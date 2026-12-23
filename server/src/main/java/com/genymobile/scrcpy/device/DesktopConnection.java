package com.genymobile.scrcpy.device;

import com.genymobile.scrcpy.control.ControlChannel;
import com.genymobile.scrcpy.util.IO;
import com.genymobile.scrcpy.util.Ln;
import com.genymobile.scrcpy.util.StringUtils;

import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.net.LocalSocketAddress;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructPollfd;

import java.io.Closeable;
import java.io.FileDescriptor;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.nio.charset.StandardCharsets;

public final class DesktopConnection implements Closeable {

    private static final int DEVICE_NAME_FIELD_LENGTH = 64;

    private static final String SOCKET_NAME_PREFIX = "scrcpy";

    private static final int SEND_TIMEOUT_MS = 10000;

    private final LocalSocket videoSocket;
    private final FileDescriptor videoFd;

    private final LocalSocket audioSocket;
    private final FileDescriptor audioFd;

    private final LocalSocket controlSocket;
    private final ControlChannel controlChannel;

    private DesktopConnection(LocalSocket videoSocket, LocalSocket audioSocket, LocalSocket controlSocket) throws IOException {
        this.videoSocket = videoSocket;
        this.audioSocket = audioSocket;
        this.controlSocket = controlSocket;

        videoFd = videoSocket != null ? videoSocket.getFileDescriptor() : null;
        audioFd = audioSocket != null ? audioSocket.getFileDescriptor() : null;
        controlChannel = controlSocket != null ? new ControlChannel(controlSocket) : null;
    }

    private static LocalSocket connect(String abstractName) throws IOException {
        LocalSocket localSocket = new LocalSocket();
        localSocket.connect(new LocalSocketAddress(abstractName));
        return localSocket;
    }

    private static String getSocketName(int scid) {
        if (scid == -1) {
            // If no SCID is set, use "scrcpy" to simplify using scrcpy-server alone
            return SOCKET_NAME_PREFIX;
        }

        return SOCKET_NAME_PREFIX + String.format("_%08x", scid);
    }

    public static DesktopConnection open(int scid, boolean tunnelForward, boolean video, boolean audio, boolean control, boolean sendDummyByte)
            throws IOException {
        String socketName = getSocketName(scid);

        LocalSocket videoSocket = null;
        LocalSocket audioSocket = null;
        LocalSocket controlSocket = null;
        try {
            if (tunnelForward) {
                try (LocalServerSocket localServerSocket = new LocalServerSocket(socketName)) {
                    if (video) {
                        videoSocket = localServerSocket.accept();
                        if (sendDummyByte) {
                            // send one byte so the client may read() to detect a connection error
                            videoSocket.getOutputStream().write(0);
                            sendDummyByte = false;
                        }
                    }
                    if (audio) {
                        audioSocket = localServerSocket.accept();
                        if (sendDummyByte) {
                            // send one byte so the client may read() to detect a connection error
                            audioSocket.getOutputStream().write(0);
                            sendDummyByte = false;
                        }
                    }
                    if (control) {
                        controlSocket = localServerSocket.accept();
                        if (sendDummyByte) {
                            // send one byte so the client may read() to detect a connection error
                            controlSocket.getOutputStream().write(0);
                            sendDummyByte = false;
                        }
                    }
                }
            } else {
                if (video) {
                    videoSocket = connect(socketName);
                }
                if (audio) {
                    audioSocket = connect(socketName);
                }
                if (control) {
                    controlSocket = connect(socketName);
                }
            }

            // setSoTimeout() sets both SO_RCVTIMEO and SO_SNDTIMEO. In the
            // usual media path only SO_SNDTIMEO matters; an optional telemetry
            // observer polls the video read half to detect peer EOF.
            if (videoSocket != null) {
                videoSocket.setSoTimeout(SEND_TIMEOUT_MS);
            }
            if (audioSocket != null) {
                audioSocket.setSoTimeout(SEND_TIMEOUT_MS);
            }
        } catch (IOException | RuntimeException e) {
            if (videoSocket != null) {
                videoSocket.close();
            }
            if (audioSocket != null) {
                audioSocket.close();
            }
            if (controlSocket != null) {
                controlSocket.close();
            }
            throw e;
        }

        return new DesktopConnection(videoSocket, audioSocket, controlSocket);
    }

    private LocalSocket getFirstSocket() {
        if (videoSocket != null) {
            return videoSocket;
        }
        if (audioSocket != null) {
            return audioSocket;
        }
        return controlSocket;
    }

