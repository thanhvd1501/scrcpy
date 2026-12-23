"""Short A/B from one generated synthetic H.264/AAC file; outputs raw and median measurements."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import statistics
import subprocess
import tempfile


def call(argv: list[str]) -> str:
    result = subprocess.run(argv, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=30)
    if result.returncode != 0:
        raise RuntimeError(f"{Path(argv[0]).name} exit {result.returncode}: {result.stderr[-2000:]}")
    return result.stdout


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--bench", required=True, type=Path)
    p.add_argument("--ffmpeg", type=str, default="ffmpeg")
    p.add_argument("--pairs", type=int, default=5, choices=range(1, 9))
    p.add_argument("--json", required=True, type=Path, help="new output report; refuses overwrite")
    args = p.parse_args()
    if args.json.exists():
        p.error("report already exists")
    bench = args.bench.resolve(strict=True)
    ffmpeg = shutil.which(args.ffmpeg)
    if not ffmpeg:
        p.error("FFmpeg not available")
    with tempfile.TemporaryDirectory(prefix="scrcpy-x07-synthetic-") as temp:
        fixture = Path(temp) / "fixture.mp4"
        call([ffmpeg, "-hide_banner", "-loglevel", "error", "-n",
              "-f", "lavfi", "-i", "testsrc2=size=96x64:rate=6:duration=36",
              "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=36",
              "-c:v", "libx264", "-preset", "ultrafast", "-g", "12", "-keyint_min", "12",
              "-sc_threshold", "0", "-bf", "0", "-threads", "1", "-pix_fmt", "yuv420p",
              "-c:a", "aac", "-b:a", "96k", "-shortest", str(fixture)])
        def one(mode: str):
            return json.loads(call([str(bench), mode, str(fixture)]))
        warmups = [one("demux"), one("ring")]
        pairs = []
        for index in range(args.pairs):
            order = ["demux", "ring"] if index % 2 == 0 else ["ring", "demux"]
            pairs.append({"order": order, **{mode: one(mode) for mode in order}})
        all_results = warmups + [pair[mode] for pair in pairs for mode in ("demux", "ring")]
        workload = {(x["input_packets"], x["payload_bytes"]) for x in all_results}
        if len(workload) != 1:
            raise RuntimeError("not equivalent demux workload")
        packet_count, payload_bytes = workload.pop()
        if any(x["ring_peak_accounted_bytes"] > 64*1024*1024 for x in all_results):
            raise RuntimeError("ring budget exceeded")
        metrics = ("capture_ns", "timed_work_ns", "timed_p95_ns", "peak_working_set_bytes",
                   "ring_peak_accounted_bytes", "ring_end_accounted_bytes", "ring_retained_packets", "ring_discarded_packets")
        medians = {mode: {m: statistics.median(pair[mode][m] for pair in pairs) for m in metrics}
                   for mode in ("demux", "ring")}
        summary = {
            "scope": "offline synthetic packet A/B (no mux, physical input, display, or phone)",
            "fixture": {"duration_s": 36, "width": 96, "height": 64, "fps": 6,
                        "codec": "H264 no-B closed GOP12 / AAC sine 48kHz",
                        "sha256": hashlib.sha256(fixture.read_bytes()).hexdigest(),
                        "file_bytes": fixture.stat().st_size, "selected_packets": packet_count,
                        "payload_bytes": payload_bytes},
            "notes": ["One excluded warmup per mode; order alternates; new subprocess each run.",
                      "capture_ns measures only demux loop + optional ring and timing calls, excludes startup/stream-info/mux.",
                      "timed_work_ns/timed_p95_ns measure clock-call baseline vs ring_push plus clock calls; p95 is per run, median of p95s.",
                      "peak_working_set_bytes is OS process peak RSS on Windows, not ring allocation or a bound; 0 means unavailable.",
                      "ring_peak_accounted_bytes is ring budget estimate including packet data/metadata, not total RSS.",
                      "This short low-res input does not establish overhead on real-time scrcpy or high-bitrate video."],
            "warmups": warmups, "pairs": pairs, "median": medians,
            "paired_capture_delta_ns": [pair["ring"]["capture_ns"] - pair["demux"]["capture_ns"] for pair in pairs],
        }
        with args.json.open("x", encoding="utf-8") as report:
            json.dump(summary, report, indent=2)
            report.write("\n")
        print(json.dumps({"fixture": summary["fixture"], "median": medians,
                          "paired_capture_delta_ns": summary["paired_capture_delta_ns"]}, indent=2))


if __name__ == "__main__":
    main()
