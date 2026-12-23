# USB video-only: phép thử đầu tiên với server tự build

**2026-12-23.** Mục đích: xác minh các mốc MediaCodec/socket trên Android
và đối chiếu PTS với client, không phải đánh giá tốc độ trước/sau tối ưu.
Android SDK Platform 37.2 rev 2, Build Tools 37.0.0, JDK 21; hai bản build
server độc lập cho cùng SHA-256. 45/45 unit test của server đạt qua
JUnitCore. Không chạy Gradle đầy đủ do dung lượng còn khoảng 3,27 GiB.

| Thành phần thực tế | Giá trị |
|---|---|
| Source | scrcpy 5.2, HEAD `ac19d5fc` + bộ đo đang phát triển |
| Client release LTO | `f65fd01491c85abef4ac7652dc8ea6e043a9165edfbb488e6caa8f59bc5ec276` |
| Server thử lần này | `934c9b095b39f1bdfb03491236f3c3670ed99700d4fd95fa9205cdd6e604d533`, 107.630 byte |
| Thiết bị / kết nối | Xiaomi Android 17, USB; phía PC Intel UHD 630 |
| Encoder / decoder | `c2.qti.avc.encoder`, H.264/D3D11VA; SDL direct3d11, texture 864×1920 |
| Cấu hình | Ca A, max-size 1920, 60 FPS, 12 Mbps, video-buffer=0, no-control, no-audio |
| Nội dung | Clip tổng hợp đã xác minh hash; không lưu màn hình, âm thanh, logcat hoặc serial |
| File gốc cục bộ | `build-perf/benchmarks/b05-paired-20261223-111520/paired-usb-01.*` |

Chạy [driver](../../benchmarks/fixture/README.md) với `--runs 1`, trỏ
`--server` vào artifact đã build và truyền hash ở trên qua
`--source-server-sha256`. Trình phát báo đến 150,000 s; cửa sổ chuyển động
được xác minh 105,005 s sau warm-up. Client exit 0, không bị buộc dừng;
**runner exit 1 đúng thiết kế** do capture Android không hoàn chỉnh.
Phiên thử và tunnel riêng đã đóng. Không coi đây là kết quả qua M1.

| Chỉ số quan sát được | Giá trị | Phạm vi |
|---|---:|---|
| Host: sự kiện ghi / mất | 53.366 / 0 | Footer hoàn chỉnh |
| Android: sự kiện đọc hợp lệ | 35.603 | Thiếu footer; tổng mất N/A |
| PTS khớp / thiếu một phía / trùng | 8.882 / 23 / 0 | Cả phiên, host recv ↔ Android write_end |
| Chờ MediaCodec output p95 | 21,396 ms | 8.904 cặp quan sát; gồm cả đợi nguồn, **không phải thời gian encode** |
| Ghi socket p95 | 0,295 ms | 8.887 cặp quan sát; 13 cặp không đủ hai mốc |
| Host FPS / p95 khoảng present | 59,18 / 22,152 ms | Cửa sổ chuyển động, 1 lượt |
| Host nhận packet → SDL present p95 | 1,210 ms | Không phải độ trễ tới pixel |

Không lấy hai đồng hồ thiết bị khác nhau trừ nhau; độ trễ một chiều, camera,
bật/tắt telemetry, so sánh chất lượng và trung vị 5 lượt đều **N/A**.
Thiếu 23 cặp PTS không có nghĩa mất 23 frame video. Vì không có footer,
không thể xác định từ lượt này bộ đệm Android mất bao nhiêu sự kiện.
Chỉ dùng để điều tra đóng phiên và chất lượng phép đo; chưa chọn thuật
toán giải mã/render để tối ưu.

## Probe cuối clip sau bản sửa SPSC

Đã chạy đúng **một** lượt với `--runs 1 --teardown-smoke`, chỉ phát từ
137,017 s đến 150,000 s, không gộp vào số liệu 150 s ở trên. Client
`a5c2fd0497601e14b68d6ea06f364ce028a1c1d8bf0a0eb997c9150fb923df25`;
server `533e096f99056b588b6bb6dff999505c03a18e632478a20203cb469990e4482c`.
Ca A video-only, cùng encoder/decoder, USB và nguồn tổng hợp. Thư mục gốc:
`build-perf/benchmarks/b05-short-20261223-112319/`.

- Host: **4.652 sự kiện/0 mất**. Android: **3.327** sự kiện được collector
  chấp nhận; 830 cặp output, 830 cặp ghi (mỗi nhóm 0 cặp thiếu/không thứ
  tự/trùng trong dữ liệu nhận). Ghép xuyên thiết bị: 775 PTS duy nhất,
  55 chỉ có ở Android, **đều sau PTS cuối cùng phía PC đã nhận**. Trong
  miền PTS giao nhau của phiên 1/epoch 0, 775/775 khóa khớp, không có lỗ
  ở giữa. Đây không phải suy luận độ trễ hoặc số frame bị mất.
