import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import matrix


class NetworkMatrix(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.base = Path(self.tmp.name)
        self.doc = {"provenance": "fixture", "runs": {}}
        for mode_i, mode in enumerate(matrix.MODES):
            path = self.base / (mode + ".jsonl")
            offset = 123456 + mode_i * 945631
            bounds = [offset + k * 60_000_000 for k in range(4)]
            self.doc["runs"][mode] = {
                "common": dict(commit="test", workload="motion", device_label="D1",
                               lan_label="L1", codec="h264", size=1920, fps=10, start_bps=12000000),
                "adaptive": mode == "adaptive", "buffer_ms": 20 if mode == "buffer20" else 0,
                "host": path.name, "host_boundaries_us": bounds, "shaper_caps_mbps": [20, 6, 20],
            }
            rows = []
            for i in range(1802):
                if mode == "fixed" and i in (600, 601, 602):
                    continue  # one gap straddles 20 -> 6 Mbps
                at = offset - 100000 + i * 100000
                for event, t in (("packet_recv", at), ("present", at+500)):
                    row = dict(v=1, event=event, clock="host", session=1, epoch=0, pts_us=i, t_us=t)
                    if event == "packet_recv":
                        row["bytes"] = 1000
                    rows.append(json.dumps(row))
            rows.append(json.dumps(dict(v=1, event="summary", written=len(rows), dropped=0, clock="host")))
            path.write_text("\n".join(rows), encoding="utf-8")

    def test_cli_and_boundary_stall(self):
        path = self.base / "run.json"
        path.write_text(json.dumps(self.doc), encoding="utf-8")
        with patch("sys.argv", ["matrix", str(path)]), contextlib.redirect_stdout(io.StringIO()) as out:
            matrix.main()
        result = json.loads(out.getvalue())
        self.assertFalse(result["m4_accepted"])
        self.assertEqual(result["phases"]["fixed"][1]["stalls_over_250ms"], 1)
        self.assertEqual(result["phases"]["adaptive"][1]["cadence_settling_s"], 3)
        self.assertEqual(result["low_cap_stall_reduction_pct"], 100)
        self.assertAlmostEqual(result["phases"]["fixed"][0]["host_receive_to_present_p95_ms"], .5)

    def test_invalid_evidence(self):
        run = self.doc["runs"]["adaptive"]
        for key, val in [("adaptive", False), ("buffer_ms", True), ("shaper_caps_mbps", [20, 20, 20]),
                         ("host_boundaries_us", [0, 1, 2, 3]), ("host", "fixed.jsonl"),
                         ("common", dict(run["common"], workload="other"))]:
            old = run[key]
            run[key] = val
            with self.subTest(key=key), self.assertRaises(ValueError):
                matrix.compare(self.doc, self.base)
            run[key] = old
        path = self.base / "fixed.jsonl"
        data = path.read_text().replace('"dropped": 0', '"dropped": 1')
        path.write_text(data, encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "dropped"):
            matrix.compare(self.doc, self.base)

    def test_recovery_needs_three_good_bins_and_nonzero_baseline(self):
        self.assertIsNone(matrix.pct_reduction(0, 0))
        self.assertIsNone(matrix.settling_seconds([], 0, 5_000_000, 60, 17))
        gaps = [(i*100000, 100000) for i in range(20)]
        self.assertIsNone(matrix.settling_seconds(gaps, 0, 2_000_000, 10, 100))


if __name__ == "__main__":
    unittest.main()
