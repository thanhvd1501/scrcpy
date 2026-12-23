package com.genymobile.scrcpy.device;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicLong;

/** Runs with a host JDK only. No Android device or simulated MediaCodec. */
public final class VideoTelemetryFixture {

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    private static final class MemorySink implements StreamPacketWriter.Sink {
        private final ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        private final IOException failure = new IOException("fixture write failure");
        private int limit = Integer.MAX_VALUE;

        @Override
        public void write(ByteBuffer buffer) throws IOException {
            while (buffer.hasRemaining()) {
                if (bytes.size() == limit) {
                    throw failure;
                }
                bytes.write(buffer.get());
            }
        }
    }

    private static final class Recorder {
        private final StringBuilder output = new StringBuilder();
        private final AtomicLong time = new AtomicLong(1000);
        private final VideoTelemetry telemetry = new VideoTelemetry(() -> time.getAndAdd(100), batch -> {
            output.append(batch);
            return true;
        }, 64, false);

        private String close() {
            telemetry.startWriterForTest();
            check(telemetry.close(), "writer drain");
            return output.toString();
        }
    }

    private static byte[] successfulWrites(Recorder recorder) throws IOException {
        MemorySink sink = new MemorySink();
        StreamPacketWriter writer = new StreamPacketWriter(sink, true, true);
        if (recorder != null) {
            writer.setTelemetry(recorder.telemetry);
        }
        writer.writeSessionMeta(1920, 1080, false);
        ByteBuffer frame = ByteBuffer.wrap(new byte[] {99, 1, 2, 3, 99});
        frame.position(1);
        frame.limit(4);
        if (recorder != null) {
            recorder.telemetry.recordDequeue(VideoTelemetry.Type.DEQUEUE_OUT, 42, 3, false, 1200, 1450);
            recorder.time.set(1600);
        }
        writer.writePacket(frame, 42, false, true);
        check(frame.position() == 4 && frame.limit() == 4, "frame offset/limit");
        ByteBuffer config = ByteBuffer.wrap(new byte[] {7, 8});
        if (recorder != null) {
            recorder.telemetry.recordDequeue(VideoTelemetry.Type.DEQUEUE_OUT, 123, 2, true, 1800, 1900);
            recorder.time.set(2000);
        }
        writer.writePacket(config, 123, true, false);
        check(config.position() == 2, "config consumed");
        writer.writeSessionMeta(1080, 1920, true);
        ByteBuffer second = ByteBuffer.allocateDirect(2);
        second.put((byte) 4).put((byte) 5).flip();
        if (recorder != null) {
            recorder.telemetry.recordDequeue(VideoTelemetry.Type.DEQUEUE_OUT, 42, 2, false, 2300, 2500);
            recorder.time.set(2600);
        }
        writer.writePacket(second, 42, false, false);
        if (recorder != null) {
            recorder.telemetry.recordDequeue(VideoTelemetry.Type.DEQUEUE_EMPTY, VideoTelemetry.NO_PTS, 0, false, 2800, 2900);
            recorder.telemetry.recordDequeue(VideoTelemetry.Type.DEQUEUE_ERROR, VideoTelemetry.NO_PTS, 0, false, 3000, 3100);
            recorder.time.set(3200);
        }
        check(second.position() == 2, "direct buffer consumed");
        return sink.bytes.toByteArray();
    }

    private static byte[] expectedWire() {
        // Independently construct the legacy wire bytes, including the resize
        // bit, keyframe and config flags, and payload length.
        ByteBuffer expected = ByteBuffer.allocate(12 * 5 + 7);
        expected.putInt(0x80000000).putInt(1920).putInt(1080);
        expected.putLong(0x200000000000002aL).putInt(3).put(new byte[] {1, 2, 3});
        expected.putLong(0x4000000000000000L).putInt(2).put(new byte[] {7, 8});
        expected.putInt(0x80000001).putInt(1080).putInt(1920);
        expected.putLong(42).putInt(2).put(new byte[] {4, 5});
        return expected.array();
    }

    private static String testWireAndEpoch() throws IOException {
        Recorder recorder = new Recorder();
        byte[] baseline = successfulWrites(null);
        check(Arrays.equals(baseline, expectedWire()), "legacy wire");
        byte[] measured = successfulWrites(recorder);
        check(Arrays.equals(baseline, measured), "telemetry must preserve wire bytes");
        String trace = recorder.close();
        check(trace.contains("\"epoch\":0,\"pts_us\":42,\"event\":\"write_end\""), "first epoch");
        check(trace.contains("\"epoch\":1,\"pts_us\":42,\"event\":\"write_end\""), "second epoch repeated PTS");
        check(trace.contains("\"epoch\":0,\"pts_us\":null,\"event\":\"write_end\""), "config PTS hidden");
        check(trace.contains("\"epoch\":0,\"pts_us\":null,\"event\":\"dequeue_out\""), "config dequeue PTS hidden");
        check(trace.contains("\"pts_us\":42,\"event\":\"dequeue_start\",\"clock\":\"android\",\"t_us\":1200"), "dequeue start");
        check(trace.contains("\"pts_us\":42,\"event\":\"dequeue_out\",\"clock\":\"android\",\"t_us\":1450"), "dequeue end");
        check(trace.contains("\"dropped\":0,\"write_errors\":0,\"dequeue_errors\":1"), "summary counters");
        return trace;
    }

