import unittest

from diagnose_ab import diagnose, scoped_android
from report import NA


def event(kind, t, pts, *, clock="host", epoch=0):
    return dict(event=kind, t_us=t, pts_us=pts, clock=clock,
                session=1, epoch=epoch, config=False, bytes=20)


def phone_packet(pts, *, epoch=0, offset=900000000):
    return [event("dequeue_start", offset, pts, clock="android", epoch=epoch),
            event("dequeue_out", offset+5000, pts, clock="android", epoch=epoch),
            event("write_start", offset+5100, pts, clock="android", epoch=epoch),
            event("write_end", offset+5300, pts, clock="android", epoch=epoch)]


class DiagnosticTests(unittest.TestCase):
    def test_common_pts_unique_tails_and_missing(self):
        host = [event("packet_recv", 100+i, pts) for i, pts in enumerate(
            [5, 10, 15, 20, 25, 25, 30, 35, 40, 50])]
        host.append(event("packet_recv", 150, 15, epoch=2))
        phone = sum((phone_packet(pts) for pts in (0, 10, 15, 15, 19, 25, 30, 35, 40, 60)), [])
        phone += phone_packet(10, epoch=3)
        selected, tallies = scoped_android(host, phone, [101, 109])
        self.assertEqual(tallies["matched"], 4)  # unique 10,30,35,40
        self.assertEqual(tallies["ambiguous"], 2) # duplicated 15 and 25
        self.assertEqual(tallies["host_missing"], 1) # Android-only 19 inside
        self.assertEqual(tallies["android_missing"], 1) # host-only 20 inside
        self.assertEqual(tallies["android_tail_outside_common"], 3) # 0,60, other epoch
        self.assertEqual({row["pts_us"] for row in selected}, {10,30,35,40})

    def test_scoped_android_not_cross_clock_latency(self):
        host = [event("packet_recv", 1000, 10), event("enqueue", 1100,10),
                event("dequeue", 1200,10), event("decode_out", 1400,10),
                event("present", 1500,10), event("packet_recv", 2000,11),
                event("present", 2500,11)]
        phone = phone_packet(10) + phone_packet(11, offset=900010000)
        # Include a long unused warmup output; it must not affect scoped p95.
        tail = phone_packet(1)
        tail[1]["t_us"] += 99999999
        phone += tail
        footer = dict(dropped=0,written=len(host))
        android_footer = dict(dropped=0,written=len(phone),write_errors=0,dequeue_errors=0)
        meta = dict(provenance="fixture",host_start_us=1000,host_stop_us=3000)
        result = diagnose(host,footer,phone,android_footer,meta)
        self.assertEqual(result["android_output_wait_p95_ms"],5)
        self.assertEqual(result["socket_write_p95_ms"],.2)
        self.assertEqual(result["cross_clock_coverage"]["matched"],2)
        self.assertEqual(result["cross_clock_latency_ms"],NA)
        self.assertEqual(result["physical_input_to_display_ms"],NA)
        self.assertEqual(result["encode_latency_ms"],NA)
        self.assertEqual(result["android_empty_dequeue_count"],NA)
        self.assertEqual(result["diagnostic_stage_p95_order"][0]["metric"],"android_output_wait")
        self.assertNotIn("host_receive_to_present",
                         [item["metric"] for item in result["diagnostic_stage_p95_order"]])
        android_footer["dropped"] = 1
        with self.assertRaisesRegex(ValueError,"Android trace"):
            diagnose(host,footer,phone,android_footer,meta)

    def test_no_common_epoch_no_matching(self):
        host = [event("packet_recv", 1000, 10, epoch=2)]
        scoped, counts = scoped_android(host, phone_packet(10,epoch=3), [0,2000])
        self.assertEqual(scoped,[])
        self.assertEqual(counts["common_epochs"],0)
        self.assertEqual(counts["host_tail_outside_common"],1)
        self.assertEqual(counts["android_tail_outside_common"],1)


if __name__ == "__main__":
    unittest.main()
