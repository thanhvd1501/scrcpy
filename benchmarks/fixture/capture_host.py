"""Own one Windows scrcpy process and retain only technical log observations."""

import ctypes
from ctypes import wintypes
import importlib.util
import os
from pathlib import Path
import queue
import re
import subprocess
import threading
import time

from video_cases import CASES
from benchmark_transport import require_transport

COLLECTOR_PROTOCOL = "split-stdio-v3-quiet-end"

_COLLECT_SPEC = importlib.util.spec_from_file_location(
    "scrcpy_android_collect", Path(__file__).resolve().parents[1] / "android" / "collect.py"
)
_COLLECT = importlib.util.module_from_spec(_COLLECT_SPEC)
_COLLECT_SPEC.loader.exec_module(_COLLECT)

_LOG_PREFIX = r"(?:\[server\] )?(?:VERBOSE|DEBUG|INFO|WARN|ERROR): "
_ENCODER = re.compile(_LOG_PREFIX + r"Using video encoder: '((?:c2|OMX)\.[A-Za-z0-9_.-]{1,96})'")
_RENDERER = re.compile(_LOG_PREFIX + r"Renderer: (direct3d(?:11|12)?|opengl|opengles2|software|vulkan|gpu|metal)")
_DECODER = re.compile(_LOG_PREFIX + r"Decoder 'video': (h264|hevc|av1|vp8|vp9|libdav1d|libaom-av1)")
_TEXTURE = re.compile(_LOG_PREFIX + r"Texture(?: \((D3D11VA|VAAPI|VideoToolbox)\))?: (\d{1,5})x(\d{1,5})")
_DECODED = re.compile(r"DEBUG: Decoded video size: ([1-9]\d{0,4})x([1-9]\d{0,4})")
_STARTED = re.compile(r"\[server\] DEBUG: Video encoder started: ((?:c2|OMX)\.[A-Za-z0-9_.-]{1,96}) at ([1-9]\d{0,4})x([1-9]\d{0,4})")
_FPS = re.compile(_LOG_PREFIX + r"(\d{1,5}) fps(?: \(\+(\d{1,5}) frames skipped\))?")
_LIFECYCLE = {
    "[server] video_telemetry_disconnect=peer_eof": "server_video_peer_eof",
    "[server] video_telemetry_disconnect=observer_disabled_error": "server_video_eof_probe_error",
    "[server] video_telemetry_disconnect=observer_disabled_unexpected_data": "server_video_eof_probe_unexpected_data",
    "[server] DEBUG: Screen streaming stopped": "server_screen_streaming_stopped",
    "[server] WARN: Video telemetry incomplete": "server_video_telemetry_incomplete",
    "WARN: Killing the server...": "host_killing_server",
}

def capture_config(case, transport=None, *, private=False):
    transport = require_transport(case, transport)
    selector = transport.selector if private else transport.public_selector
    return (*selector, "--no-audio", "--no-control", "--no-power-on",
            *CASES[case].argv(), "--print-fps", "--window-width=640",
            "--verbosity=debug", "--time-limit=162", "--pause-on-exit=false")


CAPTURE_CONFIG = capture_config("A")

