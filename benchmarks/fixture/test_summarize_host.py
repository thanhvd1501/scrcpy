import json
import tempfile
import unittest
from pathlib import Path

from summarize_host import METRICS, NA, summarize


def case(directory, number, *, hwdec="D3D11VA", lost=0, missing_marker=False,
         waiting=False, forced=False, reported_decoder="h264"):
    def marker(kind, pos):
        return dict(kind=kind, run=number, pos=pos, host_rx_us=1000000 + pos * 1000000,
                    browser_ms=100 + pos * 1000)

    markers = [marker("start", 0), marker("active", 30)]
    for pos in range(35, 136, 5):
        if not (missing_marker and pos == 75):
            markers.append(marker("sample", pos))
        if waiting and pos == 50:
            markers.append(marker("waiting", pos))
    markers.extend((marker("static", 140), marker("end", 150)))
    logs = dict(width=864, height=1920, decoder="h264", hwdec=hwdec,
                encoder="c2.qti.avc.encoder", renderer="direct3d11")
    report = dict(provenance="device", host_loss_count=lost, run=number,
                  width=864, height=1920, decoder=reported_decoder,
                  dynamic_window_us=[31000000, 136000000])
    report.update({key: 100 + number for key in METRICS})
    report["frame_drop_count"] = number
    capture = dict(player_events=markers,
                   client=dict(complete=True, forced=forced, exit_code=0, pid=99999,
                               logs=logs))
    stem = directory / f"host-usb-{number:02}"
    stem.with_suffix(".report.json").write_text(json.dumps(report), encoding="utf-8")
    stem.with_suffix(".capture.json").write_text(json.dumps(capture), encoding="utf-8")


