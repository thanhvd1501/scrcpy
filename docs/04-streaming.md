# 04 · Truyền tải ổn định trên USB và Wi-Fi

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| T01 | VERIFY (phân loại USB/fixture; thiếu đối chứng LAN và M2) | M2 | Streamer và demuxer | Phân loại được tĩnh, nghẽn mạng và quá tải decode |
| T02 | DONE (controller/replay) | T01 | controller thích ứng và test | Replay chuỗi mẫu chạm sàn, trần và cooldown |
| T03 | DONE (server-only, không cần control) | T02 | thiết kế phản hồi | Ghi quyết định server-only hoặc feedback, test no-control |
| T04 | VERIFY (build + test lỗi, thiếu MediaCodec thật) | T03 | SurfaceEncoder.java | Thử lỗi encoder, không retry vô hạn |
| T05 | DEFERRED (không chọn feedback) | T03 | control và device message | Chỉ cho feedback, kiểm tra hai chiều C/Java |
| T06 | VERIFY (tương thích 8/8; chờ T04 thực máy) | T04 | test C và Java | Nếu có T05 phải hoàn tất trước, kiểm tra phiên bản sai |
| T07 | VERIFY (công cụ 9 pha; chưa chạy LAN) | T06 | benchmarks/network | So 3 cấu hình ở cả 3 mức băng thông liên tiếp |
| T08 | DEFERRED (chưa có bằng chứng chạm sàn) | T07 | encoder và decoder | Chỉ khi chạm sàn vẫn nghẽn, test xoay và touch |
| T09 | DEFERRED (chưa chọn QUIC/thiếu T07) | T07 | prototype QUIC | Chỉ khi đủ điều kiện LAN, test từ chối peer lạ |
| T10 | DEFERRED (chờ T09) | T09 | packet assembler | Test thiếu mảnh, trùng, đảo thứ tự và giới hạn bộ nhớ |
| T11 | DEFERRED (chờ T10) | T10 | transport session | Chặn UDP phải phục hồi, xác thực lỗi phải dừng |
| T12 | DEFERRED (chờ T11) | T11 | benchmarks/network | Báo cáo so ADB, gồm CPU và pin |

[Chỉ mục](README.md) · 4–8 tuần · Cần số liệu [01](01-benchmark.md) và profile [02](02-native-video.md)

**Cập nhật 23/12:** [Báo cáo triển khai và số đo](reports/T01-T12-adaptive-adb.md) · [Cách chạy](../benchmarks/network/README.md). Mặc định tắt; chưa nghiệm thu M4.

## Tuần 1–2 — Điều chỉnh bitrate trên ADB

- [ ] **T01** Giữ luồng audio, video, control riêng như [giao thức hiện tại](../doc/develop.md). Đo thời gian ghi bị chặn tại [Streamer](../server/src/main/java/com/genymobile/scrcpy/device/Streamer.java), biến thiên thời gian đến ở [demuxer](../app/src/demuxer.c) và độ sâu hàng đợi decode. Phân biệt cảnh tĩnh, decoder quá tải và mạng nghẽn. Không suy ra mất gói TCP từ FPS thấp.
- [x] **T02** Viết bộ điều khiển độc lập với socket, phát lại số liệu đã ghi để test. Chế độ ban đầu chỉ ghi quyết định dự kiến. Các giá trị sau là tham số thử cho profile 12 Mbps.

| Điều kiện trong cửa sổ 1 giây | Quyết định thử |
|---|---|
| Hai cửa sổ liên tiếp có p95 chờ ghi trên 30 ms và jitter tăng | Giảm bitrate 20%, sàn 3 Mbps |
| Năm cửa sổ ổn định, nguồn có chuyển động, decode theo kịp | Tăng 5%, trần 12 Mbps |
| Chỉ hàng đợi decoder tăng | Ghi cảnh báo máy nhận quá tải, thử profile M2 |
| Thiếu mẫu hoặc màn hình tĩnh | Giữ cấu hình |
| Vừa đổi bitrate | Chờ ít nhất 2 giây trước lần đổi tiếp |

