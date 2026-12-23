# B05 · Android video telemetry

Disabled by default. The client flag `--telemetry-android` requires
`--telemetry=FILE` and a server built from this same source revision (a stock
5.2 server does not implement `video_telemetry=true`, even though the version
strings match). No video/audio packet protocol changes.

## Host JDK fixture (no Android SDK or device)

From the repository root, with JDK 21 available:

```powershell
$classes = Join-Path $env:TEMP ("scrcpy-b05-" + [Guid]::NewGuid())
New-Item -ItemType Directory -Path $classes | Out-Null
javac -Xlint:all -Werror -d $classes server/src/main/java/com/genymobile/scrcpy/device/VideoTelemetry.java server/src/main/java/com/genymobile/scrcpy/device/StreamPacketWriter.java benchmarks/android/VideoTelemetryFixture.java
java -cp $classes com.genymobile.scrcpy.device.VideoTelemetryFixture "$classes/prefixed-fixture.log"
javac -Xlint:all -Werror -d $classes server/src/main/java/com/genymobile/scrcpy/device/VideoDisconnectWatcher.java benchmarks/android/VideoDisconnectWatcherFixture.java
java -cp $classes com.genymobile.scrcpy.device.VideoDisconnectWatcherFixture
python -B -m unittest discover -s benchmarks/android -v
Get-Content -LiteralPath "$classes/prefixed-fixture.log" | python -B benchmarks/android/collect.py "$classes/fixture.android.jsonl"
```

The fixture exercises actual Java packet-header/payload code and telemetry
writer with an injected memory sink: byte-for-byte default wire parity
(session, resize, config, keyframe, offset/direct buffers and raw mode), partial
header and payload exceptions with unchanged position and original exception,
epoch retry, slow writer/overflow/wrap/drain, empty trace and failed sink. It
does not load Android MediaCodec or measure a real device.
The separate disconnect watcher fixture exercises its one-shot state machine
and real local loopback socket EOF, not Android/ADB disconnect behavior.

## Actual device run

First install the Android SDK/platform/build-tools required by
`server/build.gradle`, with licenses reviewed by the operator, and configure
`ANDROID_HOME` or `local.properties`. Use JDK 21 and the project Gradle wrapper:

