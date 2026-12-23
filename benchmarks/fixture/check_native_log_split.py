"""Check actual client stream routing without contacting ADB or an Android."""

import argparse
import os
from pathlib import Path
import subprocess


ENV_NAME = "SCRCPY_BENCHMARK_SPLIT_LOGS"
INFO = "INFO: No video playback, no recording, no V4L2 sink: video disabled"
ERROR = "ERROR: No video, no audio, no control, no OTG: nothing to do"


def probe(exe, bin_dir, mode):
    env = os.environ.copy()
    if mode is None:
        env.pop(ENV_NAME, None)
    else:
        env[ENV_NAME] = mode
    env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
    # Invalid configuration: argument processing emits INFO and ERROR and
    # must return before any ADB command or device interaction.
    result = subprocess.run(
        [str(exe), "--no-playback", "--no-control", "--pause-on-exit=false"],
        env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, encoding="utf-8", errors="replace",
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=10,
    )
    if result.returncode != 1:
        raise AssertionError("expected pre-ADB argument rejection")
    if mode == "1":
        if result.stdout or INFO not in result.stderr or ERROR not in result.stderr or "scrcpy " not in result.stderr:
            raise AssertionError("benchmark native log routing failed")
    else:
        if (INFO not in result.stdout or ERROR not in result.stderr
                or "scrcpy " not in result.stdout or INFO in result.stderr):
            raise AssertionError("default native log routing changed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--bin-dir", required=True, type=Path, help="client runtime DLL directory")
    args = parser.parse_args()
    for mode in (None, "0", "invalid", "1"):
        probe(args.exe.resolve(), args.bin_dir.resolve(), mode)
        print(f"split mode={mode if mode is not None else 'unset'}: passed")


if __name__ == "__main__":
    main()
