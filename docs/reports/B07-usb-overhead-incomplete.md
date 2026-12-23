# B07 · USB video — một cặp OFF/ON, chưa nghiệm thu

**2026-12-23, scrcpy 5.2, Windows/USB, video-only.** Mục tiêu là định lượng ảnh hưởng của bộ đo chi tiết trên nhịp trả về của lệnh present (không phải lúc pixel xuất hiện). Kế hoạch: 5 cặp, mỗi lượt 150 giây, thứ tự cặp đổi chiều. Ngưỡng đã chốt trước: hai phép so trung vị không tăng quá 3%. Đây không phải kết quả nghiệm thu B07/M1.

## Tái hiện và dữ liệu gốc

- HEAD `ac19d5fc07d4fa6c14afd90c9f882952f7a5b59b` + working tree. Client Windows release LTO `c6f746ac13f1307fa3964fbbd1ae95fb531efd429325dbd5525ca661498a9765`; server Android `9bf74e18a386ad9e1b96275b339c86d6c99350de817bb09cb0cb9e9641ecba86`.
- [Môi trường](../../benchmarks/environment.md). Cùng clip trung tính 150 giây, cùng bộ lấy mẫu present ở cả hai nhánh. USB A: H.264, 12 Mbit/s mục tiêu, cạnh ≤1920, cap 60 FPS, video buffer 0; `c2.qti.avc.encoder` → H.264/D3D11VA → direct3d11, **864×1920** thực. Không sử dụng âm thanh, tính năng điều khiển hay ghi màn hình.
- `python -B -u benchmarks/fixture/run_host_video.py` với đường dẫn ADB/client/server/UCRT/clip, `--runs 5 --compare-overhead --source-server-sha256 <SHA server ở trên> --out <thư mục mới>`. Kết quả cục bộ: `build-perf/benchmarks/b07-overhead-20261223-114057/`. Kết thúc sớm theo thiết kế, **exit 1** sau lượt 3; giải phóng scrcpy và đường hầm riêng. Các tệp gốc được giữ nguyên.
- `python -B benchmarks/report/overhead_ab.py <thư mục>`: **exit 2**, 2 lượt hợp lệ trong 3 lượt thu ([JSON tổng hợp không chứa nội dung thiết bị](../../benchmarks/baseline/B07-usb-overhead-incomplete.json)); `python -B benchmarks/report/diagnose_ab.py <thư mục>`: exit 0, chỉ lượt ON hợp lệ được phân tích. Các mốc 0→150 giây là thời gian media; 30 giây làm nóng, 10 giây cuối tĩnh. Phép so chính dùng khoảng 30→135 giây (105 giây động), chừa 5 giây trước phần tĩnh; không đưa khung đứng vào FPS. Không đổi cửa sổ sau khi đo.

## Kết quả

| Lượt | Telemetry chi tiết | p95 khoảng cách present (ms) | Số khoảng động | Trạng thái |
|---|---|---:|---:|---|
| 1 | OFF | 23,035 | 6.200 | Đạt kiểm tra từng lượt |
| 2 | ON | 22,562 | 6.214 | Đạt kiểm tra từng lượt |
| 3 | ON | N/A | N/A | Đã phát hết clip, Android thiếu footer hợp lệ; loại cả lượt |
| 4–10 | – | N/A | N/A | Không chạy |

**Lượt 2, đoạn động:** 59,19 FPS; present p50/p99 16,669/35,289 ms; 0 lần ngắt present >250 ms. 6.216 PTS Android↔PC ghép duy nhất, không thiếu/trùng trong khoảng chung; PC nhận 6.216 và thay 0 frame. Mức bitrate 1,062 Mbps là bitrate **thực của fixture**, không phải thông số cấu hình. PC tổng cộng 53.402 sự kiện, Android 35.609, cả hai footer báo 0 mất/0 lỗi Android.

| Cặp mốc cục bộ (lượt 2) | p95 (ms) | Cách đọc |
|---|---:|---|
| Android: chờ output MediaCodec | 21,720 | Bao gồm chờ nguồn hình; **không phải** thời gian encode riêng |
| Android: ghi socket | 0,282 | Thời gian gọi ghi, không phải thời gian truyền một chiều |
| PC: chờ trong hàng đợi | 0,042 | Không thấy bằng chứng tích tụ ở lượt này |
| PC: dequeue → decoder output | 0,444 | Bao gồm tác động backpressure |
| PC: nhận packet → present | 1,180 | Bao chồng một số mốc trên; không phải input-to-display |

**Lượt 3:** client exit 0, không bị ép dừng; thấy `server_video_peer_eof` rồi `server_screen_streaming_stopped`. Host footer 53.264 sự kiện/0 mất, bộ quan sát present 8.872/0 mất. Android giữ được 35.516 dòng nhưng không có footer được bộ thu xác thực; có một `dequeue_out` trong phiên thiếu `dequeue_start` khớp. Không thể suy ra tổng số sự kiện nguồn, nguyên nhân cụ thể hay mức overhead từ lượt này. Không vá footer hay khôi phục bằng số đếm suy diễn.

## Quyết định

**Sửa sau phép đo, chỉ khi dùng bộ benchmark:** hai luồng log của client/ADB
đã từng dùng chung pipe; bên thu còn có race giữa timeout đọc hàng đợi và
bản ghi cuối. Fixture tái hiện được hai cơ chế, nhưng không có dữ liệu gốc
để khẳng định cơ chế nào gây thiếu mốc cụ thể ở lượt 3. Harness mới rút hết
hàng đợi, dùng hai pipe độc lập và mã lỗi đã lọc; native log tách sang
stderr như nhau ở cả OFF lẫn ON. Ứng dụng bình thường và giao thức video
không thay đổi; không sửa lại server hoặc các tệp phép đo cũ.

Bản client release LTO chuẩn bị cho lần kế tiếp:
`7cfeadc1e97b752d8c6c281c2f26418dccceb17787908e12344d43c42bc49837`
(SHA-256). Collector `split-stdio-v2` từ chối ghép hoặc resume với arm
`combined-stdio-v1` ở trên. Kiểm tra Meson debug 16/16; cả debug và
release phân luồng đúng 4/4 chế độ trên executable thật mà không dùng ADB.
97/97 test Python đạt (collector 8, fixture 51, preflight 9, present 9,
report 20), test marker/idle/postroll bằng Node đạt, hai kiểm tra Git diff
đều sạch. Fixture mô phỏng race/pipe và kiểm tra manifest không thay thế
xác minh USB.

- **Đo lại.** Một cặp không đủ để nói bộ đo nhanh hơn/chậm hơn hay đạt ngưỡng 3%. Không tổng hợp với binary khác; không mở V01–V08 khi M1 chưa đạt.
- CPU/GPU/RAM/VRAM, chất lượng chữ/màu, độ trễ vật lý, một chiều và encode riêng: **N/A** ở phép thử này. Chưa có bảng xếp hạng nút thắt tổng quát. Chưa đo LAN/các ca còn lại. [Cách chuẩn bị LAN](../../benchmarks/fixture/LAN.md) chỉ là hướng dẫn, không phải bằng chứng đo.
- Một lần chạy lại sau khi sửa phải sử dụng cùng bản client/server cho cả 10 lượt, chỉ bắt đầu khi điện thoại đã sẵn sàng và được cho phép. Không cần đổi cài đặt Android để thử lại USB.
