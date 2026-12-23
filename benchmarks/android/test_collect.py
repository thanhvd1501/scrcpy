import io
import json
import unittest

from collect import PREFIX, CollectorError, collect, prefixed_lines


ROW = {"v": 1, "session": 1, "epoch": 0, "pts_us": 123, "event": "write_end",
       "clock": "android", "t_us": 567, "bytes": 12, "config": False}
SUMMARY = {"v": 1, "session": None, "epoch": None, "pts_us": None, "event": "summary",
           "clock": "android", "t_us": 800, "written": 1, "dropped": 0, "write_errors": 0, "dequeue_errors": 0}


def line(row):
    return PREFIX + json.dumps(row) + "\n"


class CollectorTests(unittest.TestCase):
    def test_only_prefix(self):
        output = io.StringIO()
        summary = collect(["device private info\n", line(ROW), "normal log\n", line(SUMMARY)], output)
        self.assertEqual(summary, SUMMARY)
        self.assertEqual([json.loads(item) for item in output.getvalue().splitlines()], [ROW, SUMMARY])
        self.assertNotIn("private", output.getvalue())

    def test_bad_extra_fields(self):
        output = io.StringIO()
        row = dict(ROW, secret="private")
        with self.assertRaisesRegex(ValueError, "invalid Android telemetry"):
            collect([line(row), line(SUMMARY)], output)
        self.assertEqual(output.getvalue(), "")

    def test_incomplete(self):
        with self.assertRaisesRegex(ValueError, "without summary"):
            collect([line(ROW)], io.StringIO())

    def test_wrong_count(self):
        with self.assertRaisesRegex(ValueError, "invalid Android telemetry"):
            collect([line(ROW), line(dict(SUMMARY, written=2))], io.StringIO())

    def test_safe_specific_diagnostics(self):
        cases = [
            ([line(ROW)], "missing_footer", None),
            ([line(ROW), line(dict(SUMMARY, written=2))], "footer_count_mismatch", 2),
            ([line(ROW), PREFIX + '{"private-secret"\n'], "malformed_json", None),
            ([line(ROW), line(dict(SUMMARY, secret="private-secret"))], "invalid_schema", None),
            ([line(ROW), line(SUMMARY).rstrip("\n")], "truncated_line", None),
            ([line(ROW), line(SUMMARY), line(ROW)], "record_after_footer", None),
        ]
        for records, category, declared in cases:
            with self.subTest(category=category), self.assertRaises(CollectorError) as cm:
                collect(records, io.StringIO())
            diagnostic = cm.exception.diagnostic()
            self.assertEqual(diagnostic["category"], category)
            self.assertEqual(diagnostic["accepted_records"], 1)
            self.assertEqual(diagnostic["declared_records"], declared)
            self.assertNotIn("private-secret", str(cm.exception))

    def test_after_summary(self):
        with self.assertRaisesRegex(ValueError, "invalid Android telemetry"):
            collect([line(ROW), line(SUMMARY), line(ROW)], io.StringIO())

    def test_config_null(self):
        with self.assertRaisesRegex(ValueError, "invalid Android telemetry"):
            collect([line(dict(ROW, config=True)), line(SUMMARY)], io.StringIO())

    def test_ignore_nonascii_normal_log(self):
        source = io.BytesIO(b"\xff\xfe unrelated\n" + line(ROW).encode("ascii") + line(SUMMARY).encode("ascii"))
        output = io.StringIO()
        self.assertEqual(collect(prefixed_lines(source), output), SUMMARY)
        self.assertEqual(len(output.getvalue().splitlines()), 2)


if __name__ == "__main__":
    unittest.main()