class SummaryTests(unittest.TestCase):
    def test_five_matching(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            for n in range(1, 6):
                case(directory, n)
            result = summarize(directory)
            self.assertEqual(result["five_repeat_median"]["fps_dynamic"], 103)
            self.assertEqual(result["valid_repeats"], 5)
            self.assertEqual(result["collector_protocol"],"combined-stdio-v1")
            self.assertEqual(result["physical_input_to_display"], NA)
            self.assertNotIn("pid", json.dumps(result))
            self.assertNotIn("host_rx_us", json.dumps(result))

    def test_new_protocol_and_legacy_mix(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory=Path(temporary)
            for n in range(1,6):
                case(directory,n)
            for n in range(1,6):
                path=directory/f"host-usb-{n:02d}.capture.json"
                data=json.loads(path.read_text(encoding="utf-8"))
                data["collector_protocol"]="split-stdio-v2"
                data["client"]["collector_protocol"]="split-stdio-v2"
                path.write_text(json.dumps(data),encoding="utf-8")
            result=summarize(directory)
            self.assertEqual(result["collector_protocol"],"split-stdio-v2")
            self.assertEqual(result["five_repeat_median"]["fps_dynamic"],103)
            path=directory/"host-usb-05.capture.json"
            data=json.loads(path.read_text(encoding="utf-8"))
            data.pop("collector_protocol");data["client"].pop("collector_protocol")
            path.write_text(json.dumps(data),encoding="utf-8")
            result=summarize(directory)
            self.assertFalse(result["consistent_collector_protocol"])
            self.assertFalse(result["consistent_fingerprint"])
            self.assertEqual(result["five_repeat_median"],NA)
            data["collector_protocol"]="split-stdio-v2"
            path.write_text(json.dumps(data),encoding="utf-8")
            result=summarize(directory)
            self.assertEqual(result["valid_repeats"],4)

    def test_fewer_and_fingerprint_mismatch(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            for n in range(1, 5):
                case(directory, n)
            self.assertEqual(summarize(directory)["five_repeat_median"], NA)
            case(directory, 5, hwdec="software")
            result = summarize(directory)
            self.assertEqual(result["five_repeat_median"], NA)
            self.assertEqual(result["valid_repeats"], 5)
            self.assertFalse(result["consistent_fingerprint"])

    def test_loss_missing_waiting_and_forced(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            case(directory, 1, lost=1)
            case(directory, 2, missing_marker=True)
            case(directory, 3, waiting=True)
            case(directory, 4, forced=True)
            case(directory, 5)
            result = summarize(directory)
            self.assertEqual(result["valid_repeats"], 1)
            self.assertEqual(result["five_repeat_median"], NA)
            self.assertFalse(result["runs"][3]["valid"])

    def test_unpaired_report(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            (directory / "host-usb-01.report.json").write_text("{}", encoding="utf-8")
            result = summarize(directory)
            self.assertEqual(result["total_repeats"], 1)
            self.assertEqual(result["valid_repeats"], 0)

    def test_combined_decoder_must_match_measured_hardware(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            case(directory, 1, reported_decoder="h264 / D3D11VA")
            case(directory, 2, reported_decoder="h264 / software")
            case(directory, 3, reported_decoder="hevc")
            result = summarize(directory)
            self.assertEqual([row["valid"] for row in result["runs"]], [True, False, False])

    def test_partial_observer_cpu_window_and_pid(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            case(directory, 1)
            rows = []
            def row(t, cpu, ram, pid=99999, clock="host_qpc"):
                rows.append(dict(t_us=t*1000000, pid=pid, clock=clock,
                                 cpu_pct=cpu, working_set_mib=ram))
            row(29, 99, 999)  # outside active
            row(41, 99, 100)  # first observation: no CPU interval inside
            row(43, 10, 120)
            row(45, 20, 140)
            row(47, 80, 900, pid=12345)
            row(47, 80, 900, clock="android")
            row(55, 90, 160)  # invalid interval after gap
            row(57, 30, 180)
            row(137, 99, 999)  # outside active
            path = directory / "observer-cpu-ram.jsonl"
            path.write_text("\n".join(map(json.dumps, rows)), encoding="utf-8")
            result = summarize(directory)["runs"][0]["host_observer"]
            self.assertEqual(result["cpu_median_pct"], 20)
            self.assertEqual(result["working_set_median_mib"], 140)
            self.assertEqual(result["cpu_intervals"], 3)
            self.assertEqual(result["observed_points"], 5)
            self.assertEqual(result["cpu_covered_s"], 6)
            self.assertEqual(result["first_observation_after_start_s"], 10)
            self.assertTrue(result["partial"])
            self.assertEqual(result["gpu_decode_pct"], NA)

    def test_loss_interval_does_not_admit_repeat(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            case(directory, 1, lost=1)
            for n in range(2, 6):
                case(directory, n)
            rows = [dict(v=1, event="present", clock="host", session=1, epoch=0,
                         t_us=t, pts_us=i, config=False)
                    for i, t in enumerate([30000000, 32000000, 33000000, 137000000])]
            footer = dict(v=1, event="summary", clock="host", written=len(rows), dropped=1)
            path = directory / "host-usb-01.jsonl"
            path.write_text("\n".join(map(json.dumps, [*rows, footer])), encoding="utf-8")
            result = summarize(directory)
            self.assertEqual(result["valid_repeats"], 4)
            self.assertEqual(result["five_repeat_median"], NA)
            observed = result["runs"][0]["lossy_diagnostic"]
            self.assertEqual(observed["observed_present_count"], 2)
            self.assertEqual(observed["global_missing_event_count"], 1)
            self.assertEqual(observed["global_written_event_count"], 4)
            self.assertEqual(observed["fps_interval"], [2/105, 3/105])
            # A hypothetical true lost present is bounded, not imputed.
            self.assertGreaterEqual(3/105, observed["fps_interval"][0])
            self.assertLessEqual(3/105, observed["fps_interval"][1])
            self.assertFalse(result["runs"][0]["valid"])

    def test_loss_interval_requires_valid_footer_and_window(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            case(directory, 1, lost=1)
            row = dict(v=1, event="present", clock="host", session=1, epoch=0,
                       t_us=32000000, pts_us=0, config=False)
            footer = dict(v=1, event="summary", clock="host", written=1, dropped=2)
            path = directory / "host-usb-01.jsonl"
            for rows in ([row], [row, footer], [row, {**footer, "dropped":1, "written":2}]):
                path.write_text("\n".join(map(json.dumps, rows)), encoding="utf-8")
                self.assertEqual(summarize(directory)["runs"][0]["lossy_diagnostic"], NA)
            path.write_text("\n".join(map(json.dumps, [row, {**footer, "dropped":1}])),
                            encoding="utf-8")
            reportpath = directory / "host-usb-01.report.json"
            report = json.loads(reportpath.read_text(encoding="utf-8"))
            report["dynamic_window_us"][0] += 1
            reportpath.write_text(json.dumps(report), encoding="utf-8")
            self.assertNotIn("lossy_diagnostic", summarize(directory)["runs"][0])


if __name__ == "__main__":
    unittest.main()
