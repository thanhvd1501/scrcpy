"""Verify an installed Studio with only Windows on PATH and no Android device."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def verify(root: Path) -> None:
    files = set()
    for line in (root / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines():
        digest, relative = line.split("  ", 1)
        target = (root / relative).resolve(strict=True)
        if not target.is_relative_to(root) or target in files:
            raise ValueError(relative)
        with target.open("rb") as f:
            if hashlib.file_digest(f, "sha256").hexdigest() != digest:
                raise ValueError(f"Checksum failed for {relative}")
        files.add(target)
    print(f"Verified {len(files)} installed files", flush=True)
    env = {k: v for k, v in os.environ.items()
           if not k.upper().startswith(("ADB", "ANDROID_", "QML", "QT_", "SCRCPY_"))}
    win = env["SYSTEMROOT"]
    env.update(PATH=win + "\\System32;" + win, QT_QPA_PLATFORM="offscreen",
               QT_QUICK_BACKEND="software", QT_FORCE_STDERR_LOGGING="1")
    with tempfile.TemporaryDirectory(prefix="Studio test ") as tmp:
        env.update(TEMP=tmp, TMP=tmp)

        def run(name, *args):
            p = subprocess.run([str(root / name), *args], cwd=tmp, env=env, capture_output=True,
                               encoding="utf-8", errors="replace", timeout=40)
            if p.returncode or "QQmlComponent: Component is not ready" in p.stderr:
                raise RuntimeError(f"{name} returned {p.returncode:#x}\n{p.stdout}\n{p.stderr[:1500]}")
            print(name, args[0], "OK", flush=True)
            return p.stdout

        if "scrcpy 5.2" not in run("scrcpy.exe", "--version"):
            raise RuntimeError("Wrong native executable")
        run("scrcpy.exe", "--help")
        run("adb.exe", "version")
        run("scrcpy-ocr-worker.exe", "--list-languages")
        run("scrcpy-session.exe", "--help")
        draft, saved = Path(tmp) / "draft.json", Path(tmp) / "saved.json"
        draft.write_text(json.dumps(dict(version=1, binary=str(root / "scrcpy.exe"), record_dir=tmp,
                                         fps=60, bitrate=8000000, codec="h264")), encoding="utf-8")
        run("scrcpy-session.exe", "save-profile", draft, saved)
        spec = json.loads(run("scrcpy-session.exe", "export-args", saved, "fixture-device"))
        if Path(spec["binary"]) != root / "scrcpy.exe" or "--serial=fixture-device" not in spec["args"]:
            raise RuntimeError("Incorrect profile arguments")
        run("scrcpy-studio.exe", "--demo", "--smoke-test")
        tests = Path(__file__).resolve().parents[2] / "app/ocr-worker/test_worker.py"
        subprocess.run([sys.executable, "-B", tests, root / "scrcpy-ocr-worker.exe"],
                       env=env, cwd=tmp, check=True, timeout=60)


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve(strict=True))
