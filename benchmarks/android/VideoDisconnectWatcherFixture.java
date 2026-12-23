package com.genymobile.scrcpy.device;

import java.io.IOException;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;

/** Host-JDK tests of the observer state machine, including real loopback EOF. */
public final class VideoDisconnectWatcherFixture {

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    private static void await(CountDownLatch latch) {
        try {
            check(latch.await(5, TimeUnit.SECONDS), "timeout");
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new AssertionError(e);
        }
    }

    private static Thread start(VideoDisconnectWatcher watcher) {
        Thread thread = new Thread(watcher);
        thread.setDaemon(true);
        thread.start();
        return thread;
    }

    private static void join(Thread thread) throws InterruptedException {
        thread.join(5000);
        check(!thread.isAlive(), "watcher stalled");
    }

    private static void testSocket(boolean sendUnexpectedByte) throws IOException, InterruptedException {
        // The production adapter uses Android Os.poll/read. This fixture
        // supplies equivalent probe outcomes using a real host-only loopback
        // socket, not an Android device or any public listener.
        InetAddress loopback = InetAddress.getLoopbackAddress();
        try (ServerSocket listener = new ServerSocket(0, 1, loopback);
                Socket peer = new Socket(loopback, listener.getLocalPort());
                Socket observed = listener.accept()) {
            observed.setSoTimeout(20);
            AtomicReference<VideoDisconnectWatcher.Result> result = new AtomicReference<>();
            AtomicInteger notifications = new AtomicInteger();
            CountDownLatch idle = new CountDownLatch(3);
            VideoDisconnectWatcher watcher = new VideoDisconnectWatcher(() -> {
                try {
                    return observed.getInputStream().read() == -1 ? VideoDisconnectWatcher.Result.PEER_EOF
                            : VideoDisconnectWatcher.Result.UNEXPECTED_DATA;
                } catch (SocketTimeoutException e) {
                    idle.countDown();
                    return VideoDisconnectWatcher.Result.IDLE;
                } catch (IOException e) {
                    return VideoDisconnectWatcher.Result.PROBE_ERROR;
                }
            }, event -> {
                result.set(event);
                notifications.incrementAndGet();
            });
            Thread thread = start(watcher);
            await(idle);
            check(result.get() == null && thread.isAlive(), "idle timeout stopped watcher");
            if (sendUnexpectedByte) {
                peer.getOutputStream().write(42);
            } else {
                peer.shutdownOutput();
            }
            join(thread);
            check(result.get() == (sendUnexpectedByte ? VideoDisconnectWatcher.Result.UNEXPECTED_DATA
                    : VideoDisconnectWatcher.Result.PEER_EOF), "wrong socket classification");
            watcher.stop();
            watcher.run();
            check(notifications.get() == 1, "duplicate notification");
        }
    }

    private static void testLongIdleAndError() {
        AtomicInteger polls = new AtomicInteger();
        AtomicReference<VideoDisconnectWatcher.Result> result = new AtomicReference<>();
        VideoDisconnectWatcher watcher = new VideoDisconnectWatcher(() -> {
            if (polls.incrementAndGet() <= 100) {
                return VideoDisconnectWatcher.Result.IDLE;
            }
            // Unclassified failures disable observation, never indicate EOF.
            throw new IllegalStateException("fixture poll error");
        }, result::set);
        watcher.run();
        check(polls.get() == 101 && result.get() == VideoDisconnectWatcher.Result.PROBE_ERROR, "idle/error distinction");
    }

    private static void testExplicitAbort() throws InterruptedException {
        CountDownLatch probing = new CountDownLatch(1);
        CountDownLatch released = new CountDownLatch(1);
        AtomicInteger notifications = new AtomicInteger();
        VideoDisconnectWatcher watcher = new VideoDisconnectWatcher(() -> {
            probing.countDown();
            await(released);
            return VideoDisconnectWatcher.Result.PEER_EOF;
        }, result -> notifications.incrementAndGet());
        Thread thread = start(watcher);
        await(probing);
        watcher.stop();
        watcher.stop();
        released.countDown();
        join(thread);
        check(notifications.get() == 0, "aborted read reported EOF");
    }

    public static void main(String[] args) throws IOException, InterruptedException {
        testSocket(false);
        testSocket(true);
        testLongIdleAndError();
        testExplicitAbort();
        System.out.println("4 video disconnect fixture scenarios passed");
    }
}
