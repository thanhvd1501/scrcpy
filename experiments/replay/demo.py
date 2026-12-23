"""Create a synthetic clip, save its replay with the offline probe, then print the result."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--probe", type=Path, required=True)
    ap.add_argument("--out-dir", type=Path, help="new directory; never reuse existing data")
    args = ap.parse_args()
    ffmpeg, ffprobe = shutil.which("ffmpeg"), shutil.which("ffprobe")
    if not ffmpeg or not ffprobe or not args.probe.is_file():
        ap.exit(1, "Missing a local build of the replay probe, FFmpeg or ffprobe. Run build.cmd first.\n")
    try:
        if args.out_dir:
            folder = args.out_dir.resolve()
            folder.mkdir(exist_ok=False)
        else:
            folder = Path(tempfile.mkdtemp(prefix="scrcpy-replay-demo-"))
        source, result = folder/"synthetic-source.mp4", folder/"replay.mkv"
        # Test patterns and a quiet generated tone only. No capture devices, network or existing media.
        subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-n",
                        "-f", "lavfi", "-i", "testsrc2=size=192x108:rate=8",
                        "-f", "lavfi", "-i", "sine=f=440:r=48000",
                        "-t", "34", "-c:v", "libx264", "-threads:v", "1", "-bf","0",
                        "-preset", "ultrafast", "-x264-params","keyint=16:min-keyint=16:scenecut=0:open-gop=0",
                        "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "64k",
                        "-filter:a", "volume=0.2", os.fspath(source)], check=True)
        subprocess.run([os.fspath(args.probe.resolve()), os.fspath(source), os.fspath(result)], check=True)
        stdout = subprocess.check_output([ffprobe, "-v","error", "-show_entries",
            "stream=codec_name:format=duration", "-of","json", os.fspath(result)])
        parsed = json.loads(stdout)
        available = sorted(s["codec_name"] for s in parsed["streams"])
        duration = float(parsed["format"]["duration"])
        if available != ["aac","h264"] or not 27.0 <= duration <= 30.025:
            raise ValueError(f"unexpected result: codecs={available}, duration={duration}")
        print(f"Offline demo passed: {duration:.3f} seconds, H.264 + AAC.")
        print(f"Replay: {result}")
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        ap.exit(1, f"Demo did not complete: {e}\n")


if __name__ == "__main__":
    main()
