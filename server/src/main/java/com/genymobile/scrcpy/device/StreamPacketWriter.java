package com.genymobile.scrcpy.device;

import java.io.IOException;
import java.nio.ByteBuffer;

/**
 * Existing wire framing, extracted to share the exact header/payload path with
 * a Java-only test sink. Telemetry only observes the writes; it does not modify
 * the payload, metadata flags or buffer positions.
 */
final class StreamPacketWriter {

    private static final long PACKET_FLAG_SESSION = 1L << 63;
    private static final long PACKET_FLAG_CONFIG = 1L << 62;
    private static final long PACKET_FLAG_KEY_FRAME = 1L << 61;

    interface Sink {
        void write(ByteBuffer buffer) throws IOException;
    }

    private final Sink sink;
    private final boolean sendStreamMeta;
    private final boolean sendFrameMeta;
    private final ByteBuffer headerBuffer = ByteBuffer.allocate(12);
    private VideoTelemetry telemetry;

    StreamPacketWriter(Sink sink, boolean sendStreamMeta, boolean sendFrameMeta) {
        this.sink = sink;
        this.sendStreamMeta = sendStreamMeta;
        this.sendFrameMeta = sendFrameMeta;
    }

    void setTelemetry(VideoTelemetry telemetry) {
        this.telemetry = telemetry;
    }

    VideoTelemetry getTelemetry() {
        return telemetry;
    }

    void writePacket(ByteBuffer buffer, long pts, boolean config, boolean keyFrame) throws IOException {
        if (telemetry == null) {
            writePacketUnmeasured(buffer, pts, config, keyFrame);
            return;
        }

        int bytes = buffer.remaining();
        long start = telemetry.nowUs();
        boolean success = false;
        try {
            writePacketUnmeasured(buffer, pts, config, keyFrame);
            success = true;
        } finally {
            long end = telemetry.nowUs();
            // Record after the I/O so queue operations are excluded from the
            // measured interval. Exceptions propagate unchanged.
            telemetry.record(VideoTelemetry.Type.WRITE_START, pts, bytes, config, start);
            telemetry.record(success ? VideoTelemetry.Type.WRITE_END : VideoTelemetry.Type.WRITE_ERROR, pts, bytes, config, end);
        }
    }

    private void writePacketUnmeasured(ByteBuffer buffer, long pts, boolean config, boolean keyFrame) throws IOException {
        if (sendFrameMeta) {
            headerBuffer.clear();
            long ptsAndFlags;
            if (config) {
                ptsAndFlags = PACKET_FLAG_CONFIG;
            } else {
                ptsAndFlags = pts;
                if (keyFrame) {
                    ptsAndFlags |= PACKET_FLAG_KEY_FRAME;
                }
            }
            headerBuffer.putLong(ptsAndFlags);
            headerBuffer.putInt(buffer.remaining());
            headerBuffer.flip();
            sink.write(headerBuffer);
        }
        sink.write(buffer);
    }

    void writeSessionMeta(int width, int height, boolean isClientResize) throws IOException {
        if (sendStreamMeta) {
            headerBuffer.clear();
            int flags = (int) (PACKET_FLAG_SESSION >> 32);
            if (isClientResize) {
                flags |= 1;
            }
            headerBuffer.putInt(flags);
            headerBuffer.putInt(width);
            headerBuffer.putInt(height);
            headerBuffer.flip();
            sink.write(headerBuffer);
            if (telemetry != null) {
                telemetry.onSession();
            }
        }
    }
}
