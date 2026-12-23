"""Scoped PTS diagnostics for completed ON arms of the overhead experiment."""

import argparse
import json
import re
from collections import Counter, defaultdict
from pathlib import Path

from overhead_ab import fingerprint, load
from report import NA, analyze
from telemetry import media_event, read_trace
from summarize_host import QUIET_COLLECTOR, num, require, verify_markers, verify_settle


def keys(events, kind):
    return Counter((row["session"], row["epoch"], row["pts_us"])
                   for row in events if row["event"] == kind and media_event(row)
                   and row["pts_us"] is not None)


def bounds(counter):
    groups = defaultdict(list)
    for session, epoch, pts in counter:
        groups[session, epoch].append(pts)
    return {group: (min(values), max(values)) for group, values in groups.items()}


def scoped_android(host, android, window):
    """Return uniquely paired Android packet events, not a clock conversion."""
    start, stop = window
    full_host = keys(host, "packet_recv")
    active_host = keys([row for row in host if start <= row["t_us"] < stop], "packet_recv")
    writes = keys(android, "write_end")
    failures = keys(android, "write_error")
    host_bounds, android_bounds = bounds(active_host), bounds(writes)
    common = {group: (max(host_bounds[group][0], android_bounds[group][0]),
                      min(host_bounds[group][1], android_bounds[group][1]))
              for group in host_bounds.keys() & android_bounds.keys()}
    common = {group: limits for group, limits in common.items() if limits[0] <= limits[1]}
    def in_common(key):
        limits = common.get(key[:2])
        return limits is not None and limits[0] <= key[2] <= limits[1]
    selected = set()
    counts = dict(matched=0, host_missing=0, android_missing=0, ambiguous=0,
                  host_tail_outside_common=0, android_tail_outside_common=0,
                  common_epochs=len(common))
    for key in set(active_host) | set(writes):
        if not in_common(key):
            counts["host_tail_outside_common"] += int(key in active_host)
            counts["android_tail_outside_common"] += int(key in writes)
        elif full_host[key] > 1 or writes[key] > 1 or failures[key]:
            counts["ambiguous"] += 1
        elif key not in active_host:
            counts["host_missing"] += 1
        elif key not in writes:
            counts["android_missing"] += 1
        else:
            counts["matched"] += 1
            selected.add(key)
    scoped = [row for row in android
              if (row["session"], row["epoch"], row["pts_us"]) in selected
              and media_event(row)]
    return scoped, counts


def diagnose(host, host_footer, android, android_footer, metadata):
    require(host_footer is not None and host_footer["dropped"] == 0,
            "host trace incomplete/lossy")
    require(android_footer is not None and android_footer["dropped"] == 0
            and android_footer["write_errors"] == 0 and android_footer["dequeue_errors"] == 0,
            "Android trace incomplete/lossy/errors")
    window = [metadata.get("host_start_us"), metadata.get("host_stop_us")]
    require(all(type(value) is int for value in window) and 0 <= window[0] < window[1],
            "invalid host window")
    scoped, counts = scoped_android(host, android, window)
    # Existing report handles all distributions. Only Android timing samples
    # corresponding to the selected uniquely matched packets are provided.
    # Do not present global Android empty/error counts as if subset scoped.
    data = analyze(host, host_footer, metadata, android=scoped)
    data["cross_clock_coverage"] = counts
    data["android_scope"] = "unique packet PTS corresponding to host active window"
    data["android_global_footer"] = {k: android_footer[k] for k in
                                     ("written", "dropped", "write_errors", "dequeue_errors")}
    data["android_loss_count"] = android_footer["dropped"]
    data["android_write_error_count"] = android_footer["write_errors"]
    data["android_dequeue_error_count"] = android_footer["dequeue_errors"]
    data["android_empty_dequeue_count"] = NA
    data["physical_input_to_display_ms"] = NA
    ranking = []
    for metric, description in (
        ("android_output_wait", "Android dequeue wait (includes source / codec wait)"),
        ("socket_write", "Android successful socket write"),
        ("queue_age", "Host enqueue to dequeue"),
        ("dequeue_to_decode_out", "Host dequeue to decoder output (includes backpressure)"),
    ):
        value, coverage = data[metric + "_p95_ms"], data[metric + "_coverage"]
        if num(value) and coverage["matched"] > 0:
            ranking.append({"metric": metric, "description": description,
                            "p95_ms": value, "matched_samples": coverage["matched"]})
    data["diagnostic_stage_p95_order"] = sorted(ranking, key=lambda item: -item["p95_ms"])
    data["ranking_caveat"] = ("Different stage populations, overlapping waits and no clock calibration; "
                              "do not sum p95 or infer a causal bottleneck or physical latency.")
    return data


