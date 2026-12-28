# Kế hoạch nâng cấp scrcpy 5.2

## Ba tính năng bổ sung cho scrcpy Studio

| Kế hoạch | Task | Ước lượng | Bản đầu |
|---|---|---|---|
| [Performance Profiler](09-performance-profiler.md) | P01–P08 | 2–3 tuần | Đã có tab đo; P01–P07 DONE, P08 VERIFY ([báo cáo fixture](reports/P01-P08-performance-profiler.md)) |
| [Presentation Mode](10-presentation-mode.md) | D01–D08 | 3–5 tuần | Bản thử Windows: D01–D07 DONE, D08 VERIFY ([fixture](reports/D01-D08-presentation-mode.md)) |
| [OCR + Translation](11-ocr-translation.md) | O01–O10 | 4–6 tuần | OCR thủ công EN local; dịch chưa có model ([báo cáo](reports/O01-O10-local-ocr.md)) |

Ước lượng 9–14 tuần nếu một người thực hiện tuần tự, có máy thử và model phù hợp. Các nhánh này có bảng trạng thái riêng, không thay thế mốc M1–M6. Nên làm P trước để đo chi phí, D tiếp theo để dùng chung phép đổi tọa độ với O. Có thể bắt đầu từng nhánh độc lập. Khi làm việc theo ID, ưu tiên trạng thái của nhánh được giao so với nhật ký của nhánh khác.

### Kiểm thử kết hợp trước khi phát hành

- Cùng một phiên USB rồi LAN, so bản tắt cả ba, từng tính năng riêng, P+D và P+O trên cùng cảnh theo [01](01-benchmark.md). Ghi CPU, RAM, p95 khoảng cách frame, số mẫu bỏ và độ trễ thao tác. Không cộng gộp mức tăng 5% cho từng tính năng khi kiểm tra tổ hợp.
- Bật D giữa lúc O đang dịch và khi đang ghi gốc. Xác minh không lộ phụ đề, cửa sổ khán giả vẫn đen trước xác nhận và tổ hợp ghi chưa che bị chặn. Thử chiều ngược lại. Nếu thiếu cơ chế lọc vùng, chỉ cho một trong D và O hoạt động.
- Chuyển serial, đổi hướng, pause và reconnect. Biểu đồ không trộn dữ liệu, không tái sử dụng lớp che hoặc kết quả OCR cũ. Tắt cả ba và xác nhận CLI gốc vẫn hoạt động. Ghi bằng chứng vào [báo cáo](08-report-template.md) trước khi duyệt bản kết hợp.

## Bắt đầu với AI

Đọc [AI.md](AI.md) và [nhật ký bàn giao](HANDOFF.md). Với lộ trình lõi, tra bảng task 01–07 và trạng thái M1–M6 bên dưới. Với ba tính năng bổ sung, tra bảng task 09–11 và dùng [prompt tương ứng](../prompt/README.md). Luôn kiểm tra tiến độ hiện tại trước khi chọn task.

Lệnh giao việc có thể dùng ngay:

> Đọc docs/README.md, docs/AI.md và docs/HANDOFF.md. Triển khai các task đủ điều kiện của M1, bắt đầu từ trạng thái thực tế trong repo. Viết code và test, chạy kiểm tra khả dụng, cập nhật bảng task và bàn giao. Nếu thiếu thiết bị hãy tiếp tục phần độc lập. Dừng ở phạm vi M1 và báo rõ các phép đo còn thiếu.

Để tiếp tục một phần cụ thể:

> Tiếp tục B04 theo docs/AI.md. Kiểm tra diff hiện có trước, hoàn thành các bước còn thiếu, chạy test và ghi lại kết quả thực tế.

**Mục tiêu đầu tiên là giảm độ trễ khi điều khiển một điện thoại qua USB trên Windows x64, đồng thời giữ hình ảnh rõ và đều khi mạng Wi-Fi thay đổi.** Mốc đối chiếu là commit `ac19d5fc`. Đây là kế hoạch đề xuất, chưa triển khai hay đo trên thiết bị.

## Thứ tự thực hiện

| Giai đoạn | Phụ thuộc | Thời gian | Kết quả để ra quyết định |
|---|---|---:|---|
| [01 · Đo hiệu năng](01-benchmark.md) | Máy thử và thiết bị thật | 1–2 tuần | Biết thời gian nằm ở khâu nào |
| [02 · Tối ưu video native](02-native-video.md) | 01 | 2–4 tuần | Bản CLI tối ưu, so sánh với 5.2 |
| [03 · Quản lý phiên bằng Rust](03-session-manager.md) | 01, CLI ổn định | 3–5 tuần | Tự kết nối lại, quản lý nhiều tiến trình |
| [04 · Truyền tải thích ứng](04-streaming.md) | 01, 02 | 4–8 tuần | Điều chỉnh bitrate qua ADB và thử nghiệm QUIC trên LAN |
| [05 · Desktop Qt 6](05-desktop.md) | 03, hợp đồng dữ liệu từ 01 | 4–6 tuần | Dashboard, thử nhúng video native |
| [06 · Kiểm thử và phát hành](06-release.md) | Các phần được chọn phát hành | 2–4 tuần | Gói Windows có thể quay về phiên bản trước |

