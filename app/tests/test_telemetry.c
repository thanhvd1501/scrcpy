#include "common.h"

#include <assert.h>
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
# include <wchar.h>
#endif
#include <SDL3/SDL_timer.h>

#include "telemetry.h"
#include "util/str.h"
#include "util/thread.h"

struct fixture {
    char output[8192];
    size_t len;
    atomic_uint entered;
    atomic_uint released;
    bool fail;
    bool pause_first;
    bool pause_second;
};

static sc_tick
fake_clock(void *userdata) {
    (void) userdata;
    return 123456;
}

// Bounded waits make test failures explicit rather than hanging Meson.
static void
wait_for_value(atomic_uint *value, unsigned expected) {
    sc_tick deadline = sc_tick_now() + SC_TICK_FROM_SEC(5);
    while (atomic_load_explicit(value, memory_order_acquire) < expected) {
        assert(sc_tick_now() < deadline);
        SDL_Delay(1);
    }
}

static bool
fake_sink(void *userdata, const char *data, size_t len) {
    struct fixture *f = userdata;
    unsigned n = atomic_fetch_add_explicit(&f->entered, 1,
                                            memory_order_release) + 1;
    if ((n == 1 && f->pause_first) || (n == 2 && f->pause_second)) {
        wait_for_value(&f->released, n);
    }
    if (f->fail) {
        return false;
    }
    assert(f->len + len < sizeof(f->output));
    memcpy(f->output + f->len, data, len);
    f->len += len;
    f->output[f->len] = '\0';
    return true;
}

static void
record(struct sc_telemetry *t, int64_t pts) {
    sc_telemetry_record(t, SC_TELEMETRY_PACKET_RECV, 1, 2, pts, 42, false);
}

static void
test_disabled_and_empty(void) {
    record(NULL, 1);
    assert(sc_telemetry_close(NULL));
    struct fixture f = {0};
    struct sc_telemetry *t =
        sc_telemetry_open_test(4, fake_sink, fake_clock, &f);
    assert(t && sc_telemetry_start_test(t));
    assert(sc_telemetry_close(t));
    assert(!strcmp(f.output,
           "{\"v\":1,\"session\":null,\"epoch\":null,\"pts_us\":null,"
           "\"event\":\"summary\",\"clock\":\"host\",\"t_us\":123456,"
           "\"written\":0,\"dropped\":0}\n"));
}

static void
test_full_wrap_slow_writer_and_drain(void) {
    struct fixture f = {.pause_first = true, .pause_second = true};
    struct sc_telemetry *t =
        sc_telemetry_open_test(4, fake_sink, fake_clock, &f);
    assert(t);
    record(t, 1);
    record(t, 2);

    assert(sc_telemetry_start_test(t));
    wait_for_value(&f.entered, 1);
    // The writer has removed the first two samples and blocked in I/O.
    // Producers fill indices 2, 3, 0, 1 (wraparound) without waiting.
    record(t, 3);
    record(t, 4);
    record(t, 5);
    record(t, 6);
    record(t, 7);  // dropped
    atomic_store_explicit(&f.released, 1, memory_order_release);
    wait_for_value(&f.entered, 2);
    record(t, 8);  // accepted in newly freed space
    atomic_store_explicit(&f.released, 2, memory_order_release);

    // Close while samples may still be pending.
    assert(sc_telemetry_close(t));
    assert(strstr(f.output, "\"written\":7,\"dropped\":1"));
    assert(!strstr(f.output, "\"pts_us\":7,"));
    const char *last = f.output;
    for (int i = 1; i <= 8; ++i) {
        if (i == 7) {
            continue;
        }
        char search[32];
        snprintf(search, sizeof(search), "\"pts_us\":%d,", i);
        last = strstr(last, search);
        assert(last);
    }
}

