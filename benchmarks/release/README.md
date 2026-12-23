# Candidate checks (R01–R09), Windows x64

[Gate status and exact results](../../docs/reports/R01-R09-local-candidate.md) ·
[plan](../../docs/06-release.md) · [soak tooling](../soak/README.md).
A local unsigned ZIP is a test candidate, not permission to publish.

## R05: schedule measurements only

`plan_abf.py` runs **no binary**, talks to **no device** and does not change the
network. It refuses mismatched stock binaries or an extracted candidate that
differs from the named ZIP. The archive checksum passed on the command line
must match the candidate recorded in the release report; a checksum is not
a signature. An upstream or native binary with the same version banner is
not an acceptable substitute. Example from the repo root, after verifying
the report digest, extracting the ZIP and locating the original B02 binary:

```powershell
$base = Join-Path $HOME 'scrcpy-benchmark-toolchain/baseline-ac19d5fc'
python -B benchmarks/release/plan_abf.py $candidateZip $extractedRoot "$base/build-perf/app/scrcpy.exe" "$base/server-prebuilt-v5.2" --zip-sha256 $approvedZipSha --out plan.json
```

The 35 pairs are 5 repeats in each of USB A, LAN B and **five separate F
conditions** (10/30 ms jitter, 1/3% loss, 6 Mbps). The output is a plan for
*one device alias and codec*, not a measurement or instruction to start.
Change the common codec only as a separate documented run; do not pool.
All profiles here use video only, fixed bitrate, identical scene and known
5.2-compatible flags. Test adaptive separately; never enable it on one arm
of a baseline comparison. A and B mean transport cases, not product names.
`stock` and `candidate` label the two arms.

When a human approves hardware testing, isolate the LAN before F and restore
the original configuration afterwards. Start with a short smoke; agree on timing
before any long runs. Verify synthetic content and serial selection privately;
do not store the real serial or raw phone logs. For each arm record separately
the actual decoder, codec, input-to-display evidence (when available),
frame-interval p95/p99, dropped frames, image quality, CPU/GPU/RAM, and any
failure. Use the [M1 thresholds](../../docs/01-benchmark.md). Do not silently
substitute historical B07 observations, a different binary or USB for F.

## Focused offline checks

```powershell
python -B -m unittest discover -s benchmarks/release -p test_plan_abf.py -v
python -B -m unittest discover -s benchmarks/soak -v
```

Use the release report for the exact local rollback harness and PR workflow.
No actual hardware, release publication, tag or signing operation is required
by these offline checks.
