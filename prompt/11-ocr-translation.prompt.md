# Triển khai OCR + Translation

Đọc [kế hoạch O01–O10](../docs/11-ocr-translation.md), [quy trình AI](../docs/AI.md), [bàn giao](../docs/HANDOFF.md) và mục tính năng bổ sung trong [README](../docs/README.md). Phạm vi là O01–O10. Không khởi động lại M1 hay tự chuyển sang tính năng khác.

Kiểm tra HEAD, git status và diff hiện có. Giữ nguyên các chỉnh sửa của người dùng, nhất là giao diện đang phát triển. Tiếp tục task khả thi theo bảng phụ thuộc, viết code và test, chạy kiểm tra phù hợp sau mỗi thay đổi.

Bắt đầu với dữ liệu tổng hợp và worker giả. Đo trước khi chốt model và kiểm tra quyền phân phối. Giữ dữ liệu cục bộ, không tự tải model, không gửi ảnh hoặc văn bản tới dịch vụ ngoài. Kiểm tra đọc frame GPU, hủy kết quả cũ và tương tác với Presentation.

Cập nhật trạng thái ngay trong bảng task của kế hoạch và ghi bàn giao theo ID. Dùng [mẫu báo cáo](../docs/08-report-template.md) cho kết quả đo. Phân biệt test mô phỏng và kiểm chứng thật. Khi bị chặn tiếp tục task độc lập. Kết thúc bằng thay đổi, test đã chạy, kết quả, phần chưa kiểm chứng và bước tiếp theo. Không tự commit, push hoặc phát hành.