class TechnicalLogs:
    def __init__(self):
        self.encoder = None
        self.renderer = None
        self.decoder = None
        self.texture_events = []
        self.decoded_size = None
        self.decoded_size_changed = False
        self.encoder_start = None
        self.fps_samples = []
        self.lifecycle_events = []

    def feed(self, line):
        # Match complete allowlisted messages. In particular, never retain the
        # device-name/serial/ADB selection lines or unstructured error strings.
        line = line.strip()
        if match := _ENCODER.fullmatch(line):
            self.encoder = match[1]
        elif match := _RENDERER.fullmatch(line):
            self.renderer = match[1]
        elif match := _DECODER.fullmatch(line):
            self.decoder = match[1]
        elif match := _DECODED.fullmatch(line):
            if max(int(match[1]), int(match[2])) <= 65535:
                size = [int(match[1]), int(match[2])]
                if self.decoded_size is not None and size != self.decoded_size:
                    self.decoded_size_changed = True
                self.decoded_size = size
        elif match := _STARTED.fullmatch(line):
            if max(int(match[2]), int(match[3])) <= 65535:
                self.encoder_start = {"name": match[1], "size": [int(match[2]), int(match[3])]}
        elif match := _TEXTURE.fullmatch(line):
            width, height = int(match[2]), int(match[3])
            if 0 < width <= 65535 and 0 < height <= 65535:
                event = {"width": width, "height": height,
                         "hwdec": match[1] or "software",
                         "evidence": "Texture (interop)"}
                if len(self.texture_events) < 256:
                    self.texture_events.append(event)
        elif match := _FPS.fullmatch(line):
            if len(self.fps_samples) < 256:
                self.fps_samples.append({
                    "fps": int(match[1]), "skipped": int(match[2] or 0),
                })
        elif line in _LIFECYCLE and len(self.lifecycle_events) < 16:
            self.lifecycle_events.append(_LIFECYCLE[line])

    def snapshot(self):
        last = self.texture_events[-1] if self.texture_events else {}
        return {
            "encoder": self.encoder,
            "encoder_evidence": "Using video encoder" if self.encoder else None,
            "renderer": self.renderer,
            "renderer_evidence": "Renderer" if self.renderer else None,
            "decoder": self.decoder,
            "decoder_evidence": "Decoder 'video'" if self.decoder else None,
            **({"decoded_size": self.decoded_size} if self.decoded_size else {}),
            **({"decoded_size_changed": True} if self.decoded_size_changed else {}),
            **({"encoder_start": self.encoder_start} if self.encoder_start else {}),
            "hwdec": last.get("hwdec"),
            "hwdec_evidence": last.get("evidence"),
            "width": last.get("width"), "height": last.get("height"),
            "texture_events": list(self.texture_events),
            "fps_samples": list(self.fps_samples),
            "lifecycle_events": list(self.lifecycle_events),
        }


def _request_window_close(pid):
    """Send WM_CLOSE only to the owned process's top-level windows."""
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    callback_type = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND,
                                      wintypes.LPARAM)
    user32.EnumWindows.argtypes = [callback_type, wintypes.LPARAM]
    user32.EnumWindows.restype = wintypes.BOOL
    user32.GetWindowThreadProcessId.argtypes = [
        wintypes.HWND, ctypes.POINTER(wintypes.DWORD),
    ]
    user32.GetWindowThreadProcessId.restype = wintypes.DWORD
    user32.PostMessageW.argtypes = [
        wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM,
    ]
    user32.PostMessageW.restype = wintypes.BOOL
    closed = 0

    @callback_type
    def visit(hwnd, _):
        nonlocal closed
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.PostMessageW(hwnd, 0x0010, 0, 0):
            closed += 1  # WM_CLOSE, asynchronous
        return True

    user32.EnumWindows(visit, 0)
    return closed


class AndroidTrace:
    """Independent bounded stdout-to-file collector; no blocking producer I/O."""

    def __init__(self, path):
        self.output = path.open("x", encoding="utf-8", newline="\n")
        self.pending = queue.Queue(maxsize=4096)
        self.done = threading.Event()
        self.failed = threading.Event()
        self.finished = threading.Event()
        self.summary = None
        self.error = None
        self.diagnostic = None
        self.thread = threading.Thread(target=self._write, daemon=True)

    def start(self):
        self.thread.start()

    def feed(self, line):
        if self.failed.is_set():
            return
        if len(line) > 1024:
            self.error = "Android telemetry line too long"
            self.diagnostic = {"category": "line_too_long"}
            self.failed.set()
            return
        try:
            self.pending.put_nowait(line)
        except queue.Full:
            self.error = "Android telemetry collection queue overflow"
            self.diagnostic = {"category": "collector_queue_overflow"}
            self.failed.set()

    def _lines(self):
        while not self.failed.is_set():
            try:
                yield self.pending.get(timeout=0.1)
            except queue.Empty:
                if self.done.is_set():
                    # The producer can enqueue the final record between our
                    # timeout and observing done. Once done is set it cannot
                    # enqueue more: recheck/drain the queue before EOF.
                    try:
                        yield self.pending.get_nowait()
                    except queue.Empty:
                        return

    def _write(self):
        # A syntactically valid footer is only committed at true EOF, after
        # the collector has verified no duplicate or trailing records. This
        # ensures even an independently-read failed artifact lacks a footer.
        class DeferredFooter:
            def __init__(self, sink):
                self.sink = sink
                self.footer = None

            def write(self, line):
                if '"event":"summary"' in line:
                    self.footer = line
                else:
                    self.sink.write(line)

        try:
            with self.output as output:
                deferred = DeferredFooter(output)
                summary = _COLLECT.collect(self._lines(), deferred)
                if not self.failed.is_set() and self.done.is_set() and deferred.footer:
                    output.write(deferred.footer)
                    output.flush()
                    self.summary = summary
                else:
                    self.failed.set()
        except _COLLECT.CollectorError as error:
            if not self.error:
                self.error = str(error)
                self.diagnostic = error.diagnostic()
            self.failed.set()
        except ValueError:
            if not self.error:
                self.error = "Android telemetry validation failed"
                self.diagnostic = {"category": "validation_failure"}
            self.failed.set()
        except OSError:
            self.error = "Android telemetry output I/O failed"
            self.diagnostic = {"category": "output_io_failure"}
            self.failed.set()
        finally:
            self.finished.set()

    def snapshot(self):
        complete = (self.finished.is_set() and not self.failed.is_set()
                    and self.summary is not None)
        return {
            "requested": True,
            "complete": complete,
            "summary": self.summary if complete else None,
            "error": None if complete else (
                self.error or "Android telemetry collector did not finish"
            ),
            "diagnostic": None if complete else (
                self.diagnostic or {"category": "collector_unfinished"}
            ),
        }


