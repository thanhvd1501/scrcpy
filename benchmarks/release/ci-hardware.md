# PR CI and physical validation (R01/R03)

`candidate-ci.yml` is a pull-request-only workflow, using GitHub-hosted runners,
read-only repository permissions and checkout without persisted credentials.
It uses no signing secret, deploy token, upload step, or personal device. The
existing `release.yml` and `session-engine.yml` remain independent and unchanged.
Passing these host checks does **not** approve publishing a release. Qt 6.5+ dashboard validation targets Windows; Linux/macOS CLI and Rust checks remain independent of Qt.

## Automated host coverage

| Job | Platform | Evidence required |
| --- | --- | --- |
| Native CLI | Ubuntu 24.04, macOS latest | Fresh Meson debug with native diagnostic probe and all tests; fresh optimized LTO build with probe off; `--version`/`--help` |
| Native CLI | Windows x64/UCRT64 | Same native test/build sequence, real Windows executable |
| Android JVM | Ubuntu 24.04/JDK 21 | Exact platform 37.2 and tools 37.0.0; Gradle wrapper unit tests, debug APK, unsigned release APK checksum |
| Rust manager | Linux/macOS/Windows | Locked Cargo fmt/clippy/test/release build; local fake-peer integration on Windows and Linux |
| Qt dashboard | Windows x64/UCRT64 | Rust release manager, independent Qt debug build, offscreen CTest including fixture demo, independent Qt release build |
| Trace/policy tools | Ubuntu 24.04 | Python trace/policy/soak-summary/A-B-F plan unit tests, synthetic data only |

The workflow uses the SDK licenses already provisioned on the hosted image; it
fails if the required SDK version is unavailable or terms are not already
accepted there. It neither accepts new terms on a user's machine nor modifies
that machine. ADB hardware tests do not run automatically, including for a
pull request from a trusted branch. No self-hosted runner is selected.

The native entrypoint is `bash benchmarks/release/ci-native.sh` on a shell with
Meson, Ninja, SDL3, FFmpeg, libusb and platform-specific development packages.
The two build directories are isolated from existing local build/release paths.
Assertions/test executables are retained in the debug build; the release build
has normal release optimization and decoder probe disabled. A test pass here is
functional evidence only, not a USB or LAN performance measurement.

Run syntax/structure checks locally (no runner or phone required):

```sh
bash -n benchmarks/release/ci-native.sh
actionlint .github/workflows/candidate-ci.yml
```

The recipe is not a claim that all runner toolchains successfully executed.
Record CI URLs/commit/actual job outcomes after a separately authorized push or
PR. Do not publish any binaries from this workflow.

## Physical validation is a separate manual, authorized lab task

Do not start these cases as a consequence of a PR or an ordinary CI run. Use a
spare/explicitly approved device, synthetic moving test content (including text
for visibility), a dedicated test folder and an authorized lab LAN. Before
starting, verify consent for the device, audio and each disruptive experiment.
Do not inspect personal screens, collect notifications, accounts, media or
input, change personal router settings, reconfigure a phone automatically,
terminate unrelated processes, fill a live disk or use a shared USB service as
an experimental target. Keep raw captures local; copy only reviewed and redacted
aggregate metrics to reports. The table below is a procedure and **not results**.

| Case ID | Separate test | Required record |
| --- | --- | --- |
| HW-01 | Windows dedicated lab machines (Intel/NVIDIA/AMD when available) plus software decode | GPU model family, driver version, requested/actual decode, color/resize checks, fallback result |
| HW-02 | Authorized Android supported low-version/60/120 Hz/without HEVC | Android API/model class (no serial), requested and actual codec/FPS, H.264 escape path |
| HW-03 | 24h controlled soak; 72h final candidate only with explicit approval | Minute samples RAM/VRAM/CPU/handles/thermal, first stable and final-hour medians, shutdown and resource recovery |
| HW-04 | Deliberate USB disconnect or controlled lab Wi-Fi limit, sleep/wake | Time to reconnect, exact pseudonymous device, retry cap/cancel, no owned-process leaks |
| HW-05 | 1/2/4 authorized fixture devices; disconnect one while active | Which pseudonymous session stopped, others unaffected, no misrouted input; audio only if verified/authorized |
| HW-06 | Recording orientation, disconnect, bounded disposable test-volume exhaustion | Expected and actual file outcome, new take per retry, finalized containers decode; never overwrite a previous recording |
| HW-07 | Mismatched client/server versions with isolated old pair | Exact pair hashes and error, retries bounded |
| HW-08 | CLI fixed rate, no control, audio-only (if endpoint available), software decoder, desktop inactive | Actual exit/result, fallback runs with Qt/Rust absent |
| HW-09 | Final portable package on clean Windows without SDK or build tools | ZIP/file SHA-256, versions, dependencies, headless CLI, binary path and matched server; real session only if separately approved |

For network shaper details use `../network/README.md` and for soak use the
release plan. No LAN threshold or USB physical result may be inferred from a
synthetic host test. Stop before a destructive or unapproved condition. A
blocked case stays BLOCKED/NOT RUN; do not substitute a shortened run for a
24/72-hour gate.

### Record one row per physical attempt (copy and fill)

```text
Case ID: HW-__
Date/time (UTC):
Tester authorization and scope: confirmed / not obtained / excluded
Commit + working tree patch ID or candidate manifest ID:
Client / server / package SHA-256:
Host OS version/architecture; compiler/dependency versions:
GPU/driver model family; Android API, encoder class, refresh rate:
Pseudonymous device label (D1/D2/...):
Workload ID (synthetic clip only), exact CLI settings (replace serial/path):
Duration; repetitions; valid/missing samples:
RAM/VRAM/handles/CPU/temperature (aggregates, units):
FPS/p95/stalls; A/V if authorized; visual quality/fallback:
Recording integrity + shutdown state:
Verdict: PASS / FAIL / BLOCKED / NOT RUN
Local raw capture location (do not publish):
Redacted evidence path or digest; unresolved limitations:
```

Redact serials, IPs, usernames, paths containing personal identifiers, screen
content, credentials and any real audio before sharing the reviewed aggregate.
Keep the authorization and private path records local. No secret-bearing CI
artifact upload or public raw log is needed.
