# Performance Profiler · Theo dõi hiệu năng theo phiên

[Chỉ mục](README.md) · [Quy trình AI](AI.md) · Ước lượng 2–3 tuần cho Windows x64 và Android, một lập trình viên. Có thể triển khai độc lập.

## Người dùng và phạm vi

Trong chi tiết thiết bị, mở tab Hiệu năng để tìm nguyên nhân giật hình khi chạy một hoặc nhiều điện thoại. Mặc định hiển thị 60 giây gần nhất. Cho chọn 5 hoặc 15 phút, giữ biểu đồ để đọc, tiếp tục theo thời gian thực và xuất CSV theo yêu cầu. Dừng vẽ biểu đồ không dừng phiên scrcpy. Bản đầu đo tiến trình scrcpy trên PC và tài nguyên toàn thiết bị Android. Không quy số liệu toàn máy cho ứng dụng đang ở foreground.

## Hàng đợi cho AI

| ID | Trạng thái | Cần hoàn tất | Đầu ra | Bằng chứng nghiệm thu |
|---|---|---|---|---|
| P01 | DONE | - | Truy vết một mẫu FPS từ native tới QML và chốt từ điển chỉ số | Fixture cũ vẫn hiển thị FPS, trường mới thiếu trả N/A |
| P02 | DONE | P01 | Bộ lấy mẫu process Windows theo PID và thời điểm tạo | Test 2 mốc CPU, PID tái sử dụng, process mất giữa lần đọc |
| P03 | DONE | P01 | Bộ đọc chỉ số Android qua ADB theo serial | Parser test có dữ liệu, thiếu quyền, timeout, đơn vị sai |
| P04 | DONE | P01 | Kiểu mẫu, bộ đệm vòng và giao thức mở rộng | 901 mẫu một giây giữ tối đa 900, sự kiện cũ bị loại |
| P05 | DONE | P02 P03 P04 | Lập lịch ở manager, xử lý get_metrics và dọn phiên | Giả lập ADB treo không chặn stop hoặc máy thứ hai |
| P06 | DONE | P04 | Model Qt, tab biểu đồ và chế độ fixture | Test mất mẫu, resize, đổi khoảng thời gian, số 0 hợp lệ |
| P07 | DONE | P05 P06 | Ghép dữ liệu thật, xuất CSV và đặt lại phiên | CSV khớp tooltip, không chứa serial và đường dẫn cá nhân |
| P08 | VERIFY | P07 | Đo chi phí và kiểm tra chạy dài | Báo cáo bật/tắt với một và nhiều máy, nêu rõ máy chưa thử |

## Tuần 1 · Nguồn và đơn vị

Đọc [session.rs](../engine/manager/src/session.rs), [protocol.rs](../engine/manager/src/protocol.rs), [bridge.cpp](../desktop/src/bridge.cpp) và [DeviceDetail.qml](../desktop/qml/DeviceDetail.qml). Hiện có SCRCPY_SESSION_METRICS → metrics.json → NativeMetrics → get_metrics → fpsActual. Giữ kiểm tra độ mới và request ID hiện có. Xác nhận hợp đồng trước khi thêm trường.

| Chỉ số hiển thị | Cách tính đề xuất | Chu kỳ |
|---|---|---|
| FPS hiển thị | Dùng fps_actual của phiên, ghi tuổi mẫu. FPS cấu hình là đường tham chiếu riêng | 1 giây |
| CPU scrcpy trên PC | 100 × chênh lệch thời gian CPU user + kernel chia cho thời gian thực trôi qua và số CPU logic dùng làm chuẩn | 1 giây |
| RAM scrcpy trên PC | Working set của tiến trình con, byte chia 1.048.576 thành MiB | 1 giây |
| CPU Android toàn máy | Khi đọc được /proc/stat, lấy chênh lệch bộ đếm tổng và idle, ghi rõ quy ước idle gồm iowait, tránh đếm guest hai lần | 3 giây |
| RAM Android ước tính | MemTotal trừ MemAvailable từ /proc/meminfo, chuẩn hóa kB sang MiB, thiếu trường trả N/A | 3 giây |
| Nhiệt độ pin Android | Đọc trường temperature trong dumpsys battery nếu nguồn trả đơn vị phần mười °C, lưu cả đơn vị đầu vào | 5 giây |

Không gán nhiệt độ pin thành nhiệt độ CPU. Nhiệt SoC chỉ mở rộng khi nguồn xác định được loại cảm biến và đơn vị. Không yêu cầu root. Mẫu CPU đầu tiên, thời gian bằng 0, counter bị reset và quyền bị từ chối đều có lý do riêng. Test số học với CPU dùng 1 giây trên 4 CPU logic trong khoảng 1 giây cho 25%, nhiệt 385 cho 38,5 °C.

## Tuần 2 · Hợp đồng và giao diện

