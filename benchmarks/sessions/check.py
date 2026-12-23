"""Short black-box checks over the same stdin/stdout interface Qt will use.
The test peer is local-only: no ADB daemon, network or screen access."""
import argparse, json, os, queue, subprocess, tempfile, threading, time
from pathlib import Path

def require(p, msg):
    if not p: raise AssertionError(msg)

def proc_resources(pid):
    if os.name=="nt":
        import ctypes
        from ctypes import wintypes
        k=ctypes.WinDLL("kernel32",use_last_error=True);ps=ctypes.WinDLL("psapi",use_last_error=True)
        class Counters(ctypes.Structure):
            _fields_=[("cb",wintypes.DWORD),("faults",wintypes.DWORD)]+[(k,ctypes.c_size_t) for k in ("peak_ws","ws","a","b","c","d","e","f")]
        k.OpenProcess.restype=wintypes.HANDLE
        h=k.OpenProcess(0x0410,False,pid)
        if not h: return None
        try:
            count=wintypes.DWORD();m=Counters();m.cb=ctypes.sizeof(m)
            if k.GetProcessHandleCount(wintypes.HANDLE(h),ctypes.byref(count)) and ps.GetProcessMemoryInfo(wintypes.HANDLE(h),ctypes.byref(m),m.cb):return (count.value,m.ws)
        finally:k.CloseHandle(wintypes.HANDLE(h))
    else:
        fd=Path(f"/proc/{pid}/fd");stat=Path(f"/proc/{pid}/statm")
        if fd.exists() and stat.exists():return (len(list(fd.iterdir())),int(stat.read_text().split()[1])*os.sysconf("SC_PAGE_SIZE"))
    return None

