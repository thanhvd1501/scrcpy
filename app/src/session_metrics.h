#ifndef SC_SESSION_METRICS_H
#define SC_SESSION_METRICS_H

#include <stdbool.h>
#include <libavcodec/codec_id.h>

struct sc_session_metrics;

// Optional single background sampler. No per-frame allocation, locks or I/O.
struct sc_session_metrics *
sc_session_metrics_open(const char *path);

void
sc_session_metrics_codec(struct sc_session_metrics *m, enum AVCodecID codec);

void
sc_session_metrics_presented(struct sc_session_metrics *m);

// Join after decoder and screen cease reporting.
void
sc_session_metrics_close(struct sc_session_metrics *m);

#endif

