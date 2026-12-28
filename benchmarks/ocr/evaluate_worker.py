"""One-shot OCR1 worker benchmark: synthetic PNGs only, no recognized text saved."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import ctypes
import hashlib
import json
import math
from pathlib import Path
import statistics
import struct
import subprocess
import sys
import threading
import time
import unicodedata

from PIL import Image


HEADER = struct.Struct("<4sHHIIIIIIQQQQ")
LINE = struct.Struct("<7I")
STATUS = ["ok", "no_text", "unavailable", "invalid", "timeout", "worker_exit", "cancelled", "unsupported"]
TRANSLATION_STATUS = ["ok", "no_text", "no_model", "invalid"]
CAP = 65536


def nfc(text: str) -> str:
    return unicodedata.normalize("NFC", text.replace("\r\n", "\n"))


def edits(reference: str, recognized: str) -> int:
    """Standard Levenshtein distance over NFC Unicode code points, case-sensitive."""
    a, b = nfc(reference), nfc(recognized)
    if len(a) > len(b):
        a, b = b, a
    row = list(range(len(a) + 1))
    for i, ch in enumerate(b, 1):
        following = [i]
        for j, ref in enumerate(a, 1):
            following.append(min(row[j] + 1, following[-1] + 1, row[j-1] + (ch != ref)))
        row = following
    return row[-1]


def percentile95(values: list[float]) -> float | None:
    return sorted(values)[max(0, math.ceil(0.95 * len(values)) - 1)] if values else None


def decode_reply(raw: bytes, ids: tuple[int, int, int, int], w: int, h: int):
    if len(raw) < HEADER.size or len(raw) > HEADER.size + CAP:
        raise ValueError("reply_size")
    magic, version, kind, header, status, translation, count, payload, reserved, *ident = HEADER.unpack_from(raw)
    if (magic != b"OCR1" or version != 1 or kind != 2 or header != HEADER.size
        or tuple(ident) != ids or status >= len(STATUS) or translation >= len(TRANSLATION_STATUS)
        or reserved or count > 32 or payload != len(raw) - HEADER.size):
        raise ValueError("reply_header")
    if status != 0 and count != 0:
        raise ValueError("reply_status_line_count")
    at = HEADER.size
    recognized = []
    confidence = []
    for _ in range(count):
        if len(raw) - at < LINE.size:
            raise ValueError("line_header")
        x, y, bw, bh, source_len, trans_len, conf = LINE.unpack_from(raw, at)
        at += LINE.size
        if (not bw or not bh or x + bw > w or y + bh > h
            or source_len > len(raw) - at or trans_len > len(raw) - at - source_len
            or not source_len or (conf != 0xffffffff and conf > 1000)):
            raise ValueError("line_bounds")
        recognized.append(raw[at:at+source_len].decode("utf-8", errors="strict"))
        at += source_len
        # Verify translation encoding but do not retain translated output.
        raw[at:at+trans_len].decode("utf-8", errors="strict")
        at += trans_len
        if conf != 0xffffffff:
            confidence.append(conf / 1000.0)
    if at != len(raw) or (status == 0 and not recognized):
        raise ValueError("reply_trailing_or_empty")
    return STATUS[status], TRANSLATION_STATUS[translation], nfc("\n".join(recognized)), confidence


class ProcessUsage:
    """Windows peak working-set query; not a GPU/mirroring overhead measurement."""
    def __init__(self, process: subprocess.Popen):
        self.peak_mib = None
        self.cpu_ms = None
        self.stop = threading.Event()
        self.thread = None
        if sys.platform != "win32":
            return
        from ctypes import wintypes

        class MemoryCounters(ctypes.Structure):
            _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD)] + [
                (k, ctypes.c_size_t) for k in ("PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage",
                                               "QuotaPagedPoolUsage", "QuotaPeakNonPagedPoolUsage", "QuotaNonPagedPoolUsage",
                                               "PagefileUsage", "PeakPagefileUsage")]

        k32 = ctypes.WinDLL("kernel32", use_last_error=True)
        k32.K32GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(MemoryCounters), wintypes.DWORD]
        k32.K32GetProcessMemoryInfo.restype = wintypes.BOOL
        k32.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)]*4
        k32.GetProcessTimes.restype = wintypes.BOOL
        # Popen owns and retains the process handle until after this monitor joins.
        handle = wintypes.HANDLE(int(process._handle))

        def query():
            counters = MemoryCounters()
            counters.cb = ctypes.sizeof(counters)
            if k32.K32GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb):
                mib = counters.PeakWorkingSetSize / (1024*1024)
                self.peak_mib = max(self.peak_mib or 0, mib)

        def work():
            while not self.stop.is_set():
                query()
                self.stop.wait(0.02)
            query()
            created, exited, kernel, user = [wintypes.FILETIME() for _ in range(4)]
            if k32.GetProcessTimes(handle, ctypes.byref(created), ctypes.byref(exited),
                                   ctypes.byref(kernel), ctypes.byref(user)):
                ticks = lambda x: (x.dwHighDateTime << 32) | x.dwLowDateTime
                self.cpu_ms = (ticks(user) + ticks(kernel)) / 10000.0

        self.thread = threading.Thread(target=work, daemon=True)
        self.thread.start()

    def finish(self):
        self.stop.set()
        if self.thread:
            self.thread.join(timeout=1.0)
        return self.peak_mib, self.cpu_ms


def run_scene(worker: Path, scene: dict, corpus: Path, request_id: int, timeout: float):
    # Trusted synthetic corpus path: reject unexpected files/dimensions or modifications.
    imagepath = corpus / scene["image"]
    if imagepath.parent.resolve() != corpus.resolve():
        raise ValueError("nonlocal_image")
    if hashlib.sha256(imagepath.read_bytes()).hexdigest() != scene["sha256"]:
        raise ValueError(f"Synthetic PNG hash differs: {scene['id']}")
    with Image.open(imagepath) as im:
        w, h = im.size
        if w != scene["width"] or h != scene["height"] or not (0 < w <= 960 and 0 < h <= 540):
            raise ValueError("invalid_image_dimensions")
        pixels = im.convert("L").tobytes()
    ids = (1, 1, 1, request_id)
    data = HEADER.pack(b"OCR1", 1, 1, HEADER.size, w, h, w, 1, len(pixels), *ids) + pixels
    status = "worker_exit"
    translation = "no_model"
    recognized = ""
    confidence = []
    started = time.perf_counter()
    process = subprocess.Popen([str(worker)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    usage = ProcessUsage(process)
    try:
        try:
            raw, _ = process.communicate(data, timeout=timeout)
        except subprocess.TimeoutExpired:
            process.kill()
            process.communicate()
            status = "timeout"
        else:
            if len(raw) > HEADER.size + CAP or process.returncode != 0:
                status = "worker_exit"
            else:
                try:
                    status, translation, recognized, confidence = decode_reply(raw, ids, w, h)
                except (ValueError, UnicodeError, struct.error):
                    status = "invalid"
    finally:
        elapsed = (time.perf_counter() - started) * 1000
        peak_mib, cpu_ms = usage.finish()
    reference = nfc(scene["text"])
    tokens = scene["protected_tokens"]
    # No recognized text, translation, clipboard content or image retained in report.
    return {"id": scene["id"], "split": scene["split"], "groups": scene["groups"],
            "language": scene["language"], "status": status,
            "translation_status": translation, "reference_chars": len(reference),
            "recognized_chars": len(recognized), "edits": edits(reference, recognized),
            "protected_total": len(tokens), "protected_preserved": sum(token in recognized for token in tokens),
            "elapsed_ms": elapsed, "peak_working_set_mib": peak_mib, "worker_cpu_ms": cpu_ms,
            "confidence_available": bool(confidence)}


def summarize(rows: list[dict]):
    nonempty = [r for r in rows if r["reference_chars"]]
    empty = [r for r in rows if not r["reference_chars"]]
    ref_chars = sum(r["reference_chars"] for r in nonempty)
    changes = sum(r["edits"] for r in nonempty)
    times = [r["elapsed_ms"] for r in rows]
    ram = [r["peak_working_set_mib"] for r in rows if r["peak_working_set_mib"] is not None]
    cpu = [r["worker_cpu_ms"] for r in rows if r["worker_cpu_ms"] is not None]
    return {"scenes": len(rows), "nonempty": len(nonempty), "reference_chars": ref_chars,
            "edits": changes, "cer": changes / ref_chars if ref_chars else None,
            "empty_scenes": len(empty), "empty_false_positives": sum(r["recognized_chars"] > 0 for r in empty),
            "empty_failed_or_unavailable": sum(r["status"] not in ("ok", "no_text") for r in empty),
            "protected_total": sum(r["protected_total"] for r in rows),
            "protected_preserved": sum(r["protected_preserved"] for r in rows),
            "status_counts": dict(Counter(r["status"] for r in rows)),
            "translation_status_counts": dict(Counter(r["translation_status"] for r in rows)),
            "p95_request_ms": percentile95(times), "median_request_ms": statistics.median(times) if times else None,
            "max_worker_peak_working_set_mib": max(ram) if ram else None,
            "median_worker_cpu_ms": statistics.median(cpu) if cpu else None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, default=Path("build-ocr-worker/scrcpy-ocr-worker.exe"))
    parser.add_argument("--corpus", type=Path, default=Path("build-ocr-corpus"))
    parser.add_argument("--out", type=Path, default=Path("build-ocr-corpus/evaluation.json"))
    parser.add_argument("--split", choices=("dev", "holdout", "all"), default="all")
    parser.add_argument("--timeout", type=float, default=3.0)
    args = parser.parse_args()
    if not (0 < args.timeout <= 10) or args.out.exists():
        parser.error("Timeout must be 0–10s, output must be new")
    worker = args.worker.resolve(strict=True)
    manifest = json.loads((args.corpus / "manifest.json").read_text(encoding="utf-8"))
    if manifest["version"] != 1 or len(manifest["scenes"]) != 60:
        raise ValueError("corpus_manifest")
    chosen = [s for s in manifest["scenes"] if args.split == "all" or s["split"] == args.split]
    # The candidate is en-US only. Do not relabel expected unsupported VI OCR as a
    # quality pass (or failure); they remain in the corpus for a future VI engine.
    selected = [s for s in chosen if s["language"] == "en-US"]
    rows = []
    for i, scene in enumerate(selected, 1):
        rows.append(run_scene(worker, scene, args.corpus, i, args.timeout))
    by_group = defaultdict(list)
    for row in rows:
        for group in row["groups"]:
            by_group[group].append(row)
        by_group[row["split"]].append(row)
        for group in row["groups"]:
            by_group[f"{row['split']}/{group}"].append(row)
    report = {"version": 1, "candidate": "Windows.Media.Ocr en-US local worker",
              "worker_sha256": hashlib.sha256(worker.read_bytes()).hexdigest(),
              "worker_size_bytes": worker.stat().st_size, "split": args.split,
              "skipped_unsupported_language": len(chosen) - len(selected),
              "timing_note": "One fresh worker process per request. First launch in this run (OS cache state uncontrolled); subsequent launches use potentially warmed OS caches. Not steady-state/persistent-worker or mirroring overhead.",
              "first_launch_ms": rows[0]["elapsed_ms"] if rows else None,
              "subsequent_p95_ms": percentile95([r["elapsed_ms"] for r in rows[1:]]),
              "metric_note": "CER=sum NFC code point edits / reference code points for nonempty scenes, no case/space forgiveness. Worker errors count as empty predictions; empty-scene errors and false positives reported separately. No translation quality or video latency claims.",
              "overall": summarize(rows), "groups": {k: summarize(v) for k, v in sorted(by_group.items())},
              "scenes": rows}
    with args.out.open("x", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)
        f.write("\n")
    print(json.dumps({"overall": report["overall"], "first_launch_ms": report["first_launch_ms"],
                      "subsequent_p95_ms": report["subsequent_p95_ms"],
                      "skipped_unsupported_language": report["skipped_unsupported_language"]}, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
