"""Summarize a single Windows process. A short sample is never a soak pass."""
import argparse
import json
import math
from pathlib import Path
from statistics import median


def finite(value, *, integral=False):
    return (type(value) is int if integral else type(value) in (int, float)) and math.isfinite(value)


def analyze(data, hours=24):
    if hours not in (24, 72):
        raise ValueError("expected 24 or 72 hours")
    if not data:
        raise ValueError("empty log")
    for row in data:
        if (not isinstance(row, dict) or row.get("v") != 1 or
            any(not finite(row.get(k), integral=True) or row[k] < 0
                for k in ("elapsed_ms", "working_bytes", "private_bytes", "handles"))):
            raise ValueError("missing/invalid basic counter")
        for key in ("cpu_host_percent", "gpu_dedicated_bytes", "temperature_c"):
            if key not in row or (row[key] is not None and not finite(row[key])):
                raise ValueError("missing/invalid optional counter")
        if row["working_bytes"] == 0:
            raise ValueError("zero working set is not a sample")
    start = data[0]["elapsed_ms"]
    t = [(r["elapsed_ms"] - start) / 1000 for r in data]
    gaps = [b - a for a, b in zip(t, t[1:])]
    if any(g <= 0 for g in gaps):
        raise ValueError("sample times must increase")
    result = {"schema": 1, "samples": len(t), "span_s": t[-1], "target_hours": hours,
              "missing_counters": [k for k in ("cpu_host_percent", "gpu_dedicated_bytes", "temperature_c")
                                   if not any(r[k] is not None for r in data)],
              "resource_result": "insufficient_window", "physical_acceptance": False}
    if t[-1] < hours * 3600 - 2:
        return result
    if max(gaps, default=0) > 90:
        return dict(result, resource_result="insufficient_cadence")
    first = [r for r, s in zip(data, t) if 1800 <= s < 5400]
    last = [r for r, s in zip(data, t) if t[-1] - 3600 < s <= t[-1]]
    if min(len(first), len(last)) < 54:
        return dict(result, resource_result="insufficient_cadence")
    def pair(key):
        return [median(r[key] for r in window) for window in (first, last)]
    ram = pair("working_bytes")
    private = pair("private_bytes")
    handles = pair("handles")
    growth = (ram[1] / ram[0] - 1) * 100
    # The project defines >10% for RAM only. Report handles separately.
    result.update(ram_window_medians_bytes=ram, private_window_medians_bytes=private,
                  handle_window_medians=handles, ram_delta_percent=round(growth, 3),
                  resource_result="investigate_ram" if ram[1] * 10 > ram[0] * 11 else "review_all_counters")
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("log", type=Path)
    p.add_argument("--hours", type=int, choices=[24, 72], default=24)
    ns = p.parse_args()
    try:
        with ns.log.open(encoding="utf-8-sig") as f:
            out = analyze([json.loads(s) for s in f if s.strip()], ns.hours)
    except (OSError, ValueError, TypeError) as exc:
        p.exit(2, f"invalid log: {exc}\n")
    print(json.dumps(out, indent=2))
    return 0 if out["resource_result"] == "review_all_counters" else 1


if __name__ == "__main__":
    raise SystemExit(main())
