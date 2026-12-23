import unittest

from check import analyze


def sample(i, ram=900):
    return dict(v=1, elapsed_ms=i*60000, working_bytes=ram, private_bytes=500,
                handles=10, cpu_host_percent=None if i == 0 else 2,
                gpu_dedicated_bytes=None, temperature_c=None)


class SoakSummary(unittest.TestCase):
    def test_short(self):
        out = analyze([sample(1), sample(2)])
        self.assertFalse(out["physical_acceptance"])
        self.assertEqual(out["resource_result"], "insufficient_window")
        self.assertIn("temperature_c", out["missing_counters"])

    def test_bad_data(self):
        for rows in ([], [sample(1),sample(1)], [sample(1,0)], [sample(1,True)], [{}]):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                analyze(rows)

    def test_large_gap(self):
        self.assertEqual(analyze([sample(1),sample(1442)])["resource_result"], "insufficient_cadence")

    def test_warmup_excluded(self):
        rows = [sample(i, 6000 if i < 30 else 900) for i in range(1441)]
        self.assertEqual(analyze(rows)["ram_window_medians_bytes"], [900,900])
        self.assertEqual(analyze(rows)["resource_result"], "review_all_counters")

    def test_threshold_above_not_at_ten(self):
        for end, status in [(990,"review_all_counters"), (991,"investigate_ram")]:
            rows = [sample(i, end if i > 1380 else 900) for i in range(1441)]
            self.assertEqual(analyze(rows)["resource_result"], status)


if __name__ == "__main__":
    unittest.main()
