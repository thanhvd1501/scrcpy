"""Build a per-user, offline Studio installer from the local x64 builds."""
from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

SOURCE = Path(__file__).resolve().parent
ROOT = SOURCE.parents[1]
WORK = ROOT / "build-studio-setup"
BASE = "scrcpy-win64-5.2-local-candidate"
BASE_ZIP = ROOT / "release/local/out" / (BASE + ".zip")
BASE_SHA256 = "e308b46ba578464faf9252a52bde2602e2af8545e6b21f52f3f0dd6a41e76834"
FFMPEG = "mingw-w64-ucrt-x86_64-ffmpeg-9.1-3-any.pkg.tar.zst"
FFMPEG_SHA256 = "bab3d20a1fe44f160fc6bf270e393c71857f486b7b341b3398003a5c8e781df5"
NAME = "scrcpy-Studio-5.2-Windows-x64-Setup.exe"


def sha(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def check(path: Path, expected: str) -> None:
    if sha(path) != expected:
        raise ValueError(f"Unexpected runtime input: {path}")


def stage_runtime(stage: Path, args: argparse.Namespace) -> None:
    # Take only the runtime from the previous archive, never its old programs,
    # profiles, manifests or launch scripts.
    archive = args.runtime_zip or BASE_ZIP
    expected = (archive.with_suffix(".zip.sha256").read_text("ascii").split()[0]
                if args.runtime_zip else BASE_SHA256)
    check(archive, expected)
    with zipfile.ZipFile(archive) as z:
        for item in z.infolist():
            rel = Path(item.filename).relative_to(BASE)
            if item.is_dir() or ".." in rel.parts:
                continue
            if not (rel.suffix.lower() == ".dll" or rel.parts[0] in {"qml", "licenses"}
                    or rel.name in {"qt.conf", "adb.exe", "LICENSE.txt", "scrcpy.png", "disconnected.png"}):
                continue
            dest = stage / rel
            dest.parent.mkdir(exist_ok=True, parents=True)
            with z.open(item) as src, dest.open("xb") as out:
                shutil.copyfileobj(src, out)

    # Fresh builds already include the matching swscale dependency via objdump.
    if not args.runtime_zip:
        add_legacy_swscale(stage, args.ffmpeg)
    if args.adb_notice:
        shutil.copy2(args.adb_notice, stage / "licenses/Android-platform-tools-NOTICE.txt")
    finish_stage(stage, args)


def add_legacy_swscale(stage: Path, archive: Path) -> None:
    check(archive, FFMPEG_SHA256)
    with tempfile.TemporaryDirectory(dir=WORK) as temp:
        libs = ["avcodec-63.dll", "avformat-63.dll", "avutil-61.dll", "swresample-7.dll"]
        scale = "swscale-10.dll"
        subprocess.run(["tar.exe", "-xf", archive, "-C", temp,
                        *("ucrt64/bin/" + n for n in libs + [scale])], check=True)
        ff = Path(temp) / "ucrt64/bin"
        for lib in libs:
            check(ff / lib, sha(stage / lib))
        shutil.copy2(ff / scale, stage)


def finish_stage(stage: Path, args: argparse.Namespace) -> None:
    for dll in ("Qt6Core.dll", "Qt6Quick.dll", "Qt6QuickControls2.dll"):
        check(args.qt / "bin" / dll, sha(stage / dll))
    controls = Path("qml/QtQuick/Controls")
    for file in ("qmldir", "qtquickcontrols2plugin.dll", "plugins.qmltypes"):
        shutil.copy2(args.qt / "share/qt6" / controls / file, stage / controls)
    for dll in ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"):
        shutil.copy2(args.crt / dll, stage)
    for src in (args.ui / "scrcpy-studio.exe", args.ui / "scrcpy-dashboard-demo.exe",
                args.manager, args.worker, args.native / "scrcpy.exe", args.native / "scrcpy-server"):
        shutil.copy2(src, stage)
    with zipfile.ZipFile(stage / "scrcpy-server") as server:
        if "classes.dex" not in server.namelist() or server.testzip() is not None:
            raise ValueError("Invalid Android server")
    shutil.copy2(SOURCE / "HUONG-DAN.txt", stage)
    files = sorted(p for p in stage.rglob("*") if p.is_file())
    (stage / "SHA256SUMS.txt").write_text("".join(
        f"{sha(p)}  {p.relative_to(stage).as_posix()}\n" for p in files), encoding="utf-8")


def write_uninstall(stage: Path, target: Path) -> None:
    # Remove packaged files only. Never recursively delete the install directory.
    entries = sorted(stage.rglob("*"), key=lambda p: len(p.parts), reverse=True)
    with target.open("w", encoding="utf-8-sig") as f:
        for path in entries:
            cmd = "RMDir" if path.is_dir() else "Delete"
            f.write(f'{cmd} "$INSTDIR\\{path.relative_to(stage)}"\n')


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime-zip", type=Path, help="Fresh release/local/package.py output with checksum")
    parser.add_argument("--adb-notice", type=Path)
    parser.add_argument("--ui", type=Path, default=WORK / "ui")
    parser.add_argument("--qt", type=Path, default=WORK / "toolchain/ucrt64")
    parser.add_argument("--native", type=Path, default=ROOT / "build-ocr-multilingual-native/app")
    parser.add_argument("--manager", type=Path, default=ROOT / "build-ui-ocr-multilingual/scrcpy-session.exe")
    parser.add_argument("--worker", type=Path, default=ROOT / "build-ocr-worker/scrcpy-ocr-worker.exe")
    parser.add_argument("--ffmpeg", type=Path, default=WORK / "deps" / FFMPEG)
    parser.add_argument("--crt", type=Path, default=Path(os.environ["ProgramFiles"]) /
                        "Microsoft Visual Studio/2022/Community/VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.CRT")
    parser.add_argument("--nsis", type=Path, default=Path.home() / "AppData/Local/tauri/NSIS-3.13/makensis.exe")
    parser.add_argument("--out", type=Path, default=ROOT / "release/output")
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    WORK.mkdir(exist_ok=True)
    dest = args.out.resolve() / NAME
    with tempfile.TemporaryDirectory(dir=WORK) as tmp:
        stage = Path(tmp) / "app"
        stage.mkdir()
        stage_runtime(stage, args)
        uninstall = Path(tmp) / "remove.nsh"
        write_uninstall(stage, uninstall)
        output = Path(tmp) / NAME
        subprocess.run([args.nsis, "/V2", "/INPUTCHARSET", "UTF8", f"/DSTAGE={stage}",
                        f"/DREMOVE_LIST={uninstall}", f"/DOUTPUT={output}",
                        SOURCE / "studio.nsi"], check=True)
        output.replace(dest)
    checksum = sha(dest)
    dest.with_suffix(".exe.sha256").write_text(f"{checksum}  {dest.name}\n", encoding="ascii")
    print(f"{dest}\n{dest.stat().st_size:,} bytes, SHA256 {checksum}")


if __name__ == "__main__":
    main()
