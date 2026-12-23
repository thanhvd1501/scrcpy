# B07 · Independent host present-return observer

For the detailed-telemetry overhead comparison, enable the same
`--present-samples=FILE` observer on both runs; add `--telemetry=FILE` (and
`--telemetry-android` if comparing both instrumented sides) only on the
measurement-on run. Use the same binary/server, workload, actual resolution,
decoder, USB/LAN mode, warmup and dynamic window.

The observer is independent of detailed telemetry and has no effect by default.
When selected, it preallocates and touches 65,536 slots (~1 MiB) before playback.
Only after a successful new-video SDL presentation call returns, the UI thread
records a monotonic host timestamp and configuration epoch. There is one clock
read and a bounded array store, with no per-frame allocation, lock or file I/O.
It excludes redraws, icons and failed updates/presentation calls. The tick is
not a measurement of when pixels physically become visible.

The output is an exclusive-new JSONL file, written when playback has stopped.
Overflow drops and counts new samples; any loss or unsuccessful flush makes the
run unusable for overhead comparison. Separate paths are required for the
observer, detailed telemetry and recording. No frame pixels, PTS, device
identifiers or input contents are recorded.

Analyze the output with the run metadata used by B07:

```powershell
python -B benchmarks/present/analyze.py benchmarks/runs/A-01.present.jsonl --metadata benchmarks/runs/A-01.meta.json
python -B -m unittest discover -s benchmarks/present -v
```

Metadata must identify provenance as `device` or `fixture` and provide the
actual QPC-derived host timestamps `host_start_us` and `host_stop_us` of the
dynamic workload, excluding warmup and static periods. The interval is
half-open (start included, stop excluded). Gaps are adjacent successful
present-return timestamps within that interval and the same epoch; epoch
transitions are never joined. A complete zero-loss footer is required.
Nearest-rank p50/p95/p99 use milliseconds. No sample means N/A, not zero.

The independent observer is enabled equally across the paired runs, so the
comparison measures the *incremental* cost of detailed telemetry with this
observer enabled in both. Report separate runs and median of five repetitions,
and apply the existing M1 3% p95 interframe-gap criterion. Fixture statistics
cannot certify overhead or hardware performance. Physical display and
input-to-display latency still require the separate M1 methodology.

The benchmark runner also sets `SCRCPY_BENCHMARK_SPLIT_LOGS=1` and drains
stdout and stderr separately in both arms. Earlier merged-stream captures and
the prior client executable are not the same candidate: do not pool them into
the paired comparison. The default standalone client log routing remains
unchanged.
