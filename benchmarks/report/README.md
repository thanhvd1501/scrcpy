# B06/B09 · Local telemetry analysis

Python 3, standard library only. Run from the repository root:

```powershell
python -B -m unittest discover -s benchmarks/report -v
python -B benchmarks/report/report.py benchmarks/runs/A-01.host.jsonl --metadata benchmarks/runs/A-01.meta.json --json benchmarks/runs/A-01.report.json --csv benchmarks/runs/A-01.report.csv
```

Optionally add `--android benchmarks/runs/A-01.android.jsonl` **only for the
same run**, and only if both logs use matching local session/epoch identifiers.
Output files must not already exist; raw logs are never modified.

## Metadata and provenance

For an actual device run, provide a JSON object with
`"provenance": "device"`. For synthetic inputs, use `"provenance": "fixture"`.
The allowlisted metadata fields are:

| Field | Meaning |
|---|---|
| commit, case, run | Source revision, benchmark case and repetition |
| codec, decoder, width, height | **Actual** negotiated codec, active decoder and pixel dimensions |
| cpu_pct, gpu_decode_pct, ram_mib, vram_mib | Independently measured resource usage for this run |
| host_start_us, host_stop_us | Optional half-open monotonic host window covering only the dynamic, unpaused workload, excluding warm-up, static periods and pause/resume |

Omit unmeasured fields; the output is N/A, not a guessed value. Record the
measurement method/units (including CPU/GPU engine, sampling interval and
aggregation), the workload, actual encoder and hardware details separately in
the run report from `docs/08-report-template.md`. Keep raw traces local and do
not enter serial numbers, clipboard text, keys or any personal content. Only
known fields are emitted.

## Interpretation

- Nearest-rank p50/p95/p99: sort samples and pick rank ceil(n*p/100); no samples
  returns N/A. The fixture 1..100 must give p95=95.
- Joins use (session, epoch, PTS in microseconds) and require exactly one
  eligible sample per event type. Missing, ambiguous, reversed and excluded
  counts are separate. Configuration packets/null PTS are excluded. Multiple
  packets/frames with identical PTS are not silently paired in arrival order.
- Host queue age, dequeue-to-decode-out and receive-to-present are same-clock
  timing samples, with their own coverage. Dequeue-to-decode-out includes
  codec/backpressure delay and does not prove a one-to-one packet/frame
  relationship or measure isolated decoding cost. A receive-to-present event measures a call within
  the host process, not screen pixel appearance. Android output wait
  (`dequeue_start` → `dequeue_out`) includes waiting for MediaCodec and
  waiting for the source, not isolated encode time. The Android producer
  attaches the eventual successful output PTS to both timestamps;
  null/config/empty/error samples cannot be paired with an output frame.
  Socket-write duration uses successful `write_start` → `write_end` pairs;
  failed/ambiguous PTS groups are excluded and reported separately. Android
  summary counters `write_errors` and `dequeue_errors` include attempted errors
  even when telemetry events were dropped. A missing summary gives N/A,
  and the exact empty dequeue count is reported only with a complete trace.
  These are same-clock timings across the supplied Android log, not the
  host dynamic window. Cross-clock coverage is calculated without
  subtracting clocks; device-to-host one-way and encode latency remain N/A.
- Frame gap distributions exclude transitions between session/epoch groups.
  Stalls count adjacent gaps strictly above 250 ms (within a group); boundary
  gaps and intervals without two present events do not prove a stall.
  FPS, count of accepted frames, count of observed replaced frames and payload-only bitrate are emitted
  only with an explicit dynamic window and a complete, zero-loss host footer.
  For a trace with any loss or absent footer, timing distributions remain
  diagnostic only; exact counts and throughput remain N/A. A bitrate is video
  packet payload, not USB or Wi-Fi wire bandwidth.
- `frame_drop_pct_of_accept` is frame-buffer replacement events divided by
  successful `frame_accept` pushes in that window, multiplied by 100. It is
  **not** a percentage of received packets or decoded frames. An accept/drop
  event pair can fall on either side of the window boundary; if no accept
  exists or drops exceed accepts, the percentage is N/A. Screen acceptance
  may continue while paused, and paused frame disposal is not a frame-buffer
  replacement event. Exclude pause/resume from an active FPS/replacement test;
  the report does not reconstruct pause state. Intentional pauses could produce
  apparent long present gaps if included in the window.
- Host and Android JSONL files must each contain only records in the matching
  clock domain, including configuration, session and summary records. Wrong
  domain files are rejected instead of silently producing mixed-clock results.
- This tool does not measure CPU, GPU, camera latency, encoder duration,
  image quality or telemetry overhead. No fixture number is a device benchmark.
  Compare telemetry enabled/disabled and perform the five real repetitions
  requested in M1 before selecting an optimization.

## Paired telemetry overhead (B07)

```powershell
python -B benchmarks/report/overhead_ab.py <run-dir> --json <new-summary.json>
python -B -m unittest discover -s benchmarks/report -p test_overhead_ab.py -v
```

Use the overhead runner's ten captures (five paired OFF/ON repetitions,
alternating OFF/ON then ON/OFF). Both arms enable the same lightweight
present observer, with only the full telemetry changed. The validator reads
the original `overhead-ab-NN.present.jsonl` via the present analyzer instead
of accepting a manual p95 number; incomplete or lost samples invalidate the
run. It checks the complete capture and playback markers, the exact
binary/server/fixture/configuration and measured renderer/decoder/size,
and separates the active window (30 to approximately 135 seconds) from the
warm-up/static periods of the full 150-second clip. The p95 gap refers to
successful new frame present calls, not physical screen/input latency.

Both the median of per-pair percentage changes and the ratio between the
two arm medians must be ≤3%, with all five pairs valid and consistent.
No partial experiment is considered a pass. The output records whether the
full telemetry comparison was host-only or host+Android, and must not be
used to claim a result for another configuration. Exit code 0 means the
threshold passed, 2 means incomplete/failed; an existing output file is
not overwritten. This checks the overhead gate only, not complete M1/B07
acceptance, independent image quality, or any cross-device delay.

### Scoped diagnostic stage comparison (verified ON arms)

```powershell
python -B benchmarks/report/diagnose_ab.py <overhead-run-dir> --json <new-diagnostic.json>
python -B -m unittest discover -s benchmarks/report -p test_diagnose_ab.py -v
```

For source-server ON captures with both complete, loss-free host and Android
telemetry, this rechecks matching raw trace footers and the established
primary active host window (~30–135s, unchanged). It associates Android writes
with packet PTS from that host window, by the same session/epoch, requiring a
unique packet on both sides. It reports missing/ambiguous keys and distinct
host/Android PTS tails outside each epoch's common range; tails include
expected warm-up/static Android packets and do not imply transport loss.
Android same-clock wait/write samples are selected only by those matched
packet keys, not by assuming the two clocks share an epoch.

The per-run diagnostic p95 ordering lists measured same-clock stages with
sample counts. It excludes the overlapping aggregate host receive-to-present
timing from ranking (still present as a separate metric). Stage populations
can differ, source/codec wait is not isolated encoding cost, and overlapping
measurements must not be added or interpreted as a causal ranking. The
physical input-to-display, one-way transport/encode delay remain N/A.
This postprocessing does not alter the overhead decision, compute a new
comparison window, or establish formal M1 acceptance.
