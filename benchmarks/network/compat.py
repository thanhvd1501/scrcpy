"""Capture the real CLI argv with a fake adb; parse it in two real server builds.

No phone, no ADB daemon and no server deployment. Supply JVM classes produced
from the listed source versions, not a DEX file; Android SDK stubs on classpath.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def check(args):
    exe = args.client.resolve(strict=True)
    server = args.server.resolve(strict=True)
    jdk = args.java_home.resolve(strict=True)/"bin"
    cp = os.pathsep.join(str(p.resolve(strict=True)) for p in (args.classes, args.android_jar))
    with tempfile.TemporaryDirectory(prefix="scrcpy-compat-") as directory:
        root = Path(directory)
        # No fake command may ever delegate to OS adb; client selects only this stub.
        stub = root / ("fixture-adb.exe" if os.name == "nt" else "fixture-adb")
        subprocess.run(["rustc", str(HERE/"fake_adb.rs"), "-o", str(stub)], check=True)
        subprocess.run([str(jdk/"javac"), "-cp", cp, "-d", str(root), str(HERE/"VersionPeer.java")], check=True)
        for mode in ("omitted", "off", "observe", "apply"):
            capture = root / ("args-" + mode)
            env = dict(os.environ, ADB=str(stub), TEST_SCRCPY_ARGV=str(capture),
                       SCRCPY_SERVER_PATH=str(server), SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
            switches = [] if mode == "omitted" else ["--adaptive-bit-rate="+mode]
            proc = subprocess.run([str(exe), "--serial=fixture01", "--no-audio", "--no-control", "--no-video-playback",
                                   "--video-bit-rate=12M", "--record="+str(root/(mode+".mkv")), *switches],
                                  env=env, capture_output=True, timeout=12)
            # A stub ends the server deliberately. The only oracle is captured argv and parser result.
            if proc.returncode != 1 or not capture.exists():
                raise ValueError("client failed before intended fixture boundary: " + (proc.stdout+proc.stderr).decode(errors="replace"))
            argv = capture.read_text(encoding="utf-8").splitlines()
            primary = "5.2" if mode in ("off", "omitted") else "5.2-adb-adaptive-v1"
            if (not argv or argv[0] != primary or "control=false" not in argv or
                    [s for s in argv if s.startswith("adaptive_bit_rate=")] !=
                    ([] if mode in ("off","omitted") else ["adaptive_bit_rate="+mode])):
                raise ValueError("Unexpected captured server argv for " + mode)
            for version, classes in (("new", args.classes), ("old", args.old_classes)):
                classpath = os.pathsep.join(map(str, (root, classes.resolve(strict=True), args.android_jar.resolve(strict=True))))
                peer = subprocess.run([str(jdk/"java"), "-cp", classpath, "VersionPeer", *argv], capture_output=True, text=True)
                reject = version == "old" and mode in ("observe", "apply")
                if peer.returncode != (3 if reject else 0) or (reject and "version" not in peer.stdout.lower()):
                    raise ValueError(f"{version}/{mode}: {peer.stdout} {peer.stderr}")
                print(f"{mode} -> {version}: {'reject (version)' if reject else 'accept'}")
    print("8/8 CLI argv/server compatibility checks passed; no real ADB or phone used.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    for key in ("client", "server", "java-home", "classes", "old-classes", "android-jar"):
        ap.add_argument("--"+key, type=Path, required=True)
    try:
        check(ap.parse_args())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        ap.exit(1, f"error: {error}\n")
