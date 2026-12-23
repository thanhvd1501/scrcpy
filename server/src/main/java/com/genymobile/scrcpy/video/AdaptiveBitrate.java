package com.genymobile.scrcpy.video;

import java.util.Arrays;

/** Conservative server-only ADB bitrate policy. Times are monotonic microseconds. No pixel or wire data is retained. */
public final class AdaptiveBitrate {
    public enum Mode {
        OFF, OBSERVE, APPLY;

        public static Mode parse(String value) {
            switch (value) {
                case "off":
                    return OFF;
                case "observe":
                    return OBSERVE;
                case "apply":
                    return APPLY;
                default:
                    throw new IllegalArgumentException("Invalid adaptive_bit_rate: " + value);
            }
        }
    }

    public static final int MIN_BIT_RATE = 3_000_000;
    public static final int MAX_BIT_RATE = 12_000_000;
    private static final long WINDOW_US = 1_000_000;
    private static final long COOLDOWN_US = 2_000_000;
    private static final long VERIFY_TIMEOUT_US = 8_000_000;
    private static final int MAX_SAMPLES = 512;
    private static final int MIN_SAMPLES = 10;

    public static final class Window {
        public final long nowUs;
        public final long elapsedUs;
        public final int count;
        public final long p50Us;
        public final long p95Us;
        public final long payloadBps;
        public final boolean active;

        Window(long nowUs, long elapsedUs, int count, long p50Us, long p95Us, long payloadBps, boolean active) {
            this.nowUs = nowUs;
            this.elapsedUs = elapsedUs;
            this.count = count;
            this.p50Us = p50Us;
            this.p95Us = p95Us;
            this.payloadBps = payloadBps;
            this.active = active;
        }
    }

    public static final class Decision {
        public final String reason;
        public final int target;
        public final boolean reset;

        Decision(String reason, int target, boolean reset) {
            this.reason = reason;
            this.target = target;
            this.reset = reset;
        }
    }

    @FunctionalInterface
    public interface RateSetter {
        void setRate(int bitrate);
    }

    /** MediaCodec implementations may reject dynamic updates despite accepting the initial configuration. */
    public static boolean tryApply(int target, RateSetter setter) {
        try {
            setter.setRate(target);
            return true;
        } catch (RuntimeException e) {
            return false;
        }
    }

    private final Mode mode;
    private final int ceiling;
    private final long[] durations = new long[MAX_SAMPLES];
    private int rate;
    private long windowStart = -1;
    private int count;
    private long bytes;
    private boolean overflow;
    private int nonKeyCount;
    private int congested;
    private int clear;
    private long nextChangeUs;
    private long verifyUntil;
    private int confirmationWindows;
    private int previousRate;
    private long previousBps;

    public AdaptiveBitrate(Mode mode, int ceiling) {
        if (mode == Mode.OFF || ceiling < MIN_BIT_RATE || ceiling > MAX_BIT_RATE) {
            throw new IllegalArgumentException("Invalid adaptive bitrate configuration");
        }
        this.mode = mode;
        this.ceiling = ceiling;
        this.rate = ceiling;
    }

    public int getRate() {
        return rate;
    }

    public boolean isVerificationPending() {
        return verifyUntil != 0;
    }

    public boolean isVerificationExpired(long nowUs) {
        return isVerificationPending() && nowUs >= verifyUntil;
    }

    /** Complete a measurement window after successful non-config payload writes only. */
    public Window sample(long startUs, long endUs, int payloadBytes, boolean keyFrame) {
        if (windowStart == -1 || startUs < windowStart) {
            windowStart = startUs;
            count = 0;
            bytes = 0;
            overflow = false;
            nonKeyCount = 0;
        }
        if (endUs < startUs || payloadBytes <= 0) {
            return null;
        }
        if (count < MAX_SAMPLES) {
            durations[count++] = endUs - startUs;
            bytes += payloadBytes;
            if (!keyFrame) {
                nonKeyCount++;
            }
        } else {
            overflow = true;
        }
        long elapsed = endUs - windowStart;
        if (elapsed < WINDOW_US) {
            return null;
        }
        Arrays.sort(durations, 0, count);
        long p50 = durations[(count - 1) / 2];
        long p95 = durations[(count * 95 + 99) / 100 - 1];
        long bps = bytes * 8_000_000L / elapsed;
        // Payload activity is a proxy for non-static video, never proof of pixel motion or network jitter.
        // Observe compares against the fixed encoder, not the hypothetical rate.
        int activityRate = mode == Mode.OBSERVE ? ceiling : rate;
        boolean active = !overflow && elapsed <= 2 * WINDOW_US && count >= MIN_SAMPLES && nonKeyCount >= MIN_SAMPLES - 2
                && bps >= Math.max(256_000, activityRate / 10);
        Window window = new Window(endUs, elapsed, count, p50, p95, bps, active);
        windowStart = -1;
        return window;
    }

    public Decision evaluate(Window window) {
        if (verifyUntil != 0) {
            // Dynamic parameter updates have no MediaCodec acknowledgement. Require observed
            // output-rate evidence in active windows; inconclusive is a failure, not success.
            if (window.active) {
                boolean confirmed;
                if (rate < previousRate) {
                    confirmed = window.payloadBps <= rate * 11L / 10 && window.payloadBps <= previousBps * 9L / 10;
                } else {
                    confirmed = window.payloadBps > previousBps * 102L / 100 && window.payloadBps <= rate * 11L / 10;
                }
                confirmationWindows = confirmed ? confirmationWindows + 1 : 0;
                if (confirmationWindows >= 2) {
                    verifyUntil = 0;
                    nextChangeUs = window.nowUs + COOLDOWN_US;
                    return new Decision("rate_verified_proxy", rate, false);
                }
            }
            if (isVerificationExpired(window.nowUs)) {
                return new Decision("rate_unverified_restore_fixed", ceiling, true);
            }
            return new Decision("verifying_payload_rate", rate, false);
        }
        if (!window.active) {
            congested = 0;
            clear = 0;
            return new Decision("insufficient_or_static", rate, false);
        }
        boolean blocked = window.p95Us > 30_000 && window.p95Us - window.p50Us >= 10_000;
        boolean stable = window.p95Us < 15_000;
        congested = blocked ? Math.min(2, congested + 1) : 0;
        clear = stable ? Math.min(5, clear + 1) : 0;
        if (window.nowUs < nextChangeUs) {
            return new Decision("cooldown", rate, false);
        }
        int proposed = rate;
        String reason;
        if (congested == 2) {
            proposed = Math.max(MIN_BIT_RATE, rate * 4 / 5);
            reason = proposed == rate ? "floor_congested" : "write_blocked_reduce";
        } else if (clear == 5) {
            proposed = Math.min(ceiling, rate * 105 / 100);
            reason = proposed == rate ? "ceiling_stable" : "write_stable_increase";
        } else {
            reason = blocked ? "congestion_pending" : stable ? "stable_pending" : "not_write_congested";
        }
        if (proposed != rate) {
            previousRate = rate;
            previousBps = window.payloadBps;
            rate = proposed;
            congested = 0;
            clear = 0;
            nextChangeUs = window.nowUs + COOLDOWN_US;
            if (mode == Mode.APPLY) {
                verifyUntil = window.nowUs + VERIFY_TIMEOUT_US;
                confirmationWindows = 0;
            }
        }
        return new Decision(reason, rate, false);
    }
}
