// Exercise the real decoder, frame sink, event and software display paths;
// no ADB, capture API, audio device, real window or private media.
#include "common.h"
#include <assert.h>
#include <stdio.h>
#include <inttypes.h>
#include "telemetry.h"
#include <string.h>
#include <SDL3/SDL.h>

#include "decoder.h"
#include "events.h"
#include "screen.h"
#include "session_ipc.h"
#include "session_metrics.h"
#include "audio_player.h"
#include "recorder.h"
#include "trait/packet_source.h"
#include "util/log.h"

struct gate {
    struct sc_frame_sink sink;
    SDL_Semaphore *entered, *resume, *pushed;
    unsigned epoch, seen;
    bool block;
};

static bool
gate_open(struct sc_frame_sink *sink, const AVCodecContext *ctx,
          const struct sc_stream_session *s) {
    (void) sink;
    assert(ctx->pix_fmt == AV_PIX_FMT_YUV420P && s->telemetry_epoch == 0);
    return true;
}

static void
gate_close(struct sc_frame_sink *sink) {
    (void) sink;
}

static void
gate_wait(struct sc_frame_sink *sink) {
    struct gate *g = container_of(sink, struct gate, sink);
    if (g->block) {
        g->block = false;
        SDL_SignalSemaphore(g->entered);
        assert(SDL_WaitSemaphoreTimeout(g->resume, 5000));
    }
}

static enum sc_sink_result
gate_session(struct sc_frame_sink *sink, const struct sc_stream_session *s) {
    struct gate *g = container_of(sink, struct gate, sink);
    // The producing thread queued frame 0, then 1, session, then 2..11.
    assert(g->seen == 2 && s->telemetry_epoch == 1);
    g->epoch = s->telemetry_epoch;
    return SC_SINK_OK;
}

static enum sc_sink_result
gate_push(struct sc_frame_sink *sink, const AVFrame *f) {
    struct gate *g = container_of(sink, struct gate, sink);
    assert(f->pts == g->seen);
    assert(g->epoch == (g->seen >= 2));
    assert(f->width == (g->epoch ? 32 : 64));
    assert(f->height == (g->epoch ? 64 : 32));
    assert(f->data[0][0] == (uint8_t) (35 + g->seen));
    ++g->seen;
    SDL_SignalSemaphore(g->pushed);
    return SC_SINK_OK;
}

static void
on_ended(struct sc_decoder *decoder, bool success, void *userdata) {
    (void) decoder;
    assert(success);
    *(bool *) userdata = true;
}

static void
event(struct sc_screen *screen, uint32_t type) {
    SDL_Event e;
    assert(sc_dequeue_event(type, &e));
    assert(sc_screen_handle_event(screen, &e));
    assert(!sc_dequeue_event(type, &e)); // duplicates would consume an empty slot
}

static bool
unavailable_texture(struct sc_interop *interop, const AVFrame *frame) {
    (void) interop;
    assert(frame->pts == 12);
    return false; // controlled failure at the texture-import boundary
}

