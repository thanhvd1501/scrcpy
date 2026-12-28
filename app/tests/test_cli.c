#include "common.h"

#include <assert.h>
#include <string.h>

#include "cli.h"
#include "options.h"

static void test_flag_version(void) {
    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
        .help = false,
        .version = false,
    };

    char *argv[] = {"scrcpy", "-v"};

    bool ok = scrcpy_init_from_argv(&args, 2, argv);
    assert(ok);
    assert(!args.help);
    assert(args.version);
    assert(!args.opts.telemetry_filename);
    assert(!args.opts.telemetry_android);
}

static void test_flag_help(void) {
    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
        .help = false,
        .version = false,
    };

    char *argv[] = {"scrcpy", "-h"};

    bool ok = scrcpy_init_from_argv(&args, 2, argv);
    assert(ok);
    assert(args.help);
    assert(!args.version);
}

static void test_options(void) {
    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
        .help = false,
        .version = false,
    };

    char *argv[] = {
        "scrcpy",
        "--always-on-top",
        "--video-bit-rate", "5M",
        "--crop", "100:200:300:400",
        "--fullscreen",
        "--max-fps", "30",
        "--max-size", "1024",
        // "--no-control" is not compatible with "--turn-screen-off"
        // "--no-playback" is not compatible with "--fulscreen"
        "--port", "1234:1236",
        "--push-target", "/sdcard/Movies",
        "--record", "file",
        "--record-format", "mkv",
        "--serial", "0123456789abcdef",
        "--show-touches",
        "--turn-screen-off",
        "--prefer-text",
        "--window-title", "my device",
        "--window-x", "100",
        "--window-y", "-1",
        "--window-width", "600",
        "--window-height", "0",
        "--window-borderless",
    };

    bool ok = scrcpy_init_from_argv(&args, ARRAY_LEN(argv), argv);
    assert(ok);

    const struct scrcpy_options *opts = &args.opts;
    assert(opts->always_on_top);
    assert(opts->video_bit_rate == 5000000);
    assert(!strcmp(opts->crop, "100:200:300:400"));
    assert(opts->fullscreen);
    assert(!strcmp(opts->max_fps, "30"));
    assert(opts->max_size == 1024);
    assert(opts->port_range.first == 1234);
    assert(opts->port_range.last == 1236);
    assert(!strcmp(opts->push_target, "/sdcard/Movies"));
    assert(!strcmp(opts->record_filename, "file"));
    assert(opts->record_format == SC_RECORD_FORMAT_MKV);
    assert(!strcmp(opts->serial, "0123456789abcdef"));
    assert(opts->show_touches);
    assert(opts->turn_screen_off);
    assert(opts->key_inject_mode == SC_KEY_INJECT_MODE_TEXT);
    assert(!strcmp(opts->window_title, "my device"));
    assert(opts->window_x == 100);
    assert(opts->window_y == -1);
    assert(opts->window_width == 600);
    assert(opts->window_height == 0);
    assert(opts->window_borderless);
}

static void test_options2(void) {
    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
        .help = false,
        .version = false,
    };

    char *argv[] = {
        "scrcpy",
        "--no-control",
        "--no-playback",
        "--record", "file.mp4", // cannot enable --no-playback without recording
    };

    bool ok = scrcpy_init_from_argv(&args, ARRAY_LEN(argv), argv);
    assert(ok);

    const struct scrcpy_options *opts = &args.opts;
    assert(!opts->control);
    assert(!opts->video_playback);
    assert(!opts->audio_playback);
    assert(!strcmp(opts->record_filename, "file.mp4"));
    assert(opts->record_format == SC_RECORD_FORMAT_MP4);
}

static void test_list_options(void) {
    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
        .help = false,
        .version = false,
    };

    assert(!args.opts.list);

    char *argv[] = {
        "scrcpy",
        "--list-encoders",
        "--list-displays",
        "--list-cameras",
        "--list-camera-sizes",
        "--list-apps",
    };

    bool ok = scrcpy_init_from_argv(&args, ARRAY_LEN(argv), argv);
    assert(ok);

    const struct scrcpy_options *opts = &args.opts;
    assert(opts->list == (SC_OPTION_LIST_ENCODERS
                        | SC_OPTION_LIST_DISPLAYS
                        | SC_OPTION_LIST_CAMERAS
                        | SC_OPTION_LIST_CAMERA_SIZES
                        | SC_OPTION_LIST_APPS));
}

