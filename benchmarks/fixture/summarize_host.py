"""Validate and summarize five exploratory, host-only USB repeats."""

import argparse
import json
import math
import re
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "merge"))
from telemetry import media_event, read_trace


FINGERPRINT = ("encoder", "decoder", "hwdec", "width", "height", "renderer")
METRICS = (
    "fps_dynamic", "present_gap_p95_ms", "queue_age_p95_ms",
    "host_receive_to_present_p95_ms", "bitrate_mbps", "frame_accept_count",
    "frame_drop_count", "present_gap_samples",
)
COUNTS = {"frame_accept_count", "frame_drop_count", "present_gap_samples"}
NA = "N/A"
LEGACY_COLLECTOR = "combined-stdio-v1"
SPLIT_COLLECTOR = "split-stdio-v2"
QUIET_COLLECTOR = "split-stdio-v3-quiet-end"


def num(value):
    return type(value) in (int, float) and math.isfinite(value) and value >= 0


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def load(path):
    data = json.loads(path.read_text(encoding="utf-8"))
    require(isinstance(data, dict), "invalid JSON object")
    return data


def collector_protocol(capture):
    """Old captures had no marker; inconsistent or unknown new markers fail."""
    client = capture.get("client", {})
    require(isinstance(client, dict), "invalid capture collector protocol")
    absent = ("collector_protocol" not in capture
              and "collector_protocol" not in client)
    if absent:
        return LEGACY_COLLECTOR
    top = capture.get("collector_protocol")
    nested = client.get("collector_protocol")
    require(top == nested and top in (LEGACY_COLLECTOR, SPLIT_COLLECTOR, QUIET_COLLECTOR),
            "unknown or inconsistent collector protocol")
    return top


def verify_settle(marks):
    end = [row for row in marks if row['kind'] == 'end']
    closed = [row for row in marks if row['kind'] == 'settled']
    require(len(end) == len(closed) == 1 and closed[0] is marks[-1]
            and end[0]['run'] == closed[0]['run']
            and 149.95 <= end[0]['pos'] == closed[0]['pos'] <= 150.05
            and closed[0]['browser_ms'] - end[0]['browser_ms'] >= 1200
            and closed[0]['host_rx_us'] >= end[0]['host_rx_us']
            and not any(x['kind'] in ('hidden', 'stopped', 'error') for x in marks),
            "missing/invalid post-EOF static dwell")


def verify_markers(marks, window):
    require(isinstance(marks, list) and marks, "missing player events")
    for event in marks:
        require(isinstance(event, dict)
                and all(num(event.get(field)) for field in ("pos", "host_rx_us", "browser_ms")),
                "invalid player event timing")
        require(type(event["host_rx_us"]) is int, "invalid host clock ticks")
        require(event.get("kind") not in ("error", "hidden", "blocked", "autoplay_blocked",
                                         "unsupported", "stopped"), "aborted playback")
    for first, second in zip(marks, marks[1:]):
        require(second["host_rx_us"] >= first["host_rx_us"]
                and second["browser_ms"] >= first["browser_ms"],
                "non-monotonic player launch clock")
    anchors = {}
    for kind, low, high in (("start", 0, 1), ("active", 30, 31),
                             ("static", 140, 141), ("end", 149, 151)):
        selected = [row for row in marks if row["kind"] == kind]
        require(len(selected) == 1 and low <= selected[0]["pos"] < high,
                f"missing/late/duplicate {kind} marker")
        anchors[kind] = selected[0]
    ordered = [anchors[key] for key in ("start", "active", "static", "end")]
    require(all(a["host_rx_us"] < b["host_rx_us"] for a, b in zip(ordered, ordered[1:])),
            "invalid phase order")
    require(isinstance(window, list) and len(window) == 2
            and all(type(value) is int for value in window)
            and window[0] < window[1], "missing report dynamic window")
    require(window[0] == anchors["active"]["host_rx_us"], "report start does not match marker")
    stops = [row for row in marks if row["kind"] == "sample"
             and row["host_rx_us"] == window[1] and 133 < row["pos"] < 138]
    require(len(stops) == 1, "report stop not matched to late active sample")
    first, last = anchors["active"], stops[0]
    samples = [row for row in marks if row["kind"] == "sample"
               and window[0] < row["host_rx_us"] < window[1]]
    for a, b in zip([first, *samples], [*samples, last]):
        require(0 <= b["pos"] - a["pos"] <= 6, "missing active progress marker")
    elapsed = last["pos"] - first["pos"]
    require(elapsed >= 100, "active window too short")
    for field, scale in (("host_rx_us", 1000000), ("browser_ms", 1000)):
        require(abs((last[field] - first[field]) / scale - elapsed) <= 1,
                "active playback discontinuity")
    require(not any(row["kind"] in ("stalled", "waiting")
                    and window[0] <= row["host_rx_us"] < window[1] for row in marks),
            "active playback stalled/waiting")
    return {
        "window_duration_s": (window[1] - window[0]) / 1000000,
        "media_elapsed_s": elapsed, "active_progress_markers": len(samples) + 1,
    }


