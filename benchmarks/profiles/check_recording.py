"""Round-trip generated H.264 through scrcpy's recorder while preview stalls."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def check(exe):
    with tempfile.TemporaryDirectory(prefix="scrcpy-v05-") as tmp:
        src, out = (Path(tmp) / n for n in ("motion.h264", "recording.mp4"))
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                        "testsrc2=size=96x64:rate=10", "-frames:v", "12", "-an",
                        "-c:v", "libx264", "-threads", "1", "-bf", "0", "-g", "6",
                        "-f", "h264", str(src)], check=True)
        subprocess.run([str(exe.resolve(strict=True)), "--record-fixture", str(src), str(out)],
                       check=True, timeout=30)
        def frames(path):
            data = subprocess.check_output(["ffmpeg", "-nostdin", "-v", "error", "-i",
                                            str(path), "-map", "0:v:0", "-fps_mode",
                                            "passthrough", "-f", "framehash", "-"])
            return [s.split(b",")[-1].strip() for s in data.splitlines()
                    if s and not s.startswith(b"#")]
        meta = json.loads(subprocess.check_output(["ffprobe", "-v", "error",
                          "-show_streams", "-of", "json", str(out)]))["streams"]
        source, result = frames(src), frames(out)
        if (len(source) != 12 or source != result or len(meta) != 1
                or meta[0]["codec_name"] != "h264" or (meta[0]["width"], meta[0]["height"]) != (96, 64)
                or abs(float(meta[0]["duration"]) - 1.2) > .001):
            raise RuntimeError("recorded pixels, timeline or stream layout changed")
        print("PASS: 12/12 decoded frame SHA-256 hashes match; H.264 96x64, 1.200 s; no audio")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test_exe", type=Path)
    check(parser.parse_args().test_exe)