static void
test_ticket_rollover_and_arbitrary_capacity(void) {
    struct fixture f = {.pause_first = true};
    struct sc_telemetry *t =
        sc_telemetry_open_test(3, fake_sink, fake_clock, &f);
    assert(t);
    sc_telemetry_seed_ticket_test(t, SIZE_MAX - 1);
    record(t, 1);
    record(t, 2);
    record(t, 3);
    record(t, 4); // logical capacity reached, despite four physical slots
    assert(sc_telemetry_start_test(t));
    wait_for_value(&f.entered, 1);
    record(t, 5);
    record(t, 6);
    atomic_store_explicit(&f.released, 1, memory_order_release);
    assert(sc_telemetry_close(t));
    assert(strstr(f.output, "\"written\":5,\"dropped\":1"));
    assert(!strstr(f.output, "\"pts_us\":4,"));
    const char *last = f.output;
    for (unsigned i = 1; i <= 6; ++i) {
        if (i != 4) {
            char key[32];
            snprintf(key, sizeof(key), "\"pts_us\":%u,", i);
            last = strstr(last, key);
            assert(last);
        }
    }

    struct fixture single = {0};
    t = sc_telemetry_open_test(1, fake_sink, fake_clock, &single);
    assert(t);
    record(t, 1);
    record(t, 2);
    assert(sc_telemetry_start_test(t));
    assert(sc_telemetry_close(t));
    assert(strstr(single.output, "\"written\":1,\"dropped\":1"));
}

struct preempt_fixture {
    struct fixture output;
    atomic_uint reserved;
    atomic_uint released;
};

static bool
preempt_sink(void *userdata, const char *data, size_t len) {
    struct preempt_fixture *f = userdata;
    return fake_sink(&f->output, data, len);
}

static void
preempt_hook(void *userdata, size_t ticket) {
    struct preempt_fixture *f = userdata;
    if (!ticket) {
        atomic_store_explicit(&f->reserved, 1, memory_order_release);
        wait_for_value(&f->released, 1);
    }
}

static int
run_preempted_producer(void *userdata) {
    record(userdata, 1);
    return 0;
}

static void
test_preempted_producer_and_stop(void) {
    struct preempt_fixture f = {0};
    struct sc_telemetry *t =
        sc_telemetry_open_test(4, preempt_sink, fake_clock, &f);
    assert(t);
    sc_telemetry_set_reserve_hook_test(t, preempt_hook);
    assert(sc_telemetry_start_test(t));
    sc_thread producer;
    assert(sc_thread_create(&producer, run_preempted_producer, "tel-preempt", t));
    wait_for_value(&f.reserved, 1);
    // Another producer can complete while the first slot is unpublished.
    record(t, 2);
    // The writer cannot emit anything past the incomplete head ticket.
    SDL_Delay(20);
    assert(!atomic_load_explicit(&f.output.entered, memory_order_acquire));
    atomic_store_explicit(&f.released, 1, memory_order_release);
    sc_thread_join(&producer, NULL);
    assert(sc_telemetry_close(t));
    const char *first = strstr(f.output.output, "\"pts_us\":1,");
    assert(first && strstr(first, "\"pts_us\":2,"));
    assert(strstr(f.output.output, "\"written\":2,\"dropped\":0"));
}

static void
test_schema_and_duplicate_pts(void) {
    struct fixture f = {0};
    struct sc_telemetry *t =
        sc_telemetry_open_test(5, fake_sink, fake_clock, &f);
    assert(t);
    sc_telemetry_record(t, SC_TELEMETRY_CONFIG, 1, 0, 999, 9, true);
    sc_telemetry_record(t, SC_TELEMETRY_PACKET_RECV, 1, 1, -10, 20, false);
    sc_telemetry_record_at(t, SC_TELEMETRY_DECODE_OUT, 1, 1, -10, 0, false,
                           987654);
    sc_telemetry_record(t, SC_TELEMETRY_FRAME_ACCEPT, 2, 0, -10, 0, false);
    sc_telemetry_record(t, SC_TELEMETRY_PRESENT, 2, 0, -10, 0, false);
    assert(sc_telemetry_start_test(t));
    assert(sc_telemetry_close(t));
    assert(strstr(f.output,
           "{\"v\":1,\"session\":1,\"epoch\":0,\"pts_us\":null,"
           "\"event\":\"config\",\"clock\":\"host\",\"t_us\":123456,"
           "\"bytes\":9,\"config\":true}\n"));
    assert(strstr(f.output,
           "\"session\":1,\"epoch\":1,\"pts_us\":-10,\"event\":\"packet_recv\""));
    assert(strstr(f.output,
           "\"event\":\"decode_out\",\"clock\":\"host\",\"t_us\":987654"));
    assert(strstr(f.output,
           "\"session\":2,\"epoch\":0,\"pts_us\":-10,\"event\":\"present\""));
    assert(strstr(f.output,
           "\"session\":2,\"epoch\":0,\"pts_us\":-10,\"event\":\"frame_accept\""));
    assert(strstr(f.output, "\"written\":5,\"dropped\":0"));
}

