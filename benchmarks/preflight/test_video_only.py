import unittest
from unittest.mock import Mock, patch

import video_only
from benchmark_transport import CaptureTransport


POWER_AWAKE = (
    "Power Manager State:\n"
    "  mWakefulness=Awake\n"
    "  mOtherState=true\n"
    "    Hardware detail:\n"
    "      mWakefulness=1"
)
POLICY_UNLOCKED = (
    "Window Manager Policy State:\n"
    "  KeyguardServiceDelegate:\n"
    "    showing=false\n"
    "    inputRestricted=false\n"
    "  AnotherService:\n"
    "    showing=true\n"
)


class VideoOnlyPreflightTest(unittest.TestCase):
    @staticmethod
    def responses(power=POWER_AWAKE, policy=POLICY_UNLOCKED, fixture_rc=0):
        return [(0, "0"), (0, "device"), (0, power), (0, policy),
                (fixture_rc, "")]

    def check_blocked(self, replies, reason):
        runner = Mock(side_effect=replies)
        ready, message = video_only.preflight("adb.exe", runner)
        self.assertFalse(ready)
        self.assertIn(reason, message)
        self.assertEqual(runner.call_count, len(replies))
        self.assertNotIn("private-serial", message)

    def test_ready_uses_only_fixed_read_only_arguments(self):
        runner = Mock(side_effect=self.responses())
        ready, message = video_only.preflight("adb.exe", runner)
        self.assertTrue(ready)
        self.assertIn("READY", message)
        commands = [call.args[0] for call in runner.call_args_list]
        self.assertEqual(commands[1:], [
            ["adb.exe", "-d", "get-state"],
            ["adb.exe", "-d", "shell", "dumpsys", "power"],
            ["adb.exe", "-d", "shell", "dumpsys", "window", "policy"],
            ["adb.exe", "-d", "shell", "test", "-f", video_only.FIXTURE],
        ])

    def test_explicit_lan_uses_only_selected_read_only_arguments(self):
        # Synthetic endpoint; the mocked runner never executes ADB.
        endpoint = "192.168.250.50:39421"
        transport = CaptureTransport("B", endpoint)
        runner = Mock(side_effect=self.responses())
        ready, message = video_only.preflight("adb.exe", runner, transport=transport)
        self.assertTrue(ready)
        self.assertIn("explicit LAN", message)
        self.assertNotIn(endpoint, message)
        commands = [call.args[0] for call in runner.call_args_list]
        self.assertEqual(commands[1:], [
            ["adb.exe", "-s", endpoint, "get-state"],
            ["adb.exe", "-s", endpoint, "shell", "dumpsys", "power"],
            ["adb.exe", "-s", endpoint, "shell", "dumpsys", "window", "policy"],
            ["adb.exe", "-s", endpoint, "shell", "test", "-f", video_only.FIXTURE],
        ])
        for reply in ((1, endpoint), (0, "offline"), (0, "unauthorized")):
            runner = Mock(side_effect=[(0, "0"), reply])
            ready, message = video_only.preflight("adb.exe", runner, transport=transport)
            self.assertFalse(ready)
            self.assertNotIn(endpoint, message)
            self.assertEqual(runner.call_count, 2)  # no USB or network fallback

    def test_existing_process(self):
        self.check_blocked([(0, "1")], "already active")

    def test_process_check_unavailable(self):
        self.check_blocked([(1, "private-serial")], "cannot verify")
        self.check_blocked([(0, "unexpected output")], "cannot verify")

    def test_device_unauthorized_or_ambiguous(self):
        self.check_blocked([(0, "0"), (1, "private-serial")], "USB device")
        self.check_blocked([(0, "0"), (0, "unauthorized")], "USB device")

    def test_doze_or_missing_power(self):
        self.check_blocked(self.responses(power="  mWakefulness=Dozing")[:3],
                           "wakefulness")
        self.check_blocked(self.responses(power="unknown")[:3], "wakefulness")
        self.check_blocked(self.responses(power=POWER_AWAKE
                                          + "\n  mWakefulness=Awake")[:3],
                           "wakefulness")
        self.check_blocked(self.responses(power=POWER_AWAKE
                                          + "\n  mWakefulness=Dozing")[:3],
                           "wakefulness")
        self.check_blocked(self.responses(power=POWER_AWAKE
                                          + "\n  mWakefulness=Unknown")[:3],
                           "wakefulness")
        self.check_blocked(self.responses(power="  mWakefulness=1")[:3],
                           "wakefulness")

    def test_locked_or_unknown_keyguard(self):
        self.check_blocked(self.responses(policy=POLICY_UNLOCKED.replace(
            "    showing=false", "    showing=true"))[:4], "keyguard")
        self.check_blocked(self.responses(policy=POLICY_UNLOCKED.replace(
            "    inputRestricted=false", "    inputRestricted=true"))[:4],
                           "keyguard")
        self.check_blocked(self.responses(policy=POLICY_UNLOCKED.replace(
            "    inputRestricted=false", "    unrelated=false"))[:4],
                           "keyguard")
        self.check_blocked(self.responses(policy="showing=false\ninputRestricted=false")[:4],
                           "keyguard")
        self.check_blocked(self.responses(policy=POLICY_UNLOCKED
                                          + "\n  KeyguardServiceDelegate\n")[:4],
                           "keyguard")

    def test_fixture_missing(self):
        self.check_blocked(self.responses(fixture_rc=1), "fixture")

    def test_timeout_and_missing_executable_fail_closed(self):
        with patch("video_only.subprocess.run", side_effect=OSError):
            self.assertEqual(video_only.run(["adb.exe"]), (None, ""))
        with patch("video_only.subprocess.run",
                   side_effect=video_only.subprocess.TimeoutExpired("adb", 1)):
            self.assertEqual(video_only.run(["adb.exe"]), (None, ""))


if __name__ == "__main__":
    unittest.main()
