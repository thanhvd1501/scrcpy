# 07 · Các thử nghiệm ngoài phạm vi bản đầu

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| X01 | DEFERRED | M2 | D3D12 | So tổng thời gian gồm chuyển resource |
| X02 | DEFERRED | M2 | Vulkan | Test modifier không hỗ trợ |
| X03 | DEFERRED | M2 | Metal | Đo màu và pacing trên máy thật |
| X04 | DEFERRED | M1 | Android | Đo chi phí JNI với cùng workload |
| X05 | DEFERRED | M1 | USB | Báo cáo tương thích và điều kiện dừng |
| X06 | DEFERRED | M1 | WebRTC | Thử hết hạn và thu hồi phiên chỉ xem |
| X07 | VERIFY | M1 (chưa nghiệm thu) | Replay 30 giây · nguyên mẫu offline hoạt động | [Kết quả, hạn mức, keyframe, A/V, đổi phiên và cách chạy](reports/X07-offline-replay.md); chưa đo trên đường scrcpy thật, chưa tích hợp/bật mặc định |

[Chỉ mục](README.md) · Chưa xếp lịch · Mỗi thử nghiệm bắt đầu bằng một giả thuyết có thể đo

| Mã | Khi nào đáng làm | Nguyên mẫu tối thiểu | Quyết định |
|---|---|---|---|
| X01 · D3D12 | M2 còn tốn thời gian đồng bộ GPU trên Windows | Render cùng tập frame với D3D11 và D3D12, đo cả chi phí chuyển resource từ decoder | Giữ D3D11 nếu tổng thời gian không đạt ngưỡng M1 |
| X02 · Vulkan | Linux còn copy hoặc bị nghẽn interop | Thử nhập DMA-BUF từ VA-API, test định dạng, modifier, đồng bộ và đổi kích thước | Giữ EGL hiện tại trên driver không tương thích |
| X03 · Metal | Có người dùng macOS và số đo chỉ ra chi phí render | Thử VideoToolbox sang Metal, kiểm tra màu và frame pacing | Chỉ chọn khi cải thiện trên máy thật |
| X04 · NDK/Kotlin | Android có điểm nghẽn đo được hoặc module mới phức tạp | Tách một thao tác, đo JNI, CPU, thời gian GC và nhiệt | Giữ Java khi MediaCodec hoặc thiết bị mới là giới hạn |
| X05 · USB trực tiếp | ADB chiếm phần lớn độ trễ sau M2 | Khảo sát quyền, driver, khả năng chạy cùng ADB và yêu cầu cài ứng dụng trước khi làm prototype | Dừng nếu phá yêu cầu không root hoặc thay driver bắt buộc |
| X06 · WebRTC | Cần trình duyệt hoặc kết nối khác mạng | Thử một phiên chỉ xem trên mạng thử, có ghép nối, xác thực, hết hạn và thu hồi | Đánh giá trễ, chi phí relay và quyền riêng tư trước khi cho phép input |
| X07 · Replay | Có nhu cầu lưu 30 giây trước khi gặp lỗi | Nhánh packet nén cạnh recorder, giới hạn RAM theo byte và tuổi, bắt đầu tại keyframe hợp lệ | Kiểm tra đồng bộ audio, đổi hướng và ảnh hưởng lên latency |

## X07 · Phạm vi đã chọn ngày 23/12/2026

Chỉ khảo sát **offline trên Windows**, dùng nguồn hình/tiếng tổng hợp và một
bộ nhớ đệm packet nén riêng. Không tích hợp hotkey/menu, không bật ghi nền,
không sửa ZIP thử M6. M1/M2 chưa nghiệm thu; không coi thử nghiệm fixture là
bằng chứng độ trễ USB/LAN hoặc A/V trên Android.

**Giả thuyết:** cùng packet đầu vào, có thể xuất MKV giải mã độc lập từ IDR
trong tối đa 30 giây gần nhất, không chuyển mã, không vượt ngân sách bộ đệm.
Ưu tiên điểm đầu giải mã được thay vì kéo vượt 30 giây; có thể ngắn hơn một
GOP hoặc ngắn nhiều hơn nếu hạn mức byte quá nhỏ. Sau đổi cấu hình/độ phân
giải tuyệt đối không ghép packet của hai thế hệ. So đầu ra với khung hình,
mẫu âm và timestamp của cùng clip tổng hợp; so chi phí ingest với đọc packet
không bật vòng đệm nếu đo được. **Dừng/không tích hợp** nếu mất giới hạn,
clip không tự giải mã, trộn thế hệ, ghi đè file hoặc đổi lệch A/V quá sai số
mốc mux (1 ms cho MKV, hoặc gián đoạn đầu đến một packet âm thanh). Không
suy ra lợi ích mặc định khi thiếu phép đo M1.

## Quy trình quyết định

- [ ] Ghi chủ sở hữu, thiết bị, giả thuyết, phạm vi và thời hạn. Dành 2–5 ngày khảo sát mỗi đề tài trước khi ước lượng triển khai.
- [ ] Dựng nguyên mẫu tách biệt và giữ đường xử lý ổn định. So A/B bằng [quy trình M1](01-benchmark.md).
- [ ] Ghi kết quả bằng [mẫu báo cáo](08-report-template.md), gồm cả kết quả âm và chi phí bảo trì. Chọn triển khai, hoãn hoặc dừng.
- [ ] Nếu được duyệt, tạo kế hoạch riêng cho tương thích, kiểm thử, phân phối và khôi phục theo [06](06-release.md).
