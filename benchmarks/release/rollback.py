"""Isolated Windows rollback probe; actual packaged CLI/manager, synthetic ADB/video.
No phone, install, real ADB invocation, or user profile modifications.
"""
import argparse
import hashlib
import json
import os
import queue
import re
import shutil
import struct
import subprocess
import tempfile
import threading
import time
import zipfile
from pathlib import Path


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(args, *, env=None, cwd=None, timeout=20):
    p = subprocess.run([str(a) for a in args], env=env, cwd=cwd,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    if p.returncode:
        raise RuntimeError(f"exit {p.returncode}: {Path(args[0]).name}\n"
                           + p.stdout.decode(errors="replace")[-3000:]
                           + p.stderr.decode(errors="replace")[-3000:])
    return p.stdout


def hashes(ffmpeg, path):
    rows = run([ffmpeg, "-nostdin", "-v", "error", "-i", path, "-map", "0:v:0",
                "-fps_mode", "passthrough", "-f", "framehash", "-"]).splitlines()
    return [r.split(b",")[-1].strip() for r in rows if r and not r.startswith(b"#")]


def create_wire(ffmpeg, ffprobe, root):
    source = root / "motion.h264"
    run([ffmpeg, "-nostdin", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=96x64:rate=10",
         "-frames:v", "12", "-an", "-c:v", "libx264", "-threads", "1", "-bf", "0",
         "-g", "6", "-f", "h264", source])
    packets = json.loads(run([ffprobe, "-v", "error", "-show_packets", "-show_entries",
                              "packet=pos,size,flags", "-of", "json", source]))["packets"]
    raw = source.read_bytes()
    data = b"Synthetic rollback".ljust(64, b"\0") + b"h264" + struct.pack(">III", 0x80000000, 96, 64)
    def append(flag, payload):
        return struct.pack(">QI", flag, len(payload)) + payload
    for i, p in enumerate(packets):
        pos, size = int(p["pos"]), int(p["size"])
        chunk = raw[pos:pos+size]
        if i == 0:
            starts = list(re.finditer(rb"\x00\x00(?:\x00)?\x01", chunk))
            cfg = b""
            for j, s in enumerate(starts):
                end = starts[j+1].start() if j+1<len(starts) else len(chunk)
                if chunk[s.end()] & 31 in (7, 8):
                    cfg += chunk[s.start():end]
            assert cfg, "missing AVC SPS/PPS"
            data += append(1 << 62, cfg)
        data += append((1 << 61 if "K" in p["flags"] else 0) + i * 100_000, chunk)
    assert len(packets) == 12
    (root / "wire.bin").write_bytes(data)
    return source


def unpack(zip_path, destination):
    with zipfile.ZipFile(zip_path) as archive:
        for name in archive.namelist():
            local = destination.joinpath(name).resolve()
            if not local.is_relative_to(destination.resolve()):
                raise ValueError("unsafe archive path")
        archive.extractall(destination)
    clients = list(destination.rglob("scrcpy.exe"))
    managers = list(destination.rglob("scrcpy-session.exe"))
    assert len(clients) == len(managers) == 1
    return clients[0], managers[0]


def check_push(root, expected, adaptive=None):
    actual = Path((root/"pushed-path").read_text(encoding="utf-8")).resolve()
    assert actual == expected.resolve(), (actual, expected)
    argv = (root/"server-argv").read_text().splitlines()
    modes = [a for a in argv if a.startswith("adaptive_bit_rate=")]
    assert modes == ([] if adaptive is None else [f"adaptive_bit_rate={adaptive}"]), modes


def prepare_arm(directory, wire):
    directory.mkdir()
    shutil.copy2(wire, directory/"wire.bin")
    return directory


def direct(client, expected_server, env, root, ffmpeg, source, opts, adaptive=None):
    recording = root / "direct.mkv"
    e = dict(env, SCRCPY_ROLLBACK_FIXTURE=str(root))
    output = run([client, "--serial=rollback-test", "--no-audio", "--no-control",
                  "--no-power-on", "--no-clipboard-autosync", "--hwdec=disabled",
                  "--render-driver=software", "--time-limit=2",
                  "--record", recording, *opts], env=e, cwd=root, timeout=15)
    assert (root/"all-frames-sent").is_file()
    check_push(root, expected_server, adaptive)
    n = hashes(ffmpeg, recording)
    assert len(n) == 12 and n == hashes(ffmpeg, source)
    return {"recording_frames": len(n), "recording_sha256": sha(recording)}


def managed_take(manager, client, server, adb, env, root, ffmpeg, source, profile):
    e = dict(env, SCRCPY_ROLLBACK_FIXTURE=str(root))
    with subprocess.Popen([str(manager), "serve", str(profile), str(adb)], env=e, cwd=root,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, encoding="utf-8", errors="replace") as p:
        q = queue.Queue()
        err = []
        def read():
            for line in p.stdout:
                q.put(json.loads(line))
        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        log = threading.Thread(target=lambda: err.extend(p.stderr), daemon=True)
        log.start()
        def send(kind, i, **kw):
            p.stdin.write(json.dumps(dict(version=1, request_id=f"r{i}", session_id="rollback", type=kind, **kw))+"\n")
            p.stdin.flush()
        def wait(predicate, seconds=10):
            until = time.monotonic()+seconds
            while True:
                ev = q.get(timeout=max(0.01, until-time.monotonic()))
                if ev.get("type")=="error":
                    raise RuntimeError(str(ev))
                if predicate(ev):
                    return ev
        try:
            send("start", 1, serial="rollback-test", record=True)
            first = wait(lambda v: v.get("type")=="recording")
            take = Path(first["path"])
            wait(lambda v: v.get("state")=="streaming")
            until=time.monotonic()+3
            while not (root/"all-frames-sent").exists() and time.monotonic()<until:
                time.sleep(.05)
            assert (root/"all-frames-sent").exists()
            # First frame readiness is distinct from recorder receiving the
            # complete synthetic payload. Local tiny stream, short settle.
            time.sleep(.35)
            send("stop", 2)
            stop = wait(lambda v: v.get("state")=="idle")
            assert stop.get("reason")=="user_stop"
            check_push(root, server)
            assert take.is_relative_to(profile.parent) and take.name=="capture.mkv"
            n = hashes(ffmpeg, take)
            assert len(n)==12 and n==hashes(ffmpeg, source)
        except BaseException:
            print("manager fixture failed:", "".join(err)[-4000:])
            raise
        finally:
            p.stdin.close()
            try:
                p.wait(timeout=7)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(timeout=2)
            reader.join(1)
            log.join(1)
        assert p.returncode == 0
        return take


def exercise(args):
    ffmpeg, ffprobe = (shutil.which(name) for name in ("ffmpeg", "ffprobe"))
    assert ffmpeg and ffprobe, "FFmpeg tools required for fixture"
    base_client, base_server = args.baseline_client.resolve(), args.baseline_server.resolve()
    if sha(base_server) != "24c077cb675b72adfa759e9d46a561585201a999fba172e196de85c71aae7e56":
        raise ValueError("baseline server is not pinned stock 5.2")
    with tempfile.TemporaryDirectory(prefix="scrcpy rollback ") as temp:
        root=Path(temp).resolve()
        adb=root/"fixture-adb.exe"
        run(["rustc", "--edition", "2021", Path(__file__).with_name("rollback_adb.rs"), "-o", adb])
        source=create_wire(ffmpeg,ffprobe,root)
        package=root/"candidate"
        package.mkdir()
        if args.zip:
            client,manager=unpack(args.zip,package)
        else:
            client,manager=args.probe_client.resolve(),args.probe_manager.resolve()
        server=client.with_name("scrcpy-server")
        assert server.is_file()
        # Candidate must resolve its own server from the extracted package,
        # not the repo, global SDK, or previously selected installation.
        e=dict(os.environ, ADB=str(adb), SDL_VIDEODRIVER="dummy", SDL_RENDER_DRIVER="software")
        for key in ("SCRCPY_SERVER_PATH","SCRCPY_ICON_DIR","SCRCPY_SESSION_READY","SCRCPY_SESSION_METRICS"):
            e.pop(key,None)
        stock=root/"stock"
        stock.mkdir()
        old_client=stock/"scrcpy.exe";old_server=stock/"scrcpy-server"
        shutil.copy2(base_client,old_client);shutil.copy2(base_server,old_server)
        old_env=dict(e,SCRCPY_SERVER_PATH=str(old_server), SCRCPY_ICON_DIR=str(args.baseline_icon_dir.resolve()))
        if args.zip:
            systemroot=Path(os.environ["SystemRoot"])
            e["PATH"]=os.pathsep.join((str(systemroot/"System32"),str(systemroot)))
        print("candidate",sha(client),sha(server),"stock",sha(old_client),sha(old_server),flush=True)
        print(run([client,"--version"],env=e,cwd=root).decode().splitlines()[0],flush=True)
        print(run([old_client,"--version"],env=old_env,cwd=root).decode().splitlines()[0],flush=True)
        # Use exact Rust serializer for both old and changed profile; backup
        # created by the actual packaged manager must byte-match original.
        profile=root/"profile.json"; draft=root/"draft.json"
        def profile_bytes(binary, fps):
            draft.write_text(json.dumps(dict(version=1,binary=str(binary),record_dir=str(root),
                                              fps=fps,bitrate=8000000,codec="h264")),encoding="utf-8")
        profile_bytes(old_client, 60)
        run([manager,"save-profile",draft,profile],env=e)
        original=profile.read_bytes()
        profile_bytes(client, 120)
        run([manager,"save-profile",draft,profile],env=e)
        backup=profile.with_name("profile.json.bak")
        assert backup.read_bytes()==original
        backup_snapshot=root/"restore.json"
        shutil.copy2(backup,backup_snapshot)
        assert backup_snapshot.read_bytes()==original
        recordings=[]
        for i in range(2):
            arm=prepare_arm(root/f"manager-{i}",root/"wire.bin")
            take=managed_take(manager,client,server,adb,e,arm,ffmpeg,source,profile)
            assert take not in [t for t,_ in recordings]
            recordings.append((take,sha(take)))
        for take,checksum in recordings:
            assert sha(take)==checksum
        run([manager,"save-profile",backup_snapshot,profile],env=e)
        assert profile.read_bytes()==original
        spec=json.loads(run([manager,"export-args",profile,"rollback-test"],env=e))
        assert Path(spec["binary"])==old_client and "--max-fps=60" in spec["args"]
        print("profile backup/restore byte-identical; two manager MKV distinct, hash preserved, 12/12 frames each",flush=True)
        direct(client,server,e,prepare_arm(root/"direct-candidate",root/"wire.bin"),
               ffmpeg,source,["--adaptive-bit-rate=off"])
        print("candidate CLI adaptive off + hwdec disabled + SDL dummy (no Dashboard/Rust): 12/12 frames",flush=True)
        direct(client,server,e,prepare_arm(root/"direct-observe",root/"wire.bin"),
               ffmpeg,source,["--adaptive-bit-rate=observe"],"observe")
        print("candidate CLI observe flag + hwdec disabled + SDL dummy: 12/12 frames (synthetic server, no real adaptive decisions)",flush=True)
        direct(old_client,old_server,old_env,prepare_arm(root/"direct-stock",root/"wire.bin"),ffmpeg,source,[])
        print("stock 5.2 fallback (explicit original server), hwdec disabled + SDL dummy, no Dashboard/Rust: 12/12 frames",flush=True)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--zip",type=Path)
    p.add_argument("--probe-client",type=Path)
    p.add_argument("--probe-manager",type=Path)
    p.add_argument("--baseline-client",type=Path,required=True)
    p.add_argument("--baseline-server",type=Path,required=True)
    p.add_argument("--baseline-icon-dir",type=Path,required=True)
    a=p.parse_args()
    if not a.zip and not (a.probe_client and a.probe_manager):
        p.error("--zip or both probe binary paths required")
    exercise(a)


if __name__=="__main__":
    main()
