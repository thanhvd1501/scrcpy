# Quản lý phiên bằng Rust

Đọc [quy trình AI](../docs/AI.md), [lộ trình](../docs/README.md) và [bàn giao](../docs/HANDOFF.md). Từ gốc repo, kiểm tra HEAD, trạng thái Git và diff liên quan. Giữ nguyên công việc có sẵn của người dùng.

Phạm vi là [S01–S09](../docs/03-session-manager.md). Đọc bảng phụ thuộc và tiêu chí nghiệm thu trong file đó. Không tự chuyển sang giai đoạn khác.

Giữ video trong client native. Xây dựng hợp đồng JSON và fixture trước khi tích hợp process thật. Kiểm thử mất kết nối, dừng khi đang retry, serial trùng model, sự kiện cũ và đóng phiên khi ghi hình. Nêu rõ ca đã chạy với thiết bị thật.

Thực hiện từng task đủ điều kiện trong phạm vi, gồm cả sửa code và chạy test khi task yêu cầu. Nếu thiếu điều kiện, ghi trở ngại và tiếp tục phần độc lập. Chỉ đánh dấu DONE khi đủ bằng chứng. Cập nhật bảng task và nhật ký bàn giao sau từng task, dùng [mẫu báo cáo](../docs/08-report-template.md) khi có phép đo. Không tự commit, push hoặc phát hành.

Kết thúc bằng danh sách ID đã làm, file thay đổi, lệnh kiểm tra và kết quả thực tế, phần chưa xác minh và bước tiếp theo.
