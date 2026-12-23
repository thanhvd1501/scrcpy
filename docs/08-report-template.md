# Mẫu báo cáo thử nghiệm

AI sao chép mẫu vào `docs/reports/<ID>-<ten-thu-nghiem>.md` khi có phép đo. Không ghi đè báo cáo cũ. Dùng đường dẫn tương đối tới tài liệu gốc từ thư mục mới. Liên kết báo cáo từ [nhật ký bàn giao](HANDOFF.md).

## Khả năng tái hiện

| Task | HEAD và thay đổi chưa commit | Lệnh chạy | Exit code | Số test đạt / lỗi / bỏ qua | Log đã lọc |
|---|---|---|---|---|---|
| | | | | | |

Ghi rõ môi trường, lỗi có sẵn trước thay đổi, phép đo chưa thực hiện và điều kiện để chạy lại. Không dùng dữ liệu fixture làm số đo thiết bị.

[Chỉ mục](README.md) · Sao chép mẫu cho từng thay đổi. Dùng N/A kèm lý do khi không đo được.

## Thông tin

- Mã công việc, ngày, người thử, người duyệt
- Giả thuyết, chỉ số chính và mức cải thiện cần đạt
- Commit A/B, build flags, phiên bản client/server và đường dẫn kết quả thô
- CPU, GPU, driver, màn hình, model Android, OS, nhiệt độ, nguồn điện
- Kết nối, điều kiện mạng, profile, encoder và decoder thực tế
- Lệnh tái hiện, cảnh thử, số lần lặp, sai số, ngoại lệ

## Kết quả

| Chỉ số | Bản A | Bản B | Chênh lệch | Đạt / Chưa đạt |
|---|---:|---:|---:|---|
| p95 thao tác đến hiển thị (ms) | | | | |
| p95 chênh lệch hình Android–PC (ms) | | | | |
| FPS trong cảnh động | | | | |
| p95 / p99 khoảng cách frame (ms) | | | | |
| p95 tuổi packet chờ decode (ms) | | | | |
| Frame bị thay / tổng frame nhận | | | | |
| Số lần đứng hình trên 250 ms | | | | |
| Bitrate thực (Mbps) | | | | |
| CPU / GPU decode (%) | | | | |
| RAM / VRAM (MiB) | | | | |
| Chất lượng chữ, màu và tiếng–hình | | | | |

## Kết luận

- [ ] Đã đối chiếu [ngưỡng M1](01-benchmark.md) và tiêu chí riêng của giai đoạn.
- [ ] Đã ghi ca lỗi, ca chưa kiểm thử và giới hạn phần cứng.
- [ ] Đã thử tắt thay đổi hoặc khôi phục bản cũ.
- [ ] Đã loại dữ liệu cá nhân khỏi log đính kèm.

**Quyết định** ☐ Bật mặc định · ☐ Chỉ bật tùy chọn · ☐ Đo lại · ☐ Dừng

Lý do, rủi ro còn lại, người xử lý và mốc kiểm tra tiếp theo
