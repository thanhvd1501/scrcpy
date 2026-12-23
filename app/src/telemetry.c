#include "telemetry.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_timer.h>

#include "util/benchmark_file.h"
#include "util/log.h"
#include "util/thread.h"

#define QUEUE_CAPACITY 4096
#define BATCH_COUNT 64
#define MAX_EVENT_LINE 320
#define IDLE_DELAY_MS 5
// A small finite retry budget allows concurrent producers to make progress
// without introducing a writer lock, yield, sleep or unbounded spin. Loss
// accounting still applies when the budget is exhausted.
#define RESERVE_ATTEMPTS 128

struct sc_telemetry_event {
    enum sc_telemetry_event_type type;
    uint32_t session;
    uint32_t epoch;
    int64_t pts_us;
    size_t bytes;
    bool config;
    sc_tick now;
};

// Sequence-based bounded MPSC ring. For a producer ticket p, the slot is
// free at sequence p and ready for the consumer at p+1. The consumer releases
// it for reuse at p+slot_count. Atomic sequence acquire/release is what protects
// the non-atomic payload across both hand-offs, not the relaxed ticket CAS.
struct sc_telemetry_slot {
    atomic_size_t sequence;
    struct sc_telemetry_event event;
};

struct sc_telemetry {
    struct sc_telemetry_slot *queue;
    size_t capacity; // logical capacity (arbitrary in fixtures)
    size_t slot_count; // physical capacity, always a power of two
    atomic_size_t head; // single writer updates; arbitrary test sizes read
    atomic_size_t tail; // next producer ticket
    atomic_bool stopping;
    atomic_bool failed;
    atomic_uint_fast64_t dropped;
    sc_thread thread;
    FILE *file;
#ifdef SC_TEST
    sc_telemetry_test_sink sink;
    sc_telemetry_test_clock clock;
    sc_telemetry_test_reserve_hook reserve_hook;
    void *userdata;
#endif
};

static const char *
event_name(enum sc_telemetry_event_type type) {
    switch (type) {
        case SC_TELEMETRY_PACKET_RECV: return "packet_recv";
        case SC_TELEMETRY_ENQUEUE: return "enqueue";
        case SC_TELEMETRY_DEQUEUE: return "dequeue";
        case SC_TELEMETRY_DECODE_OUT: return "decode_out";
        case SC_TELEMETRY_FRAME_DROP: return "frame_drop";
        case SC_TELEMETRY_PRESENT: return "present";
        case SC_TELEMETRY_SESSION: return "session";
        case SC_TELEMETRY_CONFIG: return "config";
        case SC_TELEMETRY_FRAME_ACCEPT: return "frame_accept";
    }
    assert(false);
    return "unknown";
}

static void
count_drop(struct sc_telemetry *t) {
    atomic_fetch_add_explicit(&t->dropped, 1, memory_order_relaxed);
}

static struct sc_telemetry_slot *
reserve_slot(struct sc_telemetry *t, size_t *ticket) {
    size_t pos = atomic_load_explicit(&t->tail, memory_order_relaxed);
    for (unsigned i = 0; i < RESERVE_ATTEMPTS; ++i) {
        // Preserve exact logical capacity even for non-power-of-two fixtures.
        // The production ring's physical and logical capacities are equal,
        // so no read of the consumer ticket is needed on the normal path.
        if (t->capacity != t->slot_count) {
            size_t head = atomic_load_explicit(&t->head, memory_order_acquire);
            size_t used = pos - head;
            if (used > SIZE_MAX / 2) {
                pos = atomic_load_explicit(&t->tail, memory_order_relaxed);
                continue;
            }
            if (used >= t->capacity) {
                return NULL;
            }
        }
        // Power-of-two capacity makes indexing correct across ticket rollover.
        struct sc_telemetry_slot *slot = &t->queue[pos & (t->slot_count - 1)];
        size_t seq = atomic_load_explicit(&slot->sequence, memory_order_acquire);
        size_t delta = seq - pos;
        if (!delta) {
            // Weak CAS keeps spurious failures inside our explicit retry
            // budget on architectures with load-linked/store-conditional.
            if (atomic_compare_exchange_weak_explicit(&t->tail, &pos, pos + 1,
                                                      memory_order_relaxed,
                                                      memory_order_relaxed)) {
                *ticket = pos;
                return slot;
            }
            // On failure, pos has been updated with the competing ticket.
        } else if (delta > SIZE_MAX / 2) {
            // The prior cycle's slot has not been returned: queue full at the
            // observed ticket. Use unsigned modular ordering, not signed
            // overflow/conversion.
            return NULL;
        } else {
            // The observed ticket was stale; reload rather than waiting.
            pos = atomic_load_explicit(&t->tail, memory_order_relaxed);
        }
    }
    return NULL;
}

