# Synthetic video workload for B07

Generate locally using Python 3 and FFmpeg with libx264/drawtext (Windows example):

```powershell
$out = "$HOME\AppData\Local\Temp\scrcpy-benchmark-fixture-120.mp4"
python -B benchmarks/fixture/generate.py $out --font "$env:WINDIR\Fonts\consola.ttf" --fps 120
ffprobe -v error -show_entries stream=codec_name,width,height,r_frame_rate,pix_fmt,nb_frames,duration:format=duration,size -of json $out
```

No image, audio, or font is downloaded; only a locally available font is used.
The generated file is outside the repository. The generator refuses an existing
output path. Use an explicit FFmpeg path with `--ffmpeg` if necessary.

The 150-second 1280×720 progressive H.264/YUV420p fixture contains:

| Playback time | Content |
|---|---|
| 0–30 s | Motion/grid/text with WARMUP label, excluded from metrics |
| 30–140 s | Identical motion pattern with ACTIVE label |
| 140–150 s | Completely stationary grid/card/text, no animated overlay |

The audio track is a faint quarter-second 440 Hz tone with a fade envelope every
ten seconds, for timing/alignment checks. The 10-second motion pattern loops
smoothly. Repeatable phase durations enable the same workload across all runs.

For a dynamic-only report, supply `host_start_us` and `host_stop_us` corresponding
to actual playback positions 30s and 140s, using the observed host monotonic time
of phase transitions; do not assume the wall clock or process launch is playback
start. The final static phase should be excluded from active FPS and gap
statistics, but can be inspected separately. Warm-up/active/static video clip
duration is 30s/110s/10s respectively; a complete run measures the final 120s.

The default is 120 source FPS; `--fps 60` generates a separate compatible
fallback. A 120 FPS encoded fixture does not guarantee the Android player,
display refresh, screen encoder or host presentation actually runs at 120 FPS.
Record actual device and negotiated settings; never label a 60 FPS fixture as
120 FPS source or infer input-to-display latency from a video timestamp.

## Controlled local browser playback

`playback.html` is a standalone Android browser controller for the consented
synthetic clip. Serve it only from the authorized loopback/reverse-forwarding
token path; the script uses relative endpoints:

- GET `clip`: the complete generated MP4. It is loaded into a Blob before any
  measured playback, not streamed over the USB control connection.
- GET `command`: JSON `{"action":"idle","run":0}` (or `play` with a fresh
  strictly increasing positive integer run, or `stop`). The page polls only
  while idle.
- POST `event`: JSON `{kind,run,pos,t_ms,...}` where `pos` is media seconds
  and `t_ms` is browser monotonic milliseconds at event creation. `ready`
  uses run zero and includes dimensions/duration/byte count. During a run,
  presented video-frame callbacks identify `start`, `active` (>=30 s),
  `static` (>=140 s), and `sample` near every 5 s, ending with `end`.
  `waiting`/`stalled` identify initialization vs active playback. Hidden
  document or media errors abort; no automatic replay for the same run.

The controller never enters or reads other sites, plays muted and inline, and
does not change system settings. It shows the fallback Start button only when
autoplay is blocked. Treat progress markers as browser presentation callbacks,
not measured Android display latency. Check the controller with
`node benchmarks/fixture/test_playback.js` (mock browser fixture).

### Repeat this particular USB host-only experiment (Windows)

This supplementary run uses the original, hash-checked, **stock 5.2 server**
and the local telemetry-enabled client. It measures neither the Android
encoder nor instrumentation overhead. Do not substitute it for the M1 A/B
matrix. Run only when the phone is available, unlocked, and no other scrcpy
session is open; the driver will refuse otherwise. It deliberately accepts
only the 33,836,514-byte fixture with SHA-256
`cab1296b5b37aecaf93815be9d707aa1a1711315d8c41bd9877c64e16004a8d7`,
not any media that happens to have the same name.

From the repository root in PowerShell, set `$adb` to the explicit path of
the matching USB ADB client; `$fixture` to the approved MP4 on the host;
`$ucrt` to the portable UCRT64 `bin` directory. The phone must have Chrome
installed. Choose a **new** result folder for every run:

```powershell
python -B benchmarks/preflight/video_only.py --adb $adb
$out = Join-Path 'build-perf/benchmarks' ('host-video-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
python -B -u benchmarks/fixture/run_host_video.py --adb $adb --exe build-perf/app/scrcpy.exe --server build-perf/server/scrcpy-server --bin-dir $ucrt --clip $fixture --out $out --runs 5
python -B benchmarks/fixture/summarize_host.py $out --json (Join-Path $out 'summary.json')
```

The driver preloads the MP4 in a new loopback tab; after initial transfer
only small fixture markers cross that tunnel during each run. The video plays
all 150 s; for FPS the retained half-open host-QPC window starts at receipt
of the first media callback at/after 30 s and ends near 135 s, conservatively
before the 140 s static boundary. Browser marker arrivals have transport
jitter and are **not** device frame presentation timestamps. Each scrcpy
process is closed by its own PID, the process status and telemetry footer are
checked, and only the temporary ADB reverse mapping created here is removed.
The stopped fixture tab can be closed manually. Original footage is not
recorded and runtime logs stay under the ignored build directory.

