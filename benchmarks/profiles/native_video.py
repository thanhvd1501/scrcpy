"""V01 video-only profiles. Default: print arguments; never connect implicitly."""
import argparse
import json
from pathlib import Path
import subprocess
import sys


PROFILES = {
    "interactive": ("h264", 60, 12),
    "quality": ("h265", 60, 16),
    "high-refresh": ("h264", 120, 24),
}


def arguments(values):
    codec, fps, rate = values
    return ["--no-audio", "--no-control", "--video-buffer=0", "--max-size=1920",
            "--hwdec=auto", f"--video-codec={codec}", f"--max-fps={fps}",
            f"--video-bit-rate={rate}M", "--verbosity=debug"]


def comparison(source, target):
    """One changed variable per step; full profiles are NOT A/B experiments."""
    current = list(source)
    yield arguments(current)
    for index, value in enumerate(target):
        if current[index] != value:
            current[index] = value
            yield arguments(current)


def encoder_trial(executable, argv, serial, encoder, popen=subprocess.Popen, run=subprocess.run):
    """One opt-in fallback on a known *startup encoder* failure on one device."""
    baseline = [str(executable), *argv, f"--serial={serial}"]
    candidate = [*baseline, f"--video-encoder={encoder}"]
    failure, started = False, False
    codec = next(arg.split("=", 1)[1] for arg in argv if arg.startswith("--video-codec="))
    errors = (f"[server] ERROR: Video encoder '{encoder}' for {codec} not found",
              f"[server] ERROR: Could not create video encoder '{encoder}' for {codec}")
    # No telemetry in this launcher. Relay (do not save) logs; memory is
    # independent of session length. Termination/interrupt is never a retry.
    with popen(candidate, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
               text=True, errors="replace") as child:
        for line in child.stdout:
            print(line, end="", flush=True)
            line = line.strip()
            if line.startswith("[server] DEBUG: Video encoder started:"):
                started = True
            if (line in errors or line == "[server] ERROR: Video encoder startup failed: configuration retries exhausted"
                    or (line.startswith(f'[server] ERROR: Video encoder type for "{encoder}" (')
                        and "does not match codec type" in line)):
                failure = True
        status = child.wait()
    # Only exit 1 is startup failure. Exit 2 denotes a disconnected device.
    if status != 1 or started or not failure:
        return status
    print("Encoder could not start; retrying ONCE with the default encoder on the same device.",
          file=sys.stderr)
    return run(baseline, check=False).returncode


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("profile", choices=PROFILES)
    p.add_argument("--from-profile", choices=PROFILES,
                   help="print a one-variable comparison plan (no execution)")
    p.add_argument("--serial", help="select one exact device (required for an encoder trial)")
    p.add_argument("--try-encoder", metavar="NAME",
                   help="try one encoder, restore default once on startup failure; requires --run and --serial")
    group = p.add_mutually_exclusive_group()
    group.add_argument("--check", type=Path, metavar="SCRCPY",
                       help="exercise the real CLI parser with --version (no device)")
    group.add_argument("--run", type=Path, metavar="SCRCPY",
                       help="start one video-only session using the specified executable")
    args = p.parse_args()
    values = PROFILES[args.profile]
    if args.from_profile:
        if args.check or args.run or args.serial or args.try_encoder:
            p.error("--from-profile is a print-only comparison")
        print(json.dumps(list(comparison(PROFILES[args.from_profile], values)), indent=2))
        return 0
    argv = arguments(values)
    if args.try_encoder is not None:
        if not args.run or not args.serial or not args.try_encoder.strip():
            p.error("--try-encoder requires --run, --serial and a nonempty encoder name")
        return encoder_trial(args.run.resolve(strict=True), argv, args.serial, args.try_encoder)
    if args.serial:
        argv.append(f"--serial={args.serial}")
    if args.check or args.run:
        executable = (args.check or args.run).resolve(strict=True)
        return subprocess.run([str(executable), *argv, *(["--version"] if args.check else [])],
                              check=False).returncode
    print(json.dumps(argv))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