- P04–P05. Thêm đối tượng profiler tùy chọn trong sự kiện metrics nếu parser tương thích. Nếu parser từ chối trường lạ, thương lượng khả năng trước. Mỗi chỉ số gồm key, value hoặc null, unit, age_ms, status. Định danh theo phiên, thế hệ tiến trình và số thứ tự. Không dùng thời gian Android để tính tuổi mẫu PC.
- Mỗi nguồn có tối đa một yêu cầu đang chạy trên mỗi máy. Timeout ADB ban đầu 2 giây, hủy khi đóng, giảm tần suất khi lỗi liên tiếp. Ưu tiên stop và input. Chỉ bật lấy mẫu bổ sung khi người dùng mở profiler hoặc chủ động theo dõi nền. Giữ đường FPS hiện tại khi tắt.
- P06. Thêm model chuỗi thời gian bên cạnh [bridge.h](../desktop/src/bridge.h), component dự kiến ProfilerPanel.qml và đăng ký trong [CMake](../desktop/CMakeLists.txt). Một bộ đệm lịch sử tại UI, manager chỉ giữ mẫu gần nhất. Vẽ theo timestamp, gom min/max theo chiều rộng pixel. Dùng trục riêng cho %, MiB, FPS và °C. Giá trị quá ba chu kỳ hiển thị khoảng trống, không nối qua lần reconnect.
- P07. CSV dạng dài gồm session_alias, generation, elapsed_ms, metric, value, unit, status. Xuất cửa sổ đang xem, ghi ra file tạm rồi đổi tên. Nếu ghi lỗi, giữ file cũ. Không lưu lịch sử khi đóng mặc định.

## Tuần 3 · Nghiệm thu và khôi phục

Chạy test Rust, Qt theo [hướng dẫn desktop](../desktop/README.md) và [quy trình AI](AI.md). Mở fixture với FPS 0, null và mẫu quá hạn. Thử máy offline, cáp rút khi lấy mẫu, 2 phiên cùng model, reconnect và chạy 30 phút vượt cửa sổ 15 phút. Đối chiếu CPU/RAM với cùng PID và cùng khoảng đo, ghi độ lệch.

Mục tiêu đề xuất so với tắt profiler cùng tải là p95 khoảng cách frame tăng tối đa 5% ngoài sai số và không tăng bộ nhớ liên tục sau khi đầy vòng. Dùng [mẫu báo cáo](08-report-template.md). Nếu chưa có máy thật giữ P08 ở VERIFY. Khi lỗi, dừng sampler bổ sung và hiển thị FPS cũ. Không buộc cập nhật server Android.


## 2026-12-24 · Triển khai Windows / Qt

Dùng [báo cáo P01–P08](reports/P01-P08-performance-profiler.md) để đối chiếu trạng thái và lệnh chạy.
P08 vẫn cần thử trên điện thoại thật và tải video thật; không dùng độ trễ JSONL giả lập làm độ trễ hình ảnh.

### Hợp đồng JSONL v1

Native ghi tối đa 512 byte, phiên bản 1, sequence tiến, số frame trình bày
trong khoảng elapsed_us. Manager đọc mỗi 250 ms; giữ tuổi mẫu theo clock
monotonic PC và chỉ công bố FPS cũ tới 2 giây. Bridge phải khớp request ID,
session ID và generation trước khi đưa FPS thực lên Qt. Zero hợp lệ; FPS
yêu cầu là tham chiếu riêng, không thế chỗ số đo.

Manager mới quảng bá capabilities chứa profiler_v1. Client chỉ thêm boolean
profiler vào get_metrics với manager đã nhận diện; false/thiếu hoặc lease 4
giây hết hạn thì ngừng đo bổ sung. Đáp ứng có đối tượng profiler tùy chọn:
generation, seq, elapsed_ms kể từ tiến trình con mở, và bảy metric
(fps, fps_requested, pc_cpu, pc_ram, android_cpu, android_ram,
android_battery_temp). Mỗi metric có key, value hoặc null, unit, age_ms hoặc
null, status; pin có source_unit 0.1 °C, đầu ra °C. Mẫu lỗi không biến thành 0.
Các status có thể gồm ok, waiting, offline, unsupported_audio_only, stale,
not_available, permission_denied, first_sample, counter_reset, zero_elapsed,
identity_changed, wrong_unit, invalid_format, timeout, cancelled, output_limit,
io_error. Không lưu số liệu lịch sử trên manager hoặc profile.

- Process Windows: PID từ Child mà manager sở hữu, giữ handle để ràng buộc
  creation FILETIME. CPU chuẩn hóa toàn bộ logical processors; RAM working set.
- Android: adb -s SERIAL shell cat /proc/stat /proc/meminfo (3 s), dumpsys
  battery (5 s). Mỗi lệnh tối đa 2 s, một job/serial/manager, đọc giới hạn
  128 KiB và giảm lịch theo lỗi. Không gọi root hoặc sửa server/settings.
  Dùng idle+iowait, không cộng guest lần hai. RAM là toàn Android, không là RAM
  app foreground. Nhiệt pin không là nhiệt CPU.
- Chế độ xem giữ tối đa 900 mẫu/phiên, tối đa 8 phiên cùng theo dõi; nếu mất
  mẫu hoặc reconnect thì ngắt đường; không tự lưu history. Dừng vẽ chỉ đóng
  băng biểu đồ, không dừng SDL. Export CSV tự nguyện dùng bí danh phiên.
