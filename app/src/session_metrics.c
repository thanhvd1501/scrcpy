#include "session_metrics.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <SDL3/SDL_timer.h>
#ifdef _WIN32
# include <windows.h>
#endif
#include "util/benchmark_file.h"
#include "util/log.h"
#include "util/str.h"
#include "util/thread.h"

struct sc_session_metrics {
    const char *path;
    char *tmp;
    sc_thread thread;
    atomic_bool stop;
    atomic_uint frames;
    atomic_int codec;
};

static const char *
sc_session_codec_label(int codec) {
    switch (codec) {
        case AV_CODEC_ID_H264: return "\"h264\"";
        case AV_CODEC_ID_HEVC: return "\"h265\"";
        case AV_CODEC_ID_AV1: return "\"av1\"";
        default: return "null";
    }
}

static bool
sc_replace_snapshot(const char *tmp, const char *dest) {
#ifdef _WIN32
    wchar_t *a = sc_str_to_wchars(tmp);
    wchar_t *b = sc_str_to_wchars(dest);
    bool ok = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
    if (!ok && a) {
        DeleteFileW(a); // exclusively-created scratch file only
    }
    free(a);
    free(b);
    return ok;
#else
    bool ok = !rename(tmp, dest);
    if (!ok) {
        remove(tmp);
    }
    return ok;
#endif
}

static int
sc_session_metrics_run(void *userdata) {
    struct sc_session_metrics *m = userdata;
    uint64_t sequence = 0;
    sc_tick previous = sc_tick_now();
    while (!atomic_load_explicit(&m->stop, memory_order_relaxed)) {
        SDL_Delay(500);
        if (atomic_load_explicit(&m->stop, memory_order_relaxed)) {
            break;
        }
        sc_tick now = sc_tick_now();
        unsigned frames = atomic_exchange_explicit(&m->frames, 0,
                                                    memory_order_relaxed);
        int codec = atomic_load_explicit(&m->codec, memory_order_relaxed);
        sc_tick elapsed = now - previous;
        previous = now;
        FILE *file = sc_benchmark_file_open(m->tmp);
        if (!file) {
            continue;
        }
        bool wrote = fprintf(file, "{\"version\":1,\"sequence\":%" PRIu64
                             ",\"codec\":%s,\"frames\":%u,\"elapsed_us\":%"
                             PRIi64 "}\n", ++sequence,
                             sc_session_codec_label(codec), frames,
                             (int64_t) elapsed) > 0;
        bool closed = !fclose(file);
        if (wrote && closed) {
            sc_replace_snapshot(m->tmp, m->path);
        } else {
#ifdef _WIN32
            wchar_t *tmp = sc_str_to_wchars(m->tmp);
            if (tmp) {
                DeleteFileW(tmp);
                free(tmp);
            }
#else
            remove(m->tmp);
#endif
        }
    }
    return 0;
}

struct sc_session_metrics *
sc_session_metrics_open(const char *path) {
    struct sc_session_metrics *m = malloc(sizeof(*m));
    if (!m) {
        return NULL;
    }
    m->path = path;
    m->tmp = sc_str_concat(path, ".tmp");
    atomic_init(&m->stop, false);
    atomic_init(&m->frames, 0);
    atomic_init(&m->codec, AV_CODEC_ID_NONE);
    if (!m->tmp || !sc_thread_create(&m->thread, sc_session_metrics_run,
                                     "session-metrics", m)) {
        free(m->tmp);
        free(m);
        return NULL;
    }
    return m;
}

void
sc_session_metrics_codec(struct sc_session_metrics *m, enum AVCodecID codec) {
    atomic_store_explicit(&m->codec, codec, memory_order_relaxed);
}

void
sc_session_metrics_presented(struct sc_session_metrics *m) {
    atomic_fetch_add_explicit(&m->frames, 1, memory_order_relaxed);
}

void
sc_session_metrics_close(struct sc_session_metrics *m) {
    atomic_store_explicit(&m->stop, true, memory_order_relaxed);
    sc_thread_join(&m->thread, NULL);
    free(m->tmp);
    free(m);
}

