# Adaptive bitrate over ADB (experimental, off by default)

No new network listener or protocol message. The ordinary scrcpy transport and
bitrate are unchanged. `observe` reports what the controller *would* do;
`apply` can change the encoder and recordings. Use a synthetic screen on a
dedicated, authorized device for manual tests. No shaper, ADB setting or device
is modified by the analysis tools. Audio measurement is outside this run.

## Try the matching local Windows build

From the checkout, these first two commands are entirely offline:

```powershell
.\benchmarks\network\run-streaming.ps1 --version
.\benchmarks\network\run-streaming.ps1 --help
```

Only when you intend to open the device, explicitly select it if several are
connected. Start with observe before considering apply:

```powershell
.\benchmarks\network\run-streaming.ps1 --video-bit-rate=12M --adaptive-bit-rate=observe --no-control --no-audio
# Opt-in live changes for a later comparison:
.\benchmarks\network\run-streaming.ps1 --video-bit-rate=12M --adaptive-bit-rate=apply --no-control --no-audio
```

Omit the flag (or use `off`) to restore ordinary fixed bitrate. The launcher
sets only process-local environment and restores it on return. It locates the
matched `build-streaming-release/app/scrcpy.exe` + `scrcpy-server` DEX archive;
the development binary still requires its normal SDL/FFmpeg/UCRT dependencies
and existing adb, not just the exe copied on its own. Actual CLI uses the same
two switches on every supported platform. Active modes require display video
at an initial 3–12 Mbps. The upper limit is the configured initial bitrate,
not always 12 Mbps. Don't mix an opt-in client with a stock 5.2 server; it is
expected to reject the incompatible version rather than silently ignore the mode.
A stock 5.2 client still works with the new server in fixed mode.

To rebuild elsewhere, use the [standard build](../../doc/build.md) from this
tree, including the Android server (or build the server from *this* commit and
supply it as `prebuilt_server`). An upstream binary/JAR does not implement the
feature. To reproduce this checkout layout with the separate SDK build, configure
Meson with `meson setup build-streaming-release --buildtype release -Dcompile_server=false -Dportable=true`,
compile, then place the matching built DEX archive at `build-streaming-release/app/scrcpy-server`.
See [the execution report](../../docs/reports/T01-T12-adaptive-adb.md) for exact local build method.

## Inspect decisions and traces without a device

- `SC_ADAPTIVE v=1` reports mode, measured write times (us), payload rate
  (bits/s), current/proposed bitrate and reason. Observe never calls MediaCodec.
  A long write is backpressure, not proof of network packet loss; server-side
  write spread is **not** host arrival jitter. In apply, output evidence is only
  a proxy: bitrate depends on content. An ignored/rejected change can cause one
  fixed-rate encoder restart, visible as a short gap. No separate feedback path.
- Real paired host/Android traces must come from the **same run**. Supply a
  half-open monotonic interval to exclude startup and planned idle sections.
  `source_sparse_candidate` is not pixel inspection. No cross-clock subtraction.
  `queue_depth_peak` counts observed enqueued packets not yet dequeued, not GPU depth.
- The Android v1 trace does not include keyframe flags. Offline Java replay
  therefore reports **two explicit assumptions** (all key/all non-key); it does
  not claim exact reproduction of live encoder decisions. Unequal bytes,
  duplicate/missing writes and loss/error summaries are rejected.

```powershell
python -B -m unittest discover -s benchmarks/network -p 'test_*.py' -v
python -B benchmarks/network/trace_diagnostics.py RUN.host.jsonl --android RUN.android.jsonl --summary
python -B benchmarks/network/replay_policy.py --java-home $env:JAVA_HOME --bit-rate 12000000 RUN.android.jsonl
```

The standalone Java policy fixture is `AdaptiveBitrateFixture.java`.
`compat.py --help` describes an additional CLI contract test: it sends real
native argv through a stub adb to a JVM Options parser from each of two server
builds, with/without the fork. The test uses neither Android nor a real ADB daemon.

## T07: LAN experiment (not run)

Requires an authorized dedicated **LAN** and a shaper external to the
client. Do not change the user's system-wide link, USB device or router.
First run a short observer-only capture on nonpersonal motion with text.
Only for a separately approved full run, use the **same** loop, codec, resolution,
60 fps cap, encoder and client for each of three independent 180s captures.
Verify a wired/USB reference independently; USB cannot stand in for the shaper.
Keep control enabled for separate control/input tests if allowed.

| Independent run | CLI additions for 12 Mbps initial target |
|---|---|
| fixed | `--video-bit-rate=12M` |
| adaptive | `--video-bit-rate=12M --adaptive-bit-rate=apply` |
| buffer20 | `--video-bit-rate=12M --video-buffer=20` (fixed bitrate) |

For each run start tracing first (`--telemetry=FILE` plus a paired Android
trace when available); capture a lead-in and tail. Apply measured shaper
caps **20 → 6 → 20 Mbps, 60s each**, using the same workload throughout. Record
the four switch boundaries on the host monotonic clock used by telemetry, not
wall time, Android PTS or estimated clip offsets. Save shaper logs to support
the cap values recorded in the manifest; the script does not verify the actual
on-wire capacity. Validate actual codec/config and `SC_ADAPTIVE` lines before
attributing a difference to adaptation.

Copy `matrix.example.json` beside the traces. Replace its sample boundaries,
build ID, handset/link labels (anonymous), and paths using each real run. Invoke:

```powershell
python -B benchmarks/network/matrix.py path/to/matrix.json
```

Reports 9 phase rows: payload Mbps, presentation gaps, stalls strictly over
250ms (attributed to the phase where the gap ends), host receive-to-present p95
(a proxy, not physical latency), and time to regain presentation cadence.
“Settled” means three full 1s bins in a row with ≥80% of pre-cap presented FPS,
gap p95 ≤125% of pre-cap p95 and no gap >250ms. Missing evidence or a zero fixed
stall count gives no percentage, never an artificial gain. One run per condition
is diagnostic: repeat/interleave for an acceptance decision. Review the text
chart, a uniquely named recording and decode continuity at encoder restart;
measure control, end-to-end latency and A/V sync separately when in scope. Do
not accept M4 from this report alone. No automated changing FPS/resolution,
QUIC/UDP trials or fallback to insecure connections are part of this stage.
