# Tối ưu video native

Đọc [quy trình AI](../docs/AI.md), [lộ trình](../docs/README.md) và [bàn giao](../docs/HANDOFF.md). Từ gốc repo, kiểm tra HEAD, trạng thái Git và diff liên quan. Giữ nguyên công việc có sẵn của người dùng.

Phạm vi là [V01–V08](../docs/02-native-video.md). Đọc bảng phụ thuộc và tiêu chí nghiệm thu trong file đó. Không tự chuyển sang giai đoạn khác.

Dùng số liệu M1 để chọn điểm nghẽn. Mỗi lần chỉ đổi một yếu tố và so cùng cấu hình. Chỉ thử chia sẻ texture khi có bằng chứng chi phí GPU. Kiểm tra xoay màn hình, ghi hình, giải mã software và đường dự phòng. Báo cáo p95, chất lượng hình ảnh và cách tắt thay đổi.

Thực hiện từng task đủ điều kiện trong phạm vi, gồm cả sửa code và chạy test khi task yêu cầu. Nếu thiếu điều kiện, ghi trở ngại và tiếp tục phần độc lập. Chỉ đánh dấu DONE khi đủ bằng chứng. Cập nhật bảng task và nhật ký bàn giao sau từng task, dùng [mẫu báo cáo](../docs/08-report-template.md) khi có phép đo. Không tự commit, push hoặc phát hành.

Kết thúc bằng danh sách ID đã làm, file thay đổi, lệnh kiểm tra và kết quả thực tế, phần chưa xác minh và bước tiếp theo.
