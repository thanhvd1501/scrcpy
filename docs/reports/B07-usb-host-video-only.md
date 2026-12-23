# USB video-only: năm lần phát clip thật, chưa nghiệm thu M1

**2026-12-23 · B03/B07 bổ trợ.** Điện thoại Xiaomi Android 17 đã mở khóa;
người dùng chủ động đóng client scrcpy khác trước khi bắt đầu. Chỉ phát clip
tổng hợp được phép. Không ghi video, audio, clipboard hay nội dung cá nhân.
Không dùng số liệu này để kết luận một thay đổi đã tăng FPS hay giảm độ trễ.

## Cách đo

- [Môi trường và build](../../benchmarks/environment.md): Windows x64,
  Intel UHD 630, scrcpy 5.2 `ac19d5fc` + B04 ở working tree, release LTO.
  **Bản đã đo** dùng bộ đệm telemetry try-lock ban đầu, SHA-256 executable
  `f910b114e49152fec02e82186dd0901dafabda28550082b382933ecc1cfabbcc`.
  Cả 5 lượt dùng **cùng** binary và server 5.2 stock đã kiểm tra hash.
- H.264, 12 Mbps mục tiêu (không phải bitrate thực), max-size 1920,
  max-fps 60, video-buffer 0, hwdec auto, cửa sổ rộng 640. Đã xác nhận
  qua từng log: encoder `c2.qti.avc.encoder`, decoder H.264/D3D11VA,
  texture 864×1920, SDL direct3d11. USB; audio/control/power-on đều tắt.
- [Trình phát và lệnh chạy](../../benchmarks/fixture/README.md): clip đã
  kiểm tra SHA, 1280×720/120, **tải toàn bộ vào RAM trên Android** qua
  localhost trước khi đo, phát mute trong Chrome. Chỉ trao đổi mốc số nhỏ
  khi đo. Cách phát khác probe Xiaomi ban đầu; không so hai bộ số như A/B.
  Không xác nhận được 120 Hz vật lý chỉ từ frame rate của file.
- Mỗi lượt 150 giây: chạy nóng 30 s, chuyển động tới 140 s, tĩnh 10 s,
  phát xong tới 150 s. Cửa sổ động phía PC giữ khoảng 30–135 s (~105 s)
  để loại cạnh chuyển pha. Mốc browser và QPC phía PC riêng biệt; các mốc
  dùng xác định cửa sổ, **không** trừ chéo hai đồng hồ để tính độ trễ.
- Nhiệt độ pin lấy trong lượt đầu: 33,0 °C, không theo dõi liên tục.
  Máy hoạt động bình thường; không cách ly toàn bộ tải nền của Windows.

## Kết quả

| Lượt | Mốc đã ghi / mất trong cả trace | FPS động (thực hoặc khoảng chẩn đoán) | p95 đợi hàng đợi PC (ms) | p95 nhận packet → SDL present trả về (ms) |
|---|---:|---:|---:|---:|
| 1 | 52.813 / 1 | 58,6823–58,6919 | 0,038 | 1,161 |
| 2 | 52.603 / 1 | 59,0110–59,0206 | 0,052 | 1,451 |
| 3 | 52.921 / 1 | 58,7806–58,7902 | 0,057 | 1,374 |
| 4 | 52.982 / 0 | **58,7044** | 0,056 | 1,447 |
| 5 | 53.052 / 1 | 58,8116–58,8212 | 0,068 | 1,650 |

Cả 5 tiến trình thoát 0, có đủ mốc phát và footer. Tổng 264.371 sự kiện ghi
được, 4 sự kiện đo không ghi được; **không đồng nghĩa mất 4 frame video**.
Ở lượt có mất mẫu, khoảng chẩn đoán lấy số lần present quan sát được và
giới hạn tối đa nếu toàn bộ dấu mốc bị mất là present trong cửa sổ động;
hai đầu khoảng trong bảng được làm tròn ra ngoài. Các p95 tương ứng chỉ
mô tả **những cặp đã ghép duy nhất**, không phải p95 hoàn chỉnh của cả trace.
Số cặp nhận/present từng lượt: 6.161, 6.197, 6.172, 6.164, 6.176.

Chỉ lượt 4 đủ điều kiện cho số chính xác (cửa sổ 105,001 s): p50/p95/p99
khoảng cách present 16,618/23,368/36,595 ms; **0 frame bị thay trong 6.164
frame nhận ở bộ đệm**; 0 khoảng present >250 ms. Bitrate payload thực 1,052
Mbps. Bộ quan sát tiến trình độc lập lấy 53 mẫu RAM và 52 khoảng CPU, phủ
104,72 s; trung vị CPU chuẩn hóa theo 12 CPU logic 0,45%, working set 97,46 MiB.
Không thu trace GPU toàn hệ thống; GPU/VRAM N/A.

**Trung vị 5 lượt: N/A** (1/5 trace hoàn toàn không mất mẫu). Không đo A/B
bật/tắt telemetry bằng công cụ độc lập; chưa có telemetry encoder/socket
Android, đối chiếu chất lượng hình, LAN hoặc camera 240 FPS. Thời gian tới
khi SDL trả về không phải độ trễ tới pixel hay input-to-display. Chưa có căn cứ
để chọn một tối ưu decoder/render ở giai đoạn 02.

[JSON kết quả và giới hạn từng lượt](../../benchmarks/baseline/B07-usb-host-video-only-5x150.json).
Trace, log chọn lọc, dữ liệu CPU/RAM và bản sao executable đối chứng được giữ
cục bộ ở `build-perf/benchmarks/host-video-only-20261223-103000/`.
Không đưa các file này vào Git. Trình thử đã dừng các client do nó tạo,
gỡ đúng đường hầm tạm, trả lại điện thoại; không tắt ứng dụng riêng.