- Chỉ dấu vòng đời ghi được `host_killing_server`: watchdog PC một giây
  thực sự đã buộc dừng tiến trình server. Do không có footer Android, bộ
  đếm mất cuối cùng của Android vẫn N/A; client exit 0, runner exit 1.
  Chuyển động sau khi hết clip **chưa đủ** để bảo đảm đóng phiên.
- Phiên thử và kết nối fixture đã dừng, không chạy thêm lượt 150 s / ma
  trận. Cần xác minh riêng cách đánh thức encoder khi phía PC ngắt socket
  video ở chế độ không có control rồi mới chạy lại đầy đủ.

Để tái tính phần biên PTS cho probe: đọc hai JSONL bằng
`benchmarks/merge/telemetry.py:read_trace`; lấy khóa
`(session, epoch, pts_us)` cho `packet_recv` (host) và `write_end`
(Android), loại config và PTS null. Với phiên 1/epoch 0 của probe không
có khóa trùng. Phân loại `Android − host` theo PTS nhỏ hơn min, nằm giữa,
lớn hơn max PTS của host: lần lượt **0, 0, 55**; `host − Android` rỗng.
Trong lượt dài trước đó, `host − Android` có 12 khóa ở giữa và
`Android − host` có 11 khóa ở cuối; hai lượt không phải cặp A/B kiểm soát.

## Probe EOF đạt B05/B06

**2026-12-23, USB ca A video-only.** Người dùng cho phép tối đa hai probe
ngắn; chỉ chạy một vì probe đầu đạt tiêu chí. Cùng clip và thiết bị, H.264
`c2.qti.avc.encoder`, D3D11VA/direct3d11, 864×1920. Thay đổi cần kiểm
chứng là đóng phiên có telemetry mà không mất footer; không đo hiệu năng
trước/sau. Cả runner lẫn client exit 0, không buộc dừng. Phiên và tunnel
đã đóng. Không ghi hình hoặc âm thanh.

| Bằng chứng | Giá trị quan sát |
|---|---|
| Client SHA-256 | `c6f746ac13f1307fa3964fbbd1ae95fb531efd429325dbd5525ca661498a9765` |
| Server SHA-256 | `9bf74e18a386ad9e1b96275b339c86d6c99350de817bb09cb0cb9e9641ecba86` |
| Phát thực tế | 137,017 s → 140,000 s (bắt đầu đoạn tĩnh) → 150,000 s |
| Vòng đời | `server_video_peer_eof` rồi `server_screen_streaming_stopped`, không có marker watchdog kill |
| Windows / Android | 4.664 / 3.123 sự kiện; hai footer có tổng khớp số dòng thực, **0/0 sự kiện đo bị bỏ** |
| MediaCodec Android | 779 cặp dequeue; 0 lỗi dequeue, 0 cặp thiếu/trùng/sai thứ tự |
| Socket Android | 778 cặp ghi thành công, 1 lần ghi lỗi ở packet cuối khi đóng; loại khỏi thời gian ghi thành công, không tính là mất sự kiện telemetry |
| Ghép PTS | 777/777 PTS nhận ở host ghép duy nhất với Android; 1 lần ghi thành công khác chỉ nằm ở Android, sau PTS cuối của host; 0 khóa trùng |

Các trace thô và marker có ở
`build-perf/benchmarks/b05-eof-20261223-113803/teardown-smoke.*`; tệp
`.diagnostic.json` ghi rõ `m1_baseline: false`. Tái hiện bằng driver,
đường dẫn server thực, SHA ở bảng, `--runs 1 --teardown-smoke`.
Kiểm tra lại hai JSONL bằng `read_trace`, `match`, `correlate` trong
`benchmarks/merge/telemetry.py`; các fixture riêng đã kiểm tra resize,
epoch, PTS trùng, không có PTS và packet config. Probe thực chỉ có một epoch.
Độ trễ encode riêng, độ trễ một chiều, độ trễ hiển thị vật lý: **N/A**.

Đủ bằng chứng chức năng B05 và B06. Chưa có số p95/overhead đại diện
cho toàn bài đo B07. Bước USB tiếp theo là 5 cặp xen kẽ
`--compare-overhead --runs 5`, cùng binary/server và observer, giữ nguyên
ngưỡng 3%: 10 × 150 giây = 25 phút clip, dự trù 27–30 phút cả chuẩn bị
và đóng phiên. Không chạy lượt đó trong lượt duyệt các probe ngắn.
