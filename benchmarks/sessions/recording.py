"""Exercise manager -> synthetic native client (real FFmpeg, SDL, recorder) -> soft stop -> readable Matroska. No phone."""
import argparse, json, os, queue, subprocess, tempfile, threading, time
from pathlib import Path

def hashes(file):
    lines=subprocess.check_output(["ffmpeg","-nostdin","-v","error","-i",file,"-map","0:v:0","-fps_mode","passthrough","-f","framehash","-"]).splitlines()
    return [l.split(b",")[-1].strip() for l in lines if l and not l.startswith(b"#")]
def run(manager,client):
    with tempfile.TemporaryDirectory(prefix="scrcpy manager rec ") as d:
        root=Path(d)
        peer=root/("adb fixture.exe" if os.name=="nt" else "adb fixture")
        subprocess.run(["rustc","--edition","2021",str(Path(__file__).with_name("fixture_peer.rs")),"-o",peer],check=True)
        (root/"devices").write_text("List of devices attached\nusb01 device model:Fixture\n")
        src=root/"motion.h264";p=root/"profile.json"
        subprocess.run(["ffmpeg","-nostdin","-v","error","-f","lavfi","-i","testsrc2=size=96x64:rate=10","-frames:v","12","-an","-c:v","libx264","-threads","1","-bf","0","-g","6","-f","h264",src],check=True)
        p.write_text(json.dumps(dict(version=1,binary=str(client),record_dir=d)))
        with subprocess.Popen([manager,"serve",p,peer],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,env=dict(os.environ,SCRCPY_TEST_ROOT=d,SCRCPY_TEST_RECORD_FIXTURE=str(src))) as proc:
            def send(kind,n,**kw):
                proc.stdin.write(json.dumps(dict(version=1,request_id=str(n),session_id="s",type=kind,**kw))+"\n");proc.stdin.flush()
            q=queue.Queue()
            def reader():
                for l in proc.stdout:q.put(json.loads(l))
            t=threading.Thread(target=reader,daemon=True);t.start()
            out=None
            try:
                for attempt in range(2):
                    send("start",attempt*2+1,serial="usb01",record=True)
                    deadline=time.monotonic()+10
                    while True:
                        ev=q.get(timeout=max(0.01,deadline-time.monotonic()))
                        if ev["type"]=="recording":new=Path(ev["path"])
                        if ev.get("state")=="streaming":break
                        if ev["type"]=="error":raise AssertionError(ev["code"])
                    if out==new:raise AssertionError("overwrote previous take")
                    out=new;send("stop",attempt*2+2)
                    while True:
                        ev=q.get(timeout=5)
                        if ev["type"]=="error":raise AssertionError(ev["code"])
                        if ev.get("state")=="idle":
                            if ev.get("reason")!="user_stop":raise AssertionError(ev)
                            break
                    info=json.loads(subprocess.check_output(["ffprobe","-v","error","-of","json","-show_format","-show_streams",out]))
                    if "matroska" not in info["format"]["format_name"] or len(info["streams"])!=1 or info["streams"][0]["codec_name"]!="h264":
                        raise AssertionError("unexpected stream")
                    result=hashes(out)
                    if len(result)!=12 or result!=hashes(src):raise AssertionError("frame mismatch")
                print("PASS: 2 separate Matroska files closed via manager stop and real native SDL pipe watcher; both 12/12 decoded frame hashes equal synthetic H.264 input.")
            finally:
                proc.stdin.close();proc.wait(timeout=6);t.join(1)
if __name__=="__main__":
    a=argparse.ArgumentParser();a.add_argument("manager",type=Path);a.add_argument("native_fixture",type=Path)
    opts=a.parse_args();run(opts.manager.resolve(),opts.native_fixture.resolve())

