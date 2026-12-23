#ifndef SC_DECODER_PROBE_H
#define SC_DECODER_PROBE_H

#include "common.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include "util/tick.h"

// Optional offline/bench diagnostic, never used to schedule or discard packets.
// One histogram per metric, O(1) memory. Bucket 0 is exactly zero, subsequent
// finite upper bounds are 1, 3, 7, ... microseconds.
struct sc_probe_metric {
    uint64_t bins[64];
    uint64_t count;
    sc_tick max;
};

struct sc_decoder_probe {
    bool enabled;
    uint64_t packets, bytes, peak_packets, peak_bytes;
    struct sc_probe_metric enqueue_wait, enqueue_hold, dequeue_hold;
    struct sc_probe_metric residence, discarded_residence, sink_wait, codec_call;
};

static inline void
sc_probe_add(struct sc_probe_metric *m, sc_tick duration) {
    assert(duration >= 0);
    uint64_t us = SC_TICK_TO_US(duration);
    unsigned bin = 0;
    while (us) {
        ++bin;
        us >>= 1;
    }
    ++m->bins[bin];
    ++m->count;
    if (duration > m->max) {
        m->max = duration;
    }
}

static inline uint64_t
sc_probe_p95_upper_us(const struct sc_probe_metric *m) {
    uint64_t rank = m->count - m->count / 20;
    for (unsigned i = 0; i < ARRAY_LEN(m->bins); ++i) {
        if (rank <= m->bins[i]) {
            return (UINT64_C(1) << i) - 1;
        }
        rank -= m->bins[i];
    }
    assert(false);
    return 0;
}

#endif
