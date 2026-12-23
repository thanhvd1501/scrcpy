"""Strict parsing and conservative joins for scrcpy telemetry v1."""

import json
from collections import defaultdict
from pathlib import Path


EVENTS = {
    "packet_recv", "enqueue", "dequeue", "decode_out", "frame_drop",
    "frame_accept", "present", "session", "config", "dequeue_start",
    "dequeue_out", "dequeue_empty", "dequeue_error",
    "write_start", "write_end", "write_error",
}
HOST_EVENTS = {
    "packet_recv", "enqueue", "dequeue", "decode_out", "frame_drop",
    "frame_accept", "present",
}
ANDROID_EVENTS = {"dequeue_start", "dequeue_out", "dequeue_empty",
                  "dequeue_error", "write_start", "write_end", "write_error"}


def integer(value, *, minimum=0):
    return type(value) is int and value >= minimum


def read_trace(path, *, clock):
    if clock not in ("host", "android"):
        raise ValueError("invalid expected clock domain")
    events = []
    summary = None
    with Path(path).open(encoding="utf-8") as stream:
        for number, line in enumerate(stream, 1):
            try:
                row = json.loads(line)
                if not isinstance(row, dict) or type(row.get("v")) is not int or row["v"] != 1:
                    raise ValueError("unsupported schema version")
                if summary is not None:
                    raise ValueError("event after summary")
                if row.get("clock") != clock:
                    raise ValueError(f"record in wrong clock domain; expected {clock}")
                if row.get("event") == "summary":
                    if not integer(row.get("dropped")) or not integer(row.get("written")):
                        raise ValueError("invalid summary counters")
                    summary = {key: row[key] for key in ("dropped", "written")}
                    if clock == "android":
                        for key in ("write_errors", "dequeue_errors"):
                            if not integer(row.get(key)):
                                raise ValueError(f"invalid summary counter {key}")
                            summary[key] = row[key]
                    continue
                if row.get("event") not in EVENTS:
                    raise ValueError("unknown event")
                if row.get("clock") not in ("host", "android"):
                    raise ValueError("invalid clock")
                if row["event"] in HOST_EVENTS and row["clock"] != "host":
                    raise ValueError("host event in wrong clock domain")
                if row["event"] in ANDROID_EVENTS and row["clock"] != "android":
                    raise ValueError("Android event in wrong clock domain")
                for key in ("session", "epoch", "t_us"):
                    if not integer(row.get(key)):
                        raise ValueError(f"invalid {key}")
                if "pts_us" not in row or (row["pts_us"] is not None
                                            and type(row["pts_us"]) is not int):
                    raise ValueError("invalid pts_us")
                if "bytes" in row and not integer(row["bytes"]):
                    raise ValueError("invalid byte count")
                if "config" in row and type(row["config"]) is not bool:
                    raise ValueError("invalid config marker")
                events.append({key: row[key] for key in (
                    "session", "epoch", "pts_us", "event", "clock", "t_us",
                    "bytes", "config",
                ) if key in row})
            except (ValueError, TypeError) as error:
                raise ValueError(f"{path}:{number}: {error}") from error
    if summary is not None and summary["written"] != len(events):
        raise ValueError(f"{path}: summary written count does not match log")
    return events, summary


def media_event(row):
    return row["event"] not in ("session", "config") and not row.get("config", False)


def match(events, left, right, clock, *, failed=None):
    """Match exactly one sample on each side within a session/epoch/PTS.

    Do not pair ambiguous timestamps by arrival order or subtract clocks across
    devices. Configuration and null PTS samples are counted but excluded.
    """
    groups = defaultdict(lambda: [[], [], []])
    excluded = 0
    for row in events:
        if row["clock"] != clock or row["event"] not in (left, right, failed):
            continue
        if not media_event(row) or row["pts_us"] is None:
            excluded += 1
            continue
        key = (row["session"], row["epoch"], row["pts_us"])
        side = 2 if row["event"] == failed else int(row["event"] == right)
        groups[key][side].append(row["t_us"])
    counts = dict(matched=0, missing=0, ambiguous=0, invalid_order=0, excluded=excluded)
    deltas = []
    if failed is not None:
        counts["failed"] = 0
    for before, after, failures in groups.values():
        if failures:
            counts["failed"] += 1
        elif len(before) > 1 or len(after) > 1:
            counts["ambiguous"] += 1
        elif not before or not after:
            counts["missing"] += 1
        elif after[0] < before[0]:
            counts["invalid_order"] += 1
        else:
            counts["matched"] += 1
            deltas.append(after[0] - before[0])
    return deltas, counts


def correlate(host, android):
    """Coverage only; no timing offset or latency inferred between clocks.

    Host and Android must already use the same run-local session/epoch IDs.
    """
    groups = defaultdict(lambda: [0, 0])
    for rows, clock, event, side in (
        (host, "host", "packet_recv", 0),
        (android, "android", "write_end", 1),
    ):
        for row in rows:
            if (row["clock"] == clock and row["event"] == event
                    and media_event(row) and row["pts_us"] is not None):
                groups[row["session"], row["epoch"], row["pts_us"]][side] += 1
    counts = dict(matched=0, missing=0, ambiguous=0)
    failed = {(row["session"], row["epoch"], row["pts_us"])
              for row in android if row["clock"] == "android"
              and row["event"] == "write_error" and media_event(row)
              and row["pts_us"] is not None}
    for key, (a, b) in groups.items():
        if key in failed or a > 1 or b > 1:
            counts["ambiguous"] += 1
        elif not a or not b:
            counts["missing"] += 1
        else:
            counts["matched"] += 1
    return counts
