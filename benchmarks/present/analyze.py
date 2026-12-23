"""Analyze independent host new-video present-return samples for B07."""

import argparse
import json
import sys
from pathlib import Path


NA = "N/A"
PRESENT_FIELDS = {"v", "event", "clock", "session", "epoch", "t_us"}
SUMMARY_FIELDS = {"v", "event", "clock", "written", "dropped"}


def integer(value, *, maximum=None):
    return (type(value) is int and value >= 0
            and (maximum is None or value <= maximum))


def read_samples(source):
    samples = []
    summary = None
    previous = None
    for number, line in enumerate(source, 1):
        try:
            row = json.loads(line)
            if not isinstance(row, dict) or type(row.get("v")) is not int or row["v"] != 1:
                raise ValueError("invalid version")
            if row.get("clock") != "host" or summary is not None:
                raise ValueError("wrong clock or record after footer")
            if row.get("event") == "summary":
                if set(row) != SUMMARY_FIELDS or not all(integer(row[key]) for key in ("written", "dropped")):
                    raise ValueError("invalid footer")
                summary = row
                continue
            if row.get("event") != "present" or set(row) != PRESENT_FIELDS:
                raise ValueError("invalid record fields")
            if type(row["session"]) is not int or row["session"] != 1:
                raise ValueError("invalid local session")
            if not integer(row["epoch"], maximum=2**32 - 1) or not integer(row["t_us"], maximum=2**63 - 1):
                raise ValueError("invalid epoch/time")
            if previous is not None and row["t_us"] < previous:
                raise ValueError("host timestamps reversed")
            previous = row["t_us"]
            samples.append((row["epoch"], row["t_us"]))
            if len(samples) > 65536:
                raise ValueError("trace exceeds observer capacity")
        except (ValueError, TypeError):
            raise ValueError(f"invalid present samples at line {number}") from None
    if summary is None or summary["written"] != len(samples):
        raise ValueError("missing or inconsistent present samples footer")
    if summary["dropped"]:
        # Loss invalidates the entire run, even if outside the dynamic window.
        raise ValueError("present samples overflowed; comparison invalid")
    return samples, summary


def percentile_ms(values, rank):
    if not values:
        return NA
    ordered = sorted(values)
    index = (len(ordered) * rank + 99) // 100 - 1
    return ordered[index] / 1000


def analyze(samples, summary, metadata):
    if not isinstance(metadata, dict) or metadata.get("provenance") not in ("fixture", "device"):
        raise ValueError("metadata must explicitly specify fixture or device provenance")
    start = metadata.get("host_start_us")
    stop = metadata.get("host_stop_us")
    if not integer(start) or not integer(stop) or stop <= start:
        raise ValueError("metadata requires valid host_start_us and host_stop_us")

    window = [(epoch, time) for epoch, time in samples if start <= time < stop]
    gaps = [after - before for (epoch_a, before), (epoch_b, after)
            in zip(window, window[1:]) if epoch_a == epoch_b]
    return {
        "provenance": metadata["provenance"],
        "dynamic_window_us": [start, stop],
        "host_present_samples_written": summary["written"],
        "host_present_samples_dropped": summary["dropped"],
        "frame_count": len(window),
        "present_gap_samples": len(gaps),
        "present_gap_p50_ms": percentile_ms(gaps, 50),
        "present_gap_p95_ms": percentile_ms(gaps, 95),
        "present_gap_p99_ms": percentile_ms(gaps, 99),
        "present_stall_over_250ms_count": sum(gap > 250000 for gap in gaps) if gaps else NA,
        "fps_dynamic": len(window) * 1000000 / (stop - start) if window else NA,
        "present_is_display_latency": False,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help="independent host present samples JSONL")
    parser.add_argument("--metadata", required=True, type=Path, help="local run metadata with dynamic host window")
    args = parser.parse_args()
    try:
        metadata = json.loads(args.metadata.read_text(encoding="utf-8"))
        with args.trace.open(encoding="utf-8") as source:
            samples, summary = read_samples(source)
        print(json.dumps(analyze(samples, summary, metadata), indent=2, allow_nan=False))
    except (OSError, ValueError, TypeError) as error:
        parser.exit(1, f"error: {error}\n")


if __name__ == "__main__":
    main()
