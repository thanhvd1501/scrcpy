import json
import tempfile
import unittest
from pathlib import Path

from replay_policy import packet_rows


class ReplayInputs(unittest.TestCase):
    def rows(self, pairs, dropped=0):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "capture.jsonl"
            rows = [dict(v=1, session=1, epoch=e, pts_us=p, event=k, clock="android",
                         t_us=t, bytes=b, config=cfg) for e,p,k,t,b,cfg in pairs]
            rows.append(dict(v=1,event="summary",clock="android",written=len(rows),dropped=dropped,
                             write_errors=0,dequeue_errors=0))
            path.write_text("\n".join(map(json.dumps,rows)), encoding="utf-8")
            return packet_rows(path)

    def test_epoch_scopes_duplicate_pts_and_config_exclusion(self):
        data = [(0,None,"write_start",1,30,True), (0,None,"write_end",5,30,True),
                (0,777,"write_start",10,100,False), (0,777,"write_end",14,100,False),
                (1,777,"write_start",18,200,False), (1,777,"write_end",20,200,False)]
        self.assertEqual(self.rows(data), "0 10 14 100\n1 18 20 200\n")

    def test_incomplete_rejected(self):
        a = (0,1,"write_start",10,100,False)
        b = (0,1,"write_end",20,100,False)
        for entries, loss in [([a],0),([a,b,b],0),([a,b],1),([],0)]:
            with self.subTest(entries=entries, loss=loss), self.assertRaises(ValueError):
                self.rows(entries, loss)

    def test_mismatched_sizes_and_overlapping_writes(self):
        a = (0,1,"write_start",10,100,False)
        b = (0,1,"write_end",20,100,False)
        with self.assertRaisesRegex(ValueError, "malformed"):
            self.rows([a,(0,1,"write_end",20,99,False)])
        with self.assertRaisesRegex(ValueError, "overlap"):
            self.rows([a,b,(0,2,"write_start",15,20,False),(0,2,"write_end",17,20,False)])


if __name__ == "__main__":
    unittest.main()
