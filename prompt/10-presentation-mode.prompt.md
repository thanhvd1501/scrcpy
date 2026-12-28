# Triển khai Presentation Mode

Đọc [kế hoạch D01–D08](../docs/10-presentation-mode.md), [quy trình AI](../docs/AI.md), [bàn giao](../docs/HANDOFF.md) và mục tính năng bổ sung trong [README](../docs/README.md). Phạm vi là D01–D08. Không khởi động lại M1 hay tự chuyển sang tính năng khác.

Kiểm tra HEAD, git status và diff hiện có. Giữ nguyên các chỉnh sửa của người dùng, nhất là giao diện đang phát triển. Tiếp tục task khả thi theo bảng phụ thuộc, viết code và test, chạy kiểm tra phù hợp sau mỗi thay đổi.

Bắt đầu bằng cửa sổ khán giả đen. Kiểm thử hình học, mask đục và blackout với fixture trước khi cho phép phát. Kiểm tra mọi đầu ra chưa che và chặn tổ hợp không an toàn. Không dùng nội dung cá nhân làm dữ liệu thử.

Cập nhật trạng thái ngay trong bảng task của kế hoạch và ghi bàn giao theo ID. Dùng [mẫu báo cáo](../docs/08-report-template.md) cho kết quả đo. Phân biệt test mô phỏng và kiểm chứng thật. Khi bị chặn tiếp tục task độc lập. Kết thúc bằng thay đổi, test đã chạy, kết quả, phần chưa kiểm chứng và bước tiếp theo. Không tự commit, push hoặc phát hành.
