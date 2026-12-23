"""Offline comparison of the T07 ADB experiment; never configures the network."""
import argparse
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "report"))
from report import analyze, integer, media_event, percentile, read_trace

MODES = ("fixed", "adaptive", "buffer20")
CAPS = (20, 6, 20)
SEC = 1_000_000


def pct_reduction(fixed, adaptive):
    if not isinstance(fixed, (float, int)) or not fixed or not isinstance(adaptive, (float, int)):
        return None
    return round(100 * (fixed - adaptive) / fixed, 3)


def phase_metrics(events, summary, start, stop, provenance):
    meta = dict(provenance=provenance, host_start_us=start, host_stop_us=stop)
    output = analyze(events, summary, meta)
    # The first gap of each phase may start in the previous phase. Attribute a
    # stall to its ending presentation, once. Never span an epoch or session.
    frames = sorted((r["t_us"], r["session"], r["epoch"]) for r in events
                    if r["event"] == "present" and media_event(r))
    prev = {}
    gaps = []
    for t, s, e in frames:
        key = (s, e)
        if start <= t < stop and key in prev:
            gaps.append((t, t-prev[key]))
        prev[key] = t
    return {
        "payload_mbps": output["bitrate_mbps"],
        "host_receive_to_present_p95_ms": output["host_receive_to_present_p95_ms"],
        "matched_receive_present": output["host_receive_to_present_coverage"]["matched"],
        "present_gap_p95_ms": percentile([g / 1000 for _, g in gaps], 95) if gaps else None,
        "stalls_over_250ms": sum(g > 250_000 for _, g in gaps) if gaps else None,
        "presented": sum(start <= t < stop for t, _, _ in frames),
    }, gaps


def settling_seconds(gaps, start, stop, reference_fps, reference_p95):
    """Time until 3 consecutive *complete* 1s bins regain pre-cap cadence.

    This is presentation-cadence settling, not bitrate recovery or input latency.
    """
    if not reference_fps or not reference_p95:
        return None
    bins = [[] for _ in range((stop-start) // SEC)]
    for t, g in gaps:
        i = (t-start) // SEC
        if 0 <= i < len(bins):
            bins[i].append(g/1000)
    streak = 0
    for i, values in enumerate(bins):
        if (len(values) >= max(3, math.ceil(reference_fps * .8))
                and percentile(values, 95) <= 1.25 * reference_p95
                and max(values) <= 250):
            streak += 1
            if streak == 3:
                return i+1
        else:
            streak = 0
    return None


def compare(manifest, base):
    if not isinstance(manifest, dict) or manifest.get("provenance") not in ("device", "fixture"):
        raise ValueError("provenance must explicitly be device or fixture")
    runs = manifest.get("runs")
    if not isinstance(runs, dict) or set(runs) != set(MODES):
        raise ValueError("exactly three runs required: fixed, adaptive, buffer20")
    captures = set()
    matrix = {}
    reference = None
    for mode in MODES:
        item = runs[mode]
        config = item.get("common")
        # Explicit metadata verifies a controlled comparison. Values are IDs
        # selected by the operator; never store a device serial or private name.
        keys = {"commit", "workload", "device_label", "lan_label", "codec", "size", "fps", "start_bps"}
        if not isinstance(config, dict) or set(config) != keys or any(
                type(config[k]) is not str or not config[k].strip() for k in keys-{"size", "fps", "start_bps"}):
            raise ValueError("missing common run settings")
        if not integer(config["size"], minimum=1) or not integer(config["fps"], minimum=1) or config["start_bps"] != 12_000_000:
            raise ValueError("expected 12Mbps start and positive size, fps")
        if reference is None:
            reference = config
        elif config != reference:
            raise ValueError("workload, version, device, LAN and media settings must match")
        if (item.get("adaptive") != (mode == "adaptive") or type(item.get("adaptive")) is not bool
                or type(item.get("buffer_ms")) is not int or item["buffer_ms"] != (20 if mode == "buffer20" else 0)):
            raise ValueError("incorrect adaptive/buffer controls for " + mode)
        bounds = item.get("host_boundaries_us")
        caps = item.get("shaper_caps_mbps")
        if (not isinstance(bounds, list) or len(bounds) != 4 or not all(integer(x) for x in bounds)
                or any(not 59*SEC <= b-a <= 61*SEC for a, b in zip(bounds, bounds[1:]))
                or caps != list(CAPS)):
            raise ValueError("expect four measured host boundaries, each phase 60s +/-1s, 20/6/20")
        path = (base / item["host"]).resolve()
        if path in captures:
            raise ValueError("each mode requires its own independent capture")
        captures.add(path)
        events, summary = read_trace(path, clock="host")
        if not events or not summary or summary["dropped"] != 0:
            raise ValueError("incomplete or dropped trace: " + mode)
        clocks = [r["t_us"] for r in events]
        if min(clocks) > bounds[0] or max(clocks) < bounds[-1]:
            raise ValueError("trace must bracket all four boundaries: " + mode)
        values = []
        for i, (start, stop) in enumerate(zip(bounds, bounds[1:])):
            row, gaps = phase_metrics(events, summary, start, stop, manifest["provenance"])
            row["cap_mbps"] = CAPS[i]
            row["cadence_settling_s"] = None
            if i:
                phase0 = values[0]
                fps = phase0["presented"] * SEC/(bounds[1]-bounds[0])
                row["cadence_settling_s"] = settling_seconds(gaps, start, stop, fps, phase0["present_gap_p95_ms"])
            values.append(row)
        matrix[mode] = values
    low_fixed, low_adapt = (matrix[m][1] for m in MODES[:2])
    # A cross-device one-way/input latency or verified M4 is never inferred.
    return dict(provenance=manifest["provenance"], common=reference, phases=matrix,
                low_cap_stall_reduction_pct=pct_reduction(low_fixed["stalls_over_250ms"],
                                                           low_adapt["stalls_over_250ms"]),
                m4_accepted=False, physical_latency_measured=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("manifest", type=Path)
    args = ap.parse_args()
    try:
        data = json.loads(args.manifest.read_text(encoding="utf-8"))
        result = compare(data, args.manifest.resolve().parent)
    except (KeyError, TypeError, ValueError, OSError, AttributeError) as exc:
        ap.exit(2, f"error: {exc}\n")
    print(json.dumps(result, indent=2, ensure_ascii=True, allow_nan=False))


if __name__ == "__main__":
    main()
