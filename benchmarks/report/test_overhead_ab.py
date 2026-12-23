import json
import tempfile
import unittest
from pathlib import Path

from overhead_ab import NA, summarize


def capture(directory, run, p95=None, **overrides):
    pair, order = (run + 1)//2, 1 + (run + 1)%2
    arm = ("off" if order == 1 else "on") if pair % 2 else ("on" if order == 1 else "off")
    def event(kind, pos):
        return dict(kind=kind, run=run, pos=pos, browser_ms=pos*1000,
                    host_rx_us=1000000+pos*1000000)
    marks = [event("start", 0), event("active", 30)]
    marks.extend(event("sample", pos) for pos in range(35, 136, 5))
    marks.extend((event("static",140), event("end",150)))
    stem = f"overhead-ab-{run:02}"
    trace = directory / (stem + ".present.jsonl")
    trace.write_text(json.dumps({"p95": p95 if p95 is not None else
                                 (10 if arm == "off" else 10.2)}), encoding="utf-8")
    row = dict(provenance="device", capture_mode="overhead-ab",
               valid=True, present_validation="complete", requested_pairs=5, pilot=False,
               pair=pair, order=order, arm=arm, run=run, commit="ac19d5fc",
               server_sha256="a"*64, exe_sha256="b"*64, clip_sha256="c"*64,
               telemetry_scope="host+android", argv_config=["--no-audio", "--hwdec=auto"],
               client=dict(complete=True, forced=False, exit_code=0, pid=123,
                           logs=dict(encoder="c2.qti.avc",decoder="h264",hwdec="D3D11VA",
                                     width=864,height=1920,renderer="direct3d11")),
               player_events=marks, host_start_us=31000000, host_stop_us=136000000,
               present_samples=trace.name, trace_validation={
                   "host":"complete" if arm == "on" else "disabled",
                   "android":"complete" if arm == "on" else "disabled"},
               trace_loss={"host":0 if arm == "on" else None,
                           "android":0 if arm == "on" else None})
    row.update(overrides)
    (directory / (stem+".capture.json")).write_text(json.dumps(row), encoding="utf-8")


def analyze_fixture(trace, meta):
    row = json.loads(trace.read_text(encoding="utf-8"))
    return dict(provenance="device",dynamic_window_us=[31000000,136000000],
                host_present_samples_written=1001,host_present_samples_dropped=row.get("loss",0),
                frame_count=1000,present_gap_samples=999,present_is_display_latency=False,
                present_gap_p95_ms=row["p95"])


class OverheadTests(unittest.TestCase):
    def test_five_alternating_pairs_pass(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            for run in range(1,11):
                capture(path,run)
            result = summarize(path,analyze_fixture)
            self.assertEqual(result["result"], "pass")
            self.assertEqual(len(result["pairs"]),5)
            self.assertAlmostEqual(result["median_paired_change_percent"],2)
            self.assertEqual(result["median_off_p95_ms"],10)
            self.assertNotIn("pid",json.dumps(result))

    def test_fail_threshold(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)
            for run in range(1,11):
                pair,order=(run+1)//2,1+(run+1)%2
                is_on=(order==2 if pair%2 else order==1)
                capture(path,run,p95=10.8 if is_on else 10)
            result=summarize(path,analyze_fixture)
            self.assertEqual(result["result"],"not-pass: overhead above 3%")

    def test_pilot_incomplete_and_different_binary(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)
            for run in (1,2):
                capture(path,run)
            self.assertEqual(summarize(path,analyze_fixture)["median_off_p95_ms"],NA)
            for run in range(3,11):
                capture(path,run)
            capture(path,10,exe_sha256="d"*64)
            result=summarize(path,analyze_fixture)
            self.assertEqual(result["valid_repeat_count"],10)
            self.assertEqual(result["median_off_p95_ms"],NA)

    def test_wrong_arm_and_present_loss(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)
            for run in range(1,11):
                capture(path,run)
            capture(path,4,arm="on")
            (path/"overhead-ab-05.present.jsonl").write_text(
                json.dumps(dict(p95=10,loss=1)),encoding="utf-8")
            result=summarize(path,analyze_fixture)
            self.assertEqual(result["valid_repeat_count"],8)
            self.assertEqual(result["median_ratio_change_percent"],NA)

    def test_incomplete_telemetry_and_same_observer_window(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)
            capture(path,2,trace_validation={"host":"complete","android":"invalid"})
            capture(path,3,host_start_us=32000000)
            result=summarize(path,analyze_fixture)
            self.assertEqual(result["valid_repeat_count"],0)
            self.assertTrue(result["result"].startswith("not-pass"))

    def test_collector_protocol_uniform_and_mixed(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            for run in range(1,11):
                capture(path,run)
            result = summarize(path,analyze_fixture)
            self.assertEqual(result["collector_protocol"],"combined-stdio-v1")
            for run in range(1,11):
                manifest = path / f"overhead-ab-{run:02}.capture.json"
                row = json.loads(manifest.read_text(encoding="utf-8"))
                row["collector_protocol"] = row["client"]["collector_protocol"] = "split-stdio-v2"
                manifest.write_text(json.dumps(row), encoding="utf-8")
            result = summarize(path,analyze_fixture)
            self.assertEqual(result["result"], "pass")
            self.assertEqual(result["collector_protocol"],"split-stdio-v2")
            capture(path,10)  # whole legacy capture in split dataset
            result = summarize(path,analyze_fixture)
            self.assertEqual(result["valid_repeat_count"],10)
            self.assertFalse(result["consistent_collector_protocol"])
            self.assertEqual(result["median_off_p95_ms"],NA)

    def test_collector_protocol_partial_markings(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            for run,(top,nested) in enumerate((
                ("split-stdio-v2", None), (None,"split-stdio-v2"),
                ("split-stdio-v2","combined-stdio-v1"),("unknown","unknown"),
            ),1):
                capture(path,run)
                manifest = path / f"overhead-ab-{run:02}.capture.json"
                row = json.loads(manifest.read_text(encoding="utf-8"))
                if top is not None: row["collector_protocol"] = top
                if nested is not None: row["client"]["collector_protocol"] = nested
                manifest.write_text(json.dumps(row), encoding="utf-8")
            result = summarize(path,analyze_fixture)
            self.assertEqual(result["valid_repeat_count"],0)


if __name__ == "__main__":
    unittest.main()
