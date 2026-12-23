import json
import tempfile
import unittest
from pathlib import Path

from report import NA, analyze, percentile
from telemetry import correlate, match, read_trace


def event(kind, t, pts=10, *, session=1, epoch=0, clock="host", **extra):
    return dict(v=1, session=session, epoch=epoch, pts_us=pts,
                event=kind, clock=clock, t_us=t, **extra)


META = {"provenance": "fixture", "host_start_us": 0, "host_stop_us": 1000000}


class ReportTests(unittest.TestCase):
    def test_nearest_rank(self):
        self.assertEqual(percentile(range(1, 101), 95), 95)
        self.assertEqual(percentile([], 95), NA)
        self.assertEqual(percentile([9, 1, 6], 50), 6)

    def test_join_ambiguous_missing_epoch_invalid_order(self):
        events = [
            event("enqueue", 100), event("dequeue", 200),
            event("enqueue", 110, 20), event("enqueue", 130, 20),
            event("dequeue", 180, 20),
            event("enqueue", 140, 30), event("dequeue", 190, 30, epoch=1),
            event("enqueue", 100, 40), event("dequeue", 90, 40),
            event("enqueue", 110, 50), event("dequeue", 180, 50, session=2),
            event("enqueue", 90, None), event("enqueue", 90, 99, config=True),
        ]
        deltas, counts = match(events, "enqueue", "dequeue", "host")
        self.assertEqual(deltas, [100])
        self.assertEqual(counts, dict(matched=1, ambiguous=1, missing=4,
                                     invalid_order=1, excluded=2))

    def test_cross_clock(self):
        host = [event("packet_recv", 1, 10), event("packet_recv", 2, 11),
                event("packet_recv", 3, 11)]
        android = [event("write_end", 999999999, 10, clock="android"),
                   event("write_end", 999999998, 11, clock="android")]
        self.assertEqual(correlate(host, android), dict(matched=1, missing=0, ambiguous=1))
        result = analyze(host, None, META, android=android)
        self.assertEqual(result["cross_clock_latency_ms"], NA)
        self.assertEqual(result["encode_latency_ms"], NA)

    def test_android_output_wait_and_failed_writes(self):
        def android(kind, t, pts=10, **extra):
            return event(kind, t, pts, clock="android", **extra)

        rows = [
            android("dequeue_start", 1000), android("dequeue_out", 5000),
            android("write_start", 5100), android("write_end", 5600),
            android("dequeue_start", 6000, None), android("dequeue_empty", 6100, None),
            android("dequeue_start", 6200, None), android("dequeue_error", 6500, None),
            android("dequeue_start", 7000, 20), android("dequeue_out", 9000, 20),
            android("write_start", 9100, 20), android("write_error", 9300, 20),
            android("write_end", 9400, 20),  # Never infer success for this PTS.
            android("dequeue_start", 9600, 30),  # Lost/unfinished result.
        ]
        summary = dict(dropped=0, written=len(rows), write_errors=1, dequeue_errors=1)
        result = analyze([], None, META, android=rows, android_summary=summary)
        self.assertEqual(result["android_output_wait_p95_ms"], 4.0)
        self.assertEqual(result["android_output_wait_coverage"]["matched"], 2)
        self.assertEqual(result["android_output_wait_coverage"]["missing"], 1)
        self.assertEqual(result["android_output_wait_coverage"]["excluded"], 2)
        self.assertEqual(result["android_empty_dequeue_count"], 1)
        self.assertEqual(result["socket_write_p95_ms"], 0.5)
        self.assertEqual(result["socket_write_coverage"]["failed"], 1)
        self.assertEqual(result["android_write_error_count"], 1)
        self.assertEqual(result["android_dequeue_error_count"], 1)
        summary.update(dropped=10, write_errors=5)
        result = analyze([], None, META, android=rows, android_summary=summary)
        self.assertEqual(result["android_empty_dequeue_count"], NA)
        self.assertEqual(result["android_write_error_count"], 5)
        self.assertEqual(result["encode_latency_ms"], NA)

    def test_android_summary_validation(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "android.jsonl"
            row = event("dequeue_start", 0, clock="android")
            footer = dict(v=1, event="summary", clock="android", dropped=2,
                          written=1, write_errors=4, dequeue_errors=3)
            path.write_text("\n".join(map(json.dumps, (row, footer))), encoding="utf-8")
            events, summary = read_trace(path, clock="android")
            self.assertEqual(summary["write_errors"], 4)
            self.assertEqual(summary["dequeue_errors"], 3)
            del footer["write_errors"]
            path.write_text("\n".join(map(json.dumps, (row, footer))), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "write_errors"):
                read_trace(path, clock="android")

    def test_complete_dynamic_window(self):
        rows = [event("present", 1000), event("present", 2000, 11),
                event("present", 9000, epoch=1), event("present", 11000, 11, epoch=1),
                event("present", 1000001, 12, epoch=1),
                event("packet_recv", 500, bytes=125000),
                event("frame_accept", 550),
                event("frame_accept", 580, 11),
                event("frame_drop", 600)]
        result = analyze(rows, {"dropped": 0, "written": len(rows)}, META)
        self.assertEqual(result["present_gap_p95_ms"], 2.0)
        self.assertEqual(result["fps_dynamic"], 4.0)
        self.assertEqual(result["bitrate_mbps"], 1.0)
        self.assertEqual(result["frame_drop_count"], 1)
        self.assertEqual(result["frame_accept_count"], 2)
        self.assertEqual(result["frame_drop_pct_of_accept"], 50)
        self.assertEqual(result["present_stall_over_250ms_count"], 0)
        self.assertEqual(result["codec"], NA)

    def test_stalls_same_epoch_strict_threshold(self):
        rows = [event("present", 0), event("present", 250000, 11),
                event("present", 500001, 12),
                event("present", 900000, 13, epoch=1)]
        result = analyze(rows, {"dropped": 0, "written": len(rows)}, META)
        self.assertEqual(result["present_stall_over_250ms_count"], 1)
        self.assertEqual(result["present_gap_samples"], 2)
        self.assertEqual(result["frame_drop_pct_of_accept"], NA)

    def test_no_loss_guessing(self):
        rows = [event("present", 1000)]
        for summary in (None, {"dropped": 2, "written": 1}):
            result = analyze(rows, summary, META)
            self.assertEqual(result["fps_dynamic"], NA)
            self.assertEqual(result["frame_drop_count"], NA)
            self.assertEqual(result["frame_accept_count"], NA)
            self.assertEqual(result["frame_drop_pct_of_accept"], NA)
            self.assertEqual(result["present_stall_over_250ms_count"], NA)
        result = analyze(rows, {"dropped": 0, "written": 1}, {"provenance": "fixture"})
        self.assertEqual(result["fps_dynamic"], NA)

    def test_jsonl_validation_and_privacy(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "fixture.jsonl"
            row = event("packet_recv", 100, serial="not emitted")
            footer = dict(v=1, event="summary", clock="host", dropped=0, written=1)
            path.write_text("\n".join(map(json.dumps, (row, footer))), encoding="utf-8")
            events, summary = read_trace(path, clock="host")
            self.assertNotIn("serial", events[0])
            self.assertEqual(summary["written"], 1)
            path.write_text(json.dumps(event("present", 100, clock="android")), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "wrong clock domain"):
                read_trace(path, clock="host")
            path.write_text("{", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, ":1:"):
                read_trace(path, clock="host")

    def test_clock_domains_even_for_footer_only_and_shared_events(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "fixture.jsonl"
            for actual, expected in (("android", "host"), ("host", "android")):
                footer = dict(v=1, event="summary", clock=actual, dropped=0, written=0)
                path.write_text(json.dumps(footer), encoding="utf-8")
                with self.assertRaisesRegex(ValueError, "wrong clock domain"):
                    read_trace(path, clock=expected)
                row = event("session", 0, None, clock=actual)
                path.write_text(json.dumps(row), encoding="utf-8")
                with self.assertRaisesRegex(ValueError, "wrong clock domain"):
                    read_trace(path, clock=expected)
                # Valid opposite-clock footer must also be rejected after
                # events from the requested clock.
                row["clock"] = expected
                footer["written"] = 1
                path.write_text("\n".join(map(json.dumps, (row, footer))), encoding="utf-8")
                with self.assertRaisesRegex(ValueError, "wrong clock domain"):
                    read_trace(path, clock=expected)


if __name__ == "__main__":
    unittest.main()
