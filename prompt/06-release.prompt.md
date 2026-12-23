# Kiểm thử và đóng gói

Đọc [quy trình AI](../docs/AI.md), [lộ trình](../docs/README.md) và [bàn giao](../docs/HANDOFF.md). Từ gốc repo, kiểm tra HEAD, trạng thái Git và diff liên quan. Giữ nguyên công việc có sẵn của người dùng.

Phạm vi là [R01–R09](../docs/06-release.md). Đọc bảng phụ thuộc và tiêu chí nghiệm thu trong file đó. Không tự chuyển sang giai đoạn khác.

Xác định phạm vi ứng viên phát hành từ các mốc đã duyệt. R01 có thể làm sớm. Làm R06 trước R05 theo dependency. Kiểm tra đúng cặp client/server, thử khôi phục trong thư mục riêng và ghi rõ các ca chạy dài còn thiếu. Kết luận đủ điều kiện hay còn lỗi chặn. Chỉ tạo gói cục bộ, không ký, gắn tag hoặc phát hành.

Thực hiện từng task đủ điều kiện trong phạm vi, gồm cả sửa code và chạy test khi task yêu cầu. Nếu thiếu điều kiện, ghi trở ngại và tiếp tục phần độc lập. Chỉ đánh dấu DONE khi đủ bằng chứng. Cập nhật bảng task và nhật ký bàn giao sau từng task, dùng [mẫu báo cáo](../docs/08-report-template.md) khi có phép đo. Không tự commit, push hoặc phát hành.

Kết thúc bằng danh sách ID đã làm, file thay đổi, lệnh kiểm tra và kết quả thực tế, phần chưa xác minh và bước tiếp theo.