static void test_telemetry(void) {
    struct scrcpy_cli_args args = {
        .opts = scrcpy_options_default,
    };
    assert(!args.opts.telemetry_filename);
    assert(!args.opts.telemetry_android);

    char *argv[] = {"scrcpy", "--telemetry=host events.jsonl", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(argv) - 1, argv));
    assert(!strcmp(args.opts.telemetry_filename, "host events.jsonl"));
    assert(!args.opts.telemetry_android);

    args.opts = scrcpy_options_default;
    char *separate[] = {"scrcpy", "--telemetry", "host.jsonl", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(separate) - 1, separate));
    assert(!strcmp(args.opts.telemetry_filename, "host.jsonl"));

    args.opts = scrcpy_options_default;
    char *android_without_host[] = {"scrcpy", "--telemetry-android", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(android_without_host) - 1,
                                  android_without_host));

    args.opts = scrcpy_options_default;
    char *android[] = {"scrcpy", "--telemetry-android",
                       "--telemetry=host.jsonl", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(android) - 1, android));
    assert(args.opts.telemetry_android);
    assert(!strcmp(args.opts.telemetry_filename, "host.jsonl"));

    args.opts = scrcpy_options_default;
    char *android_no_video[] = {"scrcpy", "--telemetry-android",
                                "--telemetry=host.jsonl", "--no-video", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(android_no_video) - 1,
                                 android_no_video));

    args.opts = scrcpy_options_default;
    char *empty[] = {"scrcpy", "--telemetry=", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(empty) - 1, empty));

    args.opts = scrcpy_options_default;
    char *missing[] = {"scrcpy", "--telemetry", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(missing) - 1, missing));

    args.opts = scrcpy_options_default;
    char *no_video[] = {"scrcpy", "--telemetry=host.jsonl", "--no-video", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(no_video) - 1, no_video));

    args.opts = scrcpy_options_default;
    char *list[] = {"scrcpy", "--telemetry=host.jsonl", "--list-encoders", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(list) - 1, list));

#ifdef HAVE_USB
    args.opts = scrcpy_options_default;
    char *otg[] = {"scrcpy", "--telemetry=host.jsonl", "--otg", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(otg) - 1, otg));
#endif

    args.opts = scrcpy_options_default;
    char *collision[] = {"scrcpy", "--telemetry=video.mp4",
                         "--record=video.mp4", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(collision) - 1, collision));

    args.opts = scrcpy_options_default;
    char *record[] = {"scrcpy", "--telemetry=host.jsonl",
                      "--record=video.mp4", "--no-playback", "--no-control",
                      NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(record) - 1, record));
    assert(!strcmp(args.opts.record_filename, "video.mp4"));
    assert(!strcmp(args.opts.telemetry_filename, "host.jsonl"));
    assert(args.opts.video && !args.opts.video_playback);
}

static void test_parse_shortcut_mods(void) {
    uint8_t mods;
    bool ok;

    ok = sc_parse_shortcut_mods("lctrl", &mods);
    assert(ok);
    assert(mods == SC_SHORTCUT_MOD_LCTRL);

    ok = sc_parse_shortcut_mods("rctrl,lalt", &mods);
    assert(ok);
    assert(mods == (SC_SHORTCUT_MOD_RCTRL | SC_SHORTCUT_MOD_LALT));

    ok = sc_parse_shortcut_mods("lsuper,rsuper,lctrl", &mods);
    assert(ok);
    assert(mods == (SC_SHORTCUT_MOD_LSUPER
                  | SC_SHORTCUT_MOD_RSUPER
                  | SC_SHORTCUT_MOD_LCTRL));

    ok = sc_parse_shortcut_mods("", &mods);
    assert(!ok);

    ok = sc_parse_shortcut_mods("lctrl+", &mods);
    assert(!ok);

    ok = sc_parse_shortcut_mods("lctrl,", &mods);
    assert(!ok);

    ok = sc_parse_shortcut_mods(",lctrl", &mods);
    assert(!ok);

    ok = sc_parse_shortcut_mods("lctrl,,rctrl", &mods);
    assert(!ok);
}