def media_dimensions(logs):
    """Prefer visible AVFrame pixels; older pinned clients expose only texture size."""
    storage = (logs.get("width"), logs.get("height"))
    if "decoded_size" not in logs:
        return storage
    size = logs["decoded_size"]
    require(isinstance(size, list) and len(size) == 2
            and all(type(i) is int and 0 < i <= 65535 for i in (*size, *storage))
            and all(visible <= allocated for visible, allocated in zip(size, storage)),
            "invalid decoded/texture dimensions")
    require(not logs.get("decoded_size_changed"), "decoded dimensions changed during capture")
    return tuple(size)


def verify_context(capture, report, expected_run):
    client = capture.get("client", {})
    require(client.get("complete") is True and type(client.get("exit_code")) is int
            and client["exit_code"] == 0 and client.get("forced") is False,
            "client incomplete or forced")
    logs = client.get("logs", {})
    fingerprint = {}
    for key in FINGERPRINT:
        value = logs.get(key)
        if key in ("width", "height"):
            require(type(value) is int and 0 < value <= 65535, f"missing measured {key}")
        else:
            require(isinstance(value, str) and re.fullmatch(r"[A-Za-z0-9_. +()/:-]{1,100}", value),
                    f"missing/invalid measured {key}")
        fingerprint[key] = value
    for row in logs.get("texture_events", []):
        require(all(row.get(key) == fingerprint[key] for key in ("width", "height", "hwdec")),
                "texture/decoder changed during capture")
    fingerprint["width"], fingerprint["height"] = media_dimensions(logs)
    require(report.get("provenance") == "device", "report is not device provenance")
    require(type(report.get("run")) is int and report["run"] == expected_run
            and all(type(row.get("run")) is int and row["run"] == expected_run
                    for row in capture.get("player_events", [])),
            "capture/report run number mismatch")
    for key in ("width", "height"):
        require(report.get(key) == fingerprint[key], "report/capture fingerprint mismatch")
    require(report.get("decoder") in (fingerprint["decoder"],
             fingerprint["decoder"] + " / " + fingerprint["hwdec"]),
            "report/capture decoder mismatch")
    result = verify_markers(capture.get("player_events"), report.get("dynamic_window_us"))
    return {"fingerprint": fingerprint,
            "collector_protocol": collector_protocol(capture), **result}


def verify(capture, report, expected_run):
    result = verify_context(capture, report, expected_run)
    require(type(report.get("host_loss_count")) is int and report["host_loss_count"] == 0,
            "host telemetry lost or summary missing")
    metrics = {}
    for key in METRICS:
        value = report.get(key)
        require(num(value) and (key not in COUNTS or type(value) is int),
                f"missing/invalid measured {key}")
        metrics[key] = value
    require(metrics["frame_accept_count"] > 0 and metrics["present_gap_samples"] > 0
            and metrics["fps_dynamic"] > 0 and metrics["bitrate_mbps"] > 0,
            "no valid frame/packet samples")
    require(metrics["frame_drop_count"] <= metrics["frame_accept_count"],
            "drop count exceeds acceptance")
    return {**result, "metrics": metrics}


