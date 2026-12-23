# Rà soát kết quả triển khai

Đọc [quy trình AI](../docs/AI.md), [lộ trình](../docs/README.md) và [bàn giao](../docs/HANDOFF.md). Từ gốc repo, kiểm tra HEAD, trạng thái Git và diff liên quan. Giữ nguyên công việc có sẵn của người dùng.

Chỉ đọc và báo cáo. Không sửa file, trạng thái task hoặc nhật ký. Rà soát phạm vi được yêu cầu, mặc định là diff staged, unstaged và các file mới liên quan. Nếu không có thay đổi, đối chiếu task gần nhất trong bàn giao với bằng chứng hiện có.

Đối chiếu tiêu chí nghiệm thu, dependency, code và test. Kiểm tra tương thích CLI và giao thức, vòng đời luồng và tài nguyên, độ trễ do hàng đợi, hành vi khi lỗi và khả năng quay lại cấu hình cũ nếu có liên quan. Phân biệt test fixture, phép đo trên máy thật và tuyên bố chưa có bằng chứng.

Liệt kê phát hiện theo mức độ nghiêm trọng, kèm file, dòng, tình huống tái hiện và cách kiểm chứng. Nếu chưa thấy lỗi, nói rõ phần đã kiểm tra và rủi ro còn lại.