void
sc_telemetry_record_at(struct sc_telemetry *t,
                       enum sc_telemetry_event_type type, uint32_t session,
                       uint32_t epoch, int64_t pts_us, size_t bytes, bool config,
                       sc_tick now) {
    if (!t) {
        return;
    }

    if (atomic_load_explicit(&t->failed, memory_order_relaxed)) {
        count_drop(t);
        return;
    }

    // No writer lock or unbounded retry. Only competing producers can race
    // for the ticket; a full queue or exhausted CAS budget drops a sample.
    size_t ticket;
    struct sc_telemetry_slot *slot = reserve_slot(t, &ticket);
    if (!slot) {
        count_drop(t);
        return;
    }

#ifdef SC_TEST
    if (t->reserve_hook) {
        t->reserve_hook(t->userdata, ticket);
    }
#endif
    slot->event = (struct sc_telemetry_event) {
        .type = type,
        .session = session,
        .epoch = epoch,
        .pts_us = config ? SC_TELEMETRY_NO_PTS : pts_us,
        .bytes = bytes,
        .config = config,
        .now = now,
    };
    atomic_store_explicit(&slot->sequence, ticket + 1, memory_order_release);
}

static sc_tick
clock_now(struct sc_telemetry *t) {
#ifdef SC_TEST
    if (t->clock) {
        return t->clock(t->userdata);
    }
#else
    (void) t;
#endif
    return sc_tick_now();
}

void
sc_telemetry_record(struct sc_telemetry *t,
                    enum sc_telemetry_event_type type, uint32_t session,
                    uint32_t epoch, int64_t pts_us, size_t bytes, bool config) {
    if (!t) {
        return;
    }
    sc_telemetry_record_at(t, type, session, epoch, pts_us, bytes, config,
                           clock_now(t));
}

// The writer never reads an unpublished payload. A producer preempted after
// reserving a ticket may temporarily stop the writer at that ticket; no
// producer waits for it. Close is only called once all producers are joined.
static size_t
pop_batch(struct sc_telemetry *t, struct sc_telemetry_event *batch) {
    size_t count = 0;
    size_t pos = atomic_load_explicit(&t->head, memory_order_relaxed);
    while (count < BATCH_COUNT) {
        struct sc_telemetry_slot *slot = &t->queue[pos & (t->slot_count - 1)];
        if (atomic_load_explicit(&slot->sequence, memory_order_acquire)
                != pos + 1) {
            break;
        }
        batch[count++] = slot->event;
        atomic_store_explicit(&slot->sequence, pos + t->slot_count,
                              memory_order_release);
        ++pos;
    }
    if (count) {
        atomic_store_explicit(&t->head, pos, memory_order_release);
    }
    return count;
}

static int
format_event(char *line, size_t max, const struct sc_telemetry_event *event) {
    char pts[32];
    if (event->pts_us == SC_TELEMETRY_NO_PTS) {
        strcpy(pts, "null");
    } else {
        snprintf(pts, sizeof(pts), "%" PRIi64, event->pts_us);
    }
    return snprintf(line, max,
                    "{\"v\":1,\"session\":%" PRIu32 ",\"epoch\":%" PRIu32
                    ",\"pts_us\":%s,\"event\":\"%s\",\"clock\":\"host\""
                    ",\"t_us\":%" PRItick ",\"bytes\":%" PRIu64 ",\"config\":%s}\n",
                    event->session, event->epoch, pts, event_name(event->type),
                    event->now, (uint64_t) event->bytes,
                    event->config ? "true" : "false");
}

static bool
write_batch(struct sc_telemetry *t, const char *data, size_t len) {
#ifdef SC_TEST
    if (t->sink) {
        return t->sink(t->userdata, data, len);
    }
#endif
    return fwrite(data, 1, len, t->file) == len && fflush(t->file) == 0;
}

static int
run_writer(void *userdata) {
    struct sc_telemetry *t = userdata;
    struct sc_telemetry_event batch[BATCH_COUNT];
    char lines[BATCH_COUNT * MAX_EVENT_LINE];
    uint64_t written = 0;

    for (;;) {
        // Sample stopping before dequeue. Close guarantees the producers
        // are quiescent, so an empty batch after stopping means fully drained.
        bool stopping = atomic_load_explicit(&t->stopping, memory_order_acquire);
        size_t count = pop_batch(t, batch);
        if (!count) {
            if (stopping) {
                break;
            }
            SDL_Delay(IDLE_DELAY_MS);
            continue;
        }

        size_t len = 0;
        for (size_t i = 0; i < count; ++i) {
            int n = format_event(lines + len, sizeof(lines) - len, &batch[i]);
            if (n < 0 || (size_t) n >= sizeof(lines) - len) {
                goto error;
            }
            len += n;
        }
        if (!write_batch(t, lines, len)) {
            goto error;
        }
        written += count;
    }

    uint_fast64_t dropped = atomic_load_explicit(&t->dropped,
                                               memory_order_relaxed);
    int len = snprintf(lines, sizeof(lines),
                       "{\"v\":1,\"session\":null,\"epoch\":null,"
                       "\"pts_us\":null,\"event\":\"summary\",\"clock\":\"host\","
                       "\"t_us\":%" PRItick ",\"written\":%" PRIu64
                       ",\"dropped\":%" PRIuFAST64 "}\n",
                       clock_now(t), written, dropped);
    if (len < 0 || (size_t) len >= sizeof(lines)
            || !write_batch(t, lines, len)) {
        goto error;
    }
    if (dropped) {
        LOGW("Telemetry dropped %" PRIuFAST64 " samples", dropped);
    }
    return 0;

error:
    atomic_store_explicit(&t->failed, true, memory_order_relaxed);
    LOGE("Telemetry write or flush failed; telemetry data is incomplete");
    return 1;
}