def lossy_diagnostic(capture, report, expected_run, trace):
    """Observed presents + worst-case global telemetry loss, not a point estimate."""
    context = verify_context(capture, report, expected_run)
    loss = report.get("host_loss_count")
    require(type(loss) is int and loss > 0, "no reported nonzero footer loss")
    events, footer = read_trace(trace, clock="host")
    require(footer is not None and footer["written"] == len(events)
            and footer["dropped"] == loss, "missing or mismatched trace footer")
    start, stop = report["dynamic_window_us"]
    count = sum(row["event"] == "present" and media_event(row)
                and start <= row["t_us"] < stop for row in events)
    seconds = context["window_duration_s"]
    result = {
        "scope": "diagnostic only; global loss may include non-present events",
        **context, "observed_present_count": count,
        "global_missing_event_count": loss, "global_written_event_count": footer["written"],
        "fps_interval": [count / seconds, (count + loss) / seconds],
        "same_clock_diagnostic_timings": {},
    }
    for field in ("queue_age", "dequeue_to_decode_out", "host_receive_to_present"):
        value = report.get(field + "_p95_ms")
        coverage = report.get(field + "_coverage")
        keys = ("matched", "missing", "ambiguous", "invalid_order", "excluded")
        if (num(value) and isinstance(coverage, dict)
                and all(type(coverage.get(k)) is int and coverage[k] >= 0 for k in keys)
                and 0 < coverage["matched"] <= len(events)):
            result["same_clock_diagnostic_timings"][field] = {
                "p95_ms": value, "coverage": {k: coverage[k] for k in keys},
            }
    return result


def observer_rows(path):
    if not path.is_file():
        return []
    with path.open(encoding="utf-8") as stream:
        rows = [json.loads(line) for line in stream]
    require(all(isinstance(row, dict) for row in rows), "invalid observer records")
    return rows


def observe(rows, capture, report):
    """Count only in-window observations belonging to this captured client."""
    start, stop = report["dynamic_window_us"]
    pid = capture["client"].get("pid")
    samples = sorted((row for row in rows if type(pid) is int and pid > 0
                      and type(row.get("pid")) is int and row["pid"] == pid
                      and row.get("clock") == "host_qpc"
                      and type(row.get("t_us")) is int and start <= row["t_us"] < stop),
                     key=lambda row: row["t_us"])
    # Duplicate ticks have ambiguous previous-sample history; exclude both.
    unique = [row for index, row in enumerate(samples)
              if (index == 0 or samples[index - 1]["t_us"] != row["t_us"])
              and (index == len(samples) - 1 or samples[index + 1]["t_us"] != row["t_us"])]
    memory = [row["working_set_mib"] for row in unique if num(row.get("working_set_mib"))]
    cpu = []
    elapsed = 0
    # The observer emits CPU as the delta since its preceding observation.
    # A first in-window point may include time before the interval; exclude it.
    # Accept only consecutive points approximately 2s apart, avoiding a long
    # gap from process changes, missed samples or a paused observer.
    for before, after in zip(unique, unique[1:]):
        delta = after["t_us"] - before["t_us"]
        if 1500000 <= delta <= 3000000 and num(after.get("cpu_pct")) and after["cpu_pct"] <= 100:
            cpu.append(after["cpu_pct"])
            elapsed += delta
    start_gap = (unique[0]["t_us"] - start) / 1000000 if unique else NA
    end_gap = (stop - unique[-1]["t_us"]) / 1000000 if unique else NA
    coverage = elapsed / (stop - start)
    return {
        "cpu_median_pct": statistics.median(cpu) if cpu else NA,
        "working_set_median_mib": statistics.median(memory) if memory else NA,
        "observed_points": len(unique), "cpu_intervals": len(cpu), "working_set_points": len(memory),
        "cpu_covered_s": elapsed / 1000000,
        "first_observation_after_start_s": start_gap,
        "last_observation_before_end_s": end_gap,
        "partial": (not unique or start_gap > 3 or end_gap > 3 or coverage < .95),
        "gpu_decode_pct": NA,
    }