static void test_present_samples(void) {
    struct scrcpy_cli_args args = {.opts = scrcpy_options_default};
    assert(!args.opts.present_samples_filename);
    char *observer[] = {"scrcpy", "--present-samples=observer.jsonl", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(observer) - 1, observer));
    assert(!strcmp(args.opts.present_samples_filename, "observer.jsonl"));
    assert(!args.opts.telemetry_filename && !args.opts.telemetry_android);

    args.opts = scrcpy_options_default;
    char *both[] = {"scrcpy", "--present-samples", "observer.jsonl",
                    "--telemetry=host.jsonl", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(both) - 1, both));
    assert(!strcmp(args.opts.present_samples_filename, "observer.jsonl"));
    assert(!strcmp(args.opts.telemetry_filename, "host.jsonl"));

    args.opts = scrcpy_options_default;
    char *empty[] = {"scrcpy", "--present-samples=", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(empty) - 1, empty));

    args.opts = scrcpy_options_default;
    char *no_playback[] = {"scrcpy", "--present-samples=observer.jsonl",
                           "--record=video.mp4", "--no-video-playback", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(no_playback) - 1, no_playback));

    args.opts = scrcpy_options_default;
    char *no_window[] = {"scrcpy", "--present-samples=observer.jsonl",
                         "--no-window", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(no_window) - 1, no_window));

    args.opts = scrcpy_options_default;
    char *list[] = {"scrcpy", "--present-samples=observer.jsonl",
                    "--list-encoders", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(list) - 1, list));

    args.opts = scrcpy_options_default;
    char *same_trace[] = {"scrcpy", "--present-samples=observer.jsonl",
                          "--telemetry=observer.jsonl", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(same_trace) - 1, same_trace));

    args.opts = scrcpy_options_default;
    char *same_record[] = {"scrcpy", "--present-samples=video.mp4",
                           "--record=video.mp4", NULL};
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(same_record) - 1, same_record));
}

static void test_adaptive_bit_rate(void) {
    struct scrcpy_cli_args args = {.opts = scrcpy_options_default};
    char *defaults[] = {"scrcpy", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(defaults) - 1, defaults));
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_OFF);

    args.opts = scrcpy_options_default;
    char *observe[] = {"scrcpy", "--adaptive-bit-rate=observe", "-n", "-b12M", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(observe) - 1, observe));
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_OBSERVE);
    assert(args.opts.video_bit_rate == 12000000 && !args.opts.control);

    args.opts = scrcpy_options_default;
    char *apply[] = {"scrcpy", "--adaptive-bit-rate", "apply", "-b3M", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(apply) - 1, apply));
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_APPLY);
    assert(args.opts.video_bit_rate == 3000000);

    args.opts = scrcpy_options_default;
    char *default_rate[] = {"scrcpy", "--adaptive-bit-rate=apply", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(default_rate) - 1, default_rate));
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_APPLY);
    assert(args.opts.video_bit_rate == 0); // 8M server default

    args.opts = scrcpy_options_default;
    char *off[] = {"scrcpy", "--adaptive-bit-rate=off", "-b1M", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(off) - 1, off));
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_OFF);

    char *bad[][4] = {
        {"scrcpy", "--adaptive-bit-rate=unknown", NULL},
        {"scrcpy", "--adaptive-bit-rate=", NULL},
        {"scrcpy", "--adaptive-bit-rate=apply", "--video-source=camera", NULL},
        {"scrcpy", "--adaptive-bit-rate=observe", "--no-video", NULL},
        {"scrcpy", "--adaptive-bit-rate=observe", "--list-encoders", NULL},
        {"scrcpy", "--adaptive-bit-rate=apply", "-b2999999", NULL},
        {"scrcpy", "--adaptive-bit-rate=observe", "-b12000001", NULL},
    };
    for (size_t i = 0; i < ARRAY_LEN(bad); ++i) {
        args.opts = scrcpy_options_default;
        int argc = bad[i][2] ? 3 : 2;
        assert(!scrcpy_init_from_argv(&args, argc, bad[i]));
    }
}