`summarize_host.py` does not publish a five-run median unless all five
instrumented runs have valid markers, identical measured configuration and
zero missing events. If a complete footer reports missing events, a separate
**diagnostic interval** may be reported from observed presents and the maximum
number possibly missing. It is not a replacement for an exact rate or
evidence that playback frames were lost. For optional CPU/RAM collection,
start `observe.py --exe <the-same-exe> --output <existing-run-dir>/observer-cpu-ram.jsonl`
after that run directory is created. Samples match the process image path,
PID and QPC window; incomplete coverage is identified in the summary. GPU
is left unmeasured. Use `python -B -m unittest discover -s benchmarks/fixture`
for the local Python checks.

## Host-only supplementary repeat summary

The same controlled USB workload also accepts `--case A` (default),
`--case C` (software decode), `--case D-HEVC` / `--case D-AV1` (single
codec change) and `--case E` (120 FPS cap). Use one **new output folder
per case**, the same pinned client/server and the same fixture. A requested
codec/FPS is not proof the hardware negotiated it: check the actual
encoder/decoder, texture dimensions and observed FPS. Unsupported codecs,
a device that cannot deliver 120 FPS, or a resolution fallback must be
reported explicitly rather than treated as equivalent. None of these
switches sets up LAN traffic shaping, changes Android settings or records
the screen.

For a **shutdown diagnostic only**, use the pinned source-server command with
`--runs 1 --teardown-smoke`. This starts at media time 137 s, keeps roughly
3 s of motion and 10 s of static content, then briefly animates the idle page
after EOF. It checks clean zero-loss footers and actual cross-device PTS
matches, never computes a long-run rate or counts as a B07 repetition. After
a failed run, preserve the original files (especially a missing footer);
do not append a synthetic footer or report transport latency from two clocks.

```powershell
python -B benchmarks/fixture/summarize_host.py <run-dir> --json <new-summary.json>
python -B -m unittest discover -s benchmarks/fixture -p test_summarize_host.py -v
```

The directory must contain matching `host-usb-NN.capture.json` and
`host-usb-NN.report.json` from the local runner. Exactly five complete,
zero-loss captures with distinct run numbers, consistent measured encoder,
decoder, renderer, hardware mode and image dimensions, and validated
phase/progress markers are required for a five-repeat median. Incomplete or
mismatched captures retain a per-repeat validation status; do not pool
incomplete measurements. This summary is exploratory host-only evidence, not
the formal B07 matrix or M1 acceptance. It has no Android stage measurements,
telemetry-off A/B overhead, physical input-to-display or independent visual
quality data.

## Detailed telemetry OFF/ON overhead experiment (B07)

Use the same locally built candidate containing the independent
`--present-samples` observer, the same server, USB device, and synthetic clip.
The observer records host presentation timestamps on both arms. The
other telemetry is OFF on one arm and ON on the other. With an explicit
non-stock rebuilt-server digest, ON includes both host and Android telemetry;
with the verified stock server, ON is host-only and must be interpreted as
that narrower overhead test.

```powershell
# Use the exact pinned SOURCE server from the B07 report, not a stock server.
$server = "$HOME\scrcpy-benchmark-toolchain\server-eof-17099c2279d14554b6922d2bf6ce0090\scrcpy-server"
$sourceHash = '9bf74e18a386ad9e1b96275b339c86d6c99350de817bb09cb0cb9e9641ecba86'
if ((Get-FileHash build-perf/app/scrcpy.exe).Hash -ne '7cfeadc1e97b752d8c6c281c2f26418dccceb17787908e12344d43c42bc49837' -or (Get-FileHash $server).Hash -ne $sourceHash) { throw 'B07 pins do not match' }
$out = Join-Path 'build-perf/benchmarks' ('overhead-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
python -B -u benchmarks/fixture/run_host_video.py --adb $adb --exe build-perf/app/scrcpy.exe --server $server --bin-dir $ucrt --clip $fixture --out $out --source-server-sha256 $sourceHash --compare-overhead --runs 5
```

Five pairs mean ten complete 150-second captures, ordered OFF/ON, ON/OFF,
and so on to reduce order bias (allow at least 25 minutes). To test setup
only, `--runs 1` produces two captures flagged as a **pilot**, not five-pair
acceptance evidence. The driver preserves independent probe output
(`.present.jsonl`), detailed ON-arm traces and per-run manifests
(`.capture.json`) containing exact SHA-256 fingerprints, negotiated
renderer/encoder/decoder dimensions, actual host-QPC playback anchors and
footer checks. Unverified durations, playback stalls, incomplete/lossy
telemetry or an invalid present footer block the arm. Do not compare
unmatched fingerprints or interpret presentation timing as physical
display/input latency.

The source-server controller now holds the final synthetic frame still for
1.25 s after EOF and sends a separate `settled` marker before scrcpy closes.
This replaces intentionally animating during close; it does not disable the
encoder's own repeat or change the measurement window/validation. Both OFF
and ON must use the same `split-stdio-v3-quiet-end` protocol. Do not combine
or resume with v1/v2; one 13 s USB teardown smoke matched 771/771 packets
including the last. The [full five-pair USB A comparison](../../docs/reports/B07-usb-v3-5pairs.md)
also passed (median paired change +1.14%).
The stock-server host-only runner retains the animated postroll. See the
[latest USB report](../../docs/reports/B07-usb-split-overhead.md).
