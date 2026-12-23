"""Read-only, one-second ADB transport diagnostics from paired telemetry v1.

Labels are hypotheses, not packet-loss, physical latency or motion estimates.
Supply traces from the *same run*. Only same-clock differences are measured.
"""
import argparse
import json
import math
import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "merge"))
from telemetry import media_event, read_trace

WINDOW_US = 1_000_000
MIN_PACKETS = 8
MIN_COVERAGE = 0.9
PRESSURE_US = 30_000
JITTER_US = 10_000


def p95(values):
    return round(sorted(values)[math.ceil(len(values) * 0.95) - 1] / 1000, 3) if values else None


def index(rows):
    result = defaultdict(lambda: defaultdict(list))
    for row in rows:
        if media_event(row) and row["pts_us"] is not None:
            result[(row["session"], row["epoch"], row["pts_us"])][row["event"]].append(row)
    return result


def unique(group, event):
    values = group.get(event, [])
    return values[0] if len(values) == 1 else None


def delta(group, begin, end):
    a, b = unique(group, begin), unique(group, end)
    if a is not None and b is not None and a["t_us"] <= b["t_us"]:
        return b["t_us"] - a["t_us"]
    return None


def complete(footer, *, android=False):
    return (footer is not None and footer["dropped"] == 0
            and (not android or not (footer["dequeue_errors"] or footer["write_errors"])))