def run(manager):
    root_repo=Path(__file__).resolve().parents[2]
    with tempfile.TemporaryDirectory(prefix="scrcpy session test ") as tmp:
        root=Path(tmp)
        peer=root/("test peer.exe" if os.name=="nt" else "test peer")
        subprocess.run(["rustc","--edition","2021",str(Path(__file__).with_name("fixture_peer.rs")),"-o",str(peer)],check=True)
        devices=(root_repo/"engine/fixtures/adb.txt").read_text()+"usb05 device model:Twin_Phone\nusb06 device model:Twin_Phone\n"
        (root/"devices").write_text(devices)
        profile=dict(version=1,binary=str(peer),record_dir=str(root))
        src=root/"profile source.json"; p=root/"profile saved.json"
        src.write_text(json.dumps(profile)); subprocess.run([manager,"save-profile",src,p],check=True)
        proc=subprocess.Popen([manager,"serve",p,peer],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=None,text=True,encoding="utf-8",env=dict(os.environ,SCRCPY_TEST_ROOT=str(root)))
        q=queue.Queue()
        def consume():
            for line in proc.stdout:
                q.put(json.loads(line))
        t=threading.Thread(target=consume,daemon=True);t.start()
        seq=0; history=[]
        def send(kind,sid="",**kw):
            nonlocal seq
            seq+=1; rid=str(seq)
            proc.stdin.write(json.dumps(dict(version=1,request_id=rid,session_id=sid,type=kind,**kw))+"\n")
            proc.stdin.flush();return rid
        def wait(pred,timeout=5):
            deadline=time.monotonic()+timeout
            while time.monotonic()<deadline:
                try: x=q.get(timeout=max(.01,deadline-time.monotonic()))
                except queue.Empty: break
                history.append(x)
                if pred(x): return x
            raise AssertionError(f"timed out; latest events: {history[-7:]}")
        def find(kind,**kw): return lambda x:x["type"]==kind and all(x.get(k)==v for k,v in kw.items())
        def mode(s,v):(root/("mode-"+s.replace(":","_"))).write_text(v)
        def start(sid,serial,**kw):return send("start",sid,serial=serial,**kw)
        def check_state(sid,state,**kw):return wait(find("state_changed",session_id=sid,state=state,**kw))
        def metric(sid):
            r=send("get_metrics",sid);return wait(find("metrics",request_id=r))
        try:
            r=send("list");require(len(wait(find("devices",request_id=r))["devices"])==7,"list")
            start("x","Twin_Phone");wait(find("error",code="device_not_found"))
            start("x","usb03");wait(find("error",code="device_unauthorized"))
            start("x","usb04");wait(find("error",code="device_offline"))
            mode("usb02","");start("B","usb02");check_state("B","streaming");pid_b=metric("B")["pid"]
            mode("usb01","disconnect");start("A","usb01",record=True,auto_retry=True)
            first=Path(wait(find("recording",session_id="A"))["path"]);check_state("A","streaming");check_state("A","retry_wait")
            mode("usb01","");sec=Path(wait(find("recording",session_id="A"))["path"]);check_state("A","streaming")
            require(first!=sec and first.read_bytes()==b"fixture-header","must preserve earlier take")
            r=start("C","usb01");wait(find("error",request_id=r,code="serial_busy"))
            send("stop","A");check_state("A","idle",reason="user_stop")
            require(sec.read_bytes()==b"fixture-header-fixture-trailer","graceful recording trailer")
            mode("usb01","disconnect");start("A","usb01",auto_retry=True);check_state("A","retry_wait");send("stop","A")
            check_state("A","idle",reason="user_stop");time.sleep(1.35)
            require(metric("A")["state"]=="idle","retry not cancelled")
            require(metric("B")["pid"]==pid_b,"other session replaced")
            mode("usb01","init-error");start("A","usb01");wait(find("error",code="initialization_failed"));check_state("A","idle")
            mode("usb01","normal");start("A","usb01");check_state("A","idle",reason="normal_exit")
            mode("usb01","late");start("A","usb01");old=check_state("A","opening")["generation"];send("stop","A");check_state("A","idle")
            mode("usb01","");start("A","usb01");new=check_state("A","streaming")["generation"]
            require(new>old and not any(x.get("generation")==old and x.get("state")=="streaming" for x in history),"stale event")
            send("stop","A");check_state("A","idle")
            mode("usb01","stuck");start("A","usb01",record=True);check_state("A","streaming");send("stop","A")
            wait(find("error",code="recording_may_be_incomplete"),5);check_state("A","idle",reason="forced_stop")
            mode("usb01","timeout");start("A","usb01");check_state("A","opening");wait(find("error",code="startup_timeout"),17);check_state("A","idle",reason="startup_timeout")
            mode("10.1.1.2:5555","disconnect");start("W","10.1.1.2:5555",auto_retry=True);wait(find("error",code="tcp_reselection_required"));check_state("W","idle")
            # Put two duplicate-model devices back into independent active sessions, then unplug one.
            mode("usb01","");start("A","usb01",auto_retry=True);check_state("A","streaming")
            (root/"devices").write_text(devices.replace("usb01 device","usb01 offline"))
            wait(find("devices_changed"));check_state("A","retry_wait");send("stop","A");check_state("A","idle")
            require(metric("B")["pid"]==pid_b,"wrong serial stopped")
            # Short four-peer rotation. Disconnect A twenty times and preserve the other three PIDs.
            (root/"devices").write_text(devices);wait(find("devices_changed"))
            for sid,serial in [("C","usb05"),("D","usb06")]:
                start(sid,serial);check_state(sid,"streaming")
            pinned={sid:metric(sid)["pid"] for sid in ["B","C","D"]}
            before=proc_resources(proc.pid)
            mode("usb01","disconnect")
            for _ in range(20):
                start("A","usb01");check_state("A","streaming");check_state("A","idle",reason="disconnected")
                require({sid:metric(sid)["pid"] for sid in pinned}==pinned,"peer retired during simulated disconnect")
            after=proc_resources(proc.pid)
            if before and after:
                require(after[0]<=before[0]+3,"handle/FD growth across cycles")
                print("20 short simulated disconnects / 4 devices; process handles(or FDs), RSS bytes:",before,"->",after)
            # Invalid on-disk replacement must not relaunch a child under a stale profile.
            p.write_text("not JSON");r=send("retry","A");wait(find("error",request_id=r,code="invalid_profile"));check_state("A","idle");p.write_text(json.dumps(profile))
            proc.stdin.close();require(proc.wait(timeout=5)==0,"dashboard EOF")
            require(all((root/f"ended-{pid}").exists() for pid in pinned.values()),"owned peer still alive on dashboard EOF")
            restarted=subprocess.run([manager,"serve",p,peer],input='{"version":1,"request_id":"fresh","session_id":"A","type":"get_metrics"}\n',capture_output=True,text=True,env=dict(os.environ,SCRCPY_TEST_ROOT=str(root)),timeout=5,check=True)
            require(any(json.loads(l).get("code")=="unknown_session" for l in restarted.stdout.splitlines()),"restart restored an unrequested session")
            require((root/f"ended-{pid_b}").exists(),"EOF did not gracefully stop B")
            print("PASS JSONL-through-process: ADB states/duplicate model; serial ownership; exits 0/1/2; backoff and cancellation; stale generation; soft/forced recording stop; unique retry takes; 15s startup timeout; Wi-Fi reselection; device hotplug; dashboard EOF.")
        finally:
            if proc.poll() is None:
                proc.stdin.close();proc.wait(timeout=7)
            t.join(1)
if __name__=="__main__":
    ap=argparse.ArgumentParser();ap.add_argument("manager",type=Path)
    run(ap.parse_args().manager.resolve())

