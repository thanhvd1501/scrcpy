"""Offline worker checks. All pixels are artificial; no image/text files written."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import time

HEADER = struct.Struct("<4sHHIIIIIIQQQQ")
LINE = struct.Struct("<7I")
IDS = (7, 11, 13, 17)
MAX_REPLY = 65536


def request(w: int, h: int, pixels: bytes, *, stride: int | None = None,
            fmt=1, length: int | None = None, ids=IDS) -> bytes:
    return HEADER.pack(b"OCR1", 1, 1, 64, w, h, w if stride is None else stride,
                       fmt, len(pixels) if length is None else length, *ids) + pixels


def run(exe: Path, data: bytes, flag: str | tuple[str, ...] | None = None, timeout=5):
    cmd = [str(exe)]
    if isinstance(flag, str):
        cmd.append(flag)
    elif flag:
        cmd.extend(flag)
    result = subprocess.run(cmd, input=data, capture_output=True, timeout=timeout)
    assert result.stderr == b"", "worker must not log"
    return result


def decode(result, w: int, h: int):
    assert result.returncode == 0
    assert len(result.stdout) >= 64
    magic, version, kind, header_len, status, translation, count, length, reserved, *ids = (
        HEADER.unpack_from(result.stdout))
    assert (magic, version, kind, header_len, reserved, tuple(ids)) == (b"OCR1", 1, 2, 64, 0, IDS)
    assert 0 <= count <= 32 and 0 <= length <= MAX_REPLY
    assert len(result.stdout) == 64 + length
    offset = 64
    lines = []
    for _ in range(count):
        assert offset + LINE.size <= len(result.stdout)
        x, y, rw, rh, sl, tl, confidence = LINE.unpack_from(result.stdout, offset)
        offset += LINE.size
        assert rw > 0 and rh > 0 and x + rw <= w and y + rh <= h
        assert sl and offset + sl + tl <= len(result.stdout)
        source = result.stdout[offset:offset + sl].decode("utf-8", "strict")
        assert "\x00" not in source and confidence == 0xFFFFFFFF
        offset += sl
        assert tl == 0  # No installed local translation model/tokenizer.
        lines.append(source)
    assert offset == len(result.stdout)
    if status == 0:
        assert count and translation == 2
    else:
        assert count == length == 0
    return status, translation, lines


def language_info(exe: Path, tag: str | None = None, *, reverse=False):
    flags = "--probe" if tag is None else (
        (f"--language={tag}", "--probe") if reverse else ("--probe", f"--language={tag}"))
    result = run(exe, b"", flags)
    assert result.returncode == 0
    info = json.loads(result.stdout)
    requested = tag or "en-US"
    assert info["worker_protocol"] == 1 and info["translation_available"] is False
    assert info["requested_language"] == requested
    installed = {language.lower() for language in info["installed_languages"]}
    if info["available"]:
        actual = info["actual_language"].lower()
        assert actual in installed
        assert actual.split("-")[0] == requested.lower().split("-")[0]
        req_parts = requested.lower().split("-")
        if len(req_parts) >= 2 and len(req_parts[1]) == 4 and req_parts[1].isalpha():
            assert actual.split("-")[1] == req_parts[1]
        assert info["language_fallback"] is (actual != requested.lower())
        if requested.lower() in installed:
            assert actual == requested.lower(), "prefer an installed exact language"
    else:
        assert info["actual_language"] is None and info["language_fallback"] is False
    return info


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("worker", type=Path)
    parser.add_argument("--text-smoke", action="store_true",
                        help="Run synthetic text with existing Pillow and Windows Segoe UI")
    args = parser.parse_args()
    exe = args.worker.resolve(strict=True)
    begin = time.perf_counter()
    info = language_info(exe)
    listed = run(exe, b"", "--list-languages")
    assert listed.returncode == 0 and len(listed.stdout) <= 2048
    assert listed.stdout.decode("ascii") == ";".join(info["installed_languages"]) + "\n"
    english = language_info(exe, "en")
    language_info(exe, "EN-us")  # case-insensitive matching
    chinese = language_info(exe, "zh-Hans", reverse=True)
    language_info(exe, "vi-VN")
    unavailable = language_info(exe, "qaa-Qaaa-ZZ")
    assert unavailable["available"] is False

    for bad in (
        ("--language=",), ("--language=auto",), ("--language=en--US",),
        ("--language=en-",), ("--language=../en",), ("--language=en US",),
        ("--language=vi_VN",), ("--language=en-12",),
        ("--language=en-US", "--language=vi-VN"),
        ("--probe", "--probe"), ("--probe", "--fixture"),
        ("--fixture", "--fixture-exit"), ("--language=123",),
        ("--list-languages", "--probe"),
        ("--language=en", "--list-languages"),
    ):
        result = run(exe, b"", bad)
        assert result.returncode == 2 and result.stdout == b""

    valid = request(8, 8, bytes([255])*64)
    assert decode(run(exe, valid, "--fixture"), 8, 8) == (0, 2, ["SYNTHETIC OCR fixture"])
    assert decode(run(exe, valid, ("--fixture", "--language=zh-Hans")), 8, 8) == (
        0, 2, ["SYNTHETIC OCR fixture"])
    malformed = run(exe, valid, "--fixture-malformed")
    assert malformed.returncode == 0 and len(malformed.stdout) == 64 and malformed.stdout[:4] == b"BAD1"
    failed = run(exe, valid, "--fixture-exit")
    assert failed.returncode != 0 and failed.stdout == b""
    try:
        run(exe, valid, "--fixture-timeout", timeout=.35)
    except subprocess.TimeoutExpired:
        pass  # subprocess.run kills and reaps only the synthetic child.
    else:
        raise AssertionError("timeout fixture did not wait")

    for invalid in (
        request(961, 1, b"", length=961),
        request(1, 541, b"", length=541),
        request(1, 1, b"", length=0xFFFFFFFF),
        request(8, 8, b"", stride=9, length=72),
        request(8, 8, b"", fmt=99, length=64),
        request(8, 8, bytes(20), length=64),
    ):
        assert decode(run(exe, invalid, "--fixture"), 8, 8) == (3, 3, [])
    bad_id = run(exe, request(8, 8, bytes(64), ids=(0, 11, 13, 17)), "--fixture")
    assert bad_id.returncode != 0 and bad_id.stdout == b""
    short_header = run(exe, valid[:16])
    assert short_header.returncode != 0 and short_header.stdout == b""

    blank = request(320, 120, bytes([255])*(320*120))
    status, trans, lines = decode(run(exe, blank), 320, 120)
    assert (status, trans, lines) == ((1, 1, []) if info["available"] else (2, 2, []))
    for tag, supported in (("en", english["available"]),
                           ("zh-Hans", chinese["available"]),
                           ("qaa-Qaaa-ZZ", False)):
        observed = decode(run(exe, blank, f"--language={tag}"), 320, 120)
        assert observed == ((1, 1, []) if supported else (2, 2, [])), (tag, observed)
    if args.text_smoke:
        from PIL import Image, ImageDraw, ImageFont
        fonts = Path(os.environ["WINDIR"]) / "Fonts"

        def smoke(tag, available, text, candidates):
            if not available:
                print(f"SKIP {tag} text fixture (engine unavailable; probe/blank verified)")
                return
            font = None
            for name in candidates:
                try:
                    font = ImageFont.truetype(str(fonts / name), 64)
                    break
                except OSError:
                    pass
            if font is None:
                print(f"SKIP {tag} text fixture (suitable system font unavailable; probe/blank verified)")
                return
            image = Image.new("L", (640, 160), 255)
            ImageDraw.Draw(image).text((24, 24), text, fill=0, font=font)
            status, trans, lines = decode(
                run(exe, request(image.width, image.height, image.tobytes()), f"--language={tag}"),
                image.width, image.height)
            assert status == 0 and trans == 2
            expected = "".join(text.split())
            observed = "".join("".join(lines).split())
            assert expected in observed, (tag, observed)
            print(f"PASS {tag} synthetic clear text and bounds; translation no_model")

        smoke("en", english["available"], "HELLO WORLD", ("segoeui.ttf", "arial.ttf"))
        smoke("zh-Hans", chinese["available"], "你好世界", ("msyh.ttc", "simsun.ttc", "simhei.ttf"))
    print("PASS installed-engine probe, 4 fixture behaviors, 8 malformed requests, blank input "
          f"({time.perf_counter()-begin:.3f}s); default={info['actual_language']}, "
          f"English={english['actual_language']}, Chinese={chinese['actual_language']}")


if __name__ == "__main__":
    main()
