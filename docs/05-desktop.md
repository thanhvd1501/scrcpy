# 05 · Giao diện Qt 6 và QML

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| U01 | DONE (Windows/fixture) | M3 | desktop/CMakeLists.txt | Build Qt sạch và CLI riêng |
| U02 | DONE (Windows/fixture) | U01 | desktop/src | Fixture lỗi JSON và tiến trình con thoát |
| U03 | DONE (Windows/fixture) | U02 | desktop/qml | Mở đúng serial, phân biệt offline với chưa cấp quyền |
| U04 | DONE (Windows/fixture) | U03 | desktop/profiles | So argv với profile, cảnh báo restart khi ghi |
| U05 | DEFERRED (không chọn nhúng/lưới) | U04 | native API thử nghiệm | Chỉ khi chọn nhúng, chứng minh 1 client mỗi phiên |
| U06 | DEFERRED (không chọn nhúng/lưới) | U05 | C ABI và Qt adapter | Test adapter khác và fallback SDL |
| U07 | DEFERRED (không chọn nhúng/lưới) | U06 | scene graph | Minimize, đổi DPI và thu hồi reference khi đóng |
| U08 | DEFERRED (không chọn nhúng/lưới) | U07 | input mapping | Fixture bốn góc và mất focus không kẹt phím |
| U09 | DEFERRED (không chọn nhúng/lưới) | U08 | grid | So p95 của 1/2/4 máy với CLI |
| U10 | DEFERRED (không chọn nhúng/lưới) | U09 | grid policy | Quá tải thì giảm thumbnail, không đổi máy nhận phím |
| U11 | DONE (Windows/fixture) | U04 | desktop/tests | Chạy test fixture và test mọi nhánh UI được chọn |

[Chỉ mục](README.md) · 4–6 tuần · Cần [M3](03-session-manager.md)

**Cập nhật 23/12:** [Báo cáo và ảnh từ app](reports/U01-U11-qt-dashboard.md) · [Cách chạy dashboard/demo](../desktop/README.md). Đã xác minh phần mềm; M5 còn đối chứng CLI/cấu hình thật và tài nguyên phần cứng.

## Tuần 1–2 — Dashboard dùng được với CLI

- [x] **U01** Dựng `desktop/` bằng Qt 6, QML, CMake. Kiểm tra toolchain và điều kiện phân phối module Qt dự kiến dùng. Giữ bản CLI build độc lập. Chạy UI với fixture của M3 khi không có điện thoại.
- [x] **U02** Dùng QProcess quản lý chương trình Rust và đọc JSON bất đồng bộ. Model thiết bị có mã phiên, tên, trạng thái ADB, kết nối, profile, codec thực và FPS. Chỉ cập nhật số liệu trên UI 2–4 lần/giây. Gộp mẫu cũ khi UI bận.
- [x] **U03** Làm danh sách thiết bị, tìm kiếm, ghép nối qua hướng dẫn ADB, chọn profile và nút mở/dừng. Phân biệt chưa cấp quyền, offline, đang thử lại và lỗi codec. Mỗi phiên mở cửa sổ SDL riêng ở bản đầu.
- [x] **U04** Cho xem cấu hình và xuất lệnh tương đương. Kiểm tra các tổ hợp xung đột. Chỉ cho đổi trực tiếp tham số engine hỗ trợ. Báo trước khi cần khởi động lại và tách file ghi.

## Tuần 3–4 — Thử nhúng một luồng native

- [ ] **U05** Chọn một kiến trúc thử. Ưu tiên tách phần nhận/giải mã C thành thư viện có API start, stop và callback frame trong tiến trình Qt. Rust quản lý metadata cho phiên nhúng và không khởi chạy thêm client cho cùng phiên. Lập sơ đồ quyền sở hữu decoder, texture và luồng render trước khi viết mã.
- [ ] **U06** Kiểm tra khả năng tương thích ABI giữa compiler Qt và thư viện C. Dùng C ABI, giải phóng tài nguyên tại module cấp phát. Thử D3D11 cùng adapter. Khi không chia sẻ được texture, quay về cửa sổ SDL.
- [ ] **U07** Render trên luồng scene graph, chuyển tham chiếu frame có thời hạn. Không đưa từng frame vào JSON hoặc QML Image. Kiểm tra minimize, khôi phục, đổi DPI, kéo qua màn hình khác và mất thiết bị GPU.
- [ ] **U08** Ánh xạ chuột theo vùng video thực sau scale, crop và xoay. Bỏ click ngoài vùng ảnh. Test bốn góc, tâm, kéo thả, DPI 100/150/200%, mất focus và thả phím khi chuyển máy.

## Tuần 5–6 — Lưới nhiều thiết bị nếu U05–U08 đạt

- [ ] **U09** Mở lần lượt 1, 2, 4 phiên. Ưu tiên phiên đang focus, thumbnail thử 15 FPS, cạnh dài 960. Phân biệt giới hạn render phía PC với giảm FPS encoder thực sự. Không tự khởi động lại phiên đang ghi.
- [ ] **U10** Đặt ngưỡng cảnh báo khi GPU decode bão hòa hoặc p95 tăng. Cho chuyển thumbnail về trạng thái tĩnh, chủ động mở cửa sổ riêng. Chỉ một phiên nhận phím và âm thanh theo mặc định.
- [x] **U11** Test tự động với fixture cho lỗi JSON, tiến trình Rust thoát, offline giữa thao tác và tên thiết bị dài. Test bàn phím, tương phản, tiếng Việt và khôi phục bố cục sau restart.

**Qua M5** khi dashboard hoạt động độc lập với thử nghiệm nhúng, đóng sạch mọi phiên, không gửi input nhầm và đạt M1 so với CLI cùng cấu hình. Đo thêm RAM/GPU theo số phiên. Nếu nhúng còn gây trễ, phát hành dashboard mở cửa sổ SDL riêng và ghi rõ giới hạn.
