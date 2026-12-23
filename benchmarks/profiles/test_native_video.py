import unittest
import contextlib
from io import StringIO
from unittest.mock import MagicMock
from native_video import PROFILES, arguments, comparison, encoder_trial


class Profiles(unittest.TestCase):
    def test_contract(self):
        for name, codec, fps, rate in [("interactive", "h264", 60, 12),
                                       ("quality", "h265", 60, 16),
                                       ("high-refresh", "h264", 120, 24)]:
            self.assertEqual(arguments(PROFILES[name]), [
                "--no-audio", "--no-control", "--video-buffer=0", "--max-size=1920",
                "--hwdec=auto", f"--video-codec={codec}", f"--max-fps={fps}",
                f"--video-bit-rate={rate}M", "--verbosity=debug"])

    def test_encoder_fallback_pins_device_and_removes_only_override(self):
        child, run = MagicMock(), MagicMock()
        child.return_value.__enter__.return_value.stdout = [
            "[server] ERROR: Video encoder startup failed: configuration retries exhausted\n"]
        child.return_value.__enter__.return_value.wait.return_value = 1
        run.return_value.returncode = 0
        argv = arguments(PROFILES["interactive"])
        with contextlib.redirect_stdout(StringIO()), contextlib.redirect_stderr(StringIO()):
            self.assertEqual(encoder_trial("scrcpy", argv, "fixture", "candidate", child, run), 0)
        tried = child.call_args.args[0]
        self.assertEqual(tried[-2:], ["--serial=fixture", "--video-encoder=candidate"])
        run.assert_called_once_with(tried[:-1], check=False)

    def test_no_retry_on_success_disconnect_runtime_or_unrelated_error(self):
        configure = "[server] ERROR: Video encoder startup failed: configuration retries exhausted\n"
        for status, lines in [(0, [configure]), (2, [configure]), (1, ["ADB denied\n"]),
                              (1, ["[server] ERROR: Capture/encoding error [configure, 96x64]: not terminal\n"]),
                              (1, ["[server] ERROR: Capture/encoding error [runtime, 96x64]: fixture\n"]),
                              (1, [configure, "[server] DEBUG: Video encoder started: mock at 96x64\n"])]:
            child, run = MagicMock(), MagicMock()
            child.return_value.__enter__.return_value.stdout = lines
            child.return_value.__enter__.return_value.wait.return_value = status
            with contextlib.redirect_stdout(StringIO()):
                self.assertEqual(encoder_trial("scrcpy", arguments(PROFILES["interactive"]), "fixture",
                                               "candidate", child, run), status)
            run.assert_not_called()

    def test_one_change_per_pair(self):
        for source in PROFILES.values():
            for target in PROFILES.values():
                steps = list(comparison(source, target))
                self.assertEqual(steps[0], arguments(source))
                self.assertEqual(steps[-1], arguments(target))
                for a, b in zip(steps, steps[1:]):
                    self.assertEqual(sum(x != y for x, y in zip(a, b)), 1)
