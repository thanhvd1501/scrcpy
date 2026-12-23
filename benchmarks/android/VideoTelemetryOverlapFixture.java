package com.genymobile.scrcpy.device;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;

/**
 * Exercises concurrent producer/writer copying without ever filling the queue:
 * the total offered per instance (including session) is less than its capacity.
 * A baseline run may report contention drops; the regression run requires zero.
 */
public final class VideoTelemetryOverlapFixture {

    private static final int ROUNDS = 64;
    private static final int EVENTS = 3072;
    private static final int CAPACITY = 4096;

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    private static void await(CountDownLatch latch) {
        try {
            check(latch.await(5, TimeUnit.SECONDS), "writer start/release timeout");
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new AssertionError(e);
        }
    }

    private static long metric(String summary, String name) {
        String prefix = "\"" + name + "\":";
        int start = summary.indexOf(prefix);
        check(start >= 0, "missing " + name);
        start += prefix.length();
        int end = start;
        while (end < summary.length() && Character.isDigit(summary.charAt(end))) {
            ++end;
        }
        return Long.parseLong(summary.substring(start, end));
    }

    private static long round() {
        CountDownLatch firstWrite = new CountDownLatch(1);
        CountDownLatch producerReady = new CountDownLatch(1);
        StringBuilder trace = new StringBuilder();
        VideoTelemetry telemetry = new VideoTelemetry(() -> System.nanoTime() / 1000, batch -> {
            firstWrite.countDown();
            await(producerReady);
            trace.append(batch);
            return true;
        }, CAPACITY, true);

        telemetry.onSession();
        await(firstWrite); // guarantee writer runs while the producer is active
        producerReady.countDown();
        for (int i = 0; i < EVENTS; ++i) {
            telemetry.record(VideoTelemetry.Type.WRITE_END, i, 1, false, i);
            if ((i & 15) == 0) {
                Thread.yield(); // give the writer opportunities to copy slots
            }
        }
        check(telemetry.close(), "trace close");
        String[] lines = trace.toString().split("\n");
        String summary = lines[lines.length - 1];
        check(summary.contains("\"event\":\"summary\""), "missing summary");
        long written = metric(summary, "written");
        long dropped = metric(summary, "dropped");
        check(written + dropped == EVENTS + 1, "accounting mismatch");
        check(written == lines.length - 1, "trace row count");
        check(lines[0].contains("\"event\":\"session\""), "missing session");
        long last = -1;
        for (int i = 1; i < lines.length - 1; ++i) {
            long pts = metric(lines[i], "pts_us");
            check(pts > last && pts < EVENTS && metric(lines[i], "t_us") == pts, "corrupt/reordered row");
            last = pts;
        }
        if (dropped == 0) {
            check(last == EVENTS - 1, "incomplete zero-drop trace");
        }
        return dropped;
    }

    private static void testRepeatedWrap() {
        // Only one burst is outstanding at a time. The sink signals a marker
        // after the consumer has copied the slots, so the producer can safely
        // reuse the ring over hundreds of wraparounds with no real overload.
        int burst = 128;
        int bursts = 256;
        int capacity = 257;
        Semaphore markerConsumed = new Semaphore(0);
        StringBuilder trace = new StringBuilder();
        VideoTelemetry telemetry = new VideoTelemetry(() -> 0, batch -> {
            trace.append(batch);
            if (batch.contains("\"event\":\"write_start\"")) {
                markerConsumed.release();
            }
            return true;
        }, capacity, true);
        telemetry.onSession();
        for (int b = 0; b < bursts; ++b) {
            for (int i = 0; i < burst; ++i) {
                long pts = (long) b * burst + i;
                telemetry.record(VideoTelemetry.Type.WRITE_END, pts, 1, false, pts);
            }
            telemetry.record(VideoTelemetry.Type.WRITE_START, b, 0, false, b);
            try {
                check(markerConsumed.tryAcquire(5, TimeUnit.SECONDS), "wrap marker lost");
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new AssertionError(e);
            }
        }
        check(telemetry.close(), "wrap trace close");
        String[] lines = trace.toString().split("\n");
        long expected = 0;
        for (String line : lines) {
            if (line.contains("\"event\":\"write_end\"")) {
                check(metric(line, "pts_us") == expected && metric(line, "t_us") == expected, "wrap order");
                ++expected;
            }
        }
        String summary = lines[lines.length - 1];
        check(expected == (long) burst * bursts && metric(summary, "dropped") == 0, "wrap accounting");
        check(metric(summary, "written") == 1L + (burst + 1L) * bursts, "wrap written count");
        System.out.println("wrap offered=" + (1L + (burst + 1L) * bursts) + " dropped=0 capacity=" + capacity);
    }

    public static void main(String[] args) {
        long dropped = 0;
        for (int i = 0; i < ROUNDS; ++i) {
            dropped += round();
        }
        System.out.println("offered=" + ROUNDS * (EVENTS + 1L) + " dropped=" + dropped + " rounds=" + ROUNDS
                + " capacity=" + CAPACITY);
        if (args.length == 0 || !"--observe".equals(args[0])) {
            check(dropped == 0, "unexpected drops below queue capacity");
            testRepeatedWrap();
        }
    }
}
