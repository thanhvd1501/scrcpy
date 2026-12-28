# D01–D08 · Trình chiếu có kiểm soát (Windows, fixture)

[Chỉ mục](../README.md) · [Kế hoạch](../10-presentation-mode.md) ·
[Mẫu báo cáo](../08-report-template.md) · [Bàn giao](../HANDOFF.md)

## Thông tin

24/12/2026, HEAD 0f254fe + working tree Fluent Light, Profiler và chức năng
quản lý profile trước đó. Windows x64, Meson 1.12.1, GCC/UCRT64 16.2,
SDL 3.4.22, FFmpeg avutil 61.19.100/swscale 10.5.100, Qt 6.12.1.
Không khởi động M1, không kết nối thiết bị, không mở/chụp ảnh cá nhân,
không thu âm, không phát hành/commit/push, ZIP cũ giữ nguyên.

Giả thuyết an toàn: cửa sổ khán giả chưa xác nhận có pixel đen; sau
xác nhận chỉ được vẽ buffer đủ lớp + mask đen đục sau cùng. Một lỗi
hình học, nguồn/tài nguyên, mask chưa hoàn tất, màn hình đích khác hoặc
thế hệ mới đưa về blackout/đóng audience. Native điều khiển giữ riêng.
Không có cam kết bảo vệ dữ liệu nằm ngoài mask hoặc khi cuộn.

## Khả năng tái hiện

| Task | Lệnh | Exit | Kết quả |
|---|---|---:|---|
| D01–D07 | `meson test -C build-debug --print-errorlogs --num-processes 3` | 0 | 19/19 native; gồm geometry, presentation renderer và real decoder + fake input |
| D01–D06 | `test_presentation_window` (trong suite trên, SDL offscreen + software) | 0 | 5,75 s, 149 present kiểm pixel |
| D02 | standalone GCC nghiêm ngặt -Werror và test_presentation_geometry | 0 | 8 xoay/lật, crop, DPI, letterbox/stretch/unscaled, rounding, lỗi revision/buffer/mask |
| D05–D07 | `cargo test --offline --locked --workspace --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler` | 0 | 20/20 |
| D07 | `cargo clippy --offline --locked --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler --all-targets -- -D warnings` | 0 | sạch |
| D07 | `cargo build --offline --locked --release --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler` | 0 | manager release |
| D07 | `ctest --test-dir build-ui-profiler --output-on-failure --no-tests=error` | 0 | 5/5, 12,25 s |
| D07 | `meson setup build-presentation-native --buildtype=release -Dcompile_server=false -Dportable=true`; `meson compile -C build-presentation-native -j 5` | 0 | native release |
| D07 | `desktop\run-dashboard.cmd --smoke-test` | 0 | launcher actual, synthetic peers only |
| D07 | native `--version`, `--presentation --record=NEW_TEMP.mkv` | 0/1 | option xung đột bị chặn trước ADB, không sinh file |

Lệnh build Windows dùng PATH chứa UCRT64 bin và MSYS2 usr/bin cho `cp`.
Bản native mặc định cũ trong build-desktop-native không relink được do
Windows báo "Permission denied"; không gỡ/ghi đè bản cũ hoặc dừng tiến trình.
Build riêng build-presentation-native chọn qua profile UI, giữ đúng server
đã có cạnh executable. Server copy byte-for-byte, SHA256
08cf870c8363370836186bdab5b37e59d2411c18d932038df12e824f2b840224.
Không build server mới, không tải model/dependency. Bổ sung swscale vào
Meson, CI apt, hướng dẫn build và biến thể cache FFmpeg mới để không
tái sử dụng cấu hình cũ vô hiệu hóa swscale; clean CI/portable mới chưa chạy.

## Kết quả kiểm rò rỉ fixture

Native test dùng ảnh màu tổng hợp với vùng đỏ định danh là “bí mật giả”.
Kiểm positive control vùng màu ở preview ban đầu và đọc **tất cả pixel
RGB trước mỗi SDL_RenderPresent của audience renderer**. Callback đọc pixel
chỉ compile trong test với SC_PRESENTATION_TEST, không có trong release.

| Chỉ số fixture | Lượt GCC riêng | Meson suite |
|---|---:|---:|
| Present kiểm từng pixel | 147 | 149 |
| Khung đen | 127 | 127 |
| Khung masked | 20 | 22 |
| Trong số khung masked: có chú thích | 4 | 4 |
| Khung có pixel cấm | 0 | 0 |
| Mở/đóng cùng cửa sổ điều khiển | 20 | 20 |
| p95 frame video thật, GPU/RAM khi trình chiếu | N/A | N/A |

Kiểm mask viền làm tròn ra ngoài, mask sau chú thích, pixel ngoài vùng
thực sự hiển thị để tránh kết luận sai do toàn bộ renderer luôn đen.
Thử pen/arrow/click (expiry 450 ms), undo/clear, Space/F12 không cần frame
mới, frame null/invalid, epoch, đổi chiều/size, SDL reset/display events,
mở lại không khôi phục trạng thái LIVE. Test decoder tích hợp có fake input:
chứng minh path chính nhận input, private/audience + event tồn đọng sau
đóng không gửi vào fake input, cửa sổ gốc/decoder vẫn hoạt động.

## Nguồn và giới hạn

- Audience chỉ dùng texture RGBA đã sanitize; độc lập software renderer,
  nearest scale; raw RGBA CPU mỗi frame không chia sẻ texture gốc.
- Manual preview, cap khoảng 12,5 fps; cạnh tối đa 4096 px. Hardware
  transfer nếu thành công mới convert. Nếu lỗi vẽ đen thì hủy audience.
- Cửa sổ đích có mã PID trùng editor, không tự chọn nguồn chia sẻ của tool
  họp. Mask cố định theo crop; audio/desktop/control window **không được che**.
- Giữ chế độ opt-in, không dùng cho bí mật thật cho đến khi nghiệm thu
  capture đúng cửa sổ trên DWM/app họp, USB/LAN thật, đổi màn hình DPI thật,
  rút cáp, hardware/GPU reset thật, p95 so A/B (ngưỡng 5%) và áp lực CPU/RAM.
  Các test ở trên kiểm renderer synthetic, **không phải capture DWM**.

**Quyết định:** D01–D07 DONE trong phạm vi fixture; D08 VERIFY. Bản phát
thô/M6 ZIP không thay. Chỉ bật thủ công; có thể chọn profile native cũ
hoặc bỏ option để trở về hành vi cũ.
