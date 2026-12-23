# Truyền tải thích ứng

Đọc [quy trình AI](../docs/AI.md), [lộ trình](../docs/README.md) và [bàn giao](../docs/HANDOFF.md). Từ gốc repo, kiểm tra HEAD, trạng thái Git và diff liên quan. Giữ nguyên công việc có sẵn của người dùng.

Phạm vi là [T01–T12](../docs/04-streaming.md). Đọc bảng phụ thuộc và tiêu chí nghiệm thu trong file đó. Không tự chuyển sang giai đoạn khác.

Bắt đầu trên ADB. Phân biệt cảnh tĩnh, decoder chậm và tắc nghẽn mạng. Chạy bộ điều khiển ở chế độ ghi quyết định trước khi đổi bitrate thật. Nếu chọn feedback, hoàn thành T05 trước T06. Chỉ thử QUIC khi T07 có bằng chứng và người dùng đã chọn nhánh thử nghiệm. Báo cáo khả năng hồi phục và tương thích client/server.

Thực hiện từng task đủ điều kiện trong phạm vi, gồm cả sửa code và chạy test khi task yêu cầu. Nếu thiếu điều kiện, ghi trở ngại và tiếp tục phần độc lập. Chỉ đánh dấu DONE khi đủ bằng chứng. Cập nhật bảng task và nhật ký bàn giao sau từng task, dùng [mẫu báo cáo](../docs/08-report-template.md) khi có phép đo. Không tự commit, push hoặc phát hành.

Kết thúc bằng danh sách ID đã làm, file thay đổi, lệnh kiểm tra và kết quả thực tế, phần chưa xác minh và bước tiếp theo.
