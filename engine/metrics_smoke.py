"""Smoke-test measured native codec/FPS through manager using local synthetic H264.
No actual ADB or phone; fixture processes launched from exact arguments only.
"""
import argparse
import json
import os
from pathlib import Path
from queue import Queue
import subprocess
import tempfile
import threading
import time


def run(manager, native, ffmpeg):
    repo = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="session-metrics-") as directory:
        root = Path(directory)
        adb = root / ("fixture.exe" if os.name == "nt" else "fixture")
        subprocess.run(["rustc", "--edition", "2021", str(repo/"../benchmarks/sessions/fixture_peer.rs"),
                        "-o", str(adb)], check=True)
        (root/"devices").write_text((repo/"fixtures/adb.txt").read_text())
        clip = root/"fixture.h264"
        subprocess.run([ffmpeg, "-v", "error", "-f", "lavfi", "-i",
                        "testsrc2=size=96x64:rate=10", "-frames:v", "12", "-an", "-c:v", "libx264",
                        "-pix_fmt", "yuv420p", "-bf", "0", "-threads", "1", "-g", "6", "-f", "h264",
                        str(clip)], check=True)
        profile = root/"profile.json"
        profile.write_text(json.dumps({"version":1, "binary":str(native),
                                       "record_dir":str(root), "codec":"h265"}))
        env = dict(os.environ, SCRCPY_TEST_ROOT=str(root),
                   SCRCPY_ICON_DIR=str(repo.parent/"app/data"),
                   SCRCPY_TEST_RECORD_FIXTURE=str(clip))
        proc = subprocess.Popen([str(manager), "serve", str(profile), str(adb)],
                                env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        q = Queue()
        reader = threading.Thread(target=lambda: [q.put(json.loads(l)) for l in proc.stdout],
                                  daemon=True)
        reader.start()
        def send(kind, request, **fields):
            proc.stdin.write(json.dumps(dict(version=1, session_id="desk",
                                             request_id=str(request), type=kind, **fields)) + "\n")
            proc.stdin.flush()
        def wait(predicate):
            deadline = time.monotonic()+5
            while time.monotonic() < deadline:
                e = q.get(timeout=max(.01,deadline-time.monotonic()))
                if e["type"] == "error":
                    raise AssertionError(e)
                if predicate(e):
                    return e
            raise AssertionError("event timeout")
        try:
            send("start", 1, serial="usb01", record=True)
            initial = wait(lambda x: x.get("state") == "streaming")
            gen = initial["generation"]
            # Profile requests HEVC but native fixture opens actual H.264.
            # Only a measurement from the decoder may report H.264.
            reports = []
            for i in range(2,10):
                send("get_metrics", i)
                e = wait(lambda x: x["type"]=="metrics" and x["request_id"]==str(i))
                assert e["generation"]==gen
                reports.append(e)
                if e["codec_actual"]=="h264" and e["fps_actual"] is not None and e["fps_actual"]>0:
                    break
                time.sleep(.15)
            else:
                raise AssertionError(reports)
            assert e["fps_actual"] < 20 and e["sample_age_ms"] <= 2000, e
            measured = e["fps_actual"]
            for i in range(10,20):
                send("get_metrics", i)
                e = wait(lambda x: x["type"]=="metrics" and x["request_id"]==str(i))
                if e["codec_actual"]=="h264" and e["fps_actual"]==0:
                    break
                time.sleep(.15)
            else:
                raise AssertionError("static zero FPS missing")
            send("stop", 20)
            wait(lambda x: x.get("state")=="idle")
            send("get_metrics",21)
            idle=wait(lambda x:x["type"]=="metrics")
            assert idle["codec_actual"] is None and idle["fps_actual"] is None
            print(f"PASS: actual H.264 vs requested HEVC; presented {measured:.2f} FPS (single frame in 500ms); static 0; stopped null")
        finally:
            proc.stdin.close()
            proc.wait(timeout=8)
            reader.join(timeout=2)
if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("manager", type=Path)
    p.add_argument("native", type=Path)
    p.add_argument("--ffmpeg", default="ffmpeg")
    a=p.parse_args()
    run(a.manager.resolve(strict=True), a.native.resolve(strict=True), a.ffmpeg)