static void
flow(bool interrupt_backlog) {
    struct sc_screen_params sp = {
        .video = true, .window_title = "native-video-fixture",
        .window_width = 128, .window_height = 96, .render_fit = SC_RENDER_FIT_LETTERBOX,
        .hwdec_mode = SC_HWDEC_MODE_AUTO,
    };
    struct sc_screen screen = {0};
    assert(sc_screen_init(&screen, &sp));
    assert(sc_screen_get_hw_type(&screen) == AV_HWDEVICE_TYPE_NONE);

    char trace[112];
    snprintf(trace, sizeof(trace), "native-video-test-%" PRIu64 "-%u.jsonl",
             SDL_GetPerformanceCounter(), (unsigned) interrupt_backlog);
    char ready[128];
    snprintf(ready, sizeof(ready), "%s.ready", trace);
    screen.session_ready = ready;
    screen.telemetry = sc_telemetry_open(trace); // exclusive create
    assert(screen.telemetry);
    struct sc_hwdec hw;
    assert(sc_hwdec_init(&hw, AV_HWDEVICE_TYPE_NONE, NULL, false, NULL));
    struct sc_decoder d;
    const struct sc_decoder_callbacks cb = {.on_ended = on_ended};
    bool ended = false;
    assert(sc_decoder_init(&d, "video", &hw, false, &cb, &ended));
    const struct sc_frame_sink_ops ops = {
        .open = gate_open, .close = gate_close, .push = gate_push,
        .push_session = gate_session, .apply_backpressure = gate_wait,
    };
    struct gate g = {
        .sink.ops = &ops, .entered = SDL_CreateSemaphore(0),
        .resume = SDL_CreateSemaphore(0), .pushed = SDL_CreateSemaphore(0),
        .block = true,
    };
    assert(g.entered && g.resume && g.pushed);
    sc_frame_source_add_sink(&d.frame_source, &screen.frame_sink);
    sc_frame_source_add_sink(&d.frame_source, &g.sink);
    struct sc_stream_session s = {.video = {.width = 64, .height = 32}};
    AVCodecParameters *par = avcodec_parameters_alloc();
    assert(par);
    par->codec_type = AVMEDIA_TYPE_VIDEO;
    par->codec_id = AV_CODEC_ID_RAWVIDEO;
    par->width = 64;
    par->height = 32;
    par->format = AV_PIX_FMT_YUV420P;
    struct sc_packet_sink *sink = &d.packet_sink;
    assert(sink->ops->open(sink, par, &s));
    avcodec_parameters_free(&par);
    event(&screen, SC_EVENT_OPEN_WINDOW);
    assert(sc_decoder_start(&d));

    enum { COUNT = 12 };
    AVBufferRef *owners[COUNT];
    for (int i = 0; i < COUNT; ++i) {
        if (i == 2) {
            s.video.width = 32;
            s.video.height = 64;
            s.telemetry_epoch = 1;
            assert(sink->ops->push_session(sink, &s) == SC_SINK_OK);
        }
        AVPacket *pkt = av_packet_alloc();
        assert(pkt && !av_new_packet(pkt, 64 * 32 * 3 / 2));
        memset(pkt->data, 128, pkt->size);
        memset(pkt->data, 35 + i, 64 * 32);
        owners[i] = av_buffer_ref(pkt->buf);
        assert(owners[i]);
        pkt->pts = i;
        assert(sink->ops->push(sink, pkt) == SC_SINK_OK);
        av_packet_free(&pkt);
        if (!i) {
            assert(SDL_WaitSemaphoreTimeout(g.entered, 5000));
        }
    }
    // Exactly one frame in flight, 11 packets + one session still queued.
    sc_mutex_lock(&d.mutex);
    assert(sc_vecdeque_size(&d.queue) == COUNT);
    sc_mutex_unlock(&d.mutex);
    if (interrupt_backlog) {
        sc_decoder_stop(&d);
        assert(sink->ops->push_session(sink, &s) == SC_SINK_STOPPED);
    }
    SDL_SignalSemaphore(g.resume);
    unsigned expected = interrupt_backlog ? 1 : COUNT;
    for (unsigned i = 0; i < expected; ++i) {
        assert(SDL_WaitSemaphoreTimeout(g.pushed, 5000));
    }
    if (!interrupt_backlog) {
        // Leave the event queue unserviced for at least 100 ms. Only the
        // newest frame should survive. Check pause/resume by deliberately
        // consuming that frame while paused and presenting it on resume.
        SDL_Delay(100);
        sc_screen_set_paused(&screen, true);
        event(&screen, SC_EVENT_NEW_FRAME);
        assert(screen.resume_frame && screen.resume_frame->pts == COUNT - 1);
        assert(!sc_frame_buffer_has_frame(&screen.fb));
        assert(!fopen(ready, "rb")); // window opened is not first video
        sc_screen_set_paused(&screen, false);
        assert(!screen.resume_frame && screen.frame->pts == COUNT - 1);
        assert(screen.frame_size.width == 32 && screen.frame_size.height == 64);
        assert(screen.frame->data[0][0] == 35 + COUNT - 1);
        sc_screen_set_orientation(&screen, SC_ORIENTATION_90);
        assert(screen.content_size.width == 64 && screen.content_size.height == 32);
        sc_screen_resize_to_pixel_perfect(&screen);
        // Exercise the screen's texture failure path instead of reporting a
        // successful present. This is a fixture, not a driver-failure claim.
        AVFrame *extra = av_frame_clone(screen.frame);
        assert(extra);
        extra->pts = COUNT;
        assert(screen.frame_sink.ops->push(&screen.frame_sink, extra) == SC_SINK_OK);
        av_frame_free(&extra);
        struct sc_interop *interop = screen.tex.interop;
        const struct sc_interop_ops *original = interop->ops;
        struct sc_interop_ops fault = *original;
        fault.import = unavailable_texture;
        interop->ops = &fault;
        SDL_Event failed;
        assert(sc_dequeue_event(SC_EVENT_NEW_FRAME, &failed));
        assert(sc_screen_handle_event(&screen, &failed)); // recoverable
        interop->ops = original;
        extra = av_frame_clone(screen.frame);
        assert(extra);
        extra->pts = COUNT + 1;
        assert(screen.frame_sink.ops->push(&screen.frame_sink, extra) == SC_SINK_OK);
        av_frame_free(&extra);
        event(&screen, SC_EVENT_NEW_FRAME);
        sc_decoder_stop(&d); // including the empty-queue wait path
    } else {
        // Quit while an unconsumed NEW_FRAME is pending.
        SDL_FlushEvent(SC_EVENT_NEW_FRAME);
    }
    sc_decoder_join(&d);
    sink->ops->close(sink);
    assert(ended && g.seen == expected);
#ifdef SC_DECODER_PROBE
    assert(d.probe.peak_packets == COUNT - 1);
    assert(d.probe.peak_bytes == (COUNT - 1) * 64 * 32 * 3 / 2);
    assert(d.probe.enqueue_wait.count == COUNT && d.probe.enqueue_hold.count == COUNT);
    assert(d.probe.residence.count == expected && d.probe.dequeue_hold.count == expected);
    assert(d.probe.sink_wait.count == expected && d.probe.codec_call.count >= 2 * expected);
    assert(d.probe.discarded_residence.count == COUNT - expected);
    assert(d.probe.packets == COUNT - expected); // discarded at stop
#endif
    sc_decoder_destroy(&d);
    sc_screen_interrupt(&screen);
    sc_screen_join(&screen);
    assert(sc_telemetry_close(screen.telemetry));
    screen.telemetry = NULL;
    sc_screen_destroy(&screen);
    FILE *f = fopen(trace, "rb");
    assert(f);
    unsigned drops = 0, accepts = 0, presents = 0, footers = 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "\"frame_drop\"")) {
            char match[80];
            snprintf(match, sizeof(match), "\"epoch\":%u,\"pts_us\":%u,",
                     drops >= 2, drops);
            assert(strstr(line, match)); // a replaced frame keeps its own epoch
            ++drops;
        }
        if (strstr(line, "\"frame_accept\"")) { ++accepts; }
        if (strstr(line, "\"present\"")) {
            assert(strstr(line, presents ? "\"pts_us\":13," : "\"pts_us\":11,"));
            ++presents;
        }
        if (strstr(line, "\"summary\"")) {
            assert(strstr(line, "\"dropped\":0}"));
            ++footers;
        }
    }
    assert(!ferror(f));
    assert(!fclose(f));
    assert(!remove(trace));
    FILE *marker = fopen(ready, "rb");
    if (interrupt_backlog) {
        assert(!marker);
    } else {
        assert(marker && fgets(line, sizeof(line), marker));
        assert(!strcmp(line, "{\"version\":1,\"type\":\"first_frame\"}\n"));
        assert(fgetc(marker) == EOF && !fclose(marker));
        assert(!remove(ready));
    }
    assert(footers == 1 && accepts == expected + (interrupt_backlog ? 0 : 2));
    assert(drops == (interrupt_backlog ? 0 : COUNT - 1));
    assert(presents == (interrupt_backlog ? 0 : 2));
    for (unsigned i = 0; i < COUNT; ++i) {
        // Decoder, queue and display have relinquished every tracked buffer.
        assert(av_buffer_get_ref_count(owners[i]) == 1);
        av_buffer_unref(&owners[i]);
    }
    sc_hwdec_destroy(&hw);
    SDL_DestroySemaphore(g.entered);
    SDL_DestroySemaphore(g.resume);
    SDL_DestroySemaphore(g.pushed);
}

