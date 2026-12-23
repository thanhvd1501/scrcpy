import io
import json
import os
from pathlib import Path
import tempfile
import queue
import unittest
from unittest.mock import Mock, patch

import capture_host


ANDROID_ROW = {
    "v": 1, "session": 1, "epoch": 0, "pts_us": 123, "event": "write_end",
    "clock": "android", "t_us": 567, "bytes": 12, "config": False,
}
ANDROID_SUMMARY = {
    "v": 1, "session": None, "epoch": None, "pts_us": None,
    "event": "summary", "clock": "android", "t_us": 800, "written": 1,
    "dropped": 0, "write_errors": 0, "dequeue_errors": 0,
}


def android_line(row):
    return "[scrcpy-telemetry] " + json.dumps(row) + "\n"


class LogTests(unittest.TestCase):
    def test_allowlisted_technical_lines(self):
        logs = capture_host.TechnicalLogs()
        for line in (
            "[server] DEBUG: Using video encoder: 'c2.qti.avc.encoder'",
            "INFO: Renderer: direct3d11",
            "DEBUG: Decoder 'video': h264",
            "INFO: Texture (D3D11VA): 864x1920",
            "INFO: 60 fps (+2 frames skipped)",
            "INFO: 30 fps",
        ):
            logs.feed(line)
        result = logs.snapshot()
        self.assertEqual(result["encoder"], "c2.qti.avc.encoder")
        self.assertEqual(result["renderer"], "direct3d11")
        self.assertEqual(result["decoder"], "h264")
        self.assertEqual(result["hwdec"], "D3D11VA")
        self.assertEqual((result["width"], result["height"]), (864, 1920))
        self.assertEqual(result["fps_samples"], [
            {"fps": 60, "skipped": 2}, {"fps": 30, "skipped": 0},
        ])

    def test_software_texture_and_unknown_decoder(self):
        logs = capture_host.TechnicalLogs()
        logs.feed("INFO: Texture (D3D11VA): 864x1920")
        logs.feed("INFO: Texture: 1920x864")
        result = logs.snapshot()
        self.assertIsNone(result["decoder"])
        self.assertEqual(result["hwdec"], "software")
        self.assertEqual(result["width"], 1920)
        self.assertEqual(len(result["texture_events"]), 2)

    def test_identifiers_and_untrusted_data_not_retained(self):
        logs = capture_host.TechnicalLogs()
        for line in (
            "INFO: Device: private-serial",
            "[server] INFO: Device: private-device-name",
            "WARN: Renderer: direct3d11 private-serial",
            "DEBUG: Decoder 'audio': opus",
            "INFO: Texture (D3D11VA): 864x1920 private-serial",
            "[server] DEBUG: Using video encoder: 'private-serial'",
            "INFO: 60 fps private-serial",
        ):
            logs.feed(line)
        result = logs.snapshot()
        self.assertNotIn("private-", str(result))
        self.assertIsNone(result["encoder"])
        self.assertIsNone(result["renderer"])
        self.assertEqual(result["texture_events"], [])
        self.assertEqual(result["fps_samples"], [])

    def test_allowlisted_shutdown_lifecycle_only(self):
        logs = capture_host.TechnicalLogs()
        for line in (
            "[server] video_telemetry_disconnect=peer_eof",
            "[server] video_telemetry_disconnect=observer_disabled_error",
            "[server] video_telemetry_disconnect=peer_eof private-data",
            "[server] DEBUG: Screen streaming stopped",
            "[server] WARN: Video telemetry incomplete",
            "WARN: Killing the server...",
            "[server] WARN: Video telemetry incomplete private-serial",
            "WARN: Killing the server... private-info",
        ):
            logs.feed(line)
        result = logs.snapshot()
        self.assertEqual(result["lifecycle_events"], [
            "server_video_peer_eof", "server_video_eof_probe_error",
            "server_screen_streaming_stopped",
            "server_video_telemetry_incomplete", "host_killing_server",
        ])
        self.assertNotIn("private", str(result))

    def test_graceful_stop_only_owned_pid(self):
        capture = capture_host.Capture("scrcpy.exe", "adb.exe", "server",
                                       ".", ".", None)
        capture.process = Mock(pid=12)
        capture.process.poll.side_effect = [None, 0, 0, 0]
        capture.reader = Mock()
        capture.reader.is_alive.return_value = False
        with patch("capture_host._request_window_close", return_value=1) as close:
            result = capture.stop()
        close.assert_called_once_with(12)
        capture.process.wait.assert_called_once_with(timeout=6)
        capture.process.terminate.assert_not_called()
        self.assertFalse(result["forced"])
        self.assertTrue(result["complete"])
        self.assertFalse(result["android_telemetry"]["requested"])

    def test_graceful_android_stop_allows_native_drain(self):
        capture = capture_host.Capture("scrcpy.exe", "adb.exe", "server",
                                       ".", ".", None)
        capture.android = Mock()
        capture.android.snapshot.return_value = {
            "requested": True, "complete": True, "summary": {}, "error": None,
        }
        capture.process = Mock(pid=12)
        capture.process.poll.side_effect = [None, 0, 0, 0]
        capture.reader = Mock()
        capture.reader.is_alive.return_value = False
        with patch("capture_host._request_window_close", return_value=1) as close:
            result = capture.stop()
        close.assert_called_once_with(12)
        capture.process.wait.assert_called_once_with(timeout=10)
        capture.process.terminate.assert_not_called()
        self.assertFalse(result["forced"])
        self.assertTrue(result["complete"])
        capture.android.thread.join.assert_called_once_with(timeout=1)