class Capture:
    def __init__(self, exe, adb, server, bin_dir, icon_dir, trace_path,
                 android_trace_path=None, present_samples_path=None, case="A", transport=None):
        self.transport = require_transport(case, transport)
        self.config = capture_config(case, self.transport)
        self.exe = Path(exe).resolve()
        self.adb = Path(adb).resolve()
        self.server = Path(server).resolve()
        self.bin_dir = Path(bin_dir).resolve()
        self.icon_dir = Path(icon_dir).resolve()
        self.trace_path = Path(trace_path).resolve() if trace_path is not None else None
        self.android_trace_path = (Path(android_trace_path).resolve()
                                   if android_trace_path is not None else None)
        self.present_samples_path = (Path(present_samples_path).resolve()
                                     if present_samples_path is not None else None)
        if self.android_trace_path is not None:
            if self.trace_path is None:
                raise ValueError("Android telemetry requires a host trace")
            if self.android_trace_path == self.trace_path:
                raise ValueError("Android and host telemetry paths must differ")
        paths = [p for p in (self.trace_path, self.android_trace_path,
                             self.present_samples_path) if p is not None]
        for index, first in enumerate(paths):
            for second in paths[index + 1:]:
                if (first == second
                        or (first.exists() and second.exists()
                            and first.samefile(second))):
                    raise ValueError("all sample and telemetry paths must differ")
        self.android = None
        self.process = None
        self.reader = None
        self.stderr_reader = None
        self.stdout_drained = threading.Event()
        self.stderr_drained = threading.Event()
        self.logs = TechnicalLogs()
        self.lock = threading.Lock()
        self.result = None

    def start(self):
        if self.process is not None:
            raise RuntimeError("capture already started")
        if os.name != "nt":
            raise RuntimeError("capture supports Windows only")
        if not all(path.is_file() for path in (self.exe, self.adb, self.server)):
            raise RuntimeError("scrcpy, ADB or server file not found")
        if not self.bin_dir.is_dir() or not self.icon_dir.is_dir():
            raise RuntimeError("runtime or icon directory not found")
        if self.trace_path is not None and self.trace_path.exists():
            raise RuntimeError("telemetry output already exists")
        if self.present_samples_path is not None and self.present_samples_path.exists():
            raise RuntimeError("present sample output already exists")
        env = os.environ.copy()
        env["ADB"] = str(self.adb)
        env["SCRCPY_SERVER_PATH"] = str(self.server)
        env["SCRCPY_ICON_DIR"] = str(self.icon_dir)
        env["PATH"] = str(self.bin_dir) + os.pathsep + env.get("PATH", "")
        # Same native logging route for detailed OFF/ON arms. Ordinary
        # scrcpy launches outside this runner do not receive this opt-in.
        env["SCRCPY_BENCHMARK_SPLIT_LOGS"] = "1"
        argv = [str(self.exe), *capture_config(self.transport.case, self.transport, private=True)]
        if self.trace_path is not None:
            argv.append("--telemetry=" + str(self.trace_path))
        if self.present_samples_path is not None:
            argv.append("--present-samples=" + str(self.present_samples_path))
        if self.android_trace_path is not None:
            try:
                self.android = AndroidTrace(self.android_trace_path)
            except OSError:
                raise RuntimeError("could not create new Android telemetry output") from None
            argv.append("--telemetry-android")
        try:
            self.process = subprocess.Popen(
                argv, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                stderr=subprocess.PIPE, text=True, encoding="utf-8",
                errors="replace", creationflags=subprocess.CREATE_NO_WINDOW,
            )
        except OSError:
            if self.android is not None:
                # Writer was not started yet; only this output handle is ours.
                self.android.output.close()
            # OS errors may include raw command arguments or private paths.
            raise RuntimeError("could not launch scrcpy capture") from None
        if self.android is not None:
            self.android.start()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.stderr_reader = threading.Thread(target=self._read_stderr, daemon=True)
        self.reader.start()
        self.stderr_reader.start()
        return self

    def _read(self):
        self._read_stream(self.process.stdout, android_stdout=True)

    def _read_stderr(self):
        self._read_stream(self.process.stderr, android_stdout=False)

    def _read_stream(self, stream, *, android_stdout):
        try:
            for line in stream:
                if line.startswith(_COLLECT.PREFIX):
                    if self.android is not None:
                        if android_stdout:
                            self.android.feed(line)
                        else:
                            self.android.error = "Android telemetry unexpectedly appeared on stderr"
                            self.android.diagnostic = {"category": "misrouted_stderr"}
                            self.android.failed.set()
                else:
                    if self.android is not None and _COLLECT.PREFIX in line:
                        # A prefixed record merged with a normal log line is
                        # ambiguous. Do not salvage or retain that raw line.
                        self.android.error = "Android telemetry prefix was not at line boundary"
                        self.android.diagnostic = {"category": "misaligned_prefix"}
                        self.android.failed.set()
                    with self.lock:
                        self.logs.feed(line)
        except (OSError, ValueError):
            if self.android is not None:
                self.android.error = "scrcpy output stream failed"
                self.android.diagnostic = {"category": (
                    "stdout_failure" if android_stdout else "stderr_failure"
                )}
                self.android.failed.set()
        finally:
            (self.stdout_drained if android_stdout else self.stderr_drained).set()
            if (self.android is not None and self.stdout_drained.is_set()
                    and (self.stderr_reader is None or self.stderr_drained.is_set())):
                self.android.done.set()
            stream.close()

    def is_alive(self):
        return self.process is not None and self.process.poll() is None

    def stop(self):
        if self.result is not None:
            return self.result
        if self.process is None:
            raise RuntimeError("capture not started")
        forced = False
        if self.is_alive():
            try:
                _request_window_close(self.process.pid)
            except OSError:
                pass  # The process's own time limit is a second safety guard.
            try:
                # Opted-in Android telemetry grants the native server up to
                # 5s after socket shutdown for its bounded writer drain.
                # Allow additional client/reader cleanup time without changing
                # the normal host-only capture timeout.
                self.process.wait(timeout=10 if self.android is not None else 6)
            except subprocess.TimeoutExpired:
                forced = True
                # Never kill by image name or another process's PID.
                self.process.terminate()
                try:
                    self.process.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    pass
        deadline=time.monotonic()+1
        self.reader.join(timeout=1)
        if self.stderr_reader is not None:
            self.stderr_reader.join(timeout=max(0, deadline-time.monotonic()))
        stdout_alive=self.reader.is_alive()
        stderr_alive=(self.stderr_reader is not None and self.stderr_reader.is_alive())
        if self.android is not None:
            # Reading completed before final validation. Never block shutdown
            # indefinitely if the writer or stdout pipe stalls.
            if stdout_alive or stderr_alive:
                self.android.error = "scrcpy output stream did not finish"
                self.android.diagnostic = {"category": (
                    "stdout_unfinished" if stdout_alive else "stderr_unfinished"
                )}
                self.android.failed.set()
                self.android.done.set()
            self.android.thread.join(timeout=1)
            android_status = self.android.snapshot()
        else:
            android_status = {"requested": False, "complete": None,
                              "summary": None, "error": None}
        with self.lock:
            logs = self.logs.snapshot()
        self.result = {
            "pid": self.process.pid,
            "collector_protocol": COLLECTOR_PROTOCOL,
            "exit_code": self.process.poll(),
            "forced": forced,
            "complete": (not forced and self.process.poll() == 0
                         and not stdout_alive and not stderr_alive
                         and (self.android is None or android_status["complete"])),
            "logs": logs,
            "android_telemetry": android_status,
        }
        return self.result
