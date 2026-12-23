import unittest
from trace_diagnostics import diagnose


def traces(kind, *, session=1):
    host, android = [], []
    n = 3 if kind == "sparse" else 20
    for i in range(n):
        pts = 10_000_000 + i * 40_000
        if kind == "sparse":
            pts += i * 200_000
        time = pts + 1_000_000_000
        if kind in ("transport", "mixed"):
            time += i % 2 * 25_000
        aremote = pts + 20_000_000_000  # deliberately unrelated clock
        key = dict(session=session, epoch=0, pts_us=pts, bytes=1000)
        decode_delay = 45_000 if kind in ("host", "mixed") else 300
        write_delay = 40_000 if kind in ("transport", "mixed") else 200
        for evt, t in (("packet_recv", time), ("enqueue", time+1),
                       ("dequeue", time+101), ("decode_out", time+101+decode_delay)):
            host.append(dict(key, event=evt, t_us=t))
        for evt,t in (("write_start", aremote), ("write_end", aremote+write_delay)):
            android.append(dict(key, event=evt, t_us=t))
    return host, android


class DiagnosticsTest(unittest.TestCase):
    def review(self, kind, modify=lambda host, android: None, dropped=0):
        h,a = traces(kind)
        modify(h,a)
        result = diagnose(h, {"dropped": dropped}, a,
                          {"dropped": 0,"write_errors": 0,"dequeue_errors": 0},
                          1_010_000_000, 1_011_000_000)
        return result["windows"][0]

    def test_labels(self):
        for kind,label in (("stable","stable"),("transport","transport_pressure"),
                           ("host","host_decode_pressure"),("mixed","mixed_pressure"),
                           ("sparse","source_sparse_candidate")):
            with self.subTest(kind=kind):
                self.assertEqual(self.review(kind)["label"], label)

    def test_bad_clock_not_compared(self):
        w = self.review("stable")
        self.assertEqual(w["write_p95_ms"], 0.2)
        self.assertEqual(w["arrival_jitter_p95_ms"], 0.0)

    def test_queue_depth(self):
        def alter(h,a):
            for row in h:
                if row["event"] in ("dequeue","decode_out"):
                    row["t_us"] += 45_000
        w = self.review("stable", alter)
        self.assertEqual(w["label"], "host_decode_pressure")
        self.assertGreaterEqual(w["queue_depth_peak"], 2)

    def test_single_signal_not_enough(self):
        def jitter_only(h,a):
            for row in a:
                if row["event"] == "write_end":
                    row["t_us"] -= 39_800
        def write_only(h,a):
            for row in h:
                if ((row["pts_us"] - 10_000_000) // 40_000) % 2:
                    row["t_us"] -= 25_000
        self.assertEqual(self.review("transport", jitter_only)["label"], "unknown")
        self.assertEqual(self.review("transport", write_only)["label"], "unknown")

    def test_single_queue_crossing_is_not_pressure(self):
        def alter(h,a):
            for row in h:
                row["t_us"] += 239_950
        w = self.review("stable", alter)
        self.assertEqual(w["queue_depth_final"], 1)
        self.assertEqual(w["label"], "stable")

    def test_missing_and_duplicate(self):
        self.assertEqual(self.review("stable", lambda h,a: a.clear())["label"], "unknown")
        self.assertEqual(self.review("stable", lambda h,a: h.append(h[0].copy()))["label"], "unknown")
        self.assertEqual(self.review("stable", dropped=1)["label"], "unknown")

    def test_wrong_epoch_or_bytes(self):
        def wrong_epoch(h,a):
            for row in a:
                row["epoch"] = 1
        def wrong_size(h,a):
            for row in a:
                row["bytes"] = 1
        self.assertEqual(self.review("stable", wrong_epoch)["paired_packets"],0)
        self.assertEqual(self.review("stable", wrong_size)["label"],"unknown")

    def test_empty_window_unknown(self):
        h,a = traces("stable")
        result = diagnose(h, {"dropped": 0}, a,
                          {"dropped": 0,"write_errors": 0,"dequeue_errors": 0},
                          1_011_000_000, 1_012_000_000)
        self.assertEqual(result["windows"][0]["label"],"unknown")

if __name__ == "__main__":
    unittest.main()
