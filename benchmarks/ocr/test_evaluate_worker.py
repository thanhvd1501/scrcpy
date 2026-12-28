import struct
import unittest

from evaluate_worker import HEADER, LINE, decode_reply, edits, summarize


class EvaluatorTests(unittest.TestCase):
    def test_nfc_cer_preserves_case_whitespace_and_unicode(self):
        self.assertEqual(edits("Điện", "Đie\u0323\u0302n"), 0)
        self.assertEqual(edits("ABC", "AbC"), 1)
        self.assertEqual(edits("a\nb", "a b"), 1)
        self.assertEqual(edits("$19.95", "19.95"), 1)
        self.assertEqual(edits("abc", ""), 3)

    def test_reply_and_bounds_validation(self):
        ids = (1, 2, 3, 4)
        text = "Từ khóa".encode("utf-8")
        payload = LINE.pack(10, 15, 100, 20, len(text), 0, 0xffffffff) + text
        reply = HEADER.pack(b"OCR1", 1, 2, HEADER.size, 0, 2, 1, len(payload), 0, *ids) + payload
        self.assertEqual(decode_reply(reply, ids, 320, 200), ("ok", "no_model", "Từ khóa", []))
        for bad in (reply[:15], reply[:-1], reply+b"\0"):
            with self.assertRaises(ValueError):
                decode_reply(bad, ids, 320, 200)
        with self.assertRaises(ValueError):
            decode_reply(reply, ids, 100, 200)
        with self.assertRaises(ValueError):
            decode_reply(reply, (1, 0, 3, 4), 320, 200)
        bad_count = bytearray(reply)
        struct.pack_into("<I", bad_count, 20, 33)
        with self.assertRaises(ValueError):
            decode_reply(bad_count, ids, 320, 200)

    def test_empty_false_positives_and_failures_reported_separately(self):
        base = {"elapsed_ms": 100, "worker_cpu_ms": None, "peak_working_set_mib": 12,
                "translation_status": "no_model", "protected_total": 0, "protected_preserved": 0}
        rows = [dict(base, reference_chars=10, recognized_chars=9, edits=1, status="ok"),
                dict(base, reference_chars=0, recognized_chars=2, edits=2, status="ok"),
                dict(base, reference_chars=0, recognized_chars=0, edits=0, status="timeout"),
                dict(base, reference_chars=0, recognized_chars=0, edits=0, status="no_text")]
        result = summarize(rows)
        self.assertEqual(result["cer"], 0.1)
        self.assertEqual(result["empty_scenes"], 3)
        self.assertEqual(result["empty_false_positives"], 1)
        self.assertEqual(result["empty_failed_or_unavailable"], 1)


if __name__ == "__main__":
    unittest.main()