- [x] **T03** Ưu tiên quyết định phía server nếu chỉ dùng thời gian ghi. Nếu cần jitter phía client, bổ sung thông điệp phản hồi có phiên bản, đơn vị đo, giới hạn tần suất và kiểm tra miền giá trị. Không bật chế độ cần phản hồi khi dùng `--no-control`.
- [ ] **T04** Thử cập nhật bitrate qua MediaCodec trên luồng sở hữu encoder, kiểm tra kết quả bằng bitrate thực trên cảnh chuyển động. Nếu encoder từ chối, bỏ qua hoặc crash, vô hiệu hóa tính năng cho phiên và trở về cấu hình ổn định. Không lặp khởi động encoder vô hạn.

## Tuần 3–4 — Tích hợp giao thức và kiểm thử

- [ ] **T05** Nếu mở rộng giao thức, cập nhật [control_msg.c](../app/src/control_msg.c), [ControlMessageReader](../server/src/main/java/com/genymobile/scrcpy/control/ControlMessageReader.java) và [Controller](../server/src/main/java/com/genymobile/scrcpy/control/Controller.java). Lệnh phản hồi về PC dùng [DeviceMessageWriter](../server/src/main/java/com/genymobile/scrcpy/control/DeviceMessageWriter.java) và [device_msg.c](../app/src/device_msg.c). Cập nhật các kiểu thông điệp hai phía và tài liệu byte layout.
- [ ] **T06** [Options.java](../server/src/main/java/com/genymobile/scrcpy/Options.java) kiểm tra phiên bản client. Đóng gói đúng cặp có phiên bản riêng cho fork khi đổi giao thức. Chỉ bật mở rộng nếu hai phía hỗ trợ. Test byte mẫu C/Java, gói thiếu dữ liệu, giá trị ngoài miền, client cũ và server sai phiên bản.
- [ ] **T07** Dùng cùng cảnh chuyển động, chạy LAN 20 → 6 → 20 Mbps, mỗi bước 60 giây. So bitrate cố định, thích ứng và buffer 20 ms. Ghi thời gian hồi phục, p95 trễ, số lần đứng hình trên 250 ms, độ rõ chữ và độ lệch tiếng–hình. Kiểm tra riêng ảnh hưởng lên file ghi.
- [ ] **T08** Chỉ thử đổi FPS hoặc độ phân giải sau khi bitrate chạm sàn mà mạng vẫn nghẽn. Đổi độ phân giải cần kiểm tra cấu hình lại decoder, ánh xạ touch và file ghi. Bản đầu giữ độ phân giải cố định.

## Tuần 5–8 — Thử nghiệm QUIC trên LAN có điều kiện

Chỉ thực hiện nếu T07 còn trễ đáng kể do truyền tải và người dùng bật thử nghiệm. Có thể kết thúc M4 ở T07 nếu ADB đã đạt mục tiêu.

- [ ] **T09** Dựng nguyên mẫu riêng với thư viện QUIC có sẵn, trao đổi thông tin ghép nối qua phiên ADB đã được người dùng cấp quyền. Xác thực hai đầu, giới hạn phiên, thu hồi khi đóng. Không mở dịch vụ thường trú hoặc tự mở cổng Internet.
- [ ] **T10** Giữ control và audio qua ADB trong thử nghiệm đầu. Video đi UDP trực tiếp, có mã frame, PTS, chỉ số và tổng số mảnh. Giới hạn kích thước, tuổi và số frame ráp dở. Kiểm tra gói trùng, đảo thứ tự, thiếu mảnh và frame lớn.
- [ ] **T11** Bỏ frame quá hạn, phục hồi tại keyframe khi mất dữ liệu tham chiếu, giới hạn tần suất yêu cầu keyframe. Khi UDP bị chặn, đóng đường thử và mở lại phiên ADB có thông báo. Nếu xác thực lỗi, dừng kết nối thử, không tự hạ yêu cầu xác thực.
- [ ] **T12** Lặp B/F và T07, theo dõi thêm băng thông, nhiệt, pin và CPU Android. Ghi rõ phạm vi chưa hỗ trợ như ghi hình khi chuyển đường truyền.

**Qua M4** khi giảm ít nhất 10% p95 trễ hoặc số lần đứng hình trong ca nghẽn, giữ ngưỡng M1 khi LAN tốt và USB, không làm mất điều khiển. Đánh giá QUIC độc lập. Nếu không đạt, tắt thích ứng hoặc QUIC riêng và giữ ADB bitrate cố định.
