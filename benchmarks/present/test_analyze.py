import io
import json
import unittest

from analyze import NA, analyze, read_samples


def trace(samples, *, dropped=0, footer=True):
    rows = [{"v": 1, "event": "present", "clock": "host", "session": 1,
             "epoch": epoch, "t_us": time} for epoch, time in samples]
    if footer:
        rows.append({"v": 1, "event": "summary", "clock": "host",
                     "written": len(rows), "dropped": dropped})
    return io.StringIO("".join(json.dumps(row) + "\n" for row in rows))


METADATA = {"provenance": "fixture", "host_start_us": 1000, "host_stop_us": 6000}


class PresentTests(unittest.TestCase):
    def test_window_and_epoch(self):
        samples, summary = read_samples(trace([
            (0, 0), (0, 1000), (0, 2000), (1, 3000), (0, 4000),
            (0, 5500), (0, 6000),
        ]))
        result = analyze(samples, summary, METADATA)
        self.assertEqual(result["frame_count"], 5)
        self.assertEqual(result["present_gap_samples"], 2)
        self.assertEqual(result["present_gap_p50_ms"], 1)
        self.assertEqual(result["present_gap_p95_ms"], 1.5)
        self.assertEqual(result["present_gap_p99_ms"], 1.5)
        self.assertEqual(result["fps_dynamic"], 1000)
        self.assertFalse(result["present_is_display_latency"])

    def test_nearest_rank(self):
        samples = [(0, 1000)]
        for gap in range(1, 101):
            samples.append((0, samples[-1][1] + gap * 1000))
        samples, summary = read_samples(trace(samples))
        metadata = dict(METADATA, host_stop_us=10000000)
        result = analyze(samples, summary, metadata)
        self.assertEqual(result["present_gap_p95_ms"], 95)

    def test_overflow_invalidates_entire_trace(self):
        with self.assertRaisesRegex(ValueError, "overflowed"):
            read_samples(trace([(0, 1000), (0, 999999)], dropped=1))

    def test_missing_footer(self):
        with self.assertRaisesRegex(ValueError, "footer"):
            read_samples(trace([(0, 1000)], footer=False))

    def test_wrong_footer_count(self):
        data = trace([(0, 1000)]).getvalue().replace('"written": 1', '"written": 2')
        with self.assertRaisesRegex(ValueError, "footer"):
            read_samples(io.StringIO(data))

    def test_reverse_time(self):
        with self.assertRaisesRegex(ValueError, "line 2"):
            read_samples(trace([(0, 1001), (1, 1000)]))

    def test_unknown_fields(self):
        data = trace([(0, 1000)]).getvalue().replace('"session": 1', '"session": 1, "extra": "private"')
        with self.assertRaisesRegex(ValueError, "line 1"):
            read_samples(io.StringIO(data))

    def test_no_gaps(self):
        samples, summary = read_samples(trace([(0, 1000), (1, 2000)]))
        result = analyze(samples, summary, METADATA)
        self.assertEqual(result["present_gap_p95_ms"], NA)
        self.assertEqual(result["present_gap_samples"], 0)
        samples, summary = read_samples(trace([]))
        result = analyze(samples, summary, METADATA)
        self.assertEqual(result["fps_dynamic"], NA)

    def test_metadata_required(self):
        samples, summary = read_samples(trace([]))
        with self.assertRaises(ValueError):
            analyze(samples, summary, {})
        with self.assertRaises(ValueError):
            analyze(samples, summary, dict(METADATA, host_stop_us=1000))


if __name__ == "__main__":
    unittest.main()
