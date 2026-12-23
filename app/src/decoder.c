#include "decoder.h"

#include <errno.h>
#include <stdio.h>
#include <libavcodec/packet.h>
#include <libavutil/avutil.h>
#include <libavutil/error.h>

#include "util/log.h"
#include "telemetry_frame.h"

/** Downcast packet_sink to decoder */
#define DOWNCAST(SINK) container_of(SINK, struct sc_decoder, packet_sink)

static AVCodecContext *
sc_decoder_create_context(const char *decoder_name, const AVCodec *codec,
                          const AVCodecParameters *params,
                          struct sc_hwdec *hwdec, bool copy_opaque) {
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    if (!ctx) {
        LOG_OOM();
        return NULL;
    }

    int r = avcodec_parameters_to_context(ctx, params);
    if (r < 0) {
        LOGE("Decoder '%s': could not set codec parameters", decoder_name);
        avcodec_free_context(&ctx);
        return NULL;
    }

    ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;

    if (copy_opaque) {
        // Propagate AVPacket.opaque_ref (the recv_date) to the decoded AVFrame
        ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
    }

    if (hwdec && !sc_hwdec_configure(hwdec, ctx)) {
        if (hwdec->hw_forced) {
            LOGE("Decoder '%s': hardware decoding unavailable", decoder_name);
            avcodec_free_context(&ctx);
            return NULL;
        }

        // Use software decoding (the codec context is left untouched)
        LOGW("Decoder '%s': hardware decoding unavailable, using software "
             "decoding", decoder_name);
    }

    r = avcodec_open2(ctx, codec, NULL);
    if (r < 0) {
        LOGE("Decoder '%s': could not open codec", decoder_name);
        avcodec_free_context(&ctx);
        return NULL;
    }

    return ctx;
}

static bool
sc_decoder_reopen_codec(struct sc_decoder *decoder, bool hw) {
    struct sc_hwdec *hwdec = hw ? decoder->hwdec : NULL;
    enum AVCodecID codec_id = decoder->params->codec_id;

    const AVCodec *codec = NULL;

    if (hwdec && hwdec->hw_type != AV_HWDEVICE_TYPE_NONE) {
        // The default decoder may not support hardware decoding (for example,
        // libdav1d is preferred for AV1, but only the native av1 decoder
        // supports the hardware devices)
        codec = sc_hwdec_find_decoder(hwdec, codec_id);
    }

    if (!codec) {
        codec = avcodec_find_decoder(codec_id);
        if (!codec) {
            LOGE("Decoder '%s': no decoder for %s", decoder->name,
                 avcodec_get_name(codec_id));
            return false;
        }
    }

    LOGD("Decoder '%s': %s", decoder->name, codec->name);

    AVCodecContext *ctx =
        sc_decoder_create_context(decoder->name, codec, decoder->params, hwdec,
                                  decoder->copy_opaque);
    if (!ctx) {
        return false;
    }

    // Delete the old context
    if (decoder->ctx) {
        avcodec_free_context(&decoder->ctx);
    }
    decoder->ctx = ctx;
    decoder->frame_decoded = false;
    return true;
}

static bool
sc_decoder_open(struct sc_decoder *decoder, const AVCodecParameters *params,
                const struct sc_stream_session *session) {
    // A video stream must have a session
    assert(session || params->codec_type != AVMEDIA_TYPE_VIDEO);

    decoder->params = avcodec_parameters_alloc();
    if (!decoder->params) {
        LOG_OOM();
        return false;
    }

    int r = avcodec_parameters_copy(decoder->params, params);
    if (r < 0) {
        LOG_OOM();
        goto error_free_params;
    }

    decoder->ctx = NULL;

    bool ok = sc_decoder_reopen_codec(decoder, true);
    if (!ok) {
        goto error_free_params;
    }

    decoder->frame = av_frame_alloc();
    if (!decoder->frame) {
        LOG_OOM();
        goto error_free_context;
    }

    if (!sc_frame_source_sinks_open(&decoder->frame_source, decoder->ctx,
                                    session)) {
        goto error_free_frame;
    }

    if (session) {
        decoder->session = *session;
        decoder->enqueue_epoch = session->telemetry_epoch;
    }

    memset(&decoder->frame_size, 0, sizeof(decoder->frame_size));

    return true;

error_free_frame:
    av_frame_free(&decoder->frame);
error_free_context:
    avcodec_free_context(&decoder->ctx);
error_free_params:
    avcodec_parameters_free(&decoder->params);

    return false;
}

