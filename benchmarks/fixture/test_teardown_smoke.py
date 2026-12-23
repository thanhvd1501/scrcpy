import json
import tempfile
import unittest
from pathlib import Path

from run_host_video import verify_smoke


class TeardownSmokeTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.prefix = Path(self.temp.name)/"probe"
        self.h = self.prefix.with_suffix(".jsonl")
        self.a = self.prefix.with_suffix(".android.jsonl")
        self.marks = [dict(kind=k, pos=p, host_rx_us=t) for k,p,t in
                      (("start",137,1),("static",140,3000001),("end",150,13000001))]
        for clock,path,event in (("host",self.h,"packet_recv"),("android",self.a,"write_end")):
            row = dict(v=1,clock=clock,session=1,epoch=0,pts_us=42,t_us=9,event=event)
            end = dict(v=1,clock=clock,event="summary",written=1,dropped=0)
            if clock=="android": end.update(write_errors=0,dequeue_errors=0)
            path.write_text(json.dumps(row)+"\n"+json.dumps(end)+"\n",encoding="utf-8")

    def test_complete_lifecycle_is_not_a_baseline(self):
        verify_smoke(self.marks,self.h,self.a,self.prefix)
        result=json.loads(self.prefix.with_suffix(".diagnostic.json").read_text())
        self.assertEqual(result["counts"]["matched"],1)
        self.assertIs(result["m1_baseline"],False)

    def test_incomplete_trace_and_wrong_markers_refused(self):
        self.a.write_text(self.a.read_text().splitlines()[0]+"\n")
        with self.assertRaisesRegex(ValueError,"footers"):
            verify_smoke(self.marks,self.h,self.a,self.prefix)
        self.marks[0]["pos"]=0
        with self.assertRaisesRegex(ValueError,"markers"):
            verify_smoke(self.marks,self.h,self.a,self.prefix)

    def test_short_run_rejects_unproved_write_error_and_unmatched_success(self):
        lines = list(map(json.loads, self.a.read_text().splitlines()))
        lines[-1]["write_errors"] = 1
        self.a.write_text("\n".join(map(json.dumps, lines)) + "\n")
        with self.assertRaisesRegex(ValueError, "errors"):
            verify_smoke(self.marks,self.h,self.a,self.prefix)
        lines[-1].update(written=2, write_errors=0)
        lines.insert(1, dict(lines[0], pts_us=43, t_us=10))
        self.a.write_text("\n".join(map(json.dumps, lines)) + "\n")
        with self.assertRaisesRegex(ValueError, "PTS"):
            verify_smoke(self.marks,self.h,self.a,self.prefix)
