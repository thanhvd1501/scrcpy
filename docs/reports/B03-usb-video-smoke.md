# B03 · USB Windows x64, 2026-12-23 — đạt probe video-only

**Kết luận:** người dùng đã duyệt bỏ yêu cầu audio trong phạm vi M1–M2. B03
đạt với bằng chứng probe video-only đã có ở bên dưới, không chạy phép đo mới
khi cập nhật phạm vi. Ca A có audio ban đầu thất bại vì không mở được thiết
bị phát mặc định; kết quả đó không thay đổi. Không thay cấu hình hệ thống để
ép ca A qua. Probe ngắn chưa đủ điều kiện nghiệm thu toàn M1/M2.

## Khả năng tái hiện

- Baseline: `ac19d5fc`, release LTO + server chính thức 5.2 đối chiếu SHA-256. Ứng viên: cùng HEAD và bộ thư viện, có B04 ở working tree. Xem [toolchain, đường dẫn binary](../../benchmarks/environment.md). Không chạy client 5.1 trên PATH.
- USB đã cho phép, Xiaomi 23116PN5BC, Android 17; đây không phải phép đo Wi-Fi. Phát [clip thử tổng hợp 1280×720/120 fps](../../benchmarks/fixture/README.md) đã được người dùng duyệt bằng trình phát sẵn có. Hai bản dùng cùng cấu hình: H.264, cạnh tối đa 1920, 60 FPS, 12 Mbps, buffer 0, hwdec auto, cửa sổ rộng 640. Không điều khiển/đánh thức điện thoại, không ghi video hoặc log riêng tư. Cửa sổ đo ngắn không xác định được chính xác vị trí phát trong clip.
- Tùy chọn dùng chung: `--select-usb --video-codec=h264 --max-size=1920 --max-fps=60 --video-bit-rate=12M --video-buffer=0 --hwdec=auto --print-fps --no-control --no-power-on --window-width=640 -V debug`. Chỉ giữ log kỹ thuật đã lọc.

| Phiên | Kết quả thực tế |
|---|---|
| Bản gốc: liệt kê encoder bằng `--select-usb --list-encoders` | Exit 0. H.264 `c2.qti.avc.encoder` (HW), `c2.android.avc.encoder` (SW); HEVC `c2.qti.hevc.encoder` (HW). |
| Bản gốc: ca A, thêm `--time-limit=6` | Exit 1: `Could not open audio device: No default audio device available`. WASAPI và DirectSound ở phiên Windows tương tác đều báo 0 playback endpoint; registry có 5 render endpoint, 0 active. Không dùng dummy để coi là đạt. |
| Bản gốc: thêm `--no-audio --time-limit=8` | Exit 0. Encoder Qualcomm H.264; SDL Direct3D11, D3D11VA 864×1920; đã render hình. |
| Bản đo B04: như phiên video-only trên, thêm `--telemetry=FILE` | Exit 0, cùng encoder/decoder và kích thước. 2.924 sự kiện, 0 mẫu telemetry mất; 487 frame nhận ở bộ đệm hiển thị, 10 frame bị thay, 477 lần present thành công. |

## Kết quả của probe (không phải so sánh A/B)

| Chỉ số p95, toàn bộ trace ngắn bản đo | Giá trị | Số cặp ghép |
|---|---:|---:|
| Đợi trong hàng đợi packet trên PC | 0,084 ms | 487 |
| Dequeue đến nhận frame, gồm cả chờ phía sau decoder | 1,032 ms | 487 |
| Nhận packet trên PC đến SDL present trả về | 2,662 ms | 477 |

[JSON tổng hợp](../../benchmarks/baseline/B03-usb-video-only-smoke.json). Trace gốc không có pixel/audio/input/serial, chỉ giữ trong `build-perf/benchmarks/usb-video-smoke-01.jsonl` tại máy thử. Các số trên bao gồm khởi động; không có cửa sổ chuyển động chính thức, không phải độ trễ thao tác/màn hình vật lý, không thể dùng để kết luận mức cải thiện. Không có p95 đối chứng, số đo overhead, chất lượng hình ảnh đối chiếu, đồng bộ A/V, CPU/GPU hay số lần lặp đủ chuẩn.

## Gỡ chặn

Sau probe ban đầu đã có [5 lượt đo bổ trợ phía PC](B07-usb-host-video-only.md).
Đây không phải phép đo server Android mới hay toàn bộ ma trận M1.

1. Tiếp tục các ca với `--no-audio` theo phạm vi video-only. Nếu sau này khôi phục phạm vi audio, vào **Settings → System → Sound → Output**, kết nối/chọn đầu ra mặc định, nghe thử bằng **Test**, rồi chạy lại ca A **không** có `--no-audio`. Chưa xác minh audio hoặc đồng bộ A/V.
2. Để kiểm chứng B05, cài/chọn Android SDK có platform **37.2** và build-tools **37.0.0** qua SDK Manager, xem và tự chấp nhận license; nên chọn ổ còn đủ trống (~3,6 GiB còn lại ở ổ C khi kiểm tra). Xem [lệnh Gradle và collector](../../benchmarks/android/README.md). Chỉ dùng server build từ mã đã sửa để đo Android; server stock 5.2 không có telemetry mới.
3. Hoàn tất B06, rồi chạy ma trận M1 theo đúng nhịp khởi động 30 giây, đo 120 giây, lặp 5 lần mỗi ca khả dụng. Ghi rõ ca Wi-Fi/camera còn thiếu, không ghi đè kết quả. Đến khi nghiệm thu M1 mới mở V01–V08.
