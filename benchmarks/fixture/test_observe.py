"""Fixture tests; never enumerate or inspect live processes."""
import os
import unittest

from observe import exact_path, normalized_cpu


class ObserverTests(unittest.TestCase):
    def test_cpu_normalized_by_logical_processors(self):
        # Two CPU-seconds across two seconds, four logical CPUs: 25%.
        self.assertAlmostEqual(normalized_cpu(10, 20_000_010, 2_000_000, 4), 25.0)
        self.assertEqual(normalized_cpu(10, 10, 2_000_000, 4), 0.0)

    def test_invalid_or_initial_interval_is_unknown(self):
        self.assertIsNone(normalized_cpu(None, 10, 2_000_000, 4))
        self.assertIsNone(normalized_cpu(10, 9, 2_000_000, 4))
        self.assertIsNone(normalized_cpu(10, 11, 0, 4))
        self.assertIsNone(normalized_cpu(10, 11, 2_000_000, 0))

    @unittest.skipUnless(os.name == "nt", "Windows path semantics")
    def test_exact_path_distinguishes_other_scrcpy(self):
        self.assertTrue(exact_path("C:/Repo/build/app/scrcpy.exe",
                                   "c:\\repo\\build\\app\\scrcpy.exe"))
        self.assertFalse(exact_path("C:/Repo/build/app/scrcpy.exe",
                                    "C:/Repo/build-debug/app/scrcpy.exe"))
        self.assertFalse(exact_path("C:/Repo/build/app/scrcpy.exe",
                                    "C:/Other/build/app/scrcpy.exe"))


if __name__ == "__main__":
    unittest.main()