// Integration mode for benchmarks/profiles/check_recording.py. Both sinks
// receive the same synthetic Annex B packets via the native packet fan-out.
static void
record_ended(struct sc_recorder *recorder, bool ok, void *userdata) {
    (void) recorder;
    assert(ok);
    *(bool *) userdata = true;
}

static void
record_fixture(const char *input, const char *output, const char *ready) {
    FILE *reservation = fopen(output, "wbx"); // refuse to overwrite existing files
    assert(reservation && !fclose(reservation));
    AVFormatContext *in = NULL;
    assert(!avformat_open_input(&in, input, NULL, NULL));
    assert(avformat_find_stream_info(in, NULL) >= 0 && in->nb_streams == 1);
    const AVCodecParameters *ip = in->streams[0]->codecpar;
    assert(ip->codec_id == AV_CODEC_ID_H264 && ip->extradata_size > 0);
    struct sc_stream_session s = {.video = {.width = ip->width, .height = ip->height}};
    AVCodecParameters *par = avcodec_parameters_alloc();
    assert(par);
    par->codec_type = AVMEDIA_TYPE_VIDEO;
    par->codec_id = AV_CODEC_ID_H264;
    par->width = ip->width;
    par->height = ip->height;
    par->format = AV_PIX_FMT_YUV420P;
    struct sc_screen scr = {0};
    const struct sc_screen_params sp = {
        .video = true, .window_title = "record-fixture",
        .window_width = 96, .window_height = 64,
        .render_fit = SC_RENDER_FIT_LETTERBOX, .hwdec_mode = SC_HWDEC_MODE_DISABLED,
    };
    assert(sc_screen_init(&scr, &sp));
    scr.session_ready = ready;
    const char *metrics_path = ready ? getenv("SCRCPY_SESSION_METRICS") : NULL;
    scr.session_metrics = metrics_path ? sc_session_metrics_open(metrics_path) : NULL;
    assert(!metrics_path || scr.session_metrics);
    struct sc_hwdec hw;
    assert(sc_hwdec_init(&hw, AV_HWDEVICE_TYPE_NONE, NULL, false, NULL));
    struct sc_decoder d;
    const struct sc_decoder_callbacks dcb = {.on_ended = on_ended};
    bool decoder_done = false, recorder_done = false;
    assert(sc_decoder_init(&d, "video", &hw, false, &dcb, &decoder_done));
    sc_frame_source_add_sink(&d.frame_source, &scr.frame_sink);
    struct sc_recorder r;
    const struct sc_recorder_callbacks rcb = {.on_ended = record_ended};
    assert(sc_recorder_init(&r, output, ready ? SC_RECORD_FORMAT_MKV : SC_RECORD_FORMAT_MP4, true, false,
                            SC_ORIENTATION_0, &rcb, &recorder_done));
    assert(sc_recorder_start(&r));
    struct sc_packet_source source;
    sc_packet_source_init(&source);
    sc_packet_source_add_sink(&source, &r.video_packet_sink);
    sc_packet_source_add_sink(&source, &d.packet_sink);
    assert(sc_packet_source_sinks_open(&source, par, &s));
    avcodec_parameters_free(&par);
    event(&scr, SC_EVENT_OPEN_WINDOW);
    assert(sc_decoder_start(&d));
    AVPacket *pkt = av_packet_alloc();
    assert(pkt && !av_new_packet(pkt, ip->extradata_size));
    memcpy(pkt->data, ip->extradata, ip->extradata_size);
    assert(sc_packet_source_sinks_push(&source, pkt) == SC_SINK_OK);
    av_packet_unref(pkt);
    int n = 0, result;
    while ((result = av_read_frame(in, pkt)) == 0) {
        pkt->pts = pkt->dts = n++ * INT64_C(100000); // known 10 Hz fixture
        assert(sc_packet_source_sinks_push(&source, pkt) == SC_SINK_OK);
        av_packet_unref(pkt);
    }
    assert(n == 12 && result == AVERROR_EOF);
    av_packet_free(&pkt);
    avformat_close_input(&in);
    SDL_Delay(100); // do not service the screen; the recorder must keep up
    sc_tick deadline = sc_tick_now() + SC_TICK_FROM_SEC(5);
    for (;;) {
        sc_mutex_lock(&scr.mutex);
        bool last = sc_frame_buffer_has_frame(&scr.fb)
                 && scr.fb.pending_frame->pts == (n - 1) * INT64_C(100000);
        sc_mutex_unlock(&scr.mutex);
        if (last) { break; }
        assert(sc_tick_now() < deadline);
        SDL_Delay(1);
    }
    event(&scr, SC_EVENT_NEW_FRAME);
    assert(scr.frame->pts == 1100000);
    if (ready) {
        SDL_TimerID watcher = sc_session_watch_parent();
        assert(watcher);
        SDL_Event ev;
        bool quit = false;
        Uint64 until = SDL_GetTicks() + 8000;
        while (!quit && SDL_GetTicks() < until) {
            quit = SDL_WaitEventTimeout(&ev, 100) && ev.type == SDL_EVENT_QUIT;
        }
        SDL_RemoveTimer(watcher);
        assert(quit);
    }
    sc_packet_source_sinks_close(&source);
    sc_decoder_join(&d);
    sc_recorder_join(&r);
    assert(decoder_done && recorder_done);
    sc_recorder_destroy(&r);
    sc_decoder_destroy(&d);
    sc_screen_interrupt(&scr);
    sc_screen_join(&scr);
    if (scr.session_metrics) {
        sc_session_metrics_close(scr.session_metrics);
    }
    sc_screen_destroy(&scr);
    sc_hwdec_destroy(&hw);
}