Ước lượng 16–29 tuần cho một người làm toàn thời gian, tuần tự, có kinh nghiệm native và sẵn thiết bị. Mốc **3–6 tuần** đầu đủ để đánh giá lợi ích cho người dùng CLI. Nếu ưu tiên Wi-Fi trên một máy, thực hiện 04 ngay sau 02. Có thể bỏ 03 và 05 nếu chỉ cần CLI. Kiểm thử hồi quy bắt đầu từ 01.

**Thử nghiệm ngoài bản đầu:** [X07 · Replay 30 giây offline](reports/X07-offline-replay.md) đã chạy trên clip tổng hợp; không thay CLI mặc định, dashboard hay ZIP M6.

## Quyết định kiến trúc

- Giữ C11, SDL3, FFmpeg và Java MediaCodec làm đường xử lý video chuẩn. Xem [kiến trúc hiện tại](../doc/develop.md) và [tùy chọn video](../doc/video.md).
- Rust quản lý tiến trình. Qt/QML hiển thị trạng thái. Dữ liệu pixel ở tầng native. Mỗi phần mới có thể tắt độc lập.
- Dùng ADB cho USB và làm phương án dự phòng trên LAN. Chỉ thử QUIC khi đo được hiện tượng trễ do truyền tải. Không thay đổi giao thức mặc định trong bản đầu.
- D3D12, Vulkan, Metal riêng, Kotlin/NDK, USB trực tiếp và WebRTC qua Internet thuộc [kế hoạch mở rộng](07-experiments.md), ngoài dự toán trên.

## Nguyên tắc duyệt thay đổi

1. Ghi cấu hình máy, workload và số liệu trước khi sửa. Mỗi lần chỉ đổi một yếu tố.
2. So sánh p95 độ trễ thao tác, độ đều khung hình, chất lượng ảnh và tài nguyên theo [quy ước đo](01-benchmark.md). Không chọn cấu hình chỉ theo FPS trung bình.
3. Mỗi thay đổi có một người phụ trách, bài kiểm thử, cách tắt và liên kết đến kết quả. Nếu thiếu dữ liệu, giữ mặc định 5.2 và ghi rõ phần chưa kiểm chứng.
4. Sau mỗi giai đoạn, cập nhật bảng dưới. Lưu mã nguồn mới trong các thư mục dự kiến ở từng kế hoạch khi bắt đầu triển khai.

| Mốc | Trạng thái hiện tại | Bằng chứng cần đính kèm |
|---|---|---|
| M1 · Đường chuẩn | B03/B05/B06 video-only và overhead USB A đạt; M1 chưa nghiệm thu | [Môi trường](../benchmarks/environment.md), [probe hai đầu](reports/B05-usb-paired-pilot.md#probe-eof-đạt-b05b06), [5 cặp B07 USB A](reports/B07-usb-v3-5pairs.md), [B01–B09](01-benchmark.md). Audio ngoài phạm vi. Còn thiếu các ca đối chứng, USB/LAN, số đo tài nguyên/chất lượng và camera B08. |
| M2 · CLI | Đã triển khai phần host, thử ngắn 3 profile và ca software qua USB; chưa nghiệm thu | [Hồi quy native](reports/V01-V08-native-host.md), [4 probe USB](reports/V01-V08-usb-quick.md). Còn A/B, chất lượng ảnh và độ ổn định dài hạn. Không đổi mặc định. |
| M3 · Quản lý phiên | CLI Rust và native hook đã build; chưa nghiệm thu phần cứng/CI | [Hướng dẫn](../engine/README.md), [báo cáo S01–S09](reports/S01-S09-session-manager.md); còn 2/4 máy, rút USB thật và so sánh M1. |
| M4 · Wi-Fi | Đã build nhánh quan sát/áp dụng trên ADB, mặc định tắt; chưa nghiệm thu | [Báo cáo T01–T12](reports/T01-T12-adaptive-adb.md); thiếu xác minh MediaCodec thật và đối chứng LAN 20→6→20 Mbps. Không mở QUIC. |
| M5 · Giao diện | Dashboard Qt/QML và fixture đã chạy; chưa nghiệm thu hiệu năng thực | [Báo cáo và ảnh](reports/U01-U11-qt-dashboard.md), [cách mở](../desktop/README.md). Dùng SDL riêng; chưa đo p95/RAM/GPU so với CLI trên cùng điện thoại. |
| M6 · Phát hành | Có ZIP Windows cục bộ và rollback fixture; **chưa đủ điều kiện phát hành** | [R01–R09, gói và checksum](reports/R01-R09-local-candidate.md), [biên bản rollback](reports/R07-R08-rollback-smoke.md). Thiếu CI hosted, Windows sạch, xác minh nguồn/notice, A/B/F và chạy dài. |
