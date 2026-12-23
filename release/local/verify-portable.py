"""Extract and verify only the local portable package, with a scrubbed runtime PATH and no phone."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import zipfile

NAME = "scrcpy-win64-5.2-local-candidate"


def sha(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("new_extract_dir", type=Path)
    p.add_argument("--reuse-verified-extract", action="store_true", help="recheck all files in an existing previously extracted directory")
    args = p.parse_args()
    archive = args.archive.resolve(strict=True)
    out = args.new_extract_dir.resolve()
    sidecar = archive.with_suffix(".zip.sha256").read_text("ascii").split()
    if len(sidecar) != 2 or sidecar[0] != sha(archive) or sidecar[1] != archive.name:
        raise RuntimeError("archive checksum mismatch")
    if args.reuse_verified_extract:
        if not out.is_dir():
            raise RuntimeError("existing extract not found")
    else:
        out.mkdir(parents=True, exist_ok=False)
        with zipfile.ZipFile(archive) as z:
            names = set()
            for info in z.infolist():
                parts = info.filename.split("/")
                if parts[0] != NAME or len(parts) < 2 or any(x in ("", ".", "..") for x in parts) or "\\" in info.filename:
                    raise RuntimeError("invalid archive member")
                target = out.joinpath(*parts)
                if target.drive != out.drive or not target.resolve().is_relative_to(out) or info.filename.casefold() in names:
                    raise RuntimeError("duplicate or unsafe archive member")
                mode = info.external_attr >> 16
                if stat.S_ISLNK(mode):
                    raise RuntimeError("symlink is not permitted")
                names.add(info.filename.casefold())
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, target.open("xb") as dst:
                    shutil.copyfileobj(src, dst)
    root = out / NAME
    checks = {}
    for line in (root / "SHA256SUMS.txt").read_text("utf-8").splitlines():
        value, rel = line.split("  ", 1)
        target = (root / rel).resolve(strict=True)
        if not target.is_relative_to(root) or rel in checks or sha(target) != value:
            raise RuntimeError("file checksum mismatch")
        checks[rel] = value
    files = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
    if files != checks.keys() | {"SHA256SUMS.txt"}:
        raise RuntimeError("checksum inventory mismatch")
    manifest = json.loads((root / "FILES.json").read_text("utf-8"))
    if set(manifest) != files - {"FILES.json", "SHA256SUMS.txt"}:
        raise RuntimeError("file manifest mismatch")
    for rel, item in manifest.items():
        if item["sha256"] != checks[rel] or item["size"] != (root / rel).stat().st_size:
            raise RuntimeError("file manifest inconsistent")
    print(f"Verified {len(files)} files; archive SHA256 {sidecar[0]}", flush=True)

    # Deliberately run outside the package, checkout and toolchain, with OS-only PATH.
    probe = Path(tempfile.mkdtemp(prefix="runtime test work ", dir=out))
    temp = probe / "temp"
    temp.mkdir()
    env = {key.upper(): value for key, value in os.environ.items()}
    for key in list(env):
        if key.upper().startswith(("SCRCPY_", "QT_", "QML", "ANDROID_", "ADB")):
            del env[key]
    env.update(PATH=os.pathsep.join([str(Path(env["SYSTEMROOT"]) / "System32"), env["SYSTEMROOT"]]),
               TEMP=str(temp), TMP=str(temp), QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")

    def call(name: str, argv: list[str], timeout: int = 20) -> str:
        result = subprocess.run([str(root / name), *argv], cwd=probe, env=env,
                                text=True, encoding="utf-8", errors="replace", capture_output=True, timeout=timeout)
        if result.returncode != 0:
            print(result.stdout[-2000:], result.stderr[-2000:], flush=True)
            raise RuntimeError(f"{name} {' '.join(argv[:2])} exit {result.returncode}")
        print(f"{name} {argv[0]} exit 0", flush=True)
        return result.stdout

    version = call("scrcpy.exe", ["--version"])
    if "scrcpy 5.2" not in version:
        raise RuntimeError("wrong native version")
    print("\n".join(x for x in version.splitlines() if x.strip()), flush=True)
    call("scrcpy.exe", ["--help"])
    adb = call("adb.exe", ["version"])
    if "Version 37.0.4-" not in adb:
        raise RuntimeError("wrong ADB runtime")
    call("scrcpy-session.exe", ["--help"])
    draft = probe / "draft.json"
    profile = probe / "profile.json"
    draft.write_text(json.dumps({"version": 1, "binary": str(root / "scrcpy.exe"), "record_dir": str(probe),
                                 "fps": 60, "bitrate": 8000000, "codec": "h264"}), "utf-8")
    call("scrcpy-session.exe", ["save-profile", str(draft), str(profile)])
    spec = json.loads(call("scrcpy-session.exe", ["export-args", str(profile), "fixture-device"]))
    if Path(spec["binary"]) != root / "scrcpy.exe" or "--serial=fixture-device" not in spec["args"]:
        raise RuntimeError("wrong local native export path")
    call("scrcpy-dashboard.exe", ["--demo", "--smoke-test"], 30)
    print("Portable CLI, manager profile/argv and packaged Qt demo smoke PASS; no physical device", flush=True)


if __name__ == "__main__":
    main()