def summarize(directory):
    paths = sorted({path.name.split(".")[0] for path in directory.glob("host-usb-*.capture.json")
                    if re.fullmatch(r"host-usb-\d+\.capture\.json", path.name)}
                   | {path.name.split(".")[0] for path in directory.glob("host-usb-*.report.json")
                      if re.fullmatch(r"host-usb-\d+\.report\.json", path.name)})
    runs = []
    try:
        observations = observer_rows(directory / "observer-cpu-ram.jsonl")
        observer_status = "present" if observations else "not available"
    except (OSError, ValueError, UnicodeError):
        observations = []
        observer_status = "invalid observer log"
    for index, stem in enumerate(paths, 1):
        row = {"repeat": index, "valid": False}
        try:
            capture = load(directory / (stem + ".capture.json"))
            report = load(directory / (stem + ".report.json"))
            row.update(verify(capture, report, int(stem.rsplit("-", 1)[1])), valid=True)
            row["host_observer"] = observe(observations, capture, report)
        except ValueError as error:
            # Exact parser errors might include untrusted raw fields; only
            # our short validation reasons are safe to include.
            row["reason"] = ("invalid JSON file" if isinstance(error, json.JSONDecodeError)
                             else str(error))
            if row["reason"] == "host telemetry lost or summary missing":
                try:
                    row["lossy_diagnostic"] = lossy_diagnostic(
                        capture, report, int(stem.rsplit("-", 1)[1]),
                        directory / (stem + ".jsonl"))
                except (ValueError, OSError, TypeError, KeyError, AttributeError):
                    # Never emit bounds from an incomplete/inconsistent trace.
                    row["lossy_diagnostic"] = NA
        except (OSError, TypeError, AttributeError, KeyError):
            row["reason"] = "missing or invalid capture/report"
        runs.append(row)
    good = [row for row in runs if row["valid"]]
    identical = bool(good) and all(row["fingerprint"] == good[0]["fingerprint"] for row in good)
    protocol_coherent = bool(good) and all(row["collector_protocol"] == good[0]["collector_protocol"]
                                           for row in good)
    valid_five = (len(runs) == len(good) == 5 and identical
                  and protocol_coherent
                  and len({int(stem.rsplit("-", 1)[1]) for stem in paths}) == 5)
    return {
        "scope": "exploratory host-only USB, not formal M1/B07",
        "valid_repeats": len(good), "total_repeats": len(runs),
        "consistent_fingerprint": identical and protocol_coherent,
        "consistent_collector_protocol": protocol_coherent,
        "collector_protocol": good[0]["collector_protocol"] if protocol_coherent else NA,
        "observer_status": observer_status,
        "five_repeat_median": (
            {key: statistics.median(row["metrics"][key] for row in good) for key in METRICS}
            if valid_five else NA
        ),
        "runs": runs, "image_quality": NA, "telemetry_overhead_ab": NA,
        "android_stage_timing": NA, "physical_input_to_display": NA,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--json", type=Path, help="new summary output file; otherwise stdout")
    args = parser.parse_args()
    if not args.directory.is_dir():
        parser.error("directory must exist")
    result = summarize(args.directory)
    encoded = json.dumps(result, indent=2, allow_nan=False) + "\n"
    if args.json:
        with args.json.open("x", encoding="utf-8") as file:
            file.write(encoded)
    else:
        print(encoded, end="")


if __name__ == "__main__":
    main()
