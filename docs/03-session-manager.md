# 03 · Rust quản lý thiết bị và phiên kết nối

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| S01 | DONE | M1 | engine/ và fixtures | Test round-trip, version lạ và dòng quá dài |
| S02 | DONE | S01 | engine/device | Fixture offline, unauthorized và trùng model |
| S03 | DONE | S01 | engine/profiles | Test ghi lỗi giữ cấu hình cũ và từ chối giá trị sai |
| S04 | DONE | S02 S03 | engine/session và app/src | Test exit 0/1/2, timeout, tham số có khoảng trắng |
| S05 | DONE | S04 | engine/session | Đồng hồ giả xác nhận 10 retry và hủy timer |
| S06 | DONE | S04 | engine/session | Đóng giữa lúc ghi, file mới không ghi đè |
| S07 | DONE | S05 S06 | engine/tests | Loại sự kiện cũ khi stop và start sát nhau |
| S08 | VERIFY | S07 | benchmarks/sessions | 20 lần ngắt không lẫn serial hoặc rò process |
| S09 | VERIFY | S07 | CI Rust và fixtures | Format, lint, test và fixture cho Qt đều đạt |

[Chỉ mục](README.md) · [Cách chạy manager](../engine/README.md) · [Bằng chứng Windows, fixture và giới hạn](reports/S01-S09-session-manager.md).

23/12/2026: theo yêu cầu chuyển sang 03, các task được kiểm tra độc lập bằng fixture trước khi M1/M2 nghiệm thu đầy đủ; DONE dưới đây chỉ là tiêu chí riêng của từng task. S08 còn thiếu thử nhiều điện thoại; S09 đã thêm workflow, chờ xác nhận trên runner. Không coi M3 đã đạt.

## Phạm vi và hợp đồng

Tạo Rust workspace dự kiến tại `engine/` gồm device, session, profiles, telemetry và một chương trình chạy thử không cần GUI. Giai đoạn đầu mỗi phiên dùng một tiến trình scrcpy. Không truyền frame qua Rust. Giao diện Qt có thể khởi chạy trình quản lý và giao tiếp qua stdin/stdout cục bộ.

- [x] **S01 · Tuần 1** Chốt giao thức JSON từng dòng có trường version, request_id, session_id và type. Lệnh gồm list, start, stop, retry và get_metrics. Sự kiện gồm state_changed, metrics và error. Tách stderr, giới hạn kích thước dòng, trả lỗi cho version lạ. Ví dụ sự kiện dự kiến:

```json
{"version":1,"request_id":"r1","session_id":"s1","type":"state_changed","state":"streaming"}
```

- [x] **S02** Đọc danh sách ADB và theo dõi thay đổi. Dùng fixture cho device, offline, unauthorized, serial TCP/IP và hai máy cùng model. Phân biệt thiết bị chưa cấp quyền với lỗi mạng. Không tự xác nhận yêu cầu cấp quyền.
- [x] **S03** Lưu profile JSON có phiên bản và giá trị mặc định. Kiểm tra miền bitrate, FPS, codec, đường dẫn binary và thư mục ghi. Ghi file tạm rồi thay thế khi hợp lệ. Giữ profile cũ để quay lại. Chỉ thêm SQLite khi cần truy vấn lịch sử.

## Tuần 2–3 — Vòng đời phiên

| Trạng thái | Sự kiện | Hành động |
|---|---|---|
| Chờ | Người dùng chọn máy hợp lệ | Khởi chạy với serial cụ thể, chuyển sang đang mở |
| Đang mở | Client báo frame đầu tiên | Đánh dấu đang chạy, bắt đầu đo |
| Đang mở | Hết hạn 15 giây | Thu log, dọn tiến trình con, phân loại lỗi |
| Đang chạy | Mất thiết bị | Đóng phiên cũ, vào trạng thái chờ thử lại nếu đã bật |
| Chờ thử lại | Đúng thiết bị trở lại | Tạo phiên mới, nạp cấu hình gần nhất |
| Bất kỳ | Người dùng dừng | Hủy timer, đóng đúng tiến trình của phiên, về chờ |

- [x] **S04** Dùng API tạo process với từng đối số riêng. Đọc [mã thoát](../app/src/scrcpy.h) và [main](../app/src/main.c). Mã 0 kết thúc bình thường, 1 cần phân loại lỗi khởi tạo, 2 là mất thiết bị. Xác minh ánh xạ bằng integration test. Thêm sự kiện máy đọc được ở client cho frame đầu và chế độ chỉ âm thanh. Không phụ thuộc chuỗi log bản địa hóa.
- [x] **S05** Retry sau 1, 2, 4, 8 rồi 15 giây, tối đa 10 lần, có độ lệch ngẫu nhiên nhỏ. Reset bộ đếm sau 60 giây ổn định. Không tự chuyển sang serial khác. Khi địa chỉ Wi-Fi thay đổi, yêu cầu chọn lại nếu chưa xác định được thiết bị.
- [x] **S06** Đóng mềm trước để recorder hoàn tất. Khi kết nối lại tạo tên file mới. Nếu tiến trình kẹt, chỉ dừng tiến trình thuộc phiên sau timeout và báo nguy cơ file chưa hoàn chỉnh. Tránh dừng ADB server dùng chung.

## Tuần 4–5 — Kiểm thử đồng thời và bàn giao

- [x] **S07** Dùng đồng hồ giả và process giả để thử stop trùng retry, sự kiện cũ đến muộn, lỗi spawn, profile hỏng và mất kết nối khi đang ghi. Mỗi lần mở có generation ID để loại sự kiện cũ.
- [ ] **S08** Chạy 1, 2 và 4 thiết bị khi có đủ máy. Rút một máy 20 lần, kiểm tra máy còn lại giữ phiên. Thử đóng dashboard và khởi động lại. Ghi số process, handle và RAM trước/sau.
- [ ] **S09** Đưa format, lint và test Rust vào CI khi workspace tồn tại. Cung cấp fixture JSON hợp lệ và lỗi cho [05](05-desktop.md).

**Qua M3** khi không phát sinh tiến trình mồ côi, không kết nối nhầm, người dùng dừng được trong mọi trạng thái và phiên đơn đạt ngưỡng hồi quy M1. Nếu lỗi, chạy trực tiếp CLI với profile đã xuất. Hoãn FFI đến khi có nhu cầu nhúng video cụ thể.