static void
test_write_error(void) {
    struct fixture f = {.fail = true};
    struct sc_telemetry *t =
        sc_telemetry_open_test(4, fake_sink, fake_clock, &f);
    assert(t);
    record(t, 123);
    assert(sc_telemetry_start_test(t));
    assert(!sc_telemetry_close(t));
    assert(!f.len);
    assert(atomic_load(&f.entered) == 1);
}

struct counts_fixture {
    uint64_t events;
    uint64_t written;
    uint64_t dropped;
    bool summary;
};

static bool
counting_sink(void *userdata, const char *data, size_t len) {
    struct counts_fixture *f = userdata;
    const char *summary = strstr(data, "\"event\":\"summary\"");
    if (summary) {
        const char *counters = strstr(summary, "\"written\":");
        assert(counters);
        int n = sscanf(counters, "\"written\":%" SCNu64 ",\"dropped\":%" SCNu64,
                       &f->written, &f->dropped);
        assert(n == 2 && !f->summary);
        f->summary = true;
    } else {
        for (size_t i = 0; i < len; ++i) {
            if (data[i] == '\n') {
                ++f->events;
            }
        }
    }
    return true;
}

#define STRESS_SAMPLE_COUNT 10000

static int
run_producer(void *userdata) {
    struct sc_telemetry *t = userdata;
    for (int i = 0; i < STRESS_SAMPLE_COUNT; ++i) {
        record(t, i);
    }
    return 0;
}

static void
test_concurrent_producers(void) {
    struct counts_fixture f = {0};
    struct sc_telemetry *t =
        sc_telemetry_open_test(32, counting_sink, fake_clock, &f);
    assert(t);
    record(t, 42);  // guaranteed accepted, before starting writer
    assert(sc_telemetry_start_test(t));
    sc_thread a, b;
    assert(sc_thread_create(&a, run_producer, "tel-producer-a", t));
    assert(sc_thread_create(&b, run_producer, "tel-producer-b", t));
    sc_thread_join(&a, NULL);
    sc_thread_join(&b, NULL);
    assert(sc_telemetry_close(t));
    assert(f.summary && f.events && f.events == f.written);
    assert(f.written + f.dropped == 2 * STRESS_SAMPLE_COUNT + 1);
}

#define SPARE_PRODUCERS 4
#define SPARE_EVENTS_PER_PRODUCER 256
#define SPARE_EVENTS (SPARE_PRODUCERS * SPARE_EVENTS_PER_PRODUCER)

struct spare_fixture {
    struct counts_fixture counts;
    bool seen[SPARE_EVENTS];
    unsigned expected;
};

static bool
spare_sink(void *userdata, const char *data, size_t len) {
    struct spare_fixture *f = userdata;
    if (!strstr(data, "\"event\":\"summary\"")) {
        const char *line = data;
        while (*line) {
            const char *key = strstr(line, "\"pts_us\":");
            assert(key);
            unsigned id;
            assert(sscanf(key, "\"pts_us\":%u,", &id) == 1);
            assert(id < f->expected);
            assert(!f->seen[id]);
            f->seen[id] = true;
            line = strchr(line, '\n');
            assert(line);
            ++line;
        }
    }
    return counting_sink(&f->counts, data, len);
}

struct spare_producer {
    struct sc_telemetry *t;
    atomic_uint *ready;
    atomic_uint *go;
    atomic_uint *turn; // optional serialized producer admission for regression
    unsigned index;
    unsigned count;
};

static int
run_spare_producer(void *userdata) {
    struct spare_producer *p = userdata;
    atomic_fetch_add_explicit(p->ready, 1, memory_order_release);
    wait_for_value(p->go, 1);
    unsigned base = p->index * p->count;
    for (unsigned i = 0; i < p->count; ++i) {
        if (p->turn) {
            wait_for_value(p->turn, i * SPARE_PRODUCERS + p->index);
        }
        record(p->t, base + i);
        if (p->turn) {
            atomic_fetch_add_explicit(p->turn, 1, memory_order_release);
        }
    }
    return 0;
}