static void
sc_decoder_close(struct sc_decoder *decoder) {
    sc_mutex_lock(&decoder->mutex);
    decoder->stopped = true;
    sc_cond_signal(&decoder->cond);

    // Wait until the decoder thread finished using the ctx, frame and the frame
    // sinks
    while (!decoder->ended) {
        sc_cond_wait(&decoder->cond, &decoder->mutex);
    }

    sc_mutex_unlock(&decoder->mutex);

    sc_frame_source_sinks_close(&decoder->frame_source);
    av_frame_free(&decoder->frame);
    avcodec_free_context(&decoder->ctx);
    avcodec_parameters_free(&decoder->params);
}

// In a normal build these wrappers compile down to the original calls.
#ifdef SC_DECODER_PROBE
# define SC_TIMED_DECODER_OP(d, metric, expr) ({ \
    sc_tick start_ = (d)->probe.enabled ? sc_tick_now() : 0; \
    __typeof__(expr) result_ = (expr); \
    if ((d)->probe.enabled) { \
        sc_probe_add(&(d)->probe.metric, sc_tick_now() - start_); \
    } \
    result_; \
})
#else
# define SC_TIMED_DECODER_OP(d, metric, expr) (expr)
#endif

static enum sc_sink_result
sc_decoder_process_packet(struct sc_decoder *decoder, const AVPacket *packet) {
    // Do not decode more packets before the frame sinks are ready
#ifdef SC_DECODER_PROBE
    sc_tick before_sink = decoder->probe.enabled ? sc_tick_now() : 0;
#endif
    sc_frame_source_sinks_apply_backpressure(&decoder->frame_source);
#ifdef SC_DECODER_PROBE
    if (decoder->probe.enabled) {
        sc_probe_add(&decoder->probe.sink_wait, sc_tick_now() - before_sink);
    }
#endif

    int ret = SC_TIMED_DECODER_OP(decoder, codec_call,
                                 avcodec_send_packet(decoder->ctx, packet));

    if (ret < 0 && ret != AVERROR(EAGAIN)) {
        bool fallback_to_software = decoder->ctx->hw_device_ctx
                                 && !decoder->hwdec->hw_forced
                                 && !decoder->frame_decoded;
        if (fallback_to_software) {
            LOGW("Decoder '%s': hardware decoding failed (%s), falling back "
                 "to software decoding", decoder->name, av_err2str(ret));
            if (!sc_decoder_reopen_codec(decoder, false)) {
                return SC_SINK_KO;
            }

            // Send the packet to the new decoder
            ret = SC_TIMED_DECODER_OP(decoder, codec_call,
                                      avcodec_send_packet(decoder->ctx, packet));
        }
    }

    if (ret < 0 && ret != AVERROR(EAGAIN)) {
        LOGE("Decoder '%s': could not send video packet: %s",
             decoder->name, av_err2str(ret));
        return SC_SINK_KO;
    }

    for (;;) {
        ret = SC_TIMED_DECODER_OP(decoder, codec_call,
                                  avcodec_receive_frame(decoder->ctx,
                                                        decoder->frame));
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        }

        if (ret) {
            LOGE("Decoder '%s', could not receive video frame: %s",
                 decoder->name, av_err2str(ret));
            return SC_SINK_KO;
        }

        // a frame was received
        decoder->frame_decoded = true;
        if (decoder->telemetry) {
            sc_telemetry_record(decoder->telemetry, SC_TELEMETRY_DECODE_OUT,
                                1, decoder->session.telemetry_epoch,
                                sc_telemetry_frame_pts_us(decoder->frame),
                                0, false);
        }

        if (decoder->ctx->codec_type == AVMEDIA_TYPE_VIDEO) {
            assert(decoder->frame->width >= 0);
            assert(decoder->frame->height >= 0);
            struct sc_size frame_size = {
                .width = decoder->frame->width,
                .height = decoder->frame->height,
            };
            if (decoder->frame_size.width != frame_size.width
                    || decoder->frame_size.height != frame_size.height) {
                LOGD("Decoded video size: %" PRIu32 "x%" PRIu32,
                     frame_size.width, frame_size.height);
                // The frame size has changed, check if it matches the session
                uint32_t sw = decoder->session.video.width;
                uint32_t sh = decoder->session.video.height;
                if (frame_size.width != sw || frame_size.height != sh) {
                    LOGW("Unexpected video size: %" PRIu32 "x%" PRIu32
                         " (expected %" PRIu32 "x%" PRIu32 ")",
                         frame_size.width, frame_size.height, sw, sh);

                    LOGW("The encoder did not respect the requested size, "
                         "please retry with a lower resolution "
                         "(-m/--max-size)");
                }
            }

            decoder->frame_size = frame_size;
        }

        enum sc_sink_result result =
            sc_frame_source_sinks_push(&decoder->frame_source, decoder->frame);
        av_frame_unref(decoder->frame);
        if (result != SC_SINK_OK) {
            // Not a decoder error
            return SC_SINK_STOPPED;
        }
    }

    return SC_SINK_OK;
}

