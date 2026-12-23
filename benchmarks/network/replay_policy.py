"""Replay successful Android write times through the real Java OBSERVE policy.

V1 traces lack keyframe flags: run two disclosed counterfactuals, never infer
an actual adaptive session or USB/LAN speedup. Requires a local JDK, no SDK.
"""
import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE.parent / "merge"))
from telemetry import media_event, read_trace


def packet_rows(path):
    events, summary = read_trace(path, clock="android")
    if summary is None or any(summary[k] for k in ("dropped", "write_errors", "dequeue_errors")):
        raise ValueError(f"incomplete/lossy Android capture: {path.name}")
    groups = defaultdict(lambda: defaultdict(list))
    for row in events:
        if row["event"] in ("write_start", "write_end") and media_event(row) and row["pts_us"] is not None:
            groups[row["session"], row["epoch"], row["pts_us"]][row["event"]].append(row)
    data = []
    for (s, e, pts), group in groups.items():
        if len(group["write_start"]) != 1 or len(group["write_end"]) != 1:
            raise ValueError("missing or duplicate write pair")
        a, b = group["write_start"][0], group["write_end"][0]
        if a["t_us"] > b["t_us"] or not b.get("bytes") or a.get("bytes") != b["bytes"]:
            raise ValueError("malformed write pair")
        data.append((a["t_us"], b["t_us"], (s, e), b["bytes"]))
    if not data:
        raise ValueError("no measured writes")
    data.sort()
    epochs = {}
    rows = []
    last_end = None
    for start, end, identity, size in data:
        if last_end is not None and start < last_end:
            raise ValueError("overlapping writes; retain one video stream per capture")
        last_end = end
        epoch = epochs.setdefault(identity, len(epochs))
        rows.append(f"{epoch} {start} {end} {size}\n")
    return "".join(rows)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("traces", type=Path, nargs="+")
    ap.add_argument("--bit-rate", required=True, type=int, help="actual initial encoder setting in bps")
    ap.add_argument("--java-home", type=Path)
    args = ap.parse_args()
    if not 3_000_000 <= args.bit_rate <= 12_000_000:
        ap.error("supported bitrate is 3000000..12000000")
    tools = [str(args.java_home / "bin" / name) if args.java_home else shutil.which(name) for name in ("javac", "java")]
    if not all(tools):
        ap.error("set --java-home to a JDK")
    javac, java = tools
    result = []
    try:
        with tempfile.TemporaryDirectory(prefix="scrcpy-replay-") as dest:
            policy = ROOT / "server/src/main/java/com/genymobile/scrcpy/video/AdaptiveBitrate.java"
            subprocess.run([javac, "-encoding", "UTF-8", "-d", dest, str(policy), str(HERE / "ReplayPolicy.java")], check=True)
            for path in args.traces:
                data = packet_rows(path)
                row = {"input": path.name, "initial_bps": args.bit_rate, "mode": "offline-observe"}
                for key, name in ((False, "all_nonkey_assumption"), (True, "all_key_assumption")):
                    out = subprocess.run([java, "-cp", dest, "ReplayPolicy", str(args.bit_rate), str(key).lower()],
                                         input=data, check=True, capture_output=True, text=True).stdout.splitlines()
                    n, w, c, f = map(int, out[0].split())
                    row[name] = dict(packets=n, windows=w, changes=c, lowest_target_bps=f,
                                     reasons={a:int(b) for a,b in (line.split() for line in out[1:])})
                result.append(row)
        print(json.dumps(result, indent=2))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        ap.exit(1, f"error: {error}\n")


if __name__ == "__main__":
    main()