def diagnose(host, hs, android, ads, start_us=None, stop_us=None):
    """Half-open complete windows on host time; do not align remote clocks."""
    hindex, aindex = index(host), index(android or [])
    arrivals = sorted((r["t_us"], key, r) for key, group in hindex.items()
                      if (r := unique(group, "packet_recv")) is not None)
    sample_counts = Counter()
    all_host_packets = [r for r in host if r["event"] == "packet_recv" and media_event(r)]
    if not all_host_packets:
        return {"windows": [], "labels": {}, "reason": "no host packets"}
    if start_us is None:
        start_us = min(r["t_us"] for r in all_host_packets)
    if stop_us is None:
        stop_us = max(r["t_us"] for r in host)
    if start_us < 0 or stop_us < start_us:
        raise ValueError("invalid host time range")
    n = (stop_us - start_us) // WINDOW_US
    if n > 100_000:
        raise ValueError("host interval exceeds 100000 windows")
    windows = [dict(samples=0, ambiguous_arrivals=0, paired=0, write=[], jitter=[],
                    queue=[], decode=[], queue_depth_peak=0, queue_depth_final=0,
                    pairs=[], epoch=set()) for _ in range(n)]

    def bucket(t):
        i = (t - start_us) // WINDOW_US
        return windows[i] if 0 <= i < n else None

    for row in all_host_packets:
        w = bucket(row["t_us"])
        if w is not None:
            w["samples"] += 1
            w["epoch"].add((row["session"], row["epoch"]))
    previous = None
    for current in arrivals:
        time, key, row = current
        w = bucket(time)
        if w is not None:
            group = hindex[key]
            queue = delta(group, "enqueue", "dequeue")
            decode = delta(group, "dequeue", "decode_out")
            if queue is not None:
                w["queue"].append(queue)
            if decode is not None:
                w["decode"].append(decode)
            agroup = aindex.get(key, {})
            ar = unique(agroup, "write_end")
            astart = unique(agroup, "write_start")
            wait = delta(agroup, "write_start", "write_end")
            # Require bytes at all three packet observations. Decoder enqueue
            # may include prepended config data, so don't use its byte field.
            if (wait is not None and not agroup.get("write_error")
                    and row.get("bytes") is not None
                    and row.get("bytes") == ar.get("bytes") == astart.get("bytes")):
                w["paired"] += 1
                w["write"].append(wait)
                w["pairs"].append((key[:2], astart["t_us"], ar["t_us"]))
            if previous is not None and key[:2] == previous[1][:2]:
                # Neither host nor source clock offset appears in this expression.
                dpts = key[2] - previous[1][2]
                if dpts > 0:
                    w["jitter"].append(abs((time - previous[0]) - dpts))
        previous = current

    for key, group in hindex.items():
        if len(group.get("packet_recv", [])) != 1:
            for row in group.get("packet_recv", []):
                w = bucket(row["t_us"])
                if w is not None:
                    w["ambiguous_arrivals"] += 1

    # Observed enqueue->dequeue outstanding count (not driver/GPU depth).
    # Restrict to uniquely matched, ordered spans and never pool different
    # generations: a resize is handled as unknown.
    depth_events = []
    for key, group in hindex.items():
        if delta(group, "enqueue", "dequeue") is not None:
            a, b = unique(group, "enqueue"), unique(group, "dequeue")
            # For tie timestamps the enqueue precedes its dequeue.
            depth_events.extend([(a["t_us"], 0, key[:2]), (b["t_us"], 1, key[:2])])
    depth_events.sort()
    depths = Counter()
    j = 0
    for i, w in enumerate(windows):
        left = start_us + i * WINDOW_US
        right = left + WINDOW_US
        while j < len(depth_events) and depth_events[j][0] < left:
            _, side, epoch = depth_events[j]
            depths[epoch] += 1 if side == 0 else -1
            j += 1
        w["queue_depth_start"] = max(depths.values(), default=0)
        peak = w["queue_depth_start"]
        while j < len(depth_events) and depth_events[j][0] < right:
            _, side, epoch = depth_events[j]
            depths[epoch] += 1 if side == 0 else -1
            peak = max(peak, depths[epoch])
            j += 1
        w["queue_depth_peak"] = peak
        w["queue_depth_final"] = max(depths.values(), default=0)

    host_ok = complete(hs)
    paired_ok = android is not None and complete(ads, android=True)
    output = []
    for i, w in enumerate(windows):
        count = w["samples"]
        coverage = w["paired"] / count if count else 0
        queue_coverage = len(w["queue"]) / count if count else 0
        decode_coverage = len(w["decode"]) / count if count else 0
        write, jitter, queue, decode = (p95(w[field]) for field in ("write", "jitter", "queue", "decode"))
        adequate = count >= MIN_PACKETS and not w["ambiguous_arrivals"] and len(w["epoch"]) == 1
        write_high = write is not None and write > PRESSURE_US / 1000
        jitter_high = jitter is not None and jitter >= JITTER_US / 1000
        queue_high = queue is not None and queue > PRESSURE_US / 1000
        decode_high = decode is not None and decode > PRESSURE_US / 1000
        growing = w["queue_depth_final"] >= w["queue_depth_start"] + 2
        full = (host_ok and paired_ok and adequate and coverage >= MIN_COVERAGE
                and min(queue_coverage, decode_coverage) >= MIN_COVERAGE
                and len(w["jitter"]) >= MIN_PACKETS - 1)
        # High write waiting alone may be receiver backpressure; do not
        # distinguish transport from decode without evidence on both sides.
        label = "unknown"
        if full:
            if write_high and jitter_high:
                label = "mixed_pressure" if queue_high or decode_high or growing else "transport_pressure"
            elif (queue_high or decode_high or growing) and not write_high:
                label = "host_decode_pressure"
            elif not (write_high or jitter_high or queue_high or decode_high or growing):
                label = "stable"
        elif (host_ok and paired_ok and 0 < count < MIN_PACKETS
              and len(w["epoch"]) == 1 and coverage >= MIN_COVERAGE
              and not (write_high or jitter_high or queue_high or decode_high or growing)
              and min(queue_coverage, decode_coverage) >= MIN_COVERAGE
              and len(w["pairs"]) >= 2):
            # Low packet rate with low observed write waits, but no pixel
            # movement ground truth. No-packet windows stay unknown.
            label = "source_sparse_candidate"
        sample_counts[label] += 1
        output.append(dict(window=i, host_start_us=start_us+i*WINDOW_US,
                           label=label, host_packets=count,
                           ambiguous_arrivals=w["ambiguous_arrivals"], paired_packets=w["paired"],
                           write_p95_ms=write, arrival_jitter_p95_ms=jitter,
                           queue_p95_ms=queue, decode_p95_ms=decode,
                           jitter_samples=len(w["jitter"]), queue_samples=len(w["queue"]),
                           decode_samples=len(w["decode"]),
                           queue_depth_start=w["queue_depth_start"], queue_depth_peak=w["queue_depth_peak"],
                           queue_depth_final=w["queue_depth_final"]))
    return {"window_us": WINDOW_US, "host_complete": host_ok, "android_complete": paired_ok,
            "labels": dict(sample_counts), "windows": output,
            "excluded_partial_tail_us": (stop_us - start_us) % WINDOW_US,
            "limits": "Same-run trace pairing only; source-sparse candidate is not measured pixel motion. "
                      "Write wait may include receiver backpressure; zero-window silence and incomplete evidence are unknown. "
                      "Queue depth is observed matched enqueue/dequeue work, not driver depth; no packet-loss or one-way latency."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("--android", type=Path, required=True)
    parser.add_argument("--start-us", type=int)
    parser.add_argument("--stop-us", type=int)
    parser.add_argument("--summary", action="store_true", help="omit per-window details")
    args = parser.parse_args()
    try:
        if (args.start_us is None) != (args.stop_us is None):
            parser.error("--start-us and --stop-us must be supplied together")
        host, hs = read_trace(args.host, clock="host")
        android, ads = read_trace(args.android, clock="android")
        result = diagnose(host, hs, android, ads, args.start_us, args.stop_us)
        if args.summary:
            result["window_count"] = len(result.pop("windows"))
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError) as exc:
        parser.exit(1, str(exc) + "\n")


if __name__ == "__main__":
    main()
