# Prompt 04 · ADB bitrate controller (Windows + Android build, 2026-12-23)

**Decision: fixed bitrate remains the default.** No live handset, new recording,
network shaping, link setup, external service or QUIC endpoint was used. This
work proceeds on request before formal M1/M2 acceptance. It does not close M4.

## What changed

- T01: the host demuxer's packet-arrival records, host queue/decode markers and
  Android Streamer's measured write pairs already existed (B04/B05/M2). Reused
  them, without a second measurement in the default path. New offline classifier
  uses one-second host windows, unique (session, epoch, PTS) + byte-size matches,
  within-domain timing, observed queue depth and arrival-vs-PTS jitter. Separate
  stable / source-sparse candidate / transport / host decode / mixed / unknown
  labels. No one-way latency, pixel-motion certainty or TCP loss claimed.
- T02/T03: socket-independent Java controller; server-only decision, **no host
  feedback**. The server sees output-write p50/p95 and encoded payload activity,
  not the host decoder queue or arrival jitter. Down after two sufficiently
  active blocked windows (p95 >30ms and p95–p50 ≥10ms); up after five clear
  windows (p95 <15ms). Step −20% / +5%, floor 3 Mbps, ceiling initial 3–12 Mbps,
  at least 2s between changes. Sparse, static-looking, overflowing, or partial
  windows hold. Observe mode computes hypothetical rates only.
- T04: optional apply on the encoder thread. After a requested change, require
  two active windows with consistent directional payload evidence within 8s;
  return to fixed and disable this session if rejected/unverifiable. Poll for
  timeout even if the codec stops emitting. A single adaptive fallback can cause
  a stream epoch change; original scrcpy recovery still applies for independent
  codec faults. No FPS, resolution, control or audio adjustment. This is not a
  guarantee that every hardware encoder obeys dynamic rate control.
- T05 not selected. No new control/device messages, bytes added, pixel copies,
  handshake round trip or frame-header version. T06 uses the existing launch
  version field: legacy 5.2 in fixed mode, `5.2-adb-adaptive-v1` in observe or
  apply. New server rejects mode/token mismatch, stock/previous 5.2 rejects the
  opt-in tag. `--no-control` is supported.
- T07 tooling: strict offline three-run, nine-phase comparison. Requires actual
  host time boundaries and complete nonlossy traces. It does not set traffic
  limits or accept M4 for the operator. T08 and T09–T12 are deferred: no
  sustained LAN-floor bottleneck, and no opt-in for a QUIC experiment.

## Results (local; HEAD ac19d5fc + uncommitted changes)

| Test / build | Result and scope |
|---|---|
| Windows Meson release, `meson setup build-streaming-release --buildtype release -Dcompile_server=false -Dportable=true; meson compile -C build-streaming-release -j 4` | exit 0. Linked executable in separate build; older M2/M3 releases untouched. Launcher --version/--help show 5.2 and the new switch. |
| `meson compile -C build-native-probe; meson test -C build-native-probe --print-errorlogs` | **17/17** C test programs; default, observe/no-control, apply, floor/ceiling and no-video/camera invalid path included. Real executable rejects bad modes/rates before ADB. |
| Android built with the existing manual SDK recipe (AIDL → Javac → D8, JDK 21, SDK 37.2/build-tools 37.0.0) | exit 0. Final archive contains classes.dex; companion in `build-streaming-release/app/scrcpy-server`. No claim of device execution. |
| Local JVM `AdaptiveBitrateFixture` (same compiled classes) | **8/8** scenarios: thresholds, cooldown/floor/ceiling, no fake activity, sampling, ignored / silent / verified change, rejected setter, no-control and version/argument checks. |
| Existing JUnit server tests | **45/45**, including control/device framing. |
| `python -B -m unittest discover -s benchmarks/network -p 'test_*.py' -v` | **14/14** diagnostic, replay-input and T07 matrix tests. Malformed evidence is rejected; jitter-only, low sample count and decoder pressure are not automatically blamed on the network. |
| Native launch argv vs previous and new compiled Java Options | **8/8** in `compat.py`. Mock adb terminates before media. Ordinary/explicit off accepted by both; observe/apply accepted only by new server. Asserted no-control on actual argv. |
| Read-only reanalysis of five B07 USB runs (no phone today) | **501 stable + 23 unknown = 524** complete active 1s windows; none met transport/host pressure thresholds. 02: 105/0 stable/unknown, 03: 93/12, 06: 100/5, 07: 102/3, 10: 101/3. Four short M2 logs have a final write error; all 59 windows were conservatively unclassified by the strict footer rule. |
| Direct production Java policy replay, 12 Mbps in observe mode | **44,470** successful nonconfig packet writes, **737** whole-session windows across the five B07 traces. **Zero proposed changes** assuming every frame was nonkey; also zero assuming every frame was key. B07 v1 has no keyframe flag. Different from the 524 active-host windows above: encoder-local windowing includes lead-in/idle/tail. No claim about applied bitrate. |

Executable SHA256: `7A0703D8B2FECA9533CDF22942669FAE3FD339759B18AFE99D06C1C32865BF8A`.
Android server SHA256: `08CF870C8363370836186BDAB5B37E59D2411C18D932038DF12E824F2B840224`.

### Reproduce locally

See [network tools and operator guide](../../benchmarks/network/README.md).
The test reference for B07 is `build-perf/benchmarks/b07-quiet-matrix-20261223-135345`
in this checkout; paired `.meta.json` files contain the dynamic host time bounds.
PowerShell example for replay of the original captures:

```powershell
$r = 'build-perf/benchmarks/b07-quiet-matrix-20261223-135345'
$files = (Get-ChildItem "$r/*.android.jsonl").FullName
$jdk = "$HOME/.jdks/ms-21.0.12.1"
python -B benchmarks/network/replay_policy.py --java-home $jdk --bit-rate 12000000 $files

$tools = "$HOME/scrcpy-benchmark-toolchain"
$new = "$tools/server-adaptive-utc20261223153127"
$old = "$tools/server-eof-17099c2279d14554b6922d2bf6ce0090"
$android = "$HOME/AppData/Local/Android/Sdk/platforms/android-37.2/android.jar"
# For the independently built native test ensure runtime DLLs are available:
$env:PATH = "$tools/msys64/ucrt64/bin;$env:PATH"
python -B benchmarks/network/compat.py --client build-streaming-release/app/scrcpy.exe --server build-streaming-release/app/scrcpy-server --java-home $jdk --classes "$new/classes" --old-classes "$old/classes" --android-jar $android
```

Android compilation for this host used the pre-existing
`$tools/build-server-manual-win.ps1 -Repo <checkout> -BuildDir <new-empty-output> -SdkRoot <sdk> -JdkRoot <jdk>`
recipe from the prior stage (it intentionally requires a fresh directory).
The previous server classes in this compatibility test are from the 5.2
telemetry build, before adaptation. The mock tests parse parameters, not media
from a real phone or timings through a network. Raw private data/serials are
not needed for any tests or included in these results.

## Not verified / next decision

No real MediaCodec apply/rollback, visible recovery under saturation, 180s LAN
runs, text quality, USB nonregression using the new build, end-to-end latency,
recording continuity at the fallback boundary, or A/V measurement. In
particular, **no 10% improvement has been demonstrated**. Next: a short,
consented observe-only run on a controlled Wi-Fi link with a synthetic scene.
Only if separately wanted, compare fixed/apply/20ms buffer at 20→6→20 Mbps as
documented; keep fixed mode if it does not help. No commit, push or release.
