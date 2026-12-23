"""Read-only readiness check for an explicitly selected synthetic video workload."""

import argparse
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "fixture"))
from benchmark_transport import CaptureTransport, FIXTURE_PATH


FIXTURE = FIXTURE_PATH
PROCESS_COUNT_COMMAND = (
    "$ErrorActionPreference='Stop'; "
    "@(Get-Process | Where-Object {$_.ProcessName -ieq 'scrcpy'}).Count"
)
TIMEOUT_SECONDS = 10


def run(argv):
    """Capture output without exposing phone identifiers or raw dumps."""
    try:
        result = subprocess.run(
            argv, capture_output=True, encoding="utf-8", errors="replace",
            timeout=TIMEOUT_SECONDS, check=False,
        )
    except (OSError, subprocess.SubprocessError):
        return None, ""
    return result.returncode, result.stdout


def awake(power):
    values = re.findall(r"(?m)^\s*mWakefulness=([^\s]+)\s*$", power)
    # Android may also print a numeric wakefulness value in a nested hardware
    # detail. Only the named Power Manager state is authoritative here.
    named = [value for value in values if not re.fullmatch(r"[0-9]+", value)]
    return named == ["Awake"]


def keyguard_unlocked(policy):
    lines = policy.expandtabs(8).splitlines()
    headers = [
        idx for idx, line in enumerate(lines)
        if re.fullmatch(r"\s*KeyguardServiceDelegate:?\s*", line)
    ]
    if len(headers) != 1:
        return False
    index = headers[0]
    indent = len(lines[index]) - len(lines[index].lstrip())
    section = []
    for line in lines[index + 1:]:
        if not line.strip():
            continue
        if len(line) - len(line.lstrip()) <= indent:
            break
        section.append(line)
    nested = "\n".join(section)
    showing = re.findall(r"(?m)^\s*showing=(\S+)\s*$", nested)
    restricted = re.findall(r"(?m)^\s*inputRestricted=(\S+)\s*$", nested)
    return showing == ["false"] and restricted == ["false"]


def preflight(adb, runner=run, *, transport=None):
    """Return (ready, public status). All uncertainty blocks readiness."""
    if transport is None:
        transport = CaptureTransport("A")
    if not isinstance(transport, CaptureTransport):
        raise ValueError("explicit benchmark transport required")
    process_rc, count = runner([
        "powershell.exe", "-NoProfile", "-NonInteractive", "-Command",
        PROCESS_COUNT_COMMAND,
    ])
    if process_rc != 0 or not re.fullmatch(r"[0-9]+", count.strip()):
        return False, "BLOCKED: cannot verify existing scrcpy processes."
    if int(count.strip()) != 0:
        return False, "BLOCKED: scrcpy is already active; close it yourself."

    def selected(*args):
        return runner(transport.adb_argv(adb, *args))

    state_rc, state = selected("get-state")
    if state_rc != 0 or state.strip() != "device":
        if transport.is_lan:
            return False, "BLOCKED: the explicit LAN endpoint must already be authorized and connected."
        return False, "BLOCKED: exactly one authorized USB device is required."

    power_rc, power = selected("shell", "dumpsys", "power")
    if power_rc != 0 or not awake(power):
        return False, "BLOCKED: phone wakefulness is not confirmed Awake."

    policy_rc, policy = selected("shell", "dumpsys", "window", "policy")
    if policy_rc != 0 or not keyguard_unlocked(policy):
        return False, "BLOCKED: phone unlocked/keyguard state is not confirmed."

    file_rc, _ = selected("shell", "test", "-f", FIXTURE)
    if file_rc != 0:
        return False, "BLOCKED: the named synthetic video fixture is not confirmed."

    selected_name = "explicit LAN device" if transport.is_lan else "USB device"
    return True, (f"READY: {selected_name} awake and unlocked, known fixture present, "
                  "no existing scrcpy process. Confirm synthetic video is "
                  "visible before benchmarking.")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", required=True, help="Path to adb.exe")
    parser.add_argument("--case", choices=("A", "B"), default="A")
    parser.add_argument("--lan-endpoint", help="B only: exact already-authorized private IPv4:port ADB serial")
    args = parser.parse_args(argv)
    try:
        transport = CaptureTransport(args.case, args.lan_endpoint)
    except ValueError as e:
        parser.error(str(e))
    ready, message = preflight(args.adb, transport=transport)
    print(message)
    return 0 if ready else 1


if __name__ == "__main__":
    sys.exit(main())