static void
sc_decoder_queue_clear(struct sc_decoder *decoder) {
    struct sc_decoder_queue *queue = &decoder->queue;
#ifdef SC_DECODER_PROBE
    sc_tick stopped = decoder->probe.enabled ? sc_tick_now() : 0;
#endif
    while (!sc_vecdeque_is_empty(queue)) {
        struct sc_decoder_packet *dp = sc_vecdeque_popref(queue);
        if (dp->type == SC_DECODER_PACKET_TYPE_AV_PACKET) {
#ifdef SC_DECODER_PROBE
            if (decoder->probe.enabled) {
                sc_probe_add(&decoder->probe.discarded_residence,
                             stopped - dp->arrived);
            }
#endif
            av_packet_free(&dp->packet);
        }
    }
}

static bool
sc_decoder_decode(struct sc_decoder *decoder) {
    for (;;) {
        sc_mutex_lock(&decoder->mutex);
#ifdef SC_DECODER_PROBE
        // The worker may start before packet_sink.open(). Its immutable
        // diagnostic enable flag is set at init based on the caller's stream.
        sc_tick lock_start = decoder->probe.enabled ? sc_tick_now() : 0;
#endif
        while (!decoder->stopped && sc_vecdeque_is_empty(&decoder->queue)) {
            sc_cond_wait(&decoder->cond, &decoder->mutex);
#ifdef SC_DECODER_PROBE
            lock_start = decoder->probe.enabled ? sc_tick_now() : 0;
#endif
        }
        if (decoder->stopped) {
            sc_mutex_unlock(&decoder->mutex);
            return true;
        }

        struct sc_decoder_packet dp = sc_vecdeque_pop(&decoder->queue);
        sc_tick dequeue_time = decoder->telemetry ? sc_tick_now() : 0;
#ifdef SC_DECODER_PROBE
        bool measure = decoder->probe.enabled
                    && dp.type == SC_DECODER_PACKET_TYPE_AV_PACKET;
        if (measure) {
            --decoder->probe.packets;
            decoder->probe.bytes -= dp.packet->size;
        }
        sc_tick leaving = measure ? sc_tick_now() : 0;
#endif
        sc_mutex_unlock(&decoder->mutex);
#ifdef SC_DECODER_PROBE
        if (measure) {
            sc_probe_add(&decoder->probe.dequeue_hold, leaving - lock_start);
            sc_probe_add(&decoder->probe.residence, leaving - dp.arrived);
        }
#endif

        enum sc_sink_result result;
        if (dp.type == SC_DECODER_PACKET_TYPE_AV_PACKET) {
            if (decoder->telemetry) {
                sc_telemetry_record_at(decoder->telemetry, SC_TELEMETRY_DEQUEUE,
                                       1, decoder->session.telemetry_epoch,
                                       dp.packet->pts, dp.packet->size, false,
                                       dequeue_time);
            }
            result = sc_decoder_process_packet(decoder, dp.packet);
            av_packet_free(&dp.packet);
        } else {
            assert(dp.type == SC_DECODER_PACKET_TYPE_SESSION);
            decoder->session = dp.session;

            // The codec parameters were initialized with the size of the first
            // session
            decoder->params->width = dp.session.video.width;
            decoder->params->height = dp.session.video.height;

            // A new session starts a new stream, possibly with a different
            // size, which the hardware decoder may not support. Select the
            // decoder again, so that a software fallback applies to each
            // session separately.
            bool ok = sc_decoder_reopen_codec(decoder, true);
            if (!ok) {
                return false;
            }

            enum sc_sink_result push_result =
                sc_frame_source_sinks_push_session(&decoder->frame_source,
                                                   &dp.session);
            // Not a decoder error
            result = push_result == SC_SINK_OK ? SC_SINK_OK : SC_SINK_STOPPED;
        }

        if (result == SC_SINK_STOPPED) {
            // No error
            return true;
        }

        if (result == SC_SINK_KO) {
            return false;
        }
    }
    return true;
}

