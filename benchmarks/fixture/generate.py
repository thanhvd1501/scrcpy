"""Build a synthetic phone workload: 30s warm-up, 110s motion, 10s static."""

import argparse
import json
import shutil
import subprocess
import tempfile
from pathlib import Path


def run(ffmpeg, args, cwd):
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin",
                    *args], check=True, cwd=cwd)


def generate(ffmpeg, font, output, fps):
    # Constant frame cadence, bounded 10-second encoding units. Repeated
    # segments are concatenated without lossy re-encoding. No external media.
    with tempfile.TemporaryDirectory(prefix="scrcpy-fixture-") as directory:
        cwd = Path(directory)
        shutil.copyfile(font, cwd / "font.ttf")
        level = "5.1" if fps == 120 else "4.2"
        common = ["-an", "-c:v", "libx264", "-preset", "ultrafast", "-crf", "22",
                  "-maxrate", "2600k", "-bufsize", "5200k", "-threads", "4",
                  "-pix_fmt", "yuv420p", "-profile:v", "baseline", "-level", level,
                  "-g", str(fps * 2), "-sc_threshold", "0", "-bf", "0",
                  "-video_track_timescale", "120000"]
        base = f"color=c=0x172638:s=1280x720:r={fps}:d=10"
        card = f"color=c=0x5185a3:s=280x120:r={fps}:d=10"
        for phase, filename in [("WARMUP", "warm.mp4"), ("ACTIVE", "move.mp4")]:
            # Slow, smooth trajectories (no flash), sharp grid/edges and
            # scrolling small glyphs for compression and text-detail tests.
            graph = (
                "[0:v]drawgrid=w=80:h=80:t=1:c=0x68859a@0.35,"
                "drawbox=x=84:y=184:w=1112:h=300:c=0x7496af:t=2[b];"
                "[1:v]drawgrid=w=20:h=20:t=1:c=white@0.32,"
                "drawtext=fontfile=font.ttf:text='AaBb 0123456789':"
                "fontsize=16:fontcolor=white:x=20:y=42[c];"
                "[b][c]overlay=x='100+788*(1+sin(2*PI*t/5))/2':"
                "y='206+106*(1+cos(2*PI*t/10))/2',"
                f"drawtext=fontfile=font.ttf:text='SCRCPY - SYNTHETIC / {phase}':"
                "fontsize=36:fontcolor=0xaed5ea:x=84:y=48,"
                "drawtext=fontfile=font.ttf:text='Motion / fine lines / text contrast':"
                "fontsize=22:fontcolor=white:x=84:y=109,"
                "drawtext=fontfile=font.ttf:text='001  ABC xyz  123  resolution  456':"
                "fontsize=18:fontcolor=0xe5edf7:x='90+610*(1+sin(2*PI*t/10))/2':y=530,"
                "drawtext=fontfile=font.ttf:text='BENCHMARK ONLY - NO PERSONAL CONTENT':"
                "fontsize=18:fontcolor=0xaed5ea:x=84:y=650"
            )
            run(ffmpeg, ["-f", "lavfi", "-i", base, "-f", "lavfi", "-i", card,
                           "-filter_complex_threads", "2", "-filter_complex", graph,
                           *common, filename], cwd)
        static = (
            "drawgrid=w=80:h=80:t=1:c=0x68859a@0.35,"
            "drawbox=x=84:y=184:w=1112:h=300:c=0x7496af:t=2,"
            "drawbox=x=480:y=274:w=280:h=120:c=0x5185a3:t=fill,"
            "drawtext=fontfile=font.ttf:text='SCRCPY - SYNTHETIC / STATIC':"
            "fontsize=36:fontcolor=0xaed5ea:x=84:y=48,"
            "drawtext=fontfile=font.ttf:text='Fine lines  ABC xyz  123':"
            "fontsize=20:fontcolor=white:x=94:y=530"
        )
        run(ffmpeg, ["-f", "lavfi", "-i", base, "-vf", static, *common, "static.mp4"], cwd)
        segments = ["warm.mp4"] * 3 + ["move.mp4"] * 11 + ["static.mp4"]
        (cwd / "list.txt").write_text("\n".join(f"file '{name}'" for name in segments),
                                      encoding="ascii")
        # Gentle 440 Hz tone every 10 seconds, quarter-second sine envelope.
        audio = ("aevalsrc=0.035*sin(2*PI*440*t)*"
                 "if(lt(mod(t\\,10)\\,0.25)\\,sin(PI*mod(t\\,10)/0.25)^2\\,0)"
                 ":s=48000:d=150")
        run(ffmpeg, ["-f", "concat", "-safe", "1", "-i", "list.txt",
                      "-f", "lavfi", "-i", audio,
                      "-map", "0:v", "-map", "1:a", "-c:v", "copy",
                      "-c:a", "aac", "-b:a", "96k", "-movflags", "+faststart",
                      "-t", "150", "-n", str(output)], cwd)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--fps", type=int, choices=(60, 120), default=120)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--font", type=Path, required=True,
                        help="Local TrueType font (e.g. Consolas)")
    args = parser.parse_args()
    output = args.output.resolve()
    if output.exists():
        parser.error("output already exists")
    if not args.font.is_file():
        parser.error("font must be an existing local file")
    if output.suffix.lower() != ".mp4":
        parser.error("output must be an MP4")
    generate(args.ffmpeg, args.font.resolve(), output, args.fps)
    print(json.dumps({"output": str(output), "fps": args.fps, "duration_s": 150,
                      "warmup_s": [0, 30], "motion_s": [30, 140],
                      "static_s": [140, 150]}, indent=2))


if __name__ == "__main__":
    main()
