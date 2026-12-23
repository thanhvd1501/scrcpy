package com.genymobile.scrcpy.device;

import java.util.concurrent.atomic.AtomicBoolean;

/**
 * One-shot, opt-in video peer EOF observer. The reverse direction of the video
 * socket has no protocol; nothing received there is interpreted as a command.
 */
public final class VideoDisconnectWatcher implements Runnable {

    enum Result {
        IDLE("idle"),
        PEER_EOF("peer_eof"),
        UNEXPECTED_DATA("observer_disabled_unexpected_data"),
        PROBE_ERROR("observer_disabled_error");

        private final String marker;

        Result(String marker) {
            this.marker = marker;
        }

        String getMarker() {
            return marker;
        }
    }

    interface Probe {
        Result await();
    }

    interface Listener {
        void onFinished(Result result);
    }

    private final Probe probe;
    private final Listener listener;
    private final AtomicBoolean stopped = new AtomicBoolean();

    VideoDisconnectWatcher(Probe probe, Listener listener) {
        this.probe = probe;
        this.listener = listener;
    }

    @Override
    public void run() {
        while (!stopped.get()) {
            Result result;
            try {
                result = probe.await();
            } catch (RuntimeException e) {
                // Observation failure must not stop healthy video.
                result = Result.PROBE_ERROR;
            }
            if (result != Result.IDLE) {
                if (stopped.compareAndSet(false, true)) {
                    listener.onFinished(result);
                }
                return;
            }
        }
    }

    public void stop() {
        stopped.set(true);
    }
}
