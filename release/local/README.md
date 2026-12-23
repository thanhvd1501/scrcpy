# Local Windows portable candidate (R06)

This creates a **local test archive only**. Do not upload, sign, tag, publish or
overwrite a previous scrcpy installation. The native/server build is portable;
the optional Qt dashboard opens separate native SDL windows and the Rust
manager owns subprocesses. Default streaming bitrate remains fixed; adaptive
observe/apply stays explicitly opt-in. QUIC/embedded video is not included.

## Reproduce from this checkout

Use the reviewed source-derived **matching** native/server pair (not arbitrary
scrcpy binaries on PATH). C/Rust/Qt build verification is separate. ADB comes
from the locally available 37.0.4 runtime; the Google platform-tools pinned
archive and NOTICE still need verification before redistribution.

In PowerShell, at the checkout root (adapt paths to an equivalent installed
toolchain; no downloads/install are performed here):

```powershell
$qt = "$HOME/scrcpy-benchmark-toolchain/msys64/ucrt64"
$adbDir = "$HOME/Downloads/scrcpy-win64-v5.1/scrcpy-win64-v5.1"
$vc = "$env:ProgramFiles/Microsoft Visual Studio/2022/Community/VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.CRT/vcruntime140.dll"

# Preserve the normal previously tested cargo target; omit developer-home paths
# from the new candidate's compiled Cargo panic-source metadata.
$oldRustFlags = $env:RUSTFLAGS
try {
    $env:RUSTFLAGS = "--remap-path-prefix=$HOME=/build/home"
    cargo build --release --offline --locked --manifest-path engine/Cargo.toml --target-dir "$HOME/scrcpy-benchmark-toolchain/r06-engine-remapped"
    if ($LASTEXITCODE) { throw "Rust candidate build failed" }
} finally {
    $env:RUSTFLAGS = $oldRustFlags
}

python -B release/local/package.py `
  --native build-release-r02/app/scrcpy.exe `
  --server build-release-r02/app/scrcpy-server `
  --manager "$HOME/scrcpy-benchmark-toolchain/r06-engine-remapped/release/scrcpy-session.exe" `
  --dashboard build-ui/scrcpy-dashboard.exe `
  --demo build-ui/scrcpy-dashboard-demo.exe `
  --toolchain $qt --adb-dir $adbDir --vcruntime $vc `
  --cargo-sources "$HOME/.cargo/registry/src"
```

The script requires Python 3.11+ and refuses to overwrite its output. The stage
and ZIP live under ignored `release/local/out/`, or use a new explicit
`--out` directory. A ZIP reproduces byte-for-byte for the same binary inputs,
source, Python/zlib version and toolchain content: sorted entries, normalized
timestamps and permissions. This does not claim independently repeatable
compiler output. Verify the archive hash and per-file checksums first.

## Offline packaging smoke

```powershell
python -B release/local/verify-portable.py release/local/out/scrcpy-win64-5.2-local-candidate.zip "$HOME/scrcpy-benchmark-toolchain/r06-new-extract"
```

Use a new extraction directory. The checker rejects unsafe/duplicate archive
paths, hashes every extracted file, invokes the packaged executable from an
unrelated working directory with Windows-only PATH, and runs
`scrcpy-dashboard.exe --demo --smoke-test` against the bundled Rust manager and
synthetic peer. It never invokes adb devices or opens a phone. It also checks
the Rust saved profile/exported argv points at the packaged native binary.

To launch manually, extract to a fresh folder, open Command Prompt in
`scrcpy-win64-5.2-local-candidate`, and run:

```cmd
scrcpy.exe --version
scrcpy-dashboard.exe --demo
```

For a physical run (not part of this smoke), use an explicit candidate profile
whose binary is the extracted `scrcpy.exe`, and a new recording directory.
Do not silently reuse a stable profile pointing to a different native version.
The native portable executable uses its locally packaged server; remove any
inherited SCRCPY_SERVER_PATH/ADB override for a candidate comparison.

## Inventory limitations

The package manifests own the PE-import closure and Qt QML deploy mapping, with
OS API-set, graphics and device drivers left to Windows. They include exact
component SHA256 hashes, local package versions/SPDX declarations, available
notices, Rust registry lock metadata, and source fingerprint. No developer
absolute paths are written to manifests. This does not provide matching
corresponding source, a legal assessment or distribution entitlement.
This toolchain uses a GPL-3.0-or-later FFmpeg package, which has redistribution
obligations; some dependency-specific notice texts are absent. ADB's original
NOTICE and pinned archive verification and Qt/VC redistribution conditions
also remain open. See the in-archive `licenses/INVENTORY-GAPS.txt`. Do not
publish until these are resolved. A development host with an isolated PATH is
not a clean Windows VM, and this smoke is not hardware/latency acceptance.