// A genuine decoded silent block reaches the sink, without opening a sound card.
static void
metrics_fixture(void) {
    char path[128];
    snprintf(path, sizeof(path), "native-metrics-%" PRIu64 ".json",
             SDL_GetPerformanceCounter());
    struct sc_session_metrics *m = sc_session_metrics_open(path);
    assert(m);
    sc_session_metrics_codec(m, AV_CODEC_ID_HEVC);
    for (unsigned i = 0; i < 30; ++i) {
        sc_session_metrics_presented(m);
    }
    // Wait only for the initial snapshot; no hardware clock or device.
    uint64_t deadline = SDL_GetTicks() + 3000;
    bool found = false;
    while (SDL_GetTicks() < deadline && !found) {
        FILE *f = fopen(path, "rb");
        if (f) {
            char line[256];
            if (fgets(line, sizeof(line), f)) {
                found = strstr(line, "\"codec\":\"h265\"")
                     && strstr(line, "\"frames\":30")
                     && strstr(line, "\"sequence\":1");
            }
            fclose(f);
        }
        SDL_Delay(10);
    }
    assert(found);
    sc_session_metrics_close(m);
    assert(!remove(path));
}

static void
audio_ready_fixture(void) {
    struct sc_audio_player ap;
    sc_audio_player_init(&ap, SC_TICK_FROM_MS(40), SC_TICK_FROM_MS(5));
    AVCodecContext *ctx = avcodec_alloc_context3(NULL);
    assert(ctx);
    ctx->sample_rate = 48000;
    ctx->sample_fmt = AV_SAMPLE_FMT_FLT;
    av_channel_layout_default(&ctx->ch_layout, 2);
    assert(sc_audio_regulator_init(&ap.audioreg, 2 * sizeof(float), ctx, 1920));
    AVFrame *frame = av_frame_alloc();
    assert(frame);
    frame->format = ctx->sample_fmt;
    frame->sample_rate = 48000;
    frame->nb_samples = 960;
    frame->pts = 0;
    assert(!av_channel_layout_copy(&frame->ch_layout, &ctx->ch_layout));
    assert(!av_frame_get_buffer(frame, 0));
    memset(frame->data[0], 0, 960 * 2 * sizeof(float));
    char path[96];
    snprintf(path, sizeof(path), "session-audio-%" PRIu64 ".json", SDL_GetPerformanceCounter());
    ap.session_ready = path;
    assert(ap.frame_sink.ops->push(&ap.frame_sink, frame) == SC_SINK_OK);
    assert(!ap.session_ready);
    FILE *f = fopen(path, "rb");
    char line[64];
    assert(f && fgets(line, sizeof(line), f) && !strcmp(line, "{\"version\":1,\"type\":\"first_audio\"}\n"));
    assert(!fclose(f) && !remove(path));
    av_frame_free(&frame);
    sc_audio_regulator_destroy(&ap.audioreg);
    avcodec_free_context(&ctx);
}

