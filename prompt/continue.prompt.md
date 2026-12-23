# Tiếp tục phiên trước

Đọc [quy trình AI](../docs/AI.md), [lộ trình](../docs/README.md) và [bàn giao](../docs/HANDOFF.md). Từ gốc repo, kiểm tra HEAD, trạng thái Git và diff liên quan. Giữ nguyên công việc có sẵn của người dùng.

Xác định phạm vi đang làm từ yêu cầu hiện tại và mục bàn giao mới nhất. Mở bảng task tương ứng trong docs/. Nếu chưa có phiên trước, dùng [prompt bắt đầu](prompt.md). Nếu trạng thái khác với mã nguồn, xác minh bằng diff và test trước khi chỉnh trạng thái.

Tiếp tục task DOING, kiểm tra lại điều kiện của VERIFY và BLOCKED, rồi chọn TODO đủ dependency trong phạm vi. Nếu mốc vừa hoàn tất và không có phạm vi khác được giao, báo mốc kế tiếp. Không tự mở nhánh DEFERRED.

Thực hiện từng task đủ điều kiện trong phạm vi, gồm cả sửa code và chạy test khi task yêu cầu. Nếu thiếu điều kiện, ghi trở ngại và tiếp tục phần độc lập. Chỉ đánh dấu DONE khi đủ bằng chứng. Cập nhật bảng task và nhật ký bàn giao sau từng task, dùng [mẫu báo cáo](../docs/08-report-template.md) khi có phép đo. Không tự commit, push hoặc phát hành.

Kết thúc bằng danh sách ID đã làm, file thay đổi, lệnh kiểm tra và kết quả thực tế, phần chưa xác minh và bước tiếp theo.