    private static void testRaw() throws IOException {
        MemorySink sink = new MemorySink();
        StreamPacketWriter writer = new StreamPacketWriter(sink, false, false);
        writer.writeSessionMeta(1920, 1080, false);
        writer.writePacket(ByteBuffer.wrap(new byte[] {9, 10}), 42, false, false);
        check(Arrays.equals(sink.bytes.toByteArray(), new byte[] {9, 10}), "raw mode unchanged");
    }

    private static byte[] failedWrite(Recorder recorder, int limit, int expectedPosition) throws IOException {
        MemorySink sink = new MemorySink();
        StreamPacketWriter writer = new StreamPacketWriter(sink, true, true);
        if (recorder != null) {
            writer.setTelemetry(recorder.telemetry);
        }
        writer.writeSessionMeta(1920, 1080, false);
        sink.limit = limit;
        ByteBuffer payload = ByteBuffer.wrap(new byte[] {99, 1, 2, 3, 99});
        payload.position(1);
        payload.limit(4);
        try {
            writer.writePacket(payload, 42, false, true);
            throw new AssertionError("write should fail");
        } catch (IOException e) {
            check(e == sink.failure, "preserve original exception");
        }
        check(payload.position() == expectedPosition && payload.limit() == 4, "offset preserved on failure");
        check(sink.bytes.size() == limit, "partial write length");
        return sink.bytes.toByteArray();
    }

    private static void testFailure(int limit, int expectedPosition) throws IOException {
        Recorder recorder = new Recorder();
        check(Arrays.equals(failedWrite(null, limit, expectedPosition), failedWrite(recorder, limit, expectedPosition)), "partial wire");
        String trace = recorder.close();
        check(trace.contains("\"pts_us\":42,\"event\":\"write_start\""), "start record");
        check(trace.contains("\"pts_us\":42,\"event\":\"write_error\""), "failure record");
        check(!trace.contains("\"event\":\"write_end\""), "must not claim successful delivery");
        check(trace.contains("\"write_errors\":1"), "failure counter");
    }

    private static void testSessionRetry() throws IOException {
        Recorder recorder = new Recorder();
        MemorySink sink = new MemorySink();
        StreamPacketWriter writer = new StreamPacketWriter(sink, true, true);
        writer.setTelemetry(recorder.telemetry);
        sink.limit = 3;
        try {
            writer.writeSessionMeta(1920, 1080, false);
            throw new AssertionError("failed session header");
        } catch (IOException error) {
            check(error == sink.failure, "session error unchanged");
        }
        sink.limit = Integer.MAX_VALUE;
        writer.writeSessionMeta(1080, 1920, false);
        writer.writePacket(ByteBuffer.wrap(new byte[] {1}), 3, false, false);
        String trace = recorder.close();
        check(trace.contains("\"epoch\":0,\"pts_us\":null,\"event\":\"session\""), "first valid session epoch");
        check(!trace.contains("\"epoch\":1"), "failed session must not increment epoch");
    }

    private static void waitFor(CountDownLatch latch) {
        try {
            check(latch.await(5, TimeUnit.SECONDS), "fixture latch timeout");
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new AssertionError(e);
        }
    }

    private static void testSlowWriterAndWrap() {
        StringBuilder output = new StringBuilder();
        AtomicLong clocks = new AtomicLong();
        CountDownLatch firstWrite = new CountDownLatch(1);
        CountDownLatch release = new CountDownLatch(1);
        VideoTelemetry telemetry = new VideoTelemetry(clocks::incrementAndGet, batch -> {
            firstWrite.countDown();
            waitFor(release);
            output.append(batch);
            return true;
        }, 4, false);
        telemetry.onSession();
        telemetry.record(VideoTelemetry.Type.WRITE_START, 1, 1, false, 1);
        telemetry.startWriterForTest();
        waitFor(firstWrite);
        // With the writer blocked in I/O, queue slots 2,3,0,1 wrap.
        for (int i = 2; i <= 6; ++i) {
            telemetry.record(VideoTelemetry.Type.WRITE_END, i, 1, false, i);
        }
        release.countDown();
        check(telemetry.close(), "drain slow writer");
        String trace = output.toString();
        check(trace.contains("\"written\":6,\"dropped\":1"), "bounded queue loss");
        check(!trace.contains("\"pts_us\":6,"), "drop newest");
    }

    private static void testEmptyAndFailedSink() {
        Recorder empty = new Recorder();
        check(empty.close().contains("\"written\":0,\"dropped\":0"), "empty close");
        VideoTelemetry failed = new VideoTelemetry(() -> 0, batch -> false, 2, false);
        failed.onSession();
        failed.startWriterForTest();
        check(!failed.close(), "sink failure must not report complete");
    }

    public static void main(String[] args) throws IOException {
        String trace = testWireAndEpoch();
        testRaw();
        testFailure(12 + 5, 1); // fail inside frame header
        testFailure(12 + 12 + 1, 2); // fail inside payload
        testSessionRetry();
        testSlowWriterAndWrap();
        testEmptyAndFailedSink();
        if (args.length == 1) {
            Files.writeString(Path.of(args[0]), trace, StandardOpenOption.CREATE_NEW);
        }
        System.out.println("7 fixture scenarios passed");
    }
}