class AndroidTraceTests(unittest.TestCase):
    def collect(self, lines):
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / "android.jsonl"
            capture = capture_host.Capture("scrcpy.exe", "adb.exe", "server",
                                           ".", ".", Path(temp) / "host.jsonl",
                                           output)
            capture.android = capture_host.AndroidTrace(output)
            capture.android.start()
            capture.process = Mock(stdout=io.StringIO("".join(lines)))
            capture._read()
            capture.android.thread.join(timeout=2)
            self.assertFalse(capture.android.thread.is_alive())
            self.assertTrue(capture.process.stdout.closed)
            return capture.android.snapshot(), output.read_text(encoding="utf-8"), capture.logs.snapshot()

    def test_mixed_log_stream_and_clean_footer(self):
        status, text, logs = self.collect([
            "INFO: Device serial: private-serial\n",
            "INFO: Renderer: direct3d11\n",
            android_line(ANDROID_ROW),
            "INFO: 60 fps\n",
            android_line(ANDROID_SUMMARY),
        ])
        self.assertTrue(status["complete"])
        self.assertEqual(status["summary"], ANDROID_SUMMARY)
        self.assertEqual(list(map(json.loads, text.splitlines())),
                         [ANDROID_ROW, ANDROID_SUMMARY])
        self.assertNotIn("private-serial", text)
        self.assertEqual(logs["renderer"], "direct3d11")

    def test_missing_footer(self):
        status, _, _ = self.collect([android_line(ANDROID_ROW)])
        self.assertFalse(status["complete"])
        self.assertIsNone(status["summary"])
        self.assertEqual(status["diagnostic"]["category"], "missing_footer")
        self.assertEqual(status["diagnostic"]["accepted_records"], 1)

    def test_duplicate_footer_and_records_after_footer(self):
        for tail in ANDROID_SUMMARY, ANDROID_ROW:
            with self.subTest(tail=tail["event"]):
                status, text, _ = self.collect([
                    android_line(ANDROID_ROW), android_line(ANDROID_SUMMARY),
                    android_line(tail),
                ])
                self.assertFalse(status["complete"])
                self.assertNotIn('"event":"summary"', text)
                self.assertEqual(status["diagnostic"]["category"], "record_after_footer")

    def test_corrupt_and_extra_fields_never_written(self):
        for bad in [
            "[scrcpy-telemetry] {invalid private-serial}\n",
            android_line(dict(ANDROID_ROW, serial="private-serial")),
            android_line(dict(ANDROID_SUMMARY, written=2)),
            "[scrcpy-telemetry] " + "p" * 1024 + "\n",
        ]:
            with self.subTest(bad=bad[:30]):
                status, text, _ = self.collect([
                    android_line(ANDROID_ROW), bad, android_line(ANDROID_SUMMARY),
                ])
                self.assertFalse(status["complete"])
                self.assertNotIn("private-serial", text)

    def test_footer_arriving_between_timeout_and_done_is_drained(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "android.jsonl"
            trace = capture_host.AndroidTrace(path)
            original = trace.pending
            trace.pending = Mock(wraps=original)
            calls = 0
            def racing_get(*args, **kwargs):
                nonlocal calls
                calls += 1
                if calls == 1:
                    return android_line(ANDROID_ROW)
                if calls == 2:
                    # Reproduce producer finishing exactly after timeout but
                    # before the consumer observes its done notification.
                    original.put_nowait(android_line(ANDROID_SUMMARY))
                    trace.done.set()
                raise queue.Empty()
            trace.pending.get.side_effect = racing_get
            trace._write()
            self.assertTrue(trace.snapshot()["complete"])
            self.assertEqual(list(map(json.loads, path.read_text().splitlines())),
                             [ANDROID_ROW, ANDROID_SUMMARY])

    def test_misaligned_prefix_fails_without_retaining_raw_line(self):
        status, text, _ = self.collect([
            android_line(ANDROID_ROW),
            "private-serial INFO: " + android_line(ANDROID_SUMMARY),
        ])
        self.assertFalse(status["complete"])
        self.assertEqual(status["diagnostic"]["category"], "misaligned_prefix")
        self.assertNotIn("private-serial", text)

    def test_existing_file_and_conflicting_paths(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "existing.jsonl"
            path.write_text("original", encoding="utf-8")
            with self.assertRaises(FileExistsError):
                capture_host.AndroidTrace(path)
            self.assertEqual(path.read_text(encoding="utf-8"), "original")
            with self.assertRaisesRegex(ValueError, "requires a host trace"):
                capture_host.Capture("scrcpy.exe", "adb.exe", "server",
                                     ".", ".", None, path)
            with self.assertRaisesRegex(ValueError, "paths must differ"):
                capture_host.Capture("scrcpy.exe", "adb.exe", "server",
                                     ".", ".", path, path)

    def test_android_flag_propagates_only_for_explicit_output(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            exe, adb, server = (root / name for name in ("scrcpy.exe", "adb.exe", "server"))
            for path in (exe, adb, server):
                path.touch()
            host = root / "host.jsonl"
            for android in (None, root / "android.jsonl"):
                with self.subTest(android=bool(android)):
                    process = Mock(pid=12)
                    process.poll.return_value = 0
                    process.stdout = io.StringIO(
                        android_line(ANDROID_ROW) + android_line(ANDROID_SUMMARY)
                        if android else ""
                    )
                    process.stderr = io.StringIO("")
                    with patch("capture_host.subprocess.Popen", return_value=process) as popen:
                        capture = capture_host.Capture(exe, adb, server, root, root,
                                                       host, android)
                        capture.start()
                        result = capture.stop()
                    argv = popen.call_args.args[0]
                    self.assertEqual(popen.call_args.kwargs["env"]["SCRCPY_BENCHMARK_SPLIT_LOGS"], "1")
                    self.assertEqual(popen.call_args.kwargs["stderr"], capture_host.subprocess.PIPE)
                    self.assertEqual("--telemetry-android" in argv, bool(android))
                    self.assertIn("--telemetry=" + str(host.resolve()), argv)
                    self.assertEqual(result["android_telemetry"]["requested"], bool(android))
                    self.assertTrue(result["complete"])

    def test_present_flag_and_output_aliases(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            exe, adb, server = (root / name for name in ("scrcpy.exe", "adb.exe", "server"))
            for path in (exe, adb, server):
                path.touch()
            present = root / "present.jsonl"
            process = Mock(pid=12)
            process.poll.return_value = 0
            process.stdout = io.StringIO("")
            process.stderr = io.StringIO("")
            with patch("capture_host.subprocess.Popen", return_value=process) as popen:
                capture = capture_host.Capture(exe, adb, server, root, root,
                                               None, present_samples_path=present)
                capture.start()
                capture.stop()
            argv = popen.call_args.args[0]
            self.assertIn("--present-samples=" + str(present.resolve()), argv)
            self.assertFalse(any(arg.startswith("--telemetry=") for arg in argv))
            with self.assertRaisesRegex(ValueError, "paths must differ"):
                capture_host.Capture(exe, adb, server, root, root,
                                     present, present_samples_path=present)
            present.write_text("existing", encoding="utf-8")
            alias = root / "alias.jsonl"
            os.link(present, alias)
            with self.assertRaisesRegex(ValueError, "paths must differ"):
                capture_host.Capture(exe, adb, server, root, root,
                                     alias, present_samples_path=present)
            capture = capture_host.Capture(exe, adb, server, root, root,
                                           None, present_samples_path=present)
            with self.assertRaisesRegex(RuntimeError, "already exists"):
                capture.start()
            self.assertEqual(present.read_text(encoding="utf-8"), "existing")

    def test_split_streams_stress_and_stderr_prefix_refusal(self):
        for misrouted in (False, True):
            with self.subTest(misrouted=misrouted), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                exe, adb, server = (root / name for name in ("scrcpy.exe", "adb.exe", "server"))
                for path in (exe, adb, server):
                    path.touch()
                android=root/"android.jsonl"
                count=1000
                rows=[dict(ANDROID_ROW,pts_us=i,t_us=i) for i in range(count)]
                summary=dict(ANDROID_SUMMARY,written=count)
                process=Mock(pid=12)
                process.poll.return_value=0
                process.stdout=io.StringIO(
                    "private-device-name\n" + "".join(map(android_line,rows))
                    + android_line(summary) + "[server] DEBUG: Screen streaming stopped\n")
                process.stderr=io.StringIO(
                    "INFO: Renderer: direct3d11\n" + "private-serial\n"*2048
                    + ("".join(map(android_line,rows[:1])) if misrouted else "")
                    + "WARN: Killing the server...\n")
                with patch("capture_host.subprocess.Popen",return_value=process):
                    capture=capture_host.Capture(exe,adb,server,root,root,
                                                 root/"host.jsonl",android)
                    capture.start()
                    result=capture.stop()
                self.assertTrue(process.stdout.closed)
                self.assertTrue(process.stderr.closed)
                self.assertEqual(result["complete"],not misrouted)
                self.assertEqual(result["logs"]["renderer"],"direct3d11")
                self.assertIn("host_killing_server",result["logs"]["lifecycle_events"])
                self.assertIn("server_screen_streaming_stopped",result["logs"]["lifecycle_events"])
                text=android.read_text(encoding="utf-8")
                self.assertNotIn("private",text)
                self.assertNotIn("private",str(result))
                if misrouted:
                    self.assertEqual(result["android_telemetry"]["diagnostic"]["category"],
                                     "misrouted_stderr")
                    self.assertNotIn('"event":"summary"', text)
                else:
                    self.assertEqual(list(map(json.loads,text.splitlines())),rows+[summary])


if __name__ == "__main__":
    unittest.main()
