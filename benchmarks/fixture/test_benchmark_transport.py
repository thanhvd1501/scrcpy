"""Offline tests (all process invocations mocked) of exact LAN selection."""
import os
import hashlib
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
import subprocess
from unittest.mock import Mock, patch

from benchmark_transport import CaptureTransport, FIXTURE_PATH, REDACTED_ENDPOINT
from capture_host import Capture, capture_config
from video_cases import CASES
import run_host_video as driver


# Synthetic documentation address only; never connect or pair to it.
ENDPOINT = "192.168.250.50:39421"


class TransportTests(unittest.TestCase):
    def test_B_requires_exact_endpoint_and_other_cases_reject_it(self):
        for endpoint in (None, "", "localhost:5555", "android._adb-tls-connect._tcp",
                         "8.8.8.8:5555", "127.0.0.1:5555", "169.254.1.2:5555",
                         "192.168.1.2", "192.168.1.2:0", "192.168.1.2:65536",
                         "192.168.001.2:5555", "192.168.1.2:05555",
                         "192.168.1.2:5555 -d", "192.168.1.2:5555\n", "usb-serial"):
            with self.subTest(endpoint=endpoint), self.assertRaises(ValueError):
                CaptureTransport("B", endpoint)
        for case in CASES:
            if case != "B":
                with self.subTest(case=case), self.assertRaises(ValueError):
                    CaptureTransport(case, ENDPOINT)
        self.assertEqual(CaptureTransport("A").selector, ("-d",))
        for endpoint in (ENDPOINT, "10.1.2.3:1", "172.16.1.2:65535", "172.31.1.2:5555"):
            self.assertEqual(CaptureTransport("B", endpoint).selector, ("-s", endpoint))

    def test_B_changes_only_transport_and_redacts_metadata(self):
        transport = CaptureTransport("B", ENDPOINT)
        self.assertEqual(CASES["A"].argv(), CASES["B"].argv())
        public = capture_config("B", transport)
        private = capture_config("B", transport, private=True)
        self.assertEqual(public, ("-s", REDACTED_ENDPOINT, *capture_config("A")[1:]))
        self.assertEqual(private, ("-s", ENDPOINT, *capture_config("A")[1:]))
        self.assertNotIn(ENDPOINT, repr(transport))
        self.assertNotIn(ENDPOINT, str(public))
        with self.assertRaises(ValueError):
            capture_config("B")
        with self.assertRaises(ValueError):
            capture_config("A", transport)

    def test_every_LAN_action_has_exact_serial_and_no_network_setup(self):
        transport = CaptureTransport("B", ENDPOINT)
        allowed = [
            ("get-state",),
            ("shell", "dumpsys", "power"),
            ("shell", "dumpsys", "window", "policy"),
            ("shell", "test", "-f", FIXTURE_PATH),
            ("reverse", "--no-rebind", "tcp:32123", "tcp:49123"),
            ("shell", "am", "start", "-W", "-a", "android.intent.action.VIEW", "-d",
             "http://127.0.0.1:32123/" + "a" * 36 + "/", "-p", "com.android.chrome",
             "-f", "0x10000000", "--ez", "create_new_tab", "true"),
            ("reverse", "--remove", "tcp:32123"),
        ]
        for words in allowed:
            self.assertEqual(transport.adb_argv("adb.exe", *words),
                             ["adb.exe", "-s", ENDPOINT, *words])
        rejected = [
            ("devices",), ("pair", ENDPOINT), ("connect", ENDPOINT),
            ("tcpip", "5555"), ("disconnect", ENDPOINT),
            ("shell", "input", "keyevent", "26"),
            ("shell", "settings", "put", "global", "adb_wifi_enabled", "1"),
            ("shell", "test", "-f", "/sdcard/private.mp4"),
            ("reverse", "--remove-all"),
            ("reverse", "tcp:32123", "tcp:49123"),
            ("reverse", "--remove", "tcp:1"),
            ("get-state", "-d"),
        ]
        for words in rejected:
            with self.subTest(words=words), self.assertRaises(ValueError) as exc:
                transport.adb_argv("adb.exe", *words)
            self.assertNotIn(ENDPOINT, str(exc.exception))

    @unittest.skipUnless(os.name == "nt", "Windows capture process contract")
    def test_Capture_start_uses_private_selector_only_in_mocked_process(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for item in ("scrcpy.exe", "adb.exe", "server"):
                (root / item).touch()
            transport = CaptureTransport("B", ENDPOINT)
            capture = Capture(root / "scrcpy.exe", root / "adb.exe", root / "server",
                              root, root, None, case="B", transport=transport)
            with patch("capture_host.subprocess.Popen", return_value=Mock()) as launch:
                with patch("capture_host.threading.Thread", return_value=Mock()):
                    capture.start()
            argv = launch.call_args.args[0]
            self.assertEqual(argv[1:3], ["-s", ENDPOINT])
            self.assertNotIn("-d", argv)
            self.assertEqual(argv[3:], list(capture_config("A")[1:]))
            self.assertNotIn(ENDPOINT, str(capture.config))


class RunnerTransportTests(unittest.TestCase):
    @staticmethod
    def args(**changes):
        return SimpleNamespace(**{
            "case": "B", "lan_endpoint": ENDPOINT, "source_server_sha256": "a" * 64,
            "compare_overhead": False, "resume_overhead": None, "teardown_smoke": False,
            **changes,
        })

    def test_explicit_B_opt_in_and_separate_overhead_modes(self):
        self.assertTrue(driver.select_transport(self.args()).is_lan)
        self.assertFalse(driver.select_transport(self.args(case="A", lan_endpoint=None)).is_lan)
        for changes in ({"lan_endpoint": None}, {"case": "A"},
                        {"compare_overhead": True}, {"resume_overhead": Path("old")},
                        {"teardown_smoke": True}, {"source_server_sha256": None}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                driver.select_transport(self.args(**changes))

    def test_dispatch_never_falls_back_or_leaks_timeout_argv(self):
        transport = CaptureTransport("B", ENDPOINT)
        with patch.object(driver.subprocess, "run", return_value=Mock(
                returncode=1, stdout=b"not available")) as run:
            rc, _ = driver.dispatch("adb.exe", "get-state", transport=transport)
        self.assertEqual(rc, 1)
        run.assert_called_once_with(["adb.exe", "-s", ENDPOINT, "get-state"],
                                    capture_output=True, timeout=12)
        with patch.object(driver.subprocess, "run", side_effect=subprocess.TimeoutExpired(
                ["adb.exe", "-s", ENDPOINT], 12)) as run:
            with self.assertRaises(RuntimeError) as exc:
                driver.dispatch("adb.exe", "get-state", transport=transport)
        self.assertNotIn(ENDPOINT, str(exc.exception))
        run.assert_called_once()

    def test_LAN_validation_never_excuses_loss_without_existing_terminal_proof(self):
        manifest = {"client": {"complete": True, "forced": False, "exit_code": 0,
                               "android_telemetry": {"complete": True}},
                    "player_events": []}
        with patch.object(driver, "overhead_window", return_value=[1, 2]), \
                patch.object(driver, "trace_status", side_effect=[("complete", {}), ("invalid", {})]), \
                patch.object(driver, "terminal_write_outside_window", return_value=None) as proof:
            self.assertFalse(driver.validate_lan_capture(manifest, Path("h"), Path("a"))["valid"])
            proof.assert_called_once()
        with patch.object(driver, "overhead_window", return_value=[1, 2]), \
                patch.object(driver, "trace_status", side_effect=[("complete", {}), ("invalid", {})]), \
                patch.object(driver, "terminal_write_outside_window", return_value={"kind": "proof"}):
            result = driver.validate_lan_capture(manifest, Path("h"), Path("a"))
            self.assertTrue(result["valid"])
            self.assertEqual(result["terminal_write_exception"], {"kind": "proof"})
        self.assertFalse(driver.validate_lan_capture({"client": {"forced": True}}, None, None)["valid"])

    @unittest.skipUnless(os.name == "nt", "Windows capture runner")
    def test_B_runner_all_commands_and_artifacts_share_exact_selection(self):
        # Execute the runner with a fake fixture, fake server and fake process,
        # no sockets, ADB, phone, or network access.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            src = b"synthetic-test-source"
            clip = Mock()
            clip.stat.return_value.st_size = 33836514
            clip.read_bytes.return_value = b"synthetic-test-clip"
            server = root / "server"
            server.write_bytes(src)
            exe = root / "scrcpy.exe"
            exe.touch()
            args = self.args(adb=root / "adb.exe", exe=exe, server=server,
                             bin_dir=root, clip=clip, out=root / "result", runs=1,
                             source_server_sha256=hashlib.sha256(src).hexdigest())
            def mark(kind, run, pos):
                return dict(kind=kind, run=run, pos=pos,
                            host_rx_us=1_000_000 + int(pos * 1_000_000),
                            browser_ms=int(pos * 1000))
            marks = [mark("ready", 0, 0), mark("start", 1, 0),
                     mark("active", 1, 30), mark("sample", 1, 135),
                     mark("static", 1, 140), mark("end", 1, 150)]
            marks.append(dict(marks[-1], kind="settled", host_rx_us=152250000, browser_ms=151250))
            srv = Mock(server_port=49222)
            capture = Mock()
            capture.is_alive.return_value = True
            capture.stop.return_value = {"forced": False, "complete": True, "exit_code": 0, "logs": {}}
            validated = {"valid": True, "host_window_us": [31_000_000, 136_000_000]}
            with patch.object(driver, "HASH", hashlib.sha256(b"synthetic-test-clip").hexdigest()), \
                    patch.object(driver, "commit_id", return_value="fixture"), \
                    patch.object(driver, "preflight", return_value=(True, "ready")) as preflight, \
                    patch.object(driver, "LocalServer", return_value=srv), \
                    patch.object(driver.threading, "Thread", return_value=Mock()), \
                    patch.object(driver, "dispatch", return_value=(0, "")) as dispatch, \
                    patch.object(driver, "event_until", side_effect=marks), \
                    patch.object(driver.time, "sleep"), \
                    patch("capture_host.Capture", return_value=capture) as make_capture, \
                    patch.object(driver, "validate_lan_capture", return_value=validated), \
                    patch.object(driver.subprocess, "run", return_value=Mock(returncode=0)):
                self.assertEqual(driver.execute(args), 0)
            for call in preflight.call_args_list + dispatch.call_args_list + [make_capture.call_args]:
                self.assertEqual(call.kwargs["transport"].selector, ("-s", ENDPOINT))
            self.assertEqual(dispatch.call_count, 3)
            self.assertEqual(dispatch.call_args_list[0].args[1:3], ("reverse", "--no-rebind"))
            self.assertEqual(dispatch.call_args_list[-1].args[1:3], ("reverse", "--remove"))
            manifest = (args.out / "paired-lan-01.capture.json").read_text(encoding="utf-8")
            self.assertEqual(json.loads(manifest)["transport"], "lan")
            self.assertEqual(json.loads(manifest)["argv_config"][:2], ["-s", REDACTED_ENDPOINT])
            self.assertNotIn(ENDPOINT, manifest)
            self.assertFalse((args.out / "paired-usb-01.capture.json").exists())


if __name__ == "__main__":
    unittest.main()