For this checkout, select Android SDK platform **37.2** and Android SDK Build
Tools **37.0.0**. In Android Studio: **Tools → SDK Manager**; the platform is
in **SDK Platforms** and the tools are in **SDK Tools** (show package details
to select an exact version). Apply, review the license yourself and copy the
displayed *Android SDK Location* for `ANDROID_HOME`. A new emulator/system
image is not needed for the existing USB phone. See the
[official SDK Manager guide](https://developer.android.com/studio/intro/update#sdk-manager).
The repository's alternative `server/build_without_gradle.sh` still needs
this platform's `android.jar`/`framework.aidl` plus Build Tools `aidl`/`d8`;
JDK 21 or the stock server alone cannot build the modified Android code.

```powershell
.\gradlew.bat :server:tasks --all
.\gradlew.bat :server:testDebugUnitTest :server:assembleDebug
.\gradlew.bat :server:assembleRelease
```

For a Windows benchmark host with the exact platform/build tools but limited
disk for Gradle, the [native build adapter](build-server.ps1) calls the same
AIDL, javac and D8 tools as `server/build_without_gradle.sh`. It validates
the repository's version pins and refuses to reuse a previous build folder.
From the repository root with `JAVA_HOME` and `ANDROID_HOME` set for this
shell (or pass `-JdkRoot` and `-SdkRoot`):

```powershell
$out = Join-Path 'build-perf' ('android-b05-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
powershell.exe -NoProfile -ExecutionPolicy Bypass -File benchmarks/android/build-server.ps1 -BuildDir $out
$server = (Resolve-Path (Join-Path $out 'scrcpy-server')).Path
$digest = (Get-FileHash -Algorithm SHA256 -LiteralPath $server).Hash
```

This builds the Android-side DEX archive, not a signed APK for installation;
scrcpy deploys its server for the session. The two local release-input builds
on 2026-12-23 yielded identical archive SHA-256
`934c9b095b39f1bdfb03491236f3c3670ed99700d4fd95fa9205cdd6e604d533`
(107,630 bytes). Recalculate the digest of a fresh artifact after source
changes; never substitute a stock release server when testing B05/B06.

Use the newly built release server with the matching client (do not use a
stock prebuilt server for B05). Set `SCRCPY_SERVER_PATH` locally and run with
an authorized connected Android device. Create the containing directory and
choose new filenames for each repetition, for example:

```powershell
$env:SCRCPY_SERVER_PATH = (Resolve-Path "server/build/outputs/apk/release/server-release-unsigned.apk").Path
$env:SCRCPY_BENCHMARK_SPLIT_LOGS = '1'
.\build-perf\app\scrcpy.exe --video-codec=h264 --max-size=1920 --max-fps=60 --video-bit-rate=12M --video-buffer=0 --hwdec=auto --print-fps --time-limit=150 --telemetry=benchmarks/runs/A-01.host.jsonl --telemetry-android | python -B benchmarks/android/collect.py benchmarks/runs/A-01.android.jsonl
```

This example routes only prefixed records to the collector; do not redirect
complete console/logcat output to a trace. The collector creates a new file,
validates the schema, retains only known numeric/enum fields, and omits normal
logs (which may identify the device). It exits nonzero if the Android footer
is absent, malformed or inconsistent. A broken pipe or abrupt shutdown may
produce an incomplete trace; retain it as incomplete, not a successful run.
The command above is a capture example, not evidence of a completed device
run. Use the M1 workload and measured dynamic window for each run.

Set `SCRCPY_BENCHMARK_SPLIT_LOGS=1` for both measured arms and read stderr
separately from stdout. Native scrcpy/FFmpeg logs and startup messages go to
stderr; adb's stdout carries Android console records. This prevents
independent native writes and adb output from sharing one byte stream.
Outside the explicit benchmark mode, ordinary scrcpy logging is unchanged.
Do not merge the streams with `2>&1`; prior captures with a merged stream
and the prior executable hash are a separate candidate and cannot be pooled
with split-stream measurements.
Remove the environment variable after manual benchmarking if desired.

For a controlled first USB run after building the **modified** server, use
the [local synthetic playback driver](../fixture/README.md) with `--runs 1`,
set `--server` to that rebuilt artifact, and add
`--source-server-sha256 <independently-verified-local-build-sha256>`. This mode
refuses the stock binary or a digest mismatch and captures both clocks from
the same client session. A `paired-usb-01.capture.json` records the source
digest and both collector/child exit states. Check the strict host and
Android footers, epochs and PTS coverage in the paired report. Successful
tool launch or a single paired run is not the five-run M1 comparison.

## Schema and limits

- Monotonic Android elapsed realtime in microseconds; clock domain
  `android`, separate from PTS and the host clock.
- Local session 1, epoch 0 at the first successfully emitted session header;
  later successful session headers increment the epoch. Failed session header
  writes do not increment it. Config packets carry `config:true` and null PTS.
- `dequeue_start` / `dequeue_out`: measured around MediaCodec dequeue. A
  successful nonempty output has the same PTS for both timestamps. The wait
  includes source-frame wait; it is **not encode duration**. Empty/format/EOS
  calls without payload use `dequeue_empty` and null PTS. Exceptions use
  `dequeue_error`; their PTS is null.
- `write_start` / `write_end`: full packet metadata (when enabled) plus
  payload socket write, with timestamps captured around the original writes.
  `write_error` replaces `write_end` if an original write throws.
  Byte count on failure is requested payload size, not successfully sent bytes.
  Stream/session header writes are not frame-write timing samples.
- Writer batches run on a separate daemon thread; the producer never waits for
  stdout or for the queue lock. New samples may be dropped at contention or
  capacity. Summary includes written/dropped and attempted packet write/dequeue
  errors (even if their telemetry event was dropped). No clean footer means
  incomplete. Shutdown drains with a 2-second bound; it cannot wait forever
  on a broken stdout reader.

### Graceful stop in telemetry runs

In an opted-in no-control video session the Android server can observe EOF
on the existing video socket's unused input half, so an idle encoder need
not produce another frame in order to notice client disconnect. This adds
no media bytes or new control socket. The host still interrupts the
established sockets as before. Its post-interrupt watchdog allows up to
5 seconds only with `--telemetry-android` (normal mirroring retains 1 second),
then falls back to terminating the same owned adb server process. The local
fixture runner likewise allows 10 seconds for an explicitly requested
Android trace (6 seconds for host-only runs) before its existing forced
termination fallback. A missing/incomplete Android footer remains invalid;
neither timeout change makes a partial trace acceptable.

Policy verification: `test_timeout` checks the native 1/5-second selection;
`test_capture_host.py` checks the runner's 6/10-second selection while keeping
its process termination scoped to the owned PID. These are host-side tests,
not proof that EOF propagates through every Android/ADB transport.
The fixed lifecycle marker `video_telemetry_disconnect=peer_eof` requires a
zero-byte read in the Android observer. The observer-disabled error and
unexpected-data markers do not claim EOF or initiate shutdown. The fixture
runner retains only those exact allowlisted marker values, not arbitrary
device output.

The B06/B09 report matches only unique same-session/epoch/PTS samples.
Host/Android clocks must not be directly subtracted without calibration.
Fixture results cannot satisfy M1 or prove overhead. Compare with both
telemetry flags omitted on actual hardware before accepting the metrics.