    public void shutdown() throws IOException {
        if (videoSocket != null) {
            videoSocket.shutdownInput();
            videoSocket.shutdownOutput();
        }
        if (audioSocket != null) {
            audioSocket.shutdownInput();
            audioSocket.shutdownOutput();
        }
        if (controlSocket != null) {
            controlSocket.shutdownInput();
            controlSocket.shutdownOutput();
        }
    }

    // The telemetry observer may have already noticed a disconnected peer.
    // Keep interrupting the remaining sockets even if one shutdown fails, so
    // the caller can still join the encoder and drain its telemetry writer.
    public void shutdownForTelemetry() throws IOException {
        IOException failure = null;
        LocalSocket[] sockets = {videoSocket, audioSocket, controlSocket};
        for (LocalSocket socket : sockets) {
            if (socket == null) {
                continue;
            }
            try {
                socket.shutdownInput();
            } catch (IOException e) {
                if (failure == null) {
                    failure = e;
                } else {
                    failure.addSuppressed(e);
                }
            }
            try {
                socket.shutdownOutput();
            } catch (IOException e) {
                if (failure == null) {
                    failure = e;
                } else {
                    failure.addSuppressed(e);
                }
            }
        }
        if (failure != null) {
            throw failure;
        }
    }

    public void close() throws IOException {
        if (videoSocket != null) {
            videoSocket.close();
        }
        if (audioSocket != null) {
            audioSocket.close();
        }
        if (controlSocket != null) {
            controlSocket.close();
        }
    }

    public void sendDeviceMeta(String deviceName) throws IOException {
        byte[] buffer = new byte[DEVICE_NAME_FIELD_LENGTH];

        byte[] deviceNameBytes = deviceName.getBytes(StandardCharsets.UTF_8);
        int len = StringUtils.getUtf8TruncationIndex(deviceNameBytes, DEVICE_NAME_FIELD_LENGTH - 1);
        System.arraycopy(deviceNameBytes, 0, buffer, 0, len);
        // byte[] are always 0-initialized in java, no need to set '\0' explicitly

        FileDescriptor fd = getFirstSocket().getFileDescriptor();
        IO.writeFully(fd, buffer, 0, buffer.length);
    }

    public FileDescriptor getVideoFd() {
        return videoFd;
    }

    // In a no-control telemetry session, the encoder may have no output when
    // the display is static. A disconnected peer would then not be detected
    // by a failed write. Poll its otherwise unused video read half.
    public VideoDisconnectWatcher watchVideoDisconnect(Runnable onPeerEof) {
        assert videoFd != null;
        StructPollfd pollFd = new StructPollfd();
        pollFd.fd = videoFd;
        pollFd.events = (short) (OsConstants.POLLIN | OsConstants.POLLHUP);
        StructPollfd[] fds = {pollFd};
        byte[] probeByte = new byte[1];
        VideoDisconnectWatcher watcher = new VideoDisconnectWatcher(() -> {
            try {
                pollFd.revents = 0;
                // A finite wait lets normal shutdown cancel without a join,
                // and an idle socket cannot be mistaken for disconnection.
                if (Os.poll(fds, 1000) == 0) {
                    return VideoDisconnectWatcher.Result.IDLE;
                }
                if ((pollFd.revents & (OsConstants.POLLIN | OsConstants.POLLHUP)) != 0) {
                    // Only this observer reads the reverse direction; verify
                    // actual EOF rather than guessing from an I/O error.
                    int count = Os.read(videoFd, probeByte, 0, 1);
                    return count == 0 ? VideoDisconnectWatcher.Result.PEER_EOF : VideoDisconnectWatcher.Result.UNEXPECTED_DATA;
                }
                return VideoDisconnectWatcher.Result.PROBE_ERROR;
            } catch (InterruptedIOException e) {
                return VideoDisconnectWatcher.Result.IDLE;
            } catch (ErrnoException e) {
                if (e.errno == OsConstants.EINTR || e.errno == OsConstants.EAGAIN) {
                    return VideoDisconnectWatcher.Result.IDLE;
                }
                return VideoDisconnectWatcher.Result.PROBE_ERROR;
            }
        }, result -> {
            if (result == VideoDisconnectWatcher.Result.PEER_EOF) {
                onPeerEof.run();
            }
            // Fixed, non-sensitive lifecycle marker, not a timing record.
            Ln.print("video_telemetry_disconnect=" + result.getMarker());
        });
        Thread thread = new Thread(watcher, "video-telemetry-disconnect");
        thread.setDaemon(true);
        thread.start();
        return watcher;
    }

    public FileDescriptor getAudioFd() {
        return audioFd;
    }

    public ControlChannel getControlChannel() {
        return controlChannel;
    }
}