static void test_release_defaults_and_conflicts(void) {
    struct scrcpy_cli_args args = {.opts = scrcpy_options_default};
    char *defaults[] = {"scrcpy", NULL};
    assert(scrcpy_init_from_argv(&args, 1, defaults));
    assert(args.opts.video && args.opts.audio && args.opts.control);
    assert(args.opts.video_playback && args.opts.audio_playback);
    assert(args.opts.video_codec == SC_CODEC_H264 && args.opts.audio_codec == SC_CODEC_OPUS);
    assert(args.opts.video_source == SC_VIDEO_SOURCE_DISPLAY);
    assert(args.opts.video_bit_rate == 0 && !args.opts.max_fps);
    assert(args.opts.video_buffer == 0 && args.opts.hwdec_mode == SC_HWDEC_MODE_AUTO);
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_OFF);
    assert(!args.opts.telemetry_filename && !args.opts.telemetry_android);
    assert(!args.opts.present_samples_filename && !args.opts.record_filename);

    args.opts = scrcpy_options_default;
    char *fixed[] = {"scrcpy", "--adaptive-bit-rate=off", "--hwdec=disabled",
                     "--no-control", "--no-audio", "-b12M", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(fixed) - 1, fixed));
    assert(args.opts.video && args.opts.video_playback && !args.opts.control && !args.opts.audio);
    assert(args.opts.video_bit_rate == 12000000);
    assert(args.opts.hwdec_mode == SC_HWDEC_MODE_DISABLED);
    assert(args.opts.adaptive_bit_rate == SC_ADAPTIVE_BIT_RATE_OFF);

    args.opts = scrcpy_options_default;
    char *audio_only[] = {"scrcpy", "--no-video", "--no-control", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(audio_only) - 1, audio_only));
    assert(!args.opts.video && !args.opts.video_playback && args.opts.audio && !args.opts.control);

    args.opts = scrcpy_options_default;
    char *control_only[] = {"scrcpy", "--no-video", "--no-audio", NULL};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(control_only) - 1, control_only));
    assert(!args.opts.video && !args.opts.audio && args.opts.control);

    char *bad[][4] = {
        {"scrcpy", "--no-control", "--turn-screen-off", NULL},
        {"scrcpy", "--hwdec=d3d11va", "--no-video", NULL},
        {"scrcpy", "--adaptive-bit-rate=apply", "--no-video", NULL},
    };
    for (size_t i = 0; i < ARRAY_LEN(bad); ++i) {
        args.opts = scrcpy_options_default;
        assert(!scrcpy_init_from_argv(&args, 3, bad[i]));
    }
}

static void
test_presentation_gate(void) {
    struct scrcpy_cli_args args = {.opts = scrcpy_options_default};
    assert(!args.opts.presentation && !args.opts.presentation_display);
    char *ok[] = {"scrcpy", "--presentation", "--presentation-display=2"};
#ifdef _WIN32
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(ok), ok));
    assert(args.opts.presentation && args.opts.presentation_display == 2);
    assert(sc_presentation_allowed(&args.opts));
#else
    assert(!scrcpy_init_from_argv(&args, ARRAY_LEN(ok), ok));
#endif
    char *bad[][5] = {
        {"scrcpy", "--presentation", "--record=raw.mkv", NULL},
        {"scrcpy", "--presentation", "--no-video", NULL},
        {"scrcpy", "--presentation", "--no-window", NULL},
        {"scrcpy", "--presentation", "--video-source=camera", NULL},
        {"scrcpy", "--presentation-display=2", "--no-audio", NULL},
        {"scrcpy", "--presentation", "--presentation-display=0", NULL},
        {"scrcpy", "--presentation", "--presentation-display=33", NULL},
    };
    for (size_t i = 0; i < ARRAY_LEN(bad); ++i) {
        args.opts = scrcpy_options_default;
        assert(!scrcpy_init_from_argv(&args, 3, bad[i]));
    }
    args.opts = scrcpy_options_default;
    char *record[] = {"scrcpy", "--record=raw.mkv"};
    assert(scrcpy_init_from_argv(&args, ARRAY_LEN(record), record));
    assert(!sc_presentation_allowed(&args.opts));
}

static void test_ocr_opt_in(void) {
    struct scrcpy_cli_args args = {.opts=scrcpy_options_default};
    assert(!args.opts.ocr_worker);
    char *bad[]={"scrcpy","--ocr-worker=local.exe"};
    assert(!scrcpy_init_from_argv(&args,ARRAY_LEN(bad),bad));
    args.opts=scrcpy_options_default;
    char *good[]={"scrcpy","--ocr-worker=C:/fixture/worker.exe"};
#ifdef _WIN32
    assert(scrcpy_init_from_argv(&args,ARRAY_LEN(good),good));
    assert(!strcmp(args.opts.ocr_worker,"C:/fixture/worker.exe"));
#else
    assert(!scrcpy_init_from_argv(&args,ARRAY_LEN(good),good));
#endif
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;

    test_flag_version();
    test_flag_help();
    test_options();
    test_options2();
    test_list_options();
    test_telemetry();
    test_present_samples();
    test_adaptive_bit_rate();
    test_release_defaults_and_conflicts();
    test_parse_shortcut_mods();
    test_presentation_gate();
    test_ocr_opt_in();
    return 0;
}
