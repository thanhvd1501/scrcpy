"""Generate an explicitly scoped, local JSON/CSV telemetry report."""

import argparse
import csv
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "merge"))
from telemetry import correlate, integer, match, media_event, read_trace

NA = "N/A"
METADATA = (
    "commit", "case", "run", "codec", "decoder", "width", "height",
    "cpu_pct", "gpu_decode_pct", "ram_mib", "vram_mib",
)


def percentile(values, rank):
    if not 0 < rank <= 100:
        raise ValueError("rank must be in (0,100]")
    if not values:
        return NA
    values = sorted(values)
    return values[math.ceil(len(values) * rank / 100) - 1]


def ms(value):
    return NA if value == NA else value / 1000


def analyze(events, summary, metadata, *, android=None, android_summary=None):
    # Never infer actual resolution/decoder from a requested preset.
    data = {key: metadata.get(key, NA) for key in METADATA}
    data["provenance"] = metadata["provenance"]
    data["present_gap_p50_ms"] = data["present_gap_p95_ms"] = data["present_gap_p99_ms"] = NA
    data["fps_dynamic"] = data["bitrate_mbps"] = NA
    data["host_loss_count"] = summary["dropped"] if summary else NA
    data["android_loss_count"] = android_summary["dropped"] if android_summary else NA
    data["android_write_error_count"] = (android_summary.get("write_errors", NA)
                                         if android_summary else NA)
    data["android_dequeue_error_count"] = (android_summary.get("dequeue_errors", NA)
                                           if android_summary else NA)
    data["cross_clock_latency_ms"] = NA
    data["encode_latency_ms"] = NA
    data["cross_clock_coverage"] = correlate(events, android) if android is not None else NA
    data["android_output_wait_p95_ms"] = NA
    data["android_output_wait_coverage"] = NA
    data["socket_write_p95_ms"] = NA
    data["socket_write_coverage"] = NA
    data["android_empty_dequeue_count"] = NA

    # User-supplied monotonic window excludes warm-up and static periods. If
    # absent, report latency sample distribution only, not a rate or frame gap.
    start, stop = metadata.get("host_start_us"), metadata.get("host_stop_us")
    window = (start, stop) if integer(start) and integer(stop) and stop > start else None
    data["dynamic_window_us"] = list(window) if window else NA
    data["present_gap_samples"] = 0
    data["present_stall_over_250ms_count"] = NA
    data["frame_accept_count"] = NA
    data["frame_drop_count"] = NA
    data["frame_drop_pct_of_accept"] = NA
    data["received_packet_count"] = NA
    data["packet_byte_samples"] = NA
    if window:
        events = [row for row in events if start <= row["t_us"] < stop]
    for left, right, name in (
        ("enqueue", "dequeue", "queue_age"),
        ("dequeue", "decode_out", "dequeue_to_decode_out"),
        ("packet_recv", "present", "host_receive_to_present"),
    ):
        values, counts = match(events, left, right, "host")
        data[name + "_p95_ms"] = ms(percentile(values, 95))
        data[name + "_coverage"] = counts

    # A lost/unfinished trace may still give diagnostic timing samples, but
    # never claim aggregate rates or exact dropped-frame count from it.
    complete = summary is not None and summary["dropped"] == 0
    if window and complete:
        present_rows = defaultdict(list)
        packets = []
        drops = 0
        accepts = 0
        for row in events:
            if row["clock"] != "host" or not media_event(row):
                continue
            if row["event"] == "present":
                present_rows[row["session"], row["epoch"]].append(row["t_us"])
            elif row["event"] == "packet_recv":
                packets.append(row)
            elif row["event"] == "frame_drop":
                drops += 1
            elif row["event"] == "frame_accept":
                accepts += 1
        gaps = []
        for group in present_rows.values():
            group.sort()
            gaps.extend(after - before for before, after in zip(group, group[1:]))
        for rank in (50, 95, 99):
            data[f"present_gap_p{rank}_ms"] = ms(percentile(gaps, rank))
        data["present_gap_samples"] = len(gaps)
        if gaps:
            data["present_stall_over_250ms_count"] = sum(gap > 250000 for gap in gaps)
        data["frame_drop_count"] = drops
        data["frame_accept_count"] = accepts
        # Each accepted push can replace a previously pending frame. A
        # boundary can separate its two telemetry events; do not emit a
        # percentage if the observed drop count exceeds accepted pushes.
        if accepts and drops <= accepts:
            data["frame_drop_pct_of_accept"] = drops * 100 / accepts
        data["received_packet_count"] = len(packets)
        data["packet_byte_samples"] = sum("bytes" in row for row in packets)
        if present_rows:
            data["fps_dynamic"] = sum(map(len, present_rows.values())) * 1000000 / (stop - start)
        if packets and data["packet_byte_samples"] == len(packets):
            # Excludes configuration packets; payload only, not network overhead.
            data["bitrate_mbps"] = sum(row["bytes"] for row in packets) * 8 / (stop - start)
    if android is not None:
        # No Android window calibration. Report local samples over supplied log.
        values, counts = match(android, "dequeue_start", "dequeue_out", "android")
        data["android_output_wait_p95_ms"] = ms(percentile(values, 95))
        data["android_output_wait_coverage"] = counts
        values, counts = match(android, "write_start", "write_end", "android",
                               failed="write_error")
        data["socket_write_p95_ms"] = ms(percentile(values, 95))
        data["socket_write_coverage"] = counts
        if android_summary is not None and android_summary["dropped"] == 0:
            data["android_empty_dequeue_count"] = sum(row["event"] == "dequeue_empty"
                                                      for row in android)
    data["present_is_display_latency"] = False
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help="host JSONL telemetry")
    parser.add_argument("--metadata", required=True, type=Path, help="allowlisted run metadata")
    parser.add_argument("--android", type=Path, help="optional matching Android JSONL")
    parser.add_argument("--json", type=Path, help="write JSON instead of stdout")
    parser.add_argument("--csv", type=Path, help="also write one CSV row")
    args = parser.parse_args()
    try:
        metadata = json.loads(args.metadata.read_text(encoding="utf-8"))
        if not isinstance(metadata, dict) or metadata.get("provenance") not in ("fixture", "device"):
            raise ValueError("metadata must explicitly set provenance to fixture or device")
        if any(key in metadata and type(metadata[key]) not in (str, int, float) for key in METADATA):
            raise ValueError("allowlisted metadata fields must be scalars")
        if any(key in metadata for key in ("host_start_us", "host_stop_us")):
            if not (integer(metadata.get("host_start_us")) and integer(metadata.get("host_stop_us"))
                    and metadata["host_start_us"] < metadata["host_stop_us"]):
                raise ValueError("invalid dynamic window")
        events, summary = read_trace(args.trace, clock="host")
        android, android_summary = (read_trace(args.android, clock="android")
                                    if args.android else (None, None))
        data = analyze(events, summary, metadata, android=android, android_summary=android_summary)
        output = json.dumps(data, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
        if args.json:
            with args.json.open("x", encoding="utf-8") as file:
                file.write(output)
        else:
            print(output, end="")
        if args.csv:
            with args.csv.open("x", encoding="utf-8", newline="") as file:
                writer = csv.DictWriter(file, fieldnames=list(data))
                writer.writeheader()
                writer.writerow({key: json.dumps(value) if isinstance(value, (dict, list))
                                 else value for key, value in data.items()})
    except (OSError, ValueError, TypeError) as error:
        parser.exit(1, f"error: {error}\n")


if __name__ == "__main__":
    main()
