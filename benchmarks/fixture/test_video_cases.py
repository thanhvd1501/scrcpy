import unittest

from video_cases import CASES, PROFILE_SMOKES, observed_codec
from pathlib import Path
import importlib.util


class MatrixTests(unittest.TestCase):
    def test_profile_arguments_match_user_facing_launcher(self):
        path = Path(__file__).resolve().parents[1] / "profiles" / "native_video.py"
        spec = importlib.util.spec_from_file_location("native_video", path)
        launcher = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(launcher)
        self.assertEqual(set(PROFILE_SMOKES), {"V01-" + p for p in launcher.PROFILES})
        for name, values in launcher.PROFILES.items():
            expected = set(launcher.arguments(values)) - {"--no-audio", "--no-control", "--verbosity=debug"}
            self.assertEqual(set(PROFILE_SMOKES["V01-" + name].argv()), expected)

    def test_changes_exactly_one_option(self):
        original = CASES["A"].argv()
        for key, expected in {"C": "--hwdec=disabled", "D-HEVC": "--video-codec=h265",
                              "D-AV1": "--video-codec=av1", "E": "--max-fps=120"}.items():
            with self.subTest(key=key):
                actual = CASES[key].argv()
                self.assertEqual(len(actual), len(original))
                self.assertEqual({new for old, new in zip(original, actual) if old != new},
                                 {expected})
                self.assertIn("--max-size=1920", actual)
                self.assertIn("--video-bit-rate=12M", actual)

    def test_decoder_not_requested_codec(self):
        self.assertEqual(observed_codec("hevc"), "H.265")
        self.assertEqual(observed_codec("libdav1d"), "AV1")
        self.assertIsNone(observed_codec(None))
        self.assertIsNone(observed_codec("unexpected decoder"))
