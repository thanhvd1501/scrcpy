# Case B — same-LAN video benchmark (opt-in)

Case B changes **only transport** relative to case A. It uses the same
150-second hash-pinned synthetic clip and player markers, H.264, 60 FPS
limit, 1920 maximum size, 12 Mbps, zero video buffer, hardware decoder
auto, no audio/control/power-on. It requires the same pinned locally
rebuilt Android source server and host client as the compared USB A run.
This is not an overhead A/B or network-impairment experiment.

## Operator prerequisites

Do not run case B until the operator separately authorizes a same-LAN run.
The same test phone must be unlocked, awake, have the known synthetic
fixture and Chrome, and already be connected to the selected ADB server
through an operator-paired and authorized wireless-debugging endpoint on
the same trusted LAN. The operator supplies that exact current ADB serial
as a private RFC1918 IPv4 address and port. No automatic pairing,
connection, discovery, USB fallback, wireless-debugging setting change,
or network probing is performed by this driver. An mDNS-only serial,
public IPv4 address, hostname or missing endpoint is refused instead of
trying another device.

Use the same artifact paths and SHA-256 as A; choose a new output directory.
Example for the existing Windows environment, with the variables `$adb`,
`$exe`, `$server`, `$ucrt` and `$fixture` set to those exact files:

```powershell
# Keep the endpoint out of the command history and benchmark artifacts.
# The value must be supplied by the operator (never inferred from other devices).
$endpoint = Read-Host 'Exact already-authorized LAN ADB endpoint (IPv4:port)'
$pin = (Get-FileHash -Algorithm SHA256 -LiteralPath $server).Hash.ToLowerInvariant()
$out = Join-Path 'build-perf/benchmarks' ('paired-lan-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
python -B benchmarks/preflight/video_only.py --adb $adb --case B --lan-endpoint $endpoint
# Continue only if preflight reports READY and the operator consents.
python -B -u benchmarks/fixture/run_host_video.py --case B --lan-endpoint $endpoint --adb $adb --exe $exe --server $server --bin-dir $ucrt --clip $fixture --source-server-sha256 $pin --out $out --runs 5
```

The endpoint is passed only to the exact ADB/scrcpy `-s` selector at
execution; it may be visible transiently in local process command lines.
The output manifests redact it. Every preflight, reverse mapping setup,
opening of the synthetic page, source-server session and reverse cleanup
uses that exact selector. The clip is served by the existing private
loopback-only HTTP listener and loaded before the measured playback.
The reverse mapping is created with `--no-rebind` on a randomized port
and only that successfully created mapping is removed; no ADB connection
is disconnected by the benchmark. If authorization, target readiness,
reverse support or cleanup cannot be verified, report the blocker rather
than retrying against a different device. A dropped LAN connection must
be handled by the operator, not silently reconnected.

## Interpretation

Run outputs are named `paired-lan-01.*` through `paired-lan-05.*`.
The capture manifest records `transport: lan`, `lan_case: B`, the
redacted selector and source/host/clip hashes. Reports retain the existing
player markers and paired telemetry. A valid run needs complete traces
with zero telemetry loss and clean process exit; the only accepted
Android terminal write error is the existing strict proof that the
expected peer-EOF write falls outside the measured window. This proof
is recorded explicitly in the manifest. Incomplete artifacts are not
silently promoted to results. The host-only USB summary tool does not
aggregate these paired LAN reports.

Compare all five valid repeats to the five A runs only if the actual
codec/encoder/decoder, resolution, renderer, binaries and clip identity
match (except transport). Record actual LAN conditions separately; the
driver does not infer bandwidth, interference, input-to-display latency
or clock synchronization from the endpoint. Browser marker arrivals
include transport jitter, and are not Android physical presentation
timestamps. Unit tests exercise transport selection with mocked ADB and
processes only; actual same-LAN behavior remains to be verified after
operator approval.

Offline checks:

```powershell
python -B -m unittest discover -s benchmarks/fixture -p test_benchmark_transport.py -v
python -B -m unittest discover -s benchmarks/preflight -v
```
