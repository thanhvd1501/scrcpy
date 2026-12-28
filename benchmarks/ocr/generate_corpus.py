"""Render 60 original, synthetic OCR scenes. No device/screenshots/fonts copied."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import random
import unicodedata
import os

from PIL import Image, ImageDraw, ImageFont, __version__ as PILLOW_VERSION


# Six independent scenes in each stratum: first four for development, final
# two held out. Text is original. Internet domain names are reserved .example.
# Tuples: source (newlines = ordered text lines), reference Vietnamese, protected
# literal tokens. Vietnamese-source cases intentionally have no translation.
CASES = {
    "light_clear": [
        ("Your order is ready", "Đơn hàng của bạn đã sẵn sàng", []),
        ("Storage settings\nManage downloaded files", "Cài đặt bộ nhớ\nQuản lý các tệp đã tải xuống", []),
        ("Welcome to the reading room", "Chào mừng đến phòng đọc", []),
        ("Connection successful\nYou may close this window", "Kết nối thành công\nBạn có thể đóng cửa sổ này", []),
        ("New library available\nChoose a folder to continue", "Thư viện mới đã có\nChọn thư mục để tiếp tục", []),
        ("The next delivery arrives tomorrow", "Chuyến giao hàng tiếp theo đến vào ngày mai", []),
    ],
    "dark_clear": [
        ("Night mode enabled", "Đã bật chế độ ban đêm", []),
        ("The screen will dim automatically", "Màn hình sẽ tự động giảm độ sáng", []),
        ("Playback has finished\nSelect another episode", "Đã phát xong\nChọn một tập khác", []),
        ("Turn on local notifications", "Bật thông báo cục bộ", []),
        ("Battery saver is active\nSome effects are disabled", "Đang bật tiết kiệm pin\nMột số hiệu ứng bị tắt", []),
        ("A quiet place to read at night", "Một nơi yên tĩnh để đọc sách vào ban đêm", []),
    ],
    "small_text": [
        ("Saved automatically 2 minutes ago", "Đã tự động lưu 2 phút trước", ["2"]),
        ("Last updated at 08:45", "Cập nhật lần cuối lúc 08:45", ["08:45"]),
        ("Only selected items are visible\nChanges take effect immediately", "Chỉ các mục đã chọn được hiển thị\nThay đổi có hiệu lực ngay", []),
        ("Version 4.2.1 is installed", "Đã cài đặt phiên bản 4.2.1", ["4.2.1"]),
        ("Available space: 3.75 GB", "Dung lượng còn trống: 3.75 GB", ["3.75 GB"]),
        ("Press and hold to reveal options", "Nhấn giữ để hiển thị các tùy chọn", []),
    ],
    "vietnamese": [
        ("Cài đặt hiển thị\nTùy chỉnh độ sáng", None, []),
        ("Tiếng Việt đầy đủ dấu", None, []),
        ("Kết nối thiết bị thành công", None, []),
        ("Trạng thái: Đã lưu\nBộ nhớ khả dụng", None, []),
        ("Đổi hướng màn hình\nGiữ nguyên chất lượng", None, []),
        ("Đến thư viện lúc 09:30", None, ["09:30"]),
    ],
    "prices": [
        ("Subtotal: $19.95\nShipping: $4.50", "Tạm tính: $19.95\nVận chuyển: $4.50", ["$19.95", "$4.50"]),
        ("Total: 125,000 VND", "Tổng cộng: 125,000 VND", ["125,000 VND"]),
        ("Save 25% on your next order", "Tiết kiệm 25% cho đơn hàng tiếp theo", ["25%"]),
        ("Balance: 8,450.75 USD", "Số dư: 8,450.75 USD", ["8,450.75 USD"]),
        ("Service fee: €2.99\nAmount due: €17.49", "Phí dịch vụ: €2.99\nSố tiền cần thanh toán: €17.49", ["€2.99", "€17.49"]),
        ("Discount applied: 15%\nFinal price: 279,000 VND", "Đã áp dụng giảm giá: 15%\nGiá cuối cùng: 279,000 VND", ["15%", "279,000 VND"]),
    ],
    "short_buttons": [
        ("Save\nCancel", "Lưu\nHủy", []),
        ("Apply\nReset", "Áp dụng\nĐặt lại", []),
        ("Start\nPause\nStop", "Bắt đầu\nTạm dừng\nDừng", []),
        ("Retry\nSkip", "Thử lại\nBỏ qua", []),
        ("Allow\nDeny", "Cho phép\nTừ chối", []),
        ("Next\nBack\nClose", "Tiếp theo\nQuay lại\nĐóng", []),
    ],
    "multiline": [
        ("Choose a display\nCheck the preview\nThen confirm your selection", "Chọn màn hình\nKiểm tra bản xem trước\nSau đó xác nhận lựa chọn", []),
        ("No files were changed.\nThe original copy is still here.\nYou may safely try again.", "Không có tệp nào bị thay đổi.\nBản gốc vẫn còn ở đây.\nBạn có thể thử lại an toàn.", []),
        ("Step 1: Connect the cable\nStep 2: Unlock the device\nStep 3: Refresh the list", "Bước 1: Kết nối cáp\nBước 2: Mở khóa thiết bị\nBước 3: Làm mới danh sách", ["1", "2", "3"]),
        ("A new update is available.\nReview the changes first.\nInstall when you are ready.", "Đã có bản cập nhật mới.\nHãy xem thay đổi trước.\nCài đặt khi bạn sẵn sàng.", []),
        ("Keep this window open.\nThe process may take a moment.\nYour settings will be preserved.", "Giữ cửa sổ này mở.\nQuá trình có thể mất một lúc.\nCài đặt của bạn sẽ được giữ nguyên.", []),
        ("Save a local copy\nOpen the destination folder\nCheck the filename before sharing", "Lưu một bản sao cục bộ\nMở thư mục đích\nKiểm tra tên tệp trước khi chia sẻ", []),
    ],
    "url_codes": [
        ("Reference: AX-704-B9\nVisit https://help.example/start", "Tham chiếu: AX-704-B9\nTruy cập https://help.example/start", ["AX-704-B9", "https://help.example/start"]),
        ("Code: Q7M4-P2X8", "Mã: Q7M4-P2X8", ["Q7M4-P2X8"]),
        ("Details: https://catalog.example/item/42", "Chi tiết: https://catalog.example/item/42", ["https://catalog.example/item/42"]),
        ("Error E-105: Try again later", "Lỗi E-105: Thử lại sau", ["E-105"]),
        ("Batch ID: 0O1I-8B5S\nPortal: https://lab.example/a?x=2", "Mã lô: 0O1I-8B5S\nCổng thông tin: https://lab.example/a?x=2", ["0O1I-8B5S", "https://lab.example/a?x=2"]),
        ("Ticket K2-501\nTrack at https://track.example/501", "Phiếu K2-501\nTheo dõi tại https://track.example/501", ["K2-501", "https://track.example/501"]),
    ],
    "icons": [
        ("Location services disabled", "Đã tắt dịch vụ vị trí", []),
        ("Download complete", "Tải xuống hoàn tất", []),
        ("The device is charging", "Thiết bị đang sạc", []),
        ("Network is unavailable", "Không có kết nối mạng", []),
        ("Folder is empty", "Thư mục trống", []),
        ("Microphone access blocked", "Quyền truy cập micrô bị chặn", []),
    ],
    "empty": [("", "", [])] * 6,
}


def font_paths(regular: Path | None, bold: Path | None) -> tuple[Path, Path]:
    if regular:
        return regular, bold or regular
    windir = Path(os.environ.get("WINDIR", "C:/Windows"))
    candidates = [
        (windir / "Fonts/segoeui.ttf", windir / "Fonts/segoeuib.ttf"),
        (windir / "Fonts/arial.ttf", windir / "Fonts/arialbd.ttf"),
        (Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
         Path("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")),
    ]
    for r, b in candidates:
        if r.is_file():
            return r, bold or (b if b.is_file() else r)
    raise SystemExit("No supported local font. Specify --font and optionally --bold-font.")


def icon(draw, x, y, size, accent, kind):
    """Non-text vector UI glyph: no Unicode glyph masquerades as text."""
    stroke = max(2, size // 16)
    if kind % 6 == 0:
        draw.ellipse((x + 2, y + 2, x + size - 2, y + size - 2), outline=accent, width=stroke)
        draw.line((x + size*.27, y + size*.53, x + size*.43, y + size*.70,
                   x + size*.75, y + size*.32), fill=accent, width=stroke)
    elif kind % 6 == 1:
        draw.rounded_rectangle((x + 3, y + size*.14, x + size*.9, y + size*.86),
                               radius=size//7, outline=accent, width=stroke)
        draw.line((x + size*.48, y + size*.32, x + size*.48, y + size*.7), fill=accent, width=stroke)
        draw.line((x + size*.28, y + size*.53, x + size*.68, y + size*.53), fill=accent, width=stroke)
    elif kind % 6 == 2:
        draw.arc((x+1, y+1, x+size-1, y+size-1), start=208, end=332, fill=accent, width=stroke)
        draw.arc((x+size*.18, y+size*.19, x+size*.82, y+size*.83), start=210, end=330, fill=accent, width=stroke)
        draw.ellipse((x+size*.46, y+size*.68, x+size*.54, y+size*.76), fill=accent)
    elif kind % 6 == 3:
        draw.rounded_rectangle((x+1, y+size*.2, x+size*.86, y+size*.8), radius=5, outline=accent, width=stroke)
        draw.rectangle((x+size*.9, y+size*.36, x+size*.98, y+size*.64), fill=accent)
        draw.rectangle((x+size*.14, y+size*.33, x+size*.55, y+size*.67), fill=accent)
    elif kind % 6 == 4:
        draw.line((x+size*.52, y+size*.1, x+size*.52, y+size*.68), fill=accent, width=stroke)
        draw.line((x+size*.25, y+size*.46, x+size*.52, y+size*.73,
                   x+size*.79, y+size*.46), fill=accent, width=stroke)
        draw.line((x+size*.12, y+size*.88, x+size*.9, y+size*.88), fill=accent, width=stroke)
    else:
        draw.polygon([(x+size*.5,y+2),(x+size*.96,y+size*.5),(x+size*.5,y+size-2),
                      (x+size*.04,y+size*.5)], outline=accent, width=stroke)


def paint(c, root: Path, regular: Path, bold: Path):
    group, n, text = c["primary_group"], c["index"], c["text"]
    rng = random.Random(f"ocr-corpus-v1:{c['id']}")
    size = [(960, 540), (640, 360), (800, 450), (720, 480), (960, 540), (864, 480)][n]
    if group == "small_text":
        size = (960, 540)
    if group == "short_buttons":
        size = (640, 420)
    w, h = size
    dark = group == "dark_clear" or (group not in ("light_clear",) and n % 2)
    bg = (16, 23, 35) if dark else (236, 240, 244)
    surface = (27, 39, 54) if dark else (255, 255, 255)
    edge = (54, 73, 92) if dark else (211, 220, 230)
    ink = (243, 247, 253) if dark else (25, 39, 57)
    accent = (101, 211, 241) if dark else (0, 102, 187)
    im = Image.new("RGB", size, bg)
    draw = ImageDraw.Draw(im)
    margin = max(16, w // 24)
    panel = (margin, margin, w-margin, h-margin)
    draw.rounded_rectangle((panel[0]+3, panel[1]+6, panel[2]+3, panel[3]+6), radius=21,
                           fill=(13, 20, 28) if dark else (214, 220, 228))
    draw.rounded_rectangle(panel, radius=20, fill=surface, outline=edge, width=2)
    draw.rounded_rectangle((margin+18, margin+22, margin+24, h-margin-22), radius=3, fill=accent)

    if not text:
        # True empty references, including shapes and a flat low-information ROI.
        if n == 0:
            im = Image.new("RGB", size, surface)
        elif n == 1:
            for k in range(4):
                x = margin+70+k*(w-2*margin-140)//4
                icon(draw, x, h//2-32, 64, accent, k)
        elif n == 2:
            for k in range(7):
                x = w//5 + (w//11)*k
                v = rng.randrange(35, h//3)
                draw.rounded_rectangle((x, h*2//3-v, x+w//22, h*2//3), radius=5, fill=accent)
        elif n == 3:
            for k in range(4):
                draw.ellipse((w//2-95+k*18, h//2-95+k*18, w//2+95-k*18, h//2+95-k*18),
                             outline=edge if k % 2 else accent, width=3)
        elif n == 4:
            for k in range(6):
                x, y = rng.randrange(w//4, w*3//4), rng.randrange(h//4, h*3//4)
                draw.rounded_rectangle((x-28,y-18,x+28,y+18), radius=14, fill=edge)
        else:
            icon(draw, w//2-52, h//2-52, 104, accent, 5)
        lines = []
        fontsize = 0
    else:
        # Exactly the text specified in the manifest, no decorative labels.
        x = margin + 45 + (78 if group == "icons" else 0)
        avail = w - x - margin - 40
        fontsize = [34, 29, 32, 30, 35, 33][n]
        if group == "small_text":
            fontsize = [16, 14, 18, 15, 17, 16][n]
        elif group == "short_buttons":
            fontsize = 31
        elif group == "url_codes":
            fontsize = [27, 33, 26, 30, 29, 28][n]
        elif group == "multiline":
            fontsize = [27, 24, 26, 25, 30, 27][n]
        fontfile = bold if group in ("short_buttons", "icons") else regular
        values = text.split("\n")
        while True:
            font = ImageFont.truetype(str(fontfile), fontsize)
            widths = [draw.textlength(line, font=font) for line in values]
            if max(widths) <= avail:
                break
            fontsize -= 1
            if fontsize < 12:
                raise ValueError(f"Text does not fit: {c['id']}")
        row = max(fontsize*2, 31) if group == "short_buttons" else max(int(fontsize*1.5), 24)
        total = len(values)*row
        # Vary vertical placement without changing reading order.
        y = (h-total)//2 + rng.randint(-min(22, margin), min(22, margin))
        lines = []
        if group == "icons":
            icon(draw, margin+42, y-5, 60, accent, n)
        for j, line in enumerate(values):
            yy = y + j*row
            if group == "short_buttons":
                draw.rounded_rectangle((x-15, yy-9, x+max(120, int(widths[j])+18), yy+fontsize+8),
                                       radius=9, outline=edge, width=2,
                                       fill=(39, 55, 72) if dark else (243, 247, 252))
            draw.text((x, yy), line, font=font, fill=ink, anchor="lt")
            # Pillow gives full text ink bounds (including descenders/accents).
            bbox = list(draw.textbbox((x, yy), line, font=font, anchor="lt"))
            if not (0 <= bbox[0] < bbox[2] <= w and 0 <= bbox[1] < bbox[3] <= h):
                raise ValueError(f"Invalid bounds: {c['id']}: {bbox}")
            lines.append({"text": line, "bbox": bbox})
    path = root / f"{c['id']}.png"
    im.save(path, format="PNG", optimize=True)
    groups = [group, "dark" if dark else "light"]
    if text and fontsize >= 24:
        groups.append("clear")
    return {**c, "groups": groups, "image": path.name, "width": w, "height": h,
            "font_px": fontsize, "lines": lines,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("build-ocr-corpus"))
    parser.add_argument("--font", type=Path)
    parser.add_argument("--bold-font", type=Path)
    args = parser.parse_args()
    regular, bold = font_paths(args.font, args.bold_font)
    # Never overwrite a user folder, old run or report.
    if args.out.exists() and (not args.out.is_dir() or any(args.out.iterdir())):
        raise SystemExit(f"Output must be a new or empty directory: {args.out}")
    args.out.mkdir(parents=True, exist_ok=True)
    scenes = []
    for group, values in CASES.items():
        assert len(values) == 6
        for n, (text, vi, tokens) in enumerate(values):
            text = unicodedata.normalize("NFC", text)
            vi = unicodedata.normalize("NFC", vi) if vi is not None else None
            assert all(token in text and (vi is None or token in vi) for token in tokens)
            scene = {"id": f"{group}-{n+1:02}", "index": n, "primary_group": group,
                     "split": "dev" if n < 4 else "holdout", "language": "vi-VN" if group == "vietnamese" else "en-US",
                     "text": text, "translation_vi": vi, "protected_tokens": tokens}
            scenes.append(paint(scene, args.out, regular, bold))
    assert len(scenes) == 60 and sum(s["split"] == "dev" for s in scenes) == 40
    font = ImageFont.truetype(str(regular), 24).getname()
    manifest = {"version": 1, "description": "Original synthetic scenes, no device data",
                "font_family": list(font), "pillow": PILLOW_VERSION, "scenes": scenes}
    (args.out / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Generated {len(scenes)} scenes (40 dev, 20 holdout) in {args.out}")


if __name__ == "__main__":
    main()