static int
run_decoder(void *data) {
    struct sc_decoder *decoder = data;

    bool success = sc_decoder_decode(decoder);

    sc_mutex_lock(&decoder->mutex);
    // Prevent the producer from pushing any new packet
    decoder->stopped = true;
    // Discard pending packets
    sc_decoder_queue_clear(decoder);

    decoder->ended = true;
    sc_cond_signal(&decoder->cond);

    sc_mutex_unlock(&decoder->mutex);

    if (!success) {
        LOGE("Decoding (%s) failed", decoder->name);
    }

    LOGD("Decoder (%s) thread ended", decoder->name);

    decoder->cbs->on_ended(decoder, success, decoder->cbs_userdata);

    return 0;
}

static AVPacket *
sc_decoder_packet_ref(const AVPacket *packet) {
    AVPacket *p = av_packet_alloc();
    if (!p) {
        LOG_OOM();
        return NULL;
    }

    if (av_packet_ref(p, packet)) {
        LOG_OOM();
        av_packet_free(&p);
        return NULL;
    }

    return p;
}

static enum sc_sink_result
sc_decoder_push(struct sc_decoder *decoder, const AVPacket *packet) {
    bool is_config = packet->pts == AV_NOPTS_VALUE;
    if (is_config) {
        // nothing to do
        return SC_SINK_OK;
    }

#ifdef SC_DECODER_PROBE
    sc_tick before_lock = decoder->probe.enabled ? sc_tick_now() : 0;
#endif
    sc_mutex_lock(&decoder->mutex);
#ifdef SC_DECODER_PROBE
    sc_tick after_lock = decoder->probe.enabled ? sc_tick_now() : 0;
#endif

    if (decoder->stopped) {
        // reject any new packet
        sc_mutex_unlock(&decoder->mutex);
        return SC_SINK_STOPPED;
    }

    AVPacket *p = sc_decoder_packet_ref(packet);
    if (!p) {
        sc_mutex_unlock(&decoder->mutex);
        return SC_SINK_KO;
    }

    struct sc_decoder_packet *dp =
        sc_vecdeque_push_uninitialized(&decoder->queue);
    if (!dp) {
        LOG_OOM();
        sc_mutex_unlock(&decoder->mutex);
        av_packet_free(&p);
        return SC_SINK_KO;
    }

    dp->type = SC_DECODER_PACKET_TYPE_AV_PACKET;
    dp->packet = p;

    // Timestamp the actual insertion. Do not hold the decoder lock to
    // publish a measurement; the consumer may already own/free p then.
    sc_tick enqueue_time = decoder->telemetry ? sc_tick_now() : 0;
#ifdef SC_DECODER_PROBE
    if (decoder->probe.enabled) {
        dp->arrived = sc_tick_now();
        ++decoder->probe.packets;
        decoder->probe.bytes += p->size;
        decoder->probe.peak_packets = MAX(decoder->probe.peak_packets,
                                          decoder->probe.packets);
        decoder->probe.peak_bytes = MAX(decoder->probe.peak_bytes,
                                        decoder->probe.bytes);
    }
#endif
    sc_cond_signal(&decoder->cond);
#ifdef SC_DECODER_PROBE
    sc_tick before_unlock = decoder->probe.enabled ? sc_tick_now() : 0;
#endif
    sc_mutex_unlock(&decoder->mutex);
#ifdef SC_DECODER_PROBE
    if (decoder->probe.enabled) {
        sc_probe_add(&decoder->probe.enqueue_wait, after_lock - before_lock);
        sc_probe_add(&decoder->probe.enqueue_hold, before_unlock - after_lock);
    }
#endif
    if (decoder->telemetry) {
        sc_telemetry_record_at(decoder->telemetry, SC_TELEMETRY_ENQUEUE, 1,
                               decoder->enqueue_epoch, packet->pts,
                               packet->size, false, enqueue_time);
    }
    return SC_SINK_OK;
}

