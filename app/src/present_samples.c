#include "present_samples.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util/benchmark_file.h"
#include "util/log.h"

#define PRESENT_CAPACITY 65536

struct sc_present_sample {
    sc_tick time;
    uint32_t epoch;
};

struct sc_present_samples {
    FILE *file;
    struct sc_present_sample *data;
    size_t capacity;
    size_t count;
    uint64_t dropped;
};

static struct sc_present_samples *
open_samples(const char *filename, size_t capacity) {
    if (!capacity || capacity > PRESENT_CAPACITY) {
        return NULL;
    }
    struct sc_present_samples *samples = malloc(sizeof(*samples));
    if (!samples) {
        LOG_OOM();
        return NULL;
    }
    samples->data = malloc(capacity * sizeof(*samples->data));
    if (!samples->data) {
        free(samples);
        LOG_OOM();
        return NULL;
    }
    samples->file = sc_benchmark_file_open(filename);
    if (!samples->file) {
        LOGE("Could not create present samples file '%s': %s", filename,
             strerror(errno));
        free(samples->data);
        free(samples);
        return NULL;
    }
    samples->capacity = capacity;
    samples->count = 0;
    samples->dropped = 0;
    // Touch storage before playback so normal first-use page commits are not
    // attributed to frame presentation. This is only for opted-in runs.
    volatile struct sc_present_sample *data = samples->data;
    for (size_t i = 0; i < capacity; ++i) {
        data[i].time = 0;
    }
    // Initialize the monotonic clock before starting media producers.
    (void) sc_tick_now();
    return samples;
}

struct sc_present_samples *
sc_present_samples_open(const char *filename) {
    return open_samples(filename, PRESENT_CAPACITY);
}

bool
sc_present_samples_conflicts_with_file(struct sc_present_samples *samples,
                                       const char *filename) {
    return samples && sc_benchmark_file_conflicts(samples->file, filename);
}

static void
record_at(struct sc_present_samples *samples, uint32_t epoch, sc_tick time) {
    if (samples->count == samples->capacity) {
        ++samples->dropped;
        return;
    }
    samples->data[samples->count++] = (struct sc_present_sample) {
        .time = time,
        .epoch = epoch,
    };
}

void
sc_present_samples_record(struct sc_present_samples *samples, uint32_t epoch) {
    if (samples) {
        record_at(samples, epoch, sc_tick_now());
    }
}

bool
sc_present_samples_close(struct sc_present_samples *samples) {
    if (!samples) {
        return true;
    }
    bool ok = true;
    FILE *file = samples->file;
    for (size_t i = 0; i < samples->count; ++i) {
        const struct sc_present_sample *sample = &samples->data[i];
        if (fprintf(file, "{\"v\":1,\"event\":\"present\",\"clock\":\"host\","
                          "\"session\":1,\"epoch\":%" PRIu32
                          ",\"t_us\":%" PRItick "}\n",
                    sample->epoch, sample->time) < 0) {
            ok = false;
            break;
        }
    }
    if (ok && fprintf(file, "{\"v\":1,\"event\":\"summary\",\"clock\":\"host\","
                            "\"written\":%" PRIu64 ",\"dropped\":%" PRIu64 "}\n",
                      (uint64_t) samples->count, samples->dropped) < 0) {
        ok = false;
    }
    if (fclose(file)) {
        ok = false;
    }
    if (!ok) {
        LOGE("Could not write present samples; output is incomplete");
    }
    if (samples->dropped) {
        LOGE("Present observer dropped %" PRIu64 " samples; comparison invalid",
             samples->dropped);
        ok = false;
    }
    free(samples->data);
    free(samples);
    return ok;
}

#ifdef SC_TEST
struct sc_present_samples *
sc_present_samples_open_test(const char *filename, size_t capacity) {
    return open_samples(filename, capacity);
}

void
sc_present_samples_record_at_test(struct sc_present_samples *samples,
                                  uint32_t epoch, sc_tick time) {
    record_at(samples, epoch, time);
}
#endif
