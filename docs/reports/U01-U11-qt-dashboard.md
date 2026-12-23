# Prompt 05 · Dashboard Qt/QML · 2026-12-23

**Quyết định:** dashboard độc lập mở phiên SDL riêng, không nhúng hình vào Qt.
Không kết nối, xem hoặc thay đổi thiết bị thật trong đợt này. Không thay CLI
mặc định. Không phát hành, commit hay push. Checkout Windows trên nhánh
`master`, đối chứng `ac19d5fc`; giữ nguyên công việc chưa commit M1–M4.

![Dashboard đang chọn máy thứ hai trong dữ liệu mô phỏng](U01-U11-dashboard-demo.png)

## Triển khai

| ID | Kết quả tại máy phát triển |
|---|---|
| U01 | `desktop/CMakeLists.txt`, Qt 6.12.1/GCC 16.2 UCRT64, CMake/Ninja. Hai executable: dashboard thật và peer **chỉ** cho `--demo`. Native/Rust vẫn build riêng. 8 package trong toolchain riêng (tải 78.27 MiB, cài 437.47 MiB), không cấu hình PATH toàn máy. |
| U02 | `desktop/src/bridge.{h,cpp}`: QProcess async, JSONL v1 ≤16 KiB, request/session/generation, gộp dữ liệu model tối đa 4 lần/giây, EOF cho các manager đang sở hữu. Nhiều profile dùng manager theo đường dẫn; cùng serial chỉ được sở hữu một lần trong dashboard. Tách codec/FPS cấu hình và số đo thực. |
| U03 | `desktop/qml/Main.qml`: giao diện Việt, lọc tên/serial/tình trạng, phân biệt offline/chưa cho phép/đang thử lại/lỗi, mở/dừng/thử lại, hướng dẫn ADB không tự thao tác. Không hỗ trợ nhập liệu từ dashboard, tránh gửi input sai nơi. Các phiên thật chạy bằng SDL như CLI. |
| U04 | `desktop/src/profiles.{h,cpp}`, `desktop/profiles/README.md`: profile v1 mặc định cân bằng/tiết kiệm/HEVC, kiểm tra qua Rust manager, xuất đúng executable + argv, cấm kích hoạt bản nháp lỗi. Lưu cấu hình mới vào file riêng; không chỉnh file của phiên đang chạy/retry, không tự restart. Có cảnh báo khi dừng ghi và khi buộc đóng. |
| U05–U10 | DEFERRED: chưa chọn nhánh nhúng, grid, texture/hardware cùng adapter, ánh xạ touch hay giới hạn thumbnail. Không có tuyên bố p95 hoặc hiệu năng cho các nhánh này. |
| U11 | Kiểm tra fixture theo đường người dùng: SDL peer giả, Qt bridge, Rust manager thật, thiết bị trùng tên/không sẵn sàng, profile lỗi, bàn phím, lưu bố cục, đóng khi tác vụ đang mở. Ảnh ở trên là Qt render từ danh sách giả, **không** phải ảnh điện thoại. |

### Codec và FPS thực tế

`app/src/session_metrics.{c,h}` phát snapshot nhỏ từ worker nền khi chạy dưới
manager: tên codec của decoder thực, khung **mới** trình bày trong khoảng đo từ
đồng hồ host, không đếm redraw. Không ghi mỗi frame trên luồng render. Mặc định
CLI ngoài manager không khởi động worker. Native ghi tối đa 2 Hz; Rust chỉ đọc
file của thế hệ đang chạy, kiểm tra giới hạn rồi cache/công bố tối đa 4 Hz;
quá 2s hoặc stop thì số đo rỗng, không điền bằng cấu hình. File IPC riêng
mỗi generation. Renderer và giao thức streaming M4 giữ nguyên.

## Bằng chứng cục bộ

- Build mới từ `desktop/` và bản Windows release dùng tại checkout:
  `build-ui/scrcpy-dashboard.exe`. [Lệnh build, chạy thật/demo và phạm vi
  giấy phép](../../desktop/README.md). Đường dẫn CLI Rust:
  `engine/target/release/scrcpy-session.exe`; native:
  `build-desktop-native/app/scrcpy.exe` cùng server đúng phiên bản.
- `ctest --test-dir build-ui --output-on-failure --no-tests=error`: **4/4**:
  `dashboard_bridge` (protocol lỗi, stale generation, process chết/phục hồi,
  offline giữa thao tác, 2 manager nhận EOF); `dashboard_profiles` (Rust thật,
  không ghi đè, nhập liệu xấu); `dashboard_qml` (phím, guard, tên dài, cùng
  model, N/A, tìm kiếm, layout sau restart); `dashboard_demo` (app entrypoint
  thật, 5 thiết bị mẫu, chọn riêng usb02, mở/dừng/mở lại và xác nhận đóng).
- `meson test -C build-native-probe --print-errorlogs` **17/17** chương trình C;
  `cargo test --locked --workspace --manifest-path engine/Cargo.toml` **8/8**;
  Clippy với `-D warnings`, Rust release và Meson native release đều đạt.
- `python -B engine/metrics_smoke.py engine/target/release/scrcpy-session.exe build-native-probe/app/test_native_video.exe`:
  profile đề nghị HEVC nhưng clip synthetic được giải mã **H.264**; 1 khung mới
  trong 500ms trả **2.00 FPS**, khi tĩnh trả **0**, khi dừng trả **null**; MKV
  do native ghi thật đóng an toàn. Đây là test tính đúng, **không phải**
  kết luận FPS/độ trễ khi chiếu điện thoại thật.
- Native release SHA256 `DD16D14C4C24022CB1A3CE2367D5952BC5FE26D2282D59E9221CF90D371FF0AC`;
  manager `13D61A912EC2742E500C1F98373A7E6CCE2EDD259A234087F41F18ADFFFDD87E`.
  Server M4 SHA256 `08CF870C8363370836186BDAB5B37E59D2411C18D932038DF12E824F2B840224`.

## Giới hạn nghiệm thu

M5 **chưa nghiệm thu phần cứng**: chưa có cặp cùng cấu hình CLI–dashboard trên
điện thoại/USB thật, chưa đo p95, RAM/GPU cho 1/2/4 máy hoặc nghe audio. Không
dùng màn hình/tên thiết bị cá nhân để thay bằng chứng fixture. Đường ghép nối
chỉ là hướng dẫn, không đảo cấu hình ADB. Qt động cùng QML plugin trên máy
phát triển không tự tạo installer: cần rà lại giấy phép/phụ thuộc theo artifact
thật trước khi phân phối. Tiếp theo nếu muốn kiểm chứng vật lý: một phiên
ngắn với clip synthetic được phép, đo UI so với CLI; chưa chuyển sang prompt 06.
