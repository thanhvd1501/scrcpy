# 06 · Kiểm thử, đóng gói và khôi phục

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| R01 | VERIFY | - | .github/workflows | Kiểm tra workflow debug có test và release build |
| R02 | DONE | R01 | app/tests và server/src/test | Test hồi quy cho các thay đổi đã chọn |
| R03 | VERIFY | R01 | CI matrix | Tách job cần thiết bị, kiểm tra CLI đa nền tảng |
| R04 | BLOCKED | R02 R03 | benchmarks/soak | Chạy dài trên ứng viên đã chọn, báo cáo RAM và handle |
| R05 | BLOCKED | R04 R06 | benchmarks/release | Lặp A/B/F với đúng binary đóng gói |
| R06 | VERIFY | R02 R03 | gói portable | Chạy trên Windows sạch với đúng server |
| R07 | VERIFY | R06 | biên bản khôi phục | Khôi phục profile và chạy được bản gốc |
| R08 | VERIFY | R07 | ma trận rollback | Tắt từng tính năng có trong gói, kiểm tra bản ghi |
| R09 | VERIFY | R05 R08 | báo cáo phát hành | Nêu lỗi chặn và phạm vi chưa thử, không tự publish |

[Chỉ mục](README.md) · 2–4 tuần · Chỉ đánh giá các tính năng có trong gói dự kiến phát hành

## Kết quả cục bộ · 23/12/2026

[Báo cáo R01–R09, hash ZIP, lệnh thử và quyết định **chưa phát hành**](reports/R01-R09-local-candidate.md).
R02 đủ bằng chứng hồi quy cục bộ. R01/R03 có workflow và fixture nhưng chưa chạy
hosted CI đa nền tảng. R04/R05 chờ chạy dài/đối chứng A/B/F đã được duyệt;
chỉ có công cụ chuẩn bị. R06 có ZIP lặp lại được từ cùng đầu vào và chạy ngoài
repo, chưa có Windows sạch hay kiểm kê giấy phép đủ để phân phối. R07/R08 đạt
[rollback synthetic](reports/R07-R08-rollback-smoke.md), chưa xác minh trên USB/LAN.
R09 có biên bản NO-GO; M6 vẫn mở. Không ký/tag/publish.

## Tuần 1 — Kiểm thử tự động

- [ ] **R01** Thêm workflow kiểm thử pull request riêng với [workflow phát hành](../.github/workflows/release.yml). Chạy Meson debug và test theo [01](01-benchmark.md), build release riêng, test Java qua Gradle, thêm Rust và Qt khi các module tồn tại. Không đưa thiết bị cá nhân hoặc bí mật ký gói vào job pull request.
- [x] **R02** Mở rộng [test CLI](../app/tests/test_cli.c), [serialize control](../app/tests/test_control_msg_serialize.c), [deserialize device](../app/tests/test_device_msg_deserialize.c) và [test Java](../server/src/test/java). Kiểm tra giá trị mặc định cũ, cờ xung đột, biên số, thông điệp bị cắt và chuyển phiên.
- [ ] **R03** Tách test phần cứng khỏi CI thông thường. Lưu cấu hình build, phiên bản driver, thống kê và lỗi đã ẩn dữ liệu cá nhân. Kiểm tra build CLI trên Linux và macOS nếu sửa code dùng chung.

## Tuần 2 — Ma trận thiết bị và sự cố

| Ca | Thao tác | Điều kiện đạt |
|---|---|---|
| GPU | Windows x64 với Intel, NVIDIA, AMD khi có, thêm software | Đúng màu, decoder thực tế được ghi, không treo khi fallback |
| Android | Máy cũ trong phạm vi hỗ trợ, máy 60/120 Hz, máy thiếu HEVC | H.264 hoạt động, tính năng thiếu có thông báo |
| Tải dài | 24 giờ một máy, mở rộng 72 giờ cho ứng viên cuối | Không crash, số handle và RAM không tăng liên tục sau làm nóng |
| Mất kết nối | Rút USB, tắt Wi-Fi, sleep/wake PC, đóng thủ công | Retry đúng chính sách, không còn process thừa |
| Đa phiên | 1/2/4 máy, rút một máy đang phát âm thanh | Phiên khác tiếp tục, không lẫn input |
| Ghi hình | Đổi hướng, mất kết nối, hết dung lượng trên ổ thử | File đã hoàn tất đọc được, báo rõ phần ghi lỗi |
| Giao thức | Client và server lệch phiên bản | Lỗi rõ ràng, không retry vô hạn |
| Tương thích | CLI cũ, chỉ audio, không control, tắt GPU | Không yêu cầu Qt/Rust để chạy CLI độc lập |

- [ ] **R04** Ghi RAM, VRAM, handle, CPU và nhiệt mỗi phút. Sau 30 phút làm nóng, điều tra khi trung vị RAM giờ cuối tăng trên 10% so với giờ ổn định đầu tiên cùng tải. Kiểm tra lại sau khi đóng phiên. Ghi ca chưa chạy là chưa kiểm chứng.
- [ ] **R05** Lặp ca A/B/F của M1 trên bản đóng gói. Báo cáo từng máy và từng codec. Chặn phát hành nếu crash, mất dữ liệu, gửi nhầm input hoặc vượt ngưỡng hồi quy mà chưa tắt được phần gây lỗi.

## Tuần 3–4 — Gói thử và quay lại

- [ ] **R06** Tạo gói Windows portable trước. Đóng gói client/server đúng cặp, thư viện FFmpeg, SDL3, ADB và thành phần Qt/Rust cần thiết. Kiểm kê giấy phép, thông báo bản quyền, phiên bản và checksum. Kiểm tra trên Windows sạch không có SDK.
- [ ] **R07** Cài song song 5.2 và bản thử ở hai đường dẫn riêng. Sao lưu profile, mở bản thử, ghi file ngắn, đóng sạch, phục hồi profile cũ và chạy lại A. Kiểm tra đường dẫn server thực tế để tránh dùng nhầm phiên bản.
- [ ] **R08** Thử lần lượt tắt QUIC, bitrate thích ứng, render thử nghiệm và GUI. Nếu vẫn lỗi, dùng cả bộ client/server ổn định trước đó. Không ghi đè bản ghi hoặc ép hạ schema profile.
- [ ] **R09** Lập biên bản theo [mẫu](08-report-template.md), danh sách lỗi còn mở, phạm vi thiết bị đã thử, hướng dẫn cài và khôi phục. Chỉ phát hành sau quyết định duyệt riêng.

**Qua M6** khi có gói tái lập được, báo cáo hiệu năng, kết quả thử dài, biên bản khôi phục và không còn lỗi chặn trong phạm vi công bố.