static struct sc_telemetry *
allocate_telemetry(size_t capacity) {
    if (!capacity || capacity > QUEUE_CAPACITY) {
        return NULL;
    }
    struct sc_telemetry *t = calloc(1, sizeof(*t));
    if (!t) {
        LOG_OOM();
        return NULL;
    }
    // The sequence ring requires at least two slots. Retain the previous
    // test API's logical capacity 1..4096, rounding only physical storage.
    size_t slot_count = 2;
    while (slot_count < capacity) {
        slot_count *= 2;
    }
    t->queue = malloc(slot_count * sizeof(*t->queue));
    if (!t->queue) {
        LOG_OOM();
        free(t);
        return NULL;
    }
    t->capacity = capacity;
    t->slot_count = slot_count;
    atomic_init(&t->head, 0);
    atomic_init(&t->tail, 0);
    atomic_init(&t->stopping, false);
    atomic_init(&t->failed, false);
    atomic_init(&t->dropped, 0);
    for (size_t i = 0; i < slot_count; ++i) {
        atomic_init(&t->queue[i].sequence, i);
    }
    // Never fall back to a locking atomic implementation on the media path.
    if (!atomic_is_lock_free(&t->head)
            || !atomic_is_lock_free(&t->tail)
            || !atomic_is_lock_free(&t->queue[0].sequence)
            || !atomic_is_lock_free(&t->failed)
            || !atomic_is_lock_free(&t->dropped)) {
        LOGE("Telemetry requires lock-free queue atomics");
        free(t->queue);
        free(t);
        return NULL;
    }
    return t;
}

static void
destroy_telemetry(struct sc_telemetry *t) {
    free(t->queue);
    free(t);
}

struct sc_telemetry *
sc_telemetry_open(const char *filename) {
    struct sc_telemetry *t = allocate_telemetry(QUEUE_CAPACITY);
    if (!t) {
        return NULL;
    }
    t->file = sc_benchmark_file_open(filename);
    if (!t->file) {
        LOGE("Could not create telemetry file '%s': %s", filename,
             strerror(errno));
        destroy_telemetry(t);
        return NULL;
    }
    // Initialize the platform monotonic clock before starting new workers.
    (void) sc_tick_now();
    if (!sc_thread_create(&t->thread, run_writer, "scrcpy-tel", t)) {
        fclose(t->file);
        destroy_telemetry(t);
        return NULL;
    }
    return t;
}

bool
sc_telemetry_conflicts_with_file(struct sc_telemetry *t, const char *filename) {
    return t && sc_benchmark_file_conflicts(t->file, filename);
}

bool
sc_telemetry_close(struct sc_telemetry *t) {
    if (!t) {
        return true;
    }
    atomic_store_explicit(&t->stopping, true, memory_order_release);
    int status;
    sc_thread_join(&t->thread, &status);
    bool ok = status == 0;
    if (t->file && fclose(t->file)) {
        LOGE("Could not close telemetry file: %s", strerror(errno));
        ok = false;
    }
    destroy_telemetry(t);
    return ok;
}

#ifdef SC_TEST
struct sc_telemetry *
sc_telemetry_open_test(size_t capacity, sc_telemetry_test_sink sink,
                       sc_telemetry_test_clock clock, void *userdata) {
    struct sc_telemetry *t = allocate_telemetry(capacity);
    if (!t) {
        return NULL;
    }
    t->sink = sink;
    t->clock = clock;
    t->userdata = userdata;
    return t;
}

bool
sc_telemetry_start_test(struct sc_telemetry *t) {
    return sc_thread_create(&t->thread, run_writer, "scrcpy-tel", t);
}

void
sc_telemetry_seed_ticket_test(struct sc_telemetry *t, size_t ticket) {
    // Empty queue, before any producer or writer has started.
    atomic_store_explicit(&t->head, ticket, memory_order_relaxed);
    atomic_store_explicit(&t->tail, ticket, memory_order_relaxed);
    for (size_t i = 0; i < t->slot_count; ++i) {
        size_t pos = ticket + i;
        atomic_store_explicit(&t->queue[pos & (t->slot_count - 1)].sequence,
                              pos, memory_order_relaxed);
    }
}

void
sc_telemetry_set_reserve_hook_test(struct sc_telemetry *t,
                                  sc_telemetry_test_reserve_hook hook) {
    t->reserve_hook = hook;
}
#endif