int
main(int argc, char **argv) {
    bool dummy = false, software = false;
    for (int i = 0; i < SDL_GetNumVideoDrivers(); ++i) {
        dummy |= !strcmp(SDL_GetVideoDriver(i), "dummy");
    }
    for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i) {
        software |= !strcmp(SDL_GetRenderDriver(i), "software");
    }
    if (!dummy || !software) {
        fprintf(stderr, "Fixture requires SDL dummy video and software renderer\n");
        return 77; // Meson skip only for builds explicitly lacking these drivers
    }
    assert(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    assert(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE));
    assert(SDL_Init(SDL_INIT_VIDEO));
    assert(!strcmp(SDL_GetCurrentVideoDriver(), "dummy"));
    sc_set_log_level(SC_LOG_LEVEL_DEBUG);
    assert(sc_main_thread_init());
    if (argc == 4 && !strcmp(argv[1], "--record-fixture")) {
        record_fixture(argv[2], argv[3], NULL);
        goto end;
    }
    // Dedicated test binary only: accept the manager's real argument vector
    // with a local synthetic input, never contact a phone.
    if (argc > 1 && getenv("SCRCPY_TEST_RECORD_FIXTURE")) {
        const char *ready = getenv("SCRCPY_SESSION_READY");
        const char *output = NULL;
        for (int i = 1; i + 1 < argc; ++i) {
            if (!strcmp(argv[i], "--record")) { output = argv[i + 1]; break; }
        }
        assert(ready && output);
        record_fixture(getenv("SCRCPY_TEST_RECORD_FIXTURE"), output, ready);
        goto end;
    }
    assert(argc == 1);
#ifdef SC_DECODER_PROBE
    struct sc_probe_metric histogram = {0};
    assert(sc_probe_p95_upper_us(&histogram) == 0);
    for (int i = 0; i < 19; ++i) { sc_probe_add(&histogram, 4); }
    sc_probe_add(&histogram, 1024);
    assert(histogram.count == 20 && histogram.max == 1024);
    assert(sc_probe_p95_upper_us(&histogram) == 7);
#endif
    metrics_fixture();
    audio_ready_fixture();
    flow(false);
    flow(true);
#ifdef HAVE_D3D11VA
    // An explicitly requested backend may not silently fall back on a
    // software-only renderer. Auto in flow() above must succeed instead.
    struct sc_screen screen = {0};
    struct sc_screen_params sp = {.video = true, .window_title = "forced",
                                  .hwdec_mode = SC_HWDEC_MODE_D3D11VA};
    assert(!sc_screen_init(&screen, &sp));
#endif
end:
    sc_main_thread_stop();
    sc_main_thread_destroy();
    SDL_Quit();
    return 0;
}