static enum sc_sink_result
sc_decoder_push_session(struct sc_decoder *decoder,
                        const struct sc_stream_session *session) {
    sc_mutex_lock(&decoder->mutex);

    if (decoder->stopped) {
        // reject any new packet
        sc_mutex_unlock(&decoder->mutex);
        return SC_SINK_STOPPED;
    }

    struct sc_decoder_packet *dp =
        sc_vecdeque_push_uninitialized(&decoder->queue);
    if (!dp) {
        LOG_OOM();
        sc_mutex_unlock(&decoder->mutex);
        return SC_SINK_KO;
    }

    dp->type = SC_DECODER_PACKET_TYPE_SESSION;
    dp->session = *session;
    decoder->enqueue_epoch = session->telemetry_epoch;

    sc_cond_signal(&decoder->cond);

    sc_mutex_unlock(&decoder->mutex);
    return SC_SINK_OK;
}

static bool
sc_decoder_packet_sink_open(struct sc_packet_sink *sink,
                            const AVCodecParameters *params,
                            const struct sc_stream_session *session) {
    struct sc_decoder *decoder = DOWNCAST(sink);
    return sc_decoder_open(decoder, params, session);
}

static void
sc_decoder_packet_sink_close(struct sc_packet_sink *sink) {
    struct sc_decoder *decoder = DOWNCAST(sink);
    sc_decoder_close(decoder);
}

static enum sc_sink_result
sc_decoder_packet_sink_push(struct sc_packet_sink *sink,
                            const AVPacket *packet) {
    struct sc_decoder *decoder = DOWNCAST(sink);
    return sc_decoder_push(decoder, packet);
}

static enum sc_sink_result
sc_decoder_packet_sink_push_session(struct sc_packet_sink *sink,
                                    const struct sc_stream_session *session) {
    struct sc_decoder *decoder = DOWNCAST(sink);
    return sc_decoder_push_session(decoder, session);
}

