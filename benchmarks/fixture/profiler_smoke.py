"""Offline P05/P07 manager smoke using ONLY the bundled synthetic Qt peer.
No real adb, recording, native client, Android access or personal output.
"""
import argparse
import json
import os
from pathlib import Path
import queue
import subprocess
import tempfile
import threading
import time


class Peer:
    def __init__(self, manager, profile, fixture, temp):
        env = dict(os.environ, SCRCPY_DASH_DEMO_DIR=str(temp),
                   SCRCPY_PROFILER_FIXTURE_BLOCK_SERIAL="usb01")
        self.process = subprocess.Popen([str(manager), "serve", str(profile), str(fixture)],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL, text=True, encoding="utf-8",
                                        env=env, bufsize=1)
        self.q = queue.Queue()
        self.saved = []
        self.seq = 0
        self.reader = threading.Thread(target=self.read, daemon=True)
        self.reader.start()

    def read(self):
        for line in self.process.stdout:
            self.q.put(json.loads(line))

    def send(self, kind, sid, **extra):
        self.seq += 1
        req = "fixture" + str(self.seq)
        cmd = dict(version=1, request_id=req, session_id=sid, type=kind, **extra)
        self.process.stdin.write(json.dumps(cmd)+"\n")
        self.process.stdin.flush()
        return req

    def wait(self, predicate, timeout=5):
        deadline = time.monotonic() + timeout
        while True:
            for i, item in enumerate(self.saved):
                if predicate(item):
                    return self.saved.pop(i)
            left = deadline - time.monotonic()
            if left <= 0:
                raise AssertionError("synthetic response missing")
            item = self.q.get(timeout=left)
            if predicate(item):
                return item
            if item.get("type") != "devices_changed":
                self.saved.append(item)

    def reply(self, request, kind):
        return self.wait(lambda e: e["request_id"] == request and e["type"] == kind)

    def state(self, sid, state):
        return self.wait(lambda e: (e["session_id"] == sid and e["type"] == "state_changed"
                                    and e.get("state") == state))

    def metrics(self, sid, enabled=None):
        start = time.monotonic()
        req = self.send("get_metrics", sid, **({} if enabled is None else {"profiler":enabled}))
        res = self.reply(req, "metrics")
        return res, 1000*(time.monotonic()-start)

    def close(self):
        self.process.stdin.close()
        try:
            self.process.wait(timeout=8)
        except subprocess.TimeoutExpired:
            # Own manager only; normal test is expected to shut down gracefully first.
            self.process.kill()
            self.process.wait()
            raise
        finally:
            self.process.stdout.close()
        assert self.process.returncode == 0, "fixture manager abnormal exit"


def run(build):
    manager = (build / "scrcpy-session.exe").resolve(strict=True)
    fixture = (build / "scrcpy-dashboard-demo.exe").resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="scrcpy-profiler-smoke-") as path:
        temp = Path(path)
        profile = temp/"fixture.json"
        profile.write_text(json.dumps({"version":1,"binary":str(fixture),
                                       "record_dir":str(temp)}),encoding="utf-8")
        p = Peer(manager, profile, fixture, temp)
        try:
            catalog = p.reply(p.send("list",""), "devices")
            assert "profiler_v1" in catalog.get("capabilities",[]), "capability missing"
            p.send("start","one",serial="usb01")
            p.send("start","two",serial="usb02")
            gen1 = p.state("one","streaming")["generation"]
            gen2 = p.state("two","streaming")["generation"]
            off = []
            for _ in range(5):
                event, latency = p.metrics("two")
                assert "profiler" not in event, "legacy sampling should remain disabled"
                off.append(latency)
            assert not (temp/"sampler-started-usb01").exists(), "legacy requests started ADB sampling"
            p.metrics("one",True)
            p.metrics("two",True)
            # Confirm the synthetic ADB command on usb01 is actually blocked before timing stop.
            limit = time.monotonic()+3
            while not (temp/"sampler-started-usb01").is_file():
                assert time.monotonic() < limit, "hung ADB job never started"
                time.sleep(.02)
            before = time.monotonic()
            p.send("stop","one")
            p.state("one","stopping")
            stop_ack_ms = (time.monotonic()-before)*1000
            p.state("one","idle")
            stop_idle_ms = (time.monotonic()-before)*1000
            assert stop_ack_ms < 1000 and stop_idle_ms < 1800, "slow sampler blocked stop"
            # Other serial can continue sampling while the first is cancelled.
            enabled = []
            snapshots = {}
            started = time.monotonic()
            while time.monotonic()-started < 5:
                event, latency = p.metrics("two",True)
                enabled.append(latency)
                sample = event.get("profiler")
                if sample:
                    assert sample["generation"] == gen2
                    snapshots[sample["seq"]] = sample
                time.sleep(.2)
            assert len(snapshots)>=3, "not enough 1 Hz samples for the second session"
            def metrics(sample):
                return {m["key"]:m for m in sample["metrics"]}
            values = [metrics(s) for s in snapshots.values()]
            for key, expected in {"fps":60., "android_ram":3000., "android_battery_temp":38.5}.items():
                assert any(m[key]["status"]=="ok" and abs(m[key]["value"]-expected)<.001 for m in values), key
            assert all(m["android_battery_temp"].get("source_unit")=="0.1 °C" for m in values), "input unit metadata"
            for key in ("pc_cpu","pc_ram","android_cpu"):
                assert any(m[key]["status"]=="ok" for m in values), key
            assert any(m["fps"]["status"]=="ok" and m["fps"]["value"]==0 for m in values), "native zero FPS fixture was lost"
            disabled, _ = p.metrics("two",False)
            assert "profiler" not in disabled
            p.send("stop","two")
            p.state("two","idle")
            # Fresh generation on the same logical id must not expose previous metrics.
            p.send("start","one",serial="usb01")
            new = p.state("one","streaming")["generation"]
            assert new>gen1
            event,_ = p.metrics("one")
            assert event["generation"]==new and "profiler" not in event
            p.send("stop","one")
            p.state("one","idle")
            print(json.dumps({"fixture_only":True,"stop_ack_ms":round(stop_ack_ms,2),
                              "stop_idle_ms":round(stop_idle_ms,2),
                              "legacy_requests":len(off),"profiler_requests":len(enabled),
                              "profiler_snapshots":len(snapshots),
                              "request_latency_median_off_ms":round(sorted(off)[len(off)//2],2),
                              "request_latency_median_on_ms":round(sorted(enabled)[len(enabled)//2],2),
                              "no_frame_overhead_claim":True},indent=2))
        finally:
            p.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="dashboard build directory with matched manager and synthetic peer")
    run(parser.parse_args().build.resolve(strict=True))
