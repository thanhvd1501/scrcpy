"""Real adb enumeration only. No start/stop command, pixels, serial/model in stdout, or recording."""
import argparse, collections, json, subprocess, tempfile
from pathlib import Path

def main():
    ap=argparse.ArgumentParser();ap.add_argument("manager",type=Path);ap.add_argument("client",type=Path);ap.add_argument("adb",type=Path)
    x=ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="scrcpy-list-") as d:
        profile=Path(d)/"profile.json"
        profile.write_text(json.dumps(dict(version=1,binary=str(x.client.resolve()),record_dir=d)),encoding="utf-8")
        r=subprocess.run([x.manager.resolve(),"serve",profile,x.adb.resolve()],input='{"version":1,"request_id":"list","session_id":"","type":"list"}\n',capture_output=True,text=True,encoding="utf-8",timeout=8)
        if r.returncode: raise SystemExit(f"manager failed (exit {r.returncode})")
        found=[e for l in r.stdout.splitlines() if (e:=json.loads(l)).get("request_id")=="list"]
        if len(found)!=1 or found[0]["type"]!="devices":raise SystemExit("list failed: "+str(found[0].get("code") if found else "no reply"))
        states=collections.Counter(x["state"] for x in found[0]["devices"])
        print("Real ADB through manager; counts by state only:",dict(states))
if __name__=="__main__": main()

