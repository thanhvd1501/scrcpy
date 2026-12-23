"""Collect only fixed-schema Android video telemetry from client stdout."""

import argparse
import json
import sys
from pathlib import Path


PREFIX = "[scrcpy-telemetry] "
EVENTS = {
    "session", "dequeue_start", "dequeue_out", "dequeue_empty", "dequeue_error",
    "write_start", "write_end", "write_error",
}
BASE = {"v", "session", "epoch", "pts_us", "event", "clock", "t_us"}
SUMMARY = BASE | {"written", "dropped", "write_errors", "dequeue_errors"}
EVENT_FIELDS = BASE | {"bytes", "config"}

class CollectorError(ValueError):
    """Safe categorical error plus counts only; never expose record contents."""

    def __init__(self, category, accepted, *, line=None, declared=None):
        self.category = category
        self.accepted = accepted
        self.line = line
        self.declared = declared
        if category == "missing_footer":
            message = "Android telemetry ended without summary; output is incomplete"
        else:
            message = f"invalid Android telemetry ({category}) at input line {line}"
        super().__init__(message)

    def diagnostic(self):
        return {"category": self.category, "accepted_records": self.accepted,
                "input_line": self.line, "declared_records": self.declared}


def nonnegative(value):
    return type(value) is int and value >= 0


def validate(row):
    if not isinstance(row, dict) or type(row.get("v")) is not int or row["v"] != 1:
        raise ValueError("invalid telemetry version")
    if row.get("clock") != "android" or not nonnegative(row.get("t_us")):
        raise ValueError("invalid telemetry clock/time")
    event = row.get("event")
    if event == "summary":
        if set(row) != SUMMARY or any(row[key] is not None for key in ("session", "epoch", "pts_us")):
            raise ValueError("invalid summary fields")
        if not all(nonnegative(row[key]) for key in ("written", "dropped", "write_errors", "dequeue_errors")):
            raise ValueError("invalid summary counters")
        return row
    if type(event) is not str or event not in EVENTS or set(row) != EVENT_FIELDS:
        raise ValueError("unrecognized telemetry event/fields")
    if type(row["session"]) is not int or row["session"] != 1 or not nonnegative(row["epoch"]):
        raise ValueError("invalid session/epoch")
    if row["pts_us"] is not None and type(row["pts_us"]) is not int:
        raise ValueError("invalid PTS")
    if type(row["config"]) is not bool or not nonnegative(row["bytes"]):
        raise ValueError("invalid config/size")
    if (row["config"] or event in {"session", "dequeue_empty", "dequeue_error"}) and row["pts_us"] is not None:
        raise ValueError("unexpected PTS")
    return row


def collect(source, output):
    written = 0
    summary = None
    for number, line in enumerate(source, 1):
        if not line.startswith(PREFIX):
            # Normal logs may contain device names, serials and encoder
            # diagnostics. Never print or store them.
            continue
        if len(line) > 1024:
            raise CollectorError("line_too_long", written, line=number)
        if summary is not None:
            raise CollectorError("record_after_footer", written, line=number)
        if not line.endswith("\n"):
            raise CollectorError("truncated_line", written, line=number)
        try:
            row = json.loads(line[len(PREFIX):])
        except (ValueError, TypeError):
            raise CollectorError("malformed_json", written, line=number) from None
        try:
            row = validate(row)
        except (ValueError, TypeError):
            raise CollectorError("invalid_schema", written, line=number) from None
        if row["event"] == "summary":
            if row["written"] != written:
                raise CollectorError("footer_count_mismatch", written,
                                     line=number, declared=row["written"])
            summary = row
        else:
            written += 1
        output.write(json.dumps(row, ensure_ascii=True, separators=(",", ":")) + "\n")
    if summary is None:
        raise CollectorError("missing_footer", written)
    return summary


def prefixed_lines(source):
    # Decode only our ASCII records. Unrelated device output may be encoded
    # differently; never store it or let its encoding stop the collector.
    prefix = PREFIX.encode("ascii")
    for line in source:
        yield line.decode("ascii", errors="replace") if line.startswith(prefix) else ""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new Android JSONL file (must not exist)")
    args = parser.parse_args()
    try:
        with args.output.open("x", encoding="utf-8", newline="\n") as output:
            summary = collect(prefixed_lines(sys.stdin.buffer), output)
        print(f"Android telemetry: {summary['written']} records, {summary['dropped']} dropped", file=sys.stderr)
    except (OSError, ValueError) as error:
        parser.exit(1, "error: " + str(error) + "\n")


if __name__ == "__main__":
    main()
