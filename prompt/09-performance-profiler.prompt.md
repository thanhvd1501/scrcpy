# Triển khai Performance Profiler

Đọc [kế hoạch P01–P08](../docs/09-performance-profiler.md), [quy trình AI](../docs/AI.md), [bàn giao](../docs/HANDOFF.md) và mục tính năng bổ sung trong [README](../docs/README.md). Phạm vi là P01–P08. Không khởi động lại M1 hay tự chuyển sang tính năng khác.

Kiểm tra HEAD, git status và diff hiện có. Giữ nguyên các chỉnh sửa của người dùng, nhất là giao diện đang phát triển. Tiếp tục task khả thi theo bảng phụ thuộc, viết code và test, chạy kiểm tra phù hợp sau mỗi thay đổi.

Theo dõi đường metrics.json → NativeMetrics → get_metrics → bridge.cpp → DeviceDetail.qml trước khi thêm trường. Phân biệt FPS thực với FPS yêu cầu, RAM tiến trình với RAM thiết bị và nhiệt độ pin với CPU. Đảm bảo ADB chậm không chặn stop. Dùng fixture khi thiếu thiết bị.

Cập nhật trạng thái ngay trong bảng task của kế hoạch và ghi bàn giao theo ID. Dùng [mẫu báo cáo](../docs/08-report-template.md) cho kết quả đo. Phân biệt test mô phỏng và kiểm chứng thật. Khi bị chặn tiếp tục task độc lập. Kết thúc bằng thay đổi, test đã chạy, kết quả, phần chưa kiểm chứng và bước tiếp theo. Không tự commit, push hoặc phát hành.
