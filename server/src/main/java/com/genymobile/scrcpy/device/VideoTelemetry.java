package com.genymobile.scrcpy.device;

import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.locks.LockSupport;

/**
 * Optional, best-effort video timing only. One producer (the video thread), one
 * writer. Neither the media socket nor its buffers are retained by telemetry.
 */
public final class VideoTelemetry {

    public static final String PREFIX = "[scrcpy-telemetry] ";
    public static final long NO_PTS = Long.MIN_VALUE;
    private static final int CAPACITY = 4096;
    private static final int BATCH = 64;

    public enum Type {
        SESSION("session"),
        DEQUEUE_START("dequeue_start"),
        DEQUEUE_OUT("dequeue_out"),
        DEQUEUE_EMPTY("dequeue_empty"),
        DEQUEUE_ERROR("dequeue_error"),
        WRITE_START("write_start"),
        WRITE_END("write_end"),
        WRITE_ERROR("write_error");

        private final String name;

        Type(String name) {
            this.name = name;
        }
    }

    // Small interfaces rather than java.util.function (minSdk 21).
    public interface Clock {
        long nowUs();
    }

    public interface BatchSink {
        boolean write(String batch);
    }

    private static final class Event {
        private Type type;
        private long epoch;
        private long pts;
        private long time;
        private int bytes;
        private boolean config;

        private void set(Type type, long epoch, long pts, long time, int bytes, boolean config) {
            this.type = type;
            this.epoch = epoch;
            this.pts = config ? NO_PTS : pts;
            this.time = time;
            this.bytes = bytes;
            this.config = config;
        }

        private void copy(Event source) {
            set(source.type, source.epoch, source.pts, source.time, source.bytes, source.config);
        }

        private void format(StringBuilder out) {
            out.append(PREFIX).append("{\"v\":1,\"session\":1,\"epoch\":").append(epoch).append(",\"pts_us\":");
            if (pts == NO_PTS) {
                out.append("null");
            } else {
                out.append(pts);
            }
            out.append(",\"event\":\"").append(type.name).append("\",\"clock\":\"android\",\"t_us\":").append(time)
                    .append(",\"bytes\":").append(bytes).append(",\"config\":").append(config).append("}\n");
        }
    }

    private final Clock clock;
    private final BatchSink sink;
    private final Event[] queue;
    private final AtomicLong dropped = new AtomicLong();
    private final AtomicLong writeErrors = new AtomicLong();
    private final AtomicLong dequeueErrors = new AtomicLong();
    private final Thread writer;
    // SPSC ring, with one spare slot to distinguish full from empty.
    // The encoder thread owns writeIndex; the writer thread owns readIndex.
    // A volatile write publishes a completed slot (or releases all copied
    // slots), and the other thread's volatile read acquires that publication.
    private volatile int readIndex;
    private volatile int writeIndex;
    private long epoch = -1;
    private volatile boolean closing;
    private volatile boolean failed;

    public VideoTelemetry(Clock clock, BatchSink sink) {
        this(clock, sink, CAPACITY, true);
    }

    // Package-private deterministic fixture constructor.
    VideoTelemetry(Clock clock, BatchSink sink, int capacity, boolean start) {
        if (capacity < 1 || capacity > CAPACITY) {
            throw new IllegalArgumentException("Invalid telemetry capacity");
        }
        this.clock = clock;
        this.sink = sink;
        queue = newEvents(capacity + 1);
        writer = new Thread(this::runWriter, "video-telemetry");
        writer.setDaemon(true);
        if (start) {
            writer.start();
        }
    }

    void startWriterForTest() {
        writer.start();
    }

    private static Event[] newEvents(int length) {
        Event[] events = new Event[length];
        for (int i = 0; i < length; ++i) {
            events[i] = new Event();
        }
        return events;
    }

    public long nowUs() {
        return clock.nowUs();
    }

    // This epoch maps to the host's session header order, not encoder attempts.
    // Increment only after successfully writing a session header.
    public void onSession() {
        ++epoch;
        record(Type.SESSION, NO_PTS, 0, false, nowUs());
    }

    public void recordDequeue(Type outcome, long pts, int bytes, boolean config, long start, long end) {
        record(Type.DEQUEUE_START, pts, bytes, config, start);
        record(outcome, pts, bytes, config, end);
    }

    public void record(Type type, long pts, int bytes, boolean config, long time) {
        if (type == Type.WRITE_ERROR) {
            writeErrors.incrementAndGet();
        } else if (type == Type.DEQUEUE_ERROR) {
            dequeueErrors.incrementAndGet();
        }

        // No wait for the writer, no per-record allocation or I/O.
        if (failed || closing || epoch < 0) {
            dropped.incrementAndGet();
            return;
        }
        int write = writeIndex;
        int next = nextIndex(write);
        if (next == readIndex) {
            dropped.incrementAndGet();
            return;
        }
        queue[write].set(type, epoch, pts, time, bytes, config);
        writeIndex = next;
    }

    private int nextIndex(int index) {
        return index + 1 == queue.length ? 0 : index + 1;
    }

    private int popBatch(Event[] batch) {
        int read = readIndex;
        // Snapshot only completed slots; release them once copied to the
        // writer's private scratch batch (before any formatting or I/O).
        int write = writeIndex;
        int count = 0;
        while (read != write && count < batch.length) {
            batch[count++].copy(queue[read]);
            read = nextIndex(read);
        }
        readIndex = read;
        return count;
    }

    private void runWriter() {
        try {
            Event[] batch = newEvents(BATCH);
            StringBuilder lines = new StringBuilder(BATCH * 256);
            long written = 0;
            for (;;) {
                boolean stopping = closing;
                int count = popBatch(batch);
                if (count == 0) {
                    if (stopping) {
                        break;
                    }
                    LockSupport.parkNanos(5_000_000);
                    continue;
                }
                lines.setLength(0);
                for (int i = 0; i < count; ++i) {
                    batch[i].format(lines);
                }
                if (!sink.write(lines.toString())) {
                    failed = true;
                    return;
                }
                written += count;
            }
            lines.setLength(0);
            lines.append(PREFIX).append("{\"v\":1,\"session\":null,\"epoch\":null,\"pts_us\":null,\"event\":\"summary\","
                    + "\"clock\":\"android\",\"t_us\":").append(nowUs()).append(",\"written\":").append(written)
                    .append(",\"dropped\":").append(dropped.get()).append(",\"write_errors\":").append(writeErrors.get())
                    .append(",\"dequeue_errors\":").append(dequeueErrors.get()).append("}\n");
            if (!sink.write(lines.toString())) {
                failed = true;
            }
        } catch (RuntimeException e) {
            // Measurement failure must never stop the media stream.
            failed = true;
        }
    }

    // Called after the last producer record. Never hang server shutdown on a
    // stalled stdout pipe; an absent summary is an incomplete trace.
    public boolean close() {
        closing = true;
        LockSupport.unpark(writer);
        try {
            writer.join(2000);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return false;
        }
        return !writer.isAlive() && !failed;
    }
}
