package com.genymobile.scrcpy.video;

import com.genymobile.scrcpy.BuildConfig;
import com.genymobile.scrcpy.Options;

public final class AdaptiveBitrateFixture {
    private static int tests;
    private static long tick;

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    private static AdaptiveBitrate.Decision next(AdaptiveBitrate policy, long p50, long p95, long bps, boolean active) {
        tick += 1_000_000;
        return policy.evaluate(new AdaptiveBitrate.Window(tick, 1_000_000, 60, p50, p95, bps, active));
    }

    private static AdaptiveBitrate.Decision congest(AdaptiveBitrate policy, long bps) {
        next(policy, 3_000, 45_000, bps, true);
        return next(policy, 3_000, 45_000, bps, true);
    }

    private static void observe() {
        tick = 0;
        AdaptiveBitrate policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.OBSERVE, 12_000_000);
        check(next(policy, 1000, 40_000, 8_000_000, true).target == 12_000_000, "one window");
        check(next(policy, 1000, 40_000, 8_000_000, true).target == 9_600_000, "20% decrease");
        check("cooldown".equals(next(policy, 1000, 40_000, 8_000_000, true).reason), "cooldown");
        next(policy, 1_000, 2_000, 8_000_000, false);
        for (int i = 0; i < 4; ++i) {
            check(next(policy, 1_000, 2_000, 8_000_000, true).target == 9_600_000, "five stable windows");
        }
        check(next(policy, 1000, 2000, 8_000_000, true).target == 10_080_000, "5% recovery");
        for (int i = 0; i < 60; ++i) {
            next(policy, 1000, 2000, 8_000_000, true);
        }
        check(policy.getRate() == 12_000_000, "ceiling");
        for (int i = 0; i < 60; ++i) {
            next(policy, 1000, 40_000, 8_000_000, true);
        }
        check(policy.getRate() == 3_000_000, "floor");
        check("floor_congested".equals(next(policy, 1000, 40_000, 8_000_000, true).reason), "floor still congested");
        tests++;
    }

    private static void conservative() {
        tick = 0;
        AdaptiveBitrate policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.OBSERVE, 8_000_000);
        for (int i = 0; i < 10; ++i) {
            check(next(policy, 30_000, 34_000, 7_000_000, true).target == 8_000_000, "blocked without variation");
            check(next(policy, 3_000, 45_000, 7_000_000, false).target == 8_000_000, "static hold");
            check(next(policy, 300, 2000, 7_000_000, true).target == 8_000_000, "decoder-only not inferred");
        }
        tests++;
    }

    private static void measure() {
        AdaptiveBitrate policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.OBSERVE, 12_000_000);
        AdaptiveBitrate.Window window = null;
        for (int i = 0; i < 20; ++i) {
            long start = i * 50_000L;
            window = policy.sample(start, start + (i < 14 ? 1_000 : 50_000), 60_000, false);
        }
        check(window != null && window.count == 20 && window.p50Us == 1000 && window.p95Us == 50_000, "p95/p50 exact");
        check(window.active && window.payloadBps == 9_600_000, "payload activity");
        check(policy.sample(3_000_000, 4_000_000, 100, false) != null, "single blocked write window");
        check(!policy.sample(5_000_000, 6_000_000, 100, false).active, "slow single source is not enough evidence");
        for (int i = 0; i < 600; ++i) {
            policy.sample(7_000_000L + i, 7_000_001L + i, 100_000, false);
        }
        check(!policy.sample(8_000_000, 8_000_001, 100_000, false).active, "bounded overflow window");
        tests++;
    }

    private static void applyConfirmed() {
        tick = 0;
        AdaptiveBitrate policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.APPLY, 12_000_000);
        check(congest(policy, 11_000_000).target == 9_600_000, "apply target");
        check("verifying_payload_rate".equals(next(policy, 1000, 5000, 9_000_000, true).reason), "first verify");
        check("rate_verified_proxy".equals(next(policy, 1000, 5000, 9_000_000, true).reason), "verified by rate proxy");
        check(!next(policy, 1000, 5000, 9_000_000, true).reset, "not reset after verified");
        tests++;
    }

    private static void applyIgnored() {
        tick = 0;
        AdaptiveBitrate policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.APPLY, 12_000_000);
        congest(policy, 11_000_000);
        for (int i = 0; i < 7; ++i) {
            check(!next(policy, 1000, 5000, 11_000_000, true).reset, "verify bounded grace");
        }
        AdaptiveBitrate.Decision reset = next(policy, 1000, 5000, 11_000_000, true);
        check(reset.reset && reset.target == 12_000_000, "ignored update restore original");
        tests++;
    }

    private static void applyMissing() {
        tick = 0;
        AdaptiveBitrate policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.APPLY, 8_000_000);
        congest(policy, 7_000_000);
        check(policy.isVerificationPending(), "poll while awaiting evidence");
        check(!policy.isVerificationExpired(tick + 7_999_999), "not expired before deadline");
        check(policy.isVerificationExpired(tick + 8_000_000), "deadline without frames");
        for (int i = 0; i < 7; ++i) {
            check(!next(policy, 1000, 5000, 0, false).reset, "missing grace");
        }
        check(next(policy, 1000, 5000, 0, false).reset, "missing evidence fallback");
        tests++;
    }

    private static void parameterRejected() {
        int[] calls = {0};
        check(AdaptiveBitrate.tryApply(9_600_000, rate -> {
            calls[0]++;
            check(rate == 9_600_000, "owner setter gets exact target");
        }), "accepted parameter");
        check(!AdaptiveBitrate.tryApply(9_600_000, rate -> {
            calls[0]++;
            throw new IllegalStateException("unsupported");
        }), "rejected parameter");
        check(calls[0] == 2, "never retry setter");
        tests++;
    }

    private static void rejects(String... args) {
        try {
            Options.parse(args);
            throw new AssertionError("accepted invalid options");
        } catch (IllegalArgumentException expected) {
            // expected
        }
    }

    private static void versions() {
        String standard = BuildConfig.VERSION_NAME;
        String optIn = standard + "-adb-adaptive-v1";
        check(Options.parse(standard).getAdaptiveBitRate() == AdaptiveBitrate.Mode.OFF, "legacy unchanged");
        check(Options.parse(optIn, "adaptive_bit_rate=observe", "control=false").getAdaptiveBitRate() == AdaptiveBitrate.Mode.OBSERVE,
                "observe with no control");
        check(Options.parse(optIn, "adaptive_bit_rate=apply", "video_bit_rate=12000000").getVideoBitRate() == 12_000_000, "apply cap");
        rejects(standard, "adaptive_bit_rate=observe");
        rejects(optIn);
        rejects(optIn, "adaptive_bit_rate=off");
        rejects(standard + "-adb-adaptive-v2", "adaptive_bit_rate=observe");
        rejects(optIn, "adaptive_bit_rate=adaptive");
        rejects(optIn, "adaptive_bit_rate=apply", "video=false");
        rejects(optIn, "adaptive_bit_rate=apply", "video_source=camera");
        rejects(optIn, "adaptive_bit_rate=apply", "send_frame_meta=false");
        rejects(optIn, "adaptive_bit_rate=apply", "video_bit_rate=2999999");
        rejects(optIn, "adaptive_bit_rate=apply", "video_bit_rate=12000001");
        rejects(optIn, "adaptive_bit_rate=apply", "video_codec_options=bitrate=4000000");
        tests++;
    }

    public static void main(String[] args) {
        observe();
        conservative();
        measure();
        applyConfirmed();
        applyIgnored();
        applyMissing();
        parameterRejected();
        versions();
        System.out.println("Adaptive bitrate fixtures passed: " + tests);
    }
}