bool
sc_decoder_init(struct sc_decoder *decoder, const char *name,
                struct sc_hwdec *hwdec, bool copy_opaque,
                const struct sc_decoder_callbacks *cbs, void *cbs_userdata) {
    bool ok = sc_mutex_init(&decoder->mutex);
    if (!ok) {
        return false;
    }

    ok = sc_cond_init(&decoder->cond);
    if (!ok) {
        sc_mutex_destroy(&decoder->mutex);
        return false;
    }

#ifdef SC_DECODER_PROBE
    // The caller passes a backend descriptor for video (also for software)
    // and NULL for audio. Set before the worker may start waiting.
    decoder->probe = (struct sc_decoder_probe) {.enabled = hwdec != NULL};
#endif
    decoder->name = name; // statically allocated
    sc_frame_source_init(&decoder->frame_source);

    decoder->hwdec = hwdec;
    decoder->copy_opaque = copy_opaque;
    decoder->telemetry = NULL;
    decoder->enqueue_epoch = 0;

    sc_vecdeque_init(&decoder->queue);
    decoder->stopped = false;
    decoder->ended = false;

    assert(cbs && cbs->on_ended);
    decoder->cbs = cbs;
    decoder->cbs_userdata = cbs_userdata;

    static const struct sc_packet_sink_ops ops = {
        .open = sc_decoder_packet_sink_open,
        .close = sc_decoder_packet_sink_close,
        .push = sc_decoder_packet_sink_push,
        .push_session = sc_decoder_packet_sink_push_session,
    };

    decoder->packet_sink.ops = &ops;

    return true;
}

bool
sc_decoder_start(struct sc_decoder *decoder) {
    char thread_name[16];
    // "scrcpy-vid-dec" or "scrcpy-aud-dec"
    snprintf(thread_name, sizeof(thread_name), "scrcpy-%.3s-dec",
             decoder->name);
    bool ok = sc_thread_create(&decoder->thread, run_decoder, thread_name,
                               decoder);
    if (!ok) {
        LOGE("Could not start decoder (%s) thread", decoder->name);
        return false;
    }

    return true;
}

void
sc_decoder_stop(struct sc_decoder *decoder) {
    sc_mutex_lock(&decoder->mutex);
    decoder->stopped = true;
    sc_cond_signal(&decoder->cond);
    sc_mutex_unlock(&decoder->mutex);
}

void
sc_decoder_join(struct sc_decoder *decoder) {
    sc_thread_join(&decoder->thread, NULL);
}

void
sc_decoder_destroy(struct sc_decoder *decoder) {
#ifdef SC_DECODER_PROBE
    // Producers and consumer have stopped. No I/O occurs in the decoder lock.
    if (decoder->probe.enabled) {
        const struct sc_decoder_probe *p = &decoder->probe;
        LOGI("Decoder probe: peak_packets=%" PRIu64 " peak_bytes=%" PRIu64
             " pending_at_stop=%" PRIu64, p->peak_packets, p->peak_bytes,
             p->packets);
# define LOG_PROBE(name) \
        LOGI("Decoder probe: " #name " samples=%" PRIu64 \
             " p95_upper_us=%" PRIu64 " max_us=%" PRItick, p->name.count, \
             sc_probe_p95_upper_us(&p->name), SC_TICK_TO_US(p->name.max))
        LOG_PROBE(enqueue_wait);
        LOG_PROBE(enqueue_hold);
        LOG_PROBE(dequeue_hold);
        LOG_PROBE(residence);
        LOG_PROBE(discarded_residence);
        LOG_PROBE(sink_wait);
        LOG_PROBE(codec_call);
# undef LOG_PROBE
    }
#endif
    sc_vecdeque_destroy(&decoder->queue);
    sc_cond_destroy(&decoder->cond);
    sc_mutex_destroy(&decoder->mutex);
}
