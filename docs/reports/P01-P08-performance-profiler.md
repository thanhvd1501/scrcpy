# P01–P08 · Performance Profiler Windows (fixture smoke)

[Chỉ mục](../README.md) · [Kế hoạch](../09-performance-profiler.md) ·
[Mẫu báo cáo](../08-report-template.md) · [Bàn giao](../HANDOFF.md)

## Thông tin

24/12/2026, Windows x64, HEAD 0f254fe + thay đổi chưa commit. Giữ nguyên
giao diện Fluent Light, logo WebP mới, profile bảy tùy chọn màn hình, native
SDL 5.2, ADB, server Android và định dạng bản ghi. Không khởi động M1 hay
prompt 08. Không kết nối điện thoại thật. Không phát audio. Không repack ZIP.

P01: FPS từ `app/src/session_metrics.c` ghi `metrics.json` atomically, với
`sequence`, `frames`, `elapsed_us`. `NativeMetrics::current` giữ tuổi mẫu
monotonic, 2 s freshness; `get_metrics` gửi `fps_actual`, `sample_age_ms`.
`SessionBridge::acceptLine` đối chiếu request/session/generation; chỉ hiển
thị mẫu hợp lệ trong `DeviceDetail.qml`. Không thay giới hạn này. Profiler
mở rộng qua capability, không đổi trường cũ; số 0 không bị coi là null.

## Khả năng tái hiện

| Task | Lệnh chạy | Exit | Kết quả |
|---|---|---:|---|
| P01/P02/P03/P04 | `cargo test --offline --locked --workspace --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler` | 0 | 19 Rust tests đạt (12 unit + 7 contract) |
| P02/P03/P05 | `cargo clippy --offline --locked --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler --all-targets -- -D warnings` | 0 | sạch |
| P02/P03/P05 | `cargo build --offline --locked --release --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler` | 0 | Release manager |
| P05/P07 | `python -B benchmarks/fixture/profiler_smoke.py build-ui-profiler` | 0 | 2 phiên synthetic, 5 snapshot hợp lệ, 1 ADB treo |
| P06/P07 | `ctest --test-dir build-ui-profiler --output-on-failure --no-tests=error` | 0 | 5 nhóm CTest đạt trong 10,43 s |
| UI | `desktop\run-dashboard.cmd --smoke-test` | 0 | launcher smoke synthetic; xem ảnh demo |

Rust 1.100.1 (20ddd0171), Qt 6.12.1 MSYS2 UCRT64/GCC 16.2.0, Python
fixture cục bộ. Fixture luôn chọn `scrcpy-dashboard-demo.exe` làm cả adb
và peer, tạo file profile tạm, đóng manager và dọn dữ liệu mẫu khi xong.
Không chạy adb thật, không ghi ảnh/video hay serial của người dùng.

## Kết quả thử ngắn (không phải overhead frame)

Lượt fixture P05/P07: mở hai phiên cùng catalog, yêu cầu profiler bool
và xác minh khả năng legacy get_metrics. Fixture ADB cho phiên thứ nhất
cố treo 30 s; quan sát marker để xác nhận job thực sự đang chạy trước
khi gửi stop. Manager phản hồi stop và dọn peer trong khi phiên thứ hai
tiếp tục đo. Xác minh các trường Android giả lập (RAM 3000 MiB, nhiệt độ
pin 38,5 °C), CPU Windows đo đúng tiến trình fixture, FPS 60 và 0 từ file
metrics synthetic. Disable profiler không còn trường profiler; phiên
mới tăng generation, không nhận lịch sử cũ.

| Chỉ số | Tắt | Bật | Nhận xét |
|---|---:|---:|---|
| Trung vị round-trip JSONL get_metrics (ms) | 0,13 (5 lệnh) | 0,35 (25 lệnh) | Một phép thử nhanh, tải khác nhau; không so sánh hiệu năng frame |
| Stop ACK khi fixture ADB đang treo (ms) | N/A | 0,32 | ACK state stopping |
| Về idle khi fixture ADB đang treo (ms) | N/A | 37,52 | phiên thứ hai vẫn đo |
| p95/p99 khoảng frame | N/A | N/A | Không truyền pixel/packet thật |
| Chất lượng hình, GPU thực, độ trễ thao tác | N/A | N/A | Không chạy máy thật |

Lặp lại với manager cuối (gồm source_unit): stop ACK 0,38 ms, idle 32,66 ms,
trung vị request 0,15 ms (tắt, 5 lệnh) / 0,31 ms (bật, 25 lệnh);
5 snapshot, zero FPS giữ nguyên và cả bảy metric/đơn vị hợp lệ. Đây vẫn là
kiểm thử hợp đồng/điều phối, không phải benchmark p95 video.

QtTest: 10/10 QML, 6/6 bridge, 5/5 mô hình profiler, 6/6 profile.
Trường hợp tạo hardlink bị hệ điều hành/sandbox từ chối (Win32 error 5),
nên assertion riêng với fixture hardlink chưa xác minh; các assertion
bảo vệ còn lại, chức năng xóa đúng tệp tự tạo, đóng hộp thoại, giữ tệp
mặc định/đang dùng/bên ngoài và cập nhật danh sách đều đạt. Kiểm thử QML
gồm giữ nguyên delegate khi cập nhật metrics, reorder serial và xác nhận
trạng thái sau thao tác. Không thử xóa mẫu thật.

Vòng UI giới hạn 900 mẫu/phiên, 8 phiên được theo dõi, timer không tự
lưu khi đóng. CPU/RAM thiết bị Android là **toàn thiết bị**, không là
foreground app. "Nhiệt độ pin" không là CPU/SoC. Chế độ nền là tự nguyện.
Tắt theo dõi hoặc hết lease sẽ hủy sampler; việc giữ biểu đồ chỉ đóng băng
giao diện, không dừng SDL. CSV chỉ có bí danh session-1, generation,
elapsed_ms, metric, value, unit, status; không chứa serial/path.
CSV xuất cửa sổ đang xem, ghi tệp cùng thư mục rồi rename không ghi đè.

## Phần chưa kiểm chứng

P08 ở VERIFY: chưa đo A/B p95 khoảng frame với cùng điện thoại, USB/Wi-Fi
thật, máy thứ hai, cáp rút giữa lệnh ADB, 30 phút vượt cửa sổ 15 phút,
đối chiếu CPU/RAM với Task Manager/cùng PID hoặc áp lực nhiệt/điện năng.
Không khẳng định ngưỡng tăng p95 tối đa 5% đạt dựa trên fixture. Chưa cập
nhật server hay chạy bộ M1; nếu cần đo thiết bị thật, dùng cảnh test tổng
hợp và đo A/B cùng điều kiện sau khi người dùng chọn thiết bị.

**Quyết định:** Chỉ bật profiler theo yêu cầu người dùng (tab hoặc theo dõi
nền). Giữ FPS hiện tại khi tắt. Không commit/push/release.

[Ảnh chạy thật của tab Hiệu năng với fixture](../../desktop/theme/fluent-profiler-demo.png). Không phải số đo điện thoại.