def from_manifest(path):
    manifest = load(path)
    require(manifest.get("capture_mode") == "overhead-ab" and manifest.get("arm") == "on"
            and manifest.get("provenance") == "device" and manifest.get("valid") is True
            and manifest.get("present_validation") == "complete"
            and manifest.get("telemetry_scope") == "host+android",
            "not a verified full telemetry ON arm")
    fp = fingerprint(manifest)
    require(manifest.get("trace_validation") == {"host":"complete", "android":"complete"}
            and manifest.get("trace_loss") == {"host":0, "android":0},
            "manifest trace not complete or loss-free")
    window = [manifest.get("host_start_us"), manifest.get("host_stop_us")]
    phase = verify_markers(manifest.get("player_events"), window)
    if fp["collector_protocol"] == QUIET_COLLECTOR:
        verify_settle(manifest["player_events"])
    run = int(re.fullmatch(r"overhead-ab-(\d{2})\.capture\.json", path.name)[1])
    require(manifest.get("run") == run
            and all(row.get("run") == run for row in manifest["player_events"]), "run mismatch")
    prefix = f"overhead-ab-{run:02}"
    for key, suffix in (("host_trace", ".jsonl"), ("android_trace", ".android.jsonl")):
        require(manifest.get(key) == prefix + suffix, "trace filename mismatch")
    host, hs = read_trace(path.parent / (prefix + ".jsonl"), clock="host")
    android, ads = read_trace(path.parent / (prefix + ".android.jsonl"), clock="android")
    require(manifest.get("trace_footers") == {"host": hs, "android": ads}, "trace footer mismatch")
    metadata = dict(provenance="device", case="USB paired ON exploratory", run=run,
                    commit=manifest["commit"], decoder=fp["decoder"] + " / " + fp["hwdec"],
                    codec=fp["decoder"], width=fp["width"], height=fp["height"],
                    host_start_us=window[0], host_stop_us=window[1])
    return {"run":run, "primary_active_window":"30s to late (~135s) sample; static excluded",
            **phase, "metrics": diagnose(host, hs, android, ads, metadata)}


def summarize(directory):
    results = []
    for path in sorted(directory.glob("overhead-ab-*.capture.json")):
        if not re.fullmatch(r"overhead-ab-\d{2}\.capture\.json", path.name):
            continue
        try:
            if load(path).get("arm") != "on":
                continue
            results.append(from_manifest(path))
        except (ValueError, OSError, TypeError, KeyError, AttributeError):
            results.append({"valid":False, "reason":"incomplete/inconsistent ON capture or trace"})
    return {"scope":"diagnostic ON arms only, not overhead outcome or M1 acceptance",
            "runs":results, "physical_latency":NA, "one_way_latency":NA,
            "encode_latency":NA}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    if not args.directory.is_dir():
        parser.error("directory must exist")
    result = summarize(args.directory)
    output = json.dumps(result, indent=2, allow_nan=False) + "\n"
    if args.json:
        with args.json.open("x", encoding="utf-8") as file:
            file.write(output)
    else:
        print(output, end="")


if __name__ == "__main__":
    main()
