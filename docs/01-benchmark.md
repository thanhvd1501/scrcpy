# 01 · Đo hiệu năng và xác định điểm nghẽn

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| B01 | DONE | - | [benchmarks/environment.md](../benchmarks/environment.md) | Ghi HEAD và công cụ tìm thấy, đánh dấu thiết bị thiếu |
| B02 | DONE | - | Meson debug/release | Ghi số test pass/fail và đường dẫn binary, không chấp nhận 0 test |
| B03 | DONE | B01 B02 | [probe USB](reports/B03-usb-video-smoke.md) | Đã đối chiếu phiên bản/encoder và phiên A video-only có hình; audio ngoài phạm vi được người dùng duyệt |
| B04 | DONE | - | app/src/telemetry.* và app/tests | Theo B04a–d trong hướng dẫn AI, test tràn và tắt tính năng |
| B05 | DONE | B04 | [Probe USB với EOF và hai footer](reports/B05-usb-paired-pilot.md#probe-eof-đạt-b05b06) | 3.123 mốc Android/0 mất; 779 cặp dequeue, 778 cặp ghi thành công; lỗi ghi cuối tách riêng |
| B06 | DONE | B04 B05 | [Probe thực + fixture](reports/B05-usb-paired-pilot.md#probe-eof-đạt-b05b06) | 777/777 PTS host ghép duy nhất; 1 PTS Android ở đuôi, không trùng; 2 footer, không trừ chéo đồng hồ |
| B07 | BLOCKED | B03 B06 B09 | [USB A: 5/5 cặp v3](reports/B07-usb-v3-5pairs.md), [lịch sử](reports/B07-usb-split-overhead.md) | Đạt riêng overhead USB A (+0,56% / +1,14% dưới ngưỡng 3%). Chưa đủ các ca đối chứng, USB/LAN, số đo tài nguyên và chất lượng. Không ghép với dữ liệu cũ. |
| B08 | BLOCKED | B03 | benchmarks/camera | B03 video-only đã đạt; chưa có phép đo camera ngoài 240 FPS/ảnh gốc |
| B09 | DONE | B04 | benchmarks/report | Fixture mốc 1–100 trả p95=95 theo nearest rank, mẫu rỗng trả N/A |

[Chỉ mục](README.md) · 1–2 tuần · Đầu ra M1

**Phạm vi đã điều chỉnh ngày 2026-12-23:** người dùng cho phép bỏ yêu cầu kiểm
chứng audio trong M1–M2 và tiếp tục video-only. Các ca thực nghiệm đều dùng
`--no-audio`; không thay mặc định của ứng dụng hoặc hạ tiêu chí đo video.
Lỗi mở thiết bị phát âm thanh của ca A ban đầu vẫn được lưu trong báo cáo.
Đo âm thanh và đồng bộ A/V là ngoài phạm vi hiện tại, chưa được xác minh.

## Tuần 1 — Dựng môi trường và bộ đo

- [x] **B01** Ghi commit, CPU, GPU, driver, tần số màn hình PC, model Android, phiên bản OS, chế độ tiết kiệm pin, cáp, cổng USB và điều kiện Wi-Fi. Chọn một máy 60 Hz và một máy 120 Hz nếu có. Ghi rõ thiết bị còn thiếu.
- [x] **B02** Làm theo [hướng dẫn build](../doc/build.md) trong MSYS2 MinGW64 trên Windows. Dùng Android SDK/JDK tương thích. Tách bản debug kiểm thử khỏi bản release dùng đo. [Meson](../app/meson.build) chỉ đăng ký nhóm test client khi buildtype là debug.

```sh
meson setup build-debug --buildtype=debug
meson compile -C build-debug
meson test -C build-debug --print-errorlogs
meson setup build-perf --buildtype=release -Db_lto=true
meson compile -C build-perf
```

- [x] **B03** Dùng bản vừa build với đúng server cùng phiên bản. Kiểm tra đường dẫn binary trước khi chạy. Với nhiều máy, thêm `-s SERIAL`. Đã có [probe USB video-only](reports/B03-usb-video-smoke.md); lệnh sau giả định bản cần đo đã nằm trên PATH.

```sh
scrcpy --version
scrcpy --list-encoders
scrcpy --video-codec=h264 --max-size=1920 --max-fps=60 --video-bit-rate=12M --video-buffer=0 --hwdec=auto --print-fps --no-audio
```

- [x] **B04** Bổ sung bộ đo tùy chọn ở [demuxer](../app/src/demuxer.c), [decoder](../app/src/decoder.c), [screen](../app/src/screen.c) và [FPS counter](../app/src/fps_counter.c). Dùng đồng hồ đơn điệu, ghi lúc nhận đủ packet, vào/ra hàng đợi, nhận frame từ FFmpeg và gọi present. Gom sự kiện trong bộ đệm giới hạn, ghi file theo lô ngoài luồng render.
- [x] **B05** Phía Android, đo thời gian chờ output và thời gian ghi socket tại [SurfaceEncoder](../server/src/main/java/com/genymobile/scrcpy/video/SurfaceEncoder.java) và [Streamer](../server/src/main/java/com/genymobile/scrcpy/device/Streamer.java). Thời gian chờ output gồm cả chờ nguồn hình. Chỉ báo cáo thời gian encode riêng khi có mốc đầu vào tương ứng.
- [x] **B06** Ghép frame theo phiên, lần đổi cấu hình và PTS khi hợp lệ. Tách packet cấu hình và frame không ghép được. Không trừ trực tiếp hai đồng hồ khác máy. Ghi độ trễ một chiều là N/A nếu chưa hiệu chỉnh đồng hồ và sai số.

## Tuần 2 — Chạy ma trận

| Ca | Thay đổi so với lệnh B03 | Mục đích |
|---|---|---|
| A | USB, giữ nguyên | Đường chuẩn |
| B | Wi-Fi cùng LAN | Chi phí đường truyền |
| C | USB, tắt giải mã phần cứng bằng `--hwdec=disabled` | So sánh CPU/GPU |
| D | Thử H.265 rồi AV1 khi có encoder | So cùng bitrate và độ phân giải |
| E | Tăng giới hạn lên 120 FPS trên máy phù hợp | Kiểm tra độ đều khung hình |
| F | Wi-Fi, lần lượt thêm jitter 10/30 ms, mất gói 1/3%, giới hạn 6 Mbps trên mạng thử | Kiểm tra tắc nghẽn và hồi phục |
| G | Lặp A video-only khi bật ghi hình | Cô lập chi phí ghi video; so sánh audio ngoài phạm vi |

- [ ] **B07** Mỗi ca chạy nóng 30 giây, đo 120 giây, lặp 5 lần, xen kẽ bản cũ/mới. Dùng cùng hoạt cảnh cuộn chữ, chuyển động liên tục và 10 giây đứng hình. Tách đoạn tĩnh khi tính FPS vì nguồn có thể ngừng phát frame.
- [ ] **B08** Quay đồng thời chỉ báo thao tác vật lý và màn hình PC ở 240 FPS nếu có. Đếm từ lúc nhấn đến phản hồi đầu tiên, ít nhất 100 lần mỗi cấu hình vào vòng chọn. Sai số lượng tử khoảng 4,17 ms mỗi khung camera. Đo riêng chênh lệch hình Android–PC. Lệnh present chưa xác nhận pixel đã hiện.
- [x] **B09** Lưu CSV/JSON cục bộ theo commit, ca và lần chạy. Mỗi dòng tổng hợp gồm codec thực tế, decoder, kích thước, FPS, p50/p95/p99 khoảng cách frame, p95 tuổi hàng đợi, số frame bị thay thế, bitrate, CPU, RAM và GPU. Không lưu clipboard, nội dung phím hoặc serial thật. Đối chiếu ảnh chữ nhỏ và cảnh chuyển động ở cùng mốc.

## Điều kiện qua M1

- [ ] Lặp lại được A/B, biết decoder thực tế, có kết quả riêng từng lần và trung vị của 5 lần. Đo chênh lệch bật/tắt telemetry. Nếu p95 khoảng cách frame tăng quá 3%, giảm tần suất lấy mẫu.
- [ ] Chốt trước ngưỡng thử nghiệm cho M2–M5. Chỉ nhận tối ưu khi chỉ số mục tiêu tốt hơn ít nhất 10% và vượt sai số đo, p95 độ trễ cùng khoảng cách frame không xấu hơn 5% ngoài sai số, không có suy giảm ảnh rõ rệt. Nếu kết quả dao động, tăng số lần chạy. So theo từng thiết bị.
- [ ] Mục tiêu tham khảo cho chênh lệch hình Android–PC ở 120 Hz là p95 ≤35 ms USB và ≤50 ms LAN tốt. Báo cáo input-to-display riêng. Không dùng giá trị chưa đo làm cam kết.
- [ ] Bàn giao bảng xếp hạng điểm nghẽn cho [02](02-native-video.md). Nếu bộ đo lỗi, tắt telemetry và giữ bản release gốc để đối chiếu.