static void
test_spare_capacity(bool serialized) {
    unsigned per_producer = serialized ? 8 : SPARE_EVENTS_PER_PRODUCER;
    unsigned expected = SPARE_PRODUCERS * per_producer;
    struct spare_fixture f = {.expected = expected};
    // Even if the writer were entirely blocked, this workload cannot fill
    // the queue. When producers compete, the bounded retry budget can still
    // be exhausted. Test exact accounting and payload uniqueness rather
    // than promising zero drops under arbitrary scheduling.
    struct sc_telemetry *t =
        sc_telemetry_open_test(4096, spare_sink, fake_clock, &f);
    assert(t && sc_telemetry_start_test(t));
    atomic_uint ready = 0;
    atomic_uint go = 0;
    atomic_uint turn = 0;
    sc_thread threads[SPARE_PRODUCERS];
    struct spare_producer producers[SPARE_PRODUCERS];
    for (unsigned i = 0; i < SPARE_PRODUCERS; ++i) {
        producers[i] = (struct spare_producer) {
            .t = t,
            .ready = &ready,
            .go = &go,
            .turn = serialized ? &turn : NULL,
            .index = i,
            .count = per_producer,
        };
        assert(sc_thread_create(&threads[i], run_spare_producer,
                                "tel-spare", &producers[i]));
    }
    wait_for_value(&ready, SPARE_PRODUCERS);
    atomic_store_explicit(&go, 1, memory_order_release);
    for (unsigned i = 0; i < SPARE_PRODUCERS; ++i) {
        sc_thread_join(&threads[i], NULL);
    }
    assert(sc_telemetry_close(t));
    assert(f.counts.summary && f.counts.written
            && f.counts.events == f.counts.written
            && f.counts.written + f.counts.dropped == expected);
    unsigned unique = 0;
    for (unsigned i = 0; i < expected; ++i) {
        unique += f.seen[i];
    }
    assert(unique == f.counts.written);
    if (serialized) {
        // No producer races: the active writer must not cause any loss,
        // unlike a ring where the consumer holds the producer's mutex.
        assert(!f.counts.dropped);
        assert(unique == expected);
    } else {
        printf("spare capacity contention: %" PRIu64 "/%u lost\n",
               f.counts.dropped, expected);
    }
}

static void
test_file(void) {
    char path[128];
    snprintf(path, sizeof(path), "test-telemetry-%" PRItick "-%u.jsonl",
             sc_tick_now(), sc_thread_get_id());
    struct sc_telemetry *t = sc_telemetry_open(path);
    assert(t);
    // Existing files must never be truncated.
    assert(!sc_telemetry_open(path));
    assert(sc_telemetry_conflicts_with_file(t, path));
    char alias[136];
    snprintf(alias, sizeof(alias), "./%s", path);
    assert(sc_telemetry_conflicts_with_file(t, alias));
#ifdef _WIN32
    // OS share mode rejects even a competing writer through a path alias.
    assert(!fopen(alias, "wb"));
#endif
    snprintf(alias, sizeof(alias), "%s.none", path);
    assert(!sc_telemetry_conflicts_with_file(t, alias));
    assert(!sc_telemetry_conflicts_with_file(NULL, path));
    assert(sc_telemetry_close(t));
    FILE *file = fopen(path, "rb");
    assert(file);
    char line[320];
    assert(fgets(line, sizeof(line), file));
    assert(strstr(line, "\"event\":\"summary\""));
    assert(strstr(line, "\"written\":0,\"dropped\":0"));
    assert(!fgets(line, sizeof(line), file));
    assert(feof(file));
    assert(!fclose(file));
    assert(!remove(path));  // remove only the file created by this test
    assert(!sc_telemetry_open(""));
}

#ifdef _WIN32
static void
test_unicode_path(void) {
    // UTF-8 for Vietnamese d with stroke, followed by o.
    char path[128];
    snprintf(path, sizeof(path), "test-\xc4\x91o-%" PRItick ".jsonl",
             sc_tick_now());
    struct sc_telemetry *t = sc_telemetry_open(path);
    assert(t && sc_telemetry_conflicts_with_file(t, path));
    assert(sc_telemetry_close(t));
    wchar_t *wide = sc_str_to_wchars(path);
    assert(wide);
    FILE *file = _wfopen(wide, L"rb");
    assert(file);
    char line[320];
    assert(fgets(line, sizeof(line), file));
    assert(strstr(line, "\"event\":\"summary\""));
    assert(!fclose(file));
    assert(!_wremove(wide));
    free(wide);
}
#endif

int
main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;
    test_disabled_and_empty();
    test_full_wrap_slow_writer_and_drain();
    test_ticket_rollover_and_arbitrary_capacity();
    test_preempted_producer_and_stop();
    test_schema_and_duplicate_pts();
    test_write_error();
    test_concurrent_producers();
    test_spare_capacity(true);
    test_spare_capacity(false);
    test_file();
#ifdef _WIN32
    test_unicode_path();
#endif
    return 0;
}
