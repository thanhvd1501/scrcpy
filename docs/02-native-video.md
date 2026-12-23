# 02 · Tối ưu đường xử lý video native

## Hàng đợi cho AI

Đọc [quy trình thực thi](AI.md) trước khi sửa. Bảng này là nguồn trạng thái của từng task. Đọc thêm mô tả cùng mã bên dưới. Các đường dẫn mới là vị trí dự kiến.

| ID | Trạng thái | Cần hoàn tất | Phạm vi | Bằng chứng bắt buộc |
|---|---|---|---|---|
| V01 | VERIFY | M1 | benchmarks/profiles | Xác nhận CLI đọc được từng profile, log kích thước thật |
| V02 | VERIFY | V01 | SurfaceEncoder.java | So encoder mặc định, lỗi cấu hình quay lại được |
| V03 | VERIFY | M1 | app/src/decoder.c | Test chậm, stop, đổi phiên và đếm ref |
| V04 | BLOCKED | V03 | decoder.c và recorder.c | Chỉ khi tồn đọng, phục hồi keyframe và giữ file ghi hợp lệ |
| V05 | VERIFY | M1 | frame_buffer.c và screen.c | Chặn 100 ms rồi nhận frame mới nhất |
| V06 | BLOCKED | M1 | interop_d3d11va.c | Chỉ khi GPU là nghi vấn, đo copy và chờ riêng |
| V07 | BLOCKED | V06 | interop_d3d11va.c | Chỉ khi V06 có bằng chứng, test pool cạn và resize |
| V08 | VERIFY | V01 | hwdec.c và interop | Thử auto, ép decoder, lỗi texture trên mọi nhánh được chọn |

[Chỉ mục](README.md) · 2–4 tuần · Cần [M1](01-benchmark.md)

Ngày 2026-12-23, người dùng cho phép phạm vi M1–M2 video-only
(`--no-audio`). Chỉ bỏ yêu cầu so sánh audio và đồng bộ A/V; yêu cầu
nghiệm thu video, ghi hình, độ trễ và bảng điểm nghẽn M1 vẫn nguyên vẹn.
Theo yêu cầu tiếp tục 02 trong khi hoãn B07, cho phép triển khai profile,
chẩn đoán và hồi quy độc lập trên PC. **Không bỏ điều kiện nghiệm thu M1/M2**.
Xem [báo cáo V01/V02/V03/V05/V08](reports/V01-V08-native-host.md).

[B07 USB A v3](reports/B07-usb-v3-5pairs.md) đã có đủ 5 cặp hợp lệ:
overhead dưới 3%, p95 queue trung vị 0,049 ms, không có frame bị thay thế trong
đoạn động. Không có cơ sở để đổi queue hay GPU. [3 profile và 1 ca software
trên điện thoại thật](reports/V01-V08-usb-quick.md) đều decode đúng 864×1920;
cap 120 chỉ khoảng 60 present/s trong đoạn động rất ngắn, không kết luận FPS ổn định.

[Năm lượt USB thực tế](reports/B07-usb-host-video-only.md) đã xác nhận
đường giải mã D3D11VA. [Probe ngắn B05/B06](reports/B05-usb-paired-pilot.md#probe-eof-đạt-b05b06)
đã xác minh mốc MediaCodec/socket Android và ghép PTS với phía PC. Các phép
thử đầu dừng sớm không được ghép vào 5 cặp mới. Còn thiếu đối chứng USB/LAN
và các ca khác để nghiệm thu M1.

## Tuần 1 — Phân loại theo số liệu

| Dấu hiệu | Việc thử đầu tiên | Cách xác nhận |
|---|---|---|
| Chậm ngay từ Android | Đổi encoder cùng codec, giảm cạnh dài | So cùng cảnh, theo dõi nhiệt và tốc độ output |
| Ghi socket bị chặn lâu trên Wi-Fi | Giảm bitrate, đối chiếu USB | Nếu chỉ Wi-Fi cải thiện, chuyển phát hiện sang [04](04-streaming.md) |
| Hàng đợi decode dài dần | So giải mã CPU và D3D11VA | Đo tuổi packet cũ nhất, tốc độ lấy frame |
| Decode nhanh nhưng present thất thường | Đo thời gian chờ GPU, VSync và copy | So khoảng cách frame và camera ngoài |
| Chỉ giật khi bật âm thanh | Kiểm tra [video regulator](../app/src/video_regulator.c) và [audio regulator](../app/src/audio_regulator.c) | So bật/tắt audio và đo lệch tiếng–hình (ngoài phạm vi hiện tại) |

- [ ] **V01** Lập ba profile thử với cạnh dài tối đa 1920, video buffer 0, hardware auto. Tương tác dùng H.264 60 FPS 12 Mbps. Chất lượng dùng HEVC 60 FPS 16 Mbps. Tần số cao dùng H.264 120 FPS 24 Mbps. Tách từng biến khi so A/B.
- [ ] **V02** Kiểm tra [SurfaceEncoder](../server/src/main/java/com/genymobile/scrcpy/video/SurfaceEncoder.java). Giữ cấu hình priority và latency đã có làm chuẩn. Thử từng thay đổi encoder trên thiết bị hỗ trợ. Ghi riêng lỗi configure, lỗi runtime, kích thước thực tế sau retry. Quay về encoder mặc định nếu thất bại.

## Tuần 2 — Hàng đợi và giải mã

- [ ] **V03** Tại [decoder.c](../app/src/decoder.c), đo số packet, byte, tuổi packet và thời gian giữ mutex. Tách thời gian chờ khỏi thời gian xử lý FFmpeg. Viết test nguồn nhanh hơn decoder, dừng khi đang chờ và đổi phiên giữa hàng đợi.
- [ ] **V04** Nếu tồn đọng, thử giới hạn theo tuổi packet. Khi cần bỏ dữ liệu nén, phục hồi ở keyframe giải mã được cùng thông tin codec hợp lệ. Giữ thứ tự sự kiện đổi phiên. Không bỏ tùy ý frame phụ thuộc nhau. Tách nhánh [ghi hình](../app/src/recorder.c) để không mất dữ liệu do chính sách hiển thị.
- [ ] **V05** Kiểm tra [frame buffer](../app/src/frame_buffer.c) khi renderer bị chặn 100 ms. Xác nhận frame chờ cũ được thay, bộ đếm chính xác, không rò tham chiếu. Thử pause, resume, xoay, resize và đóng cửa sổ trong lúc quá tải.

## Tuần 3–4 — GPU nếu M1 chứng minh cần thiết

- [ ] **V06** Đo riêng GPU copy và đồng bộ tại [interop_d3d11va.c](../app/src/interop/interop_d3d11va.c). Dùng truy vấn thời gian GPU lấy kết quả trễ vài frame. Đo cả chi phí CPU của flush. Tránh buộc GPU chờ từng frame.
- [ ] **V07** Thử dùng trực tiếp bề mặt decoder khi cùng adapter, định dạng và quyền truy cập tương thích. Giữ tham chiếu AVFrame đến khi GPU đọc xong, giới hạn số bề mặt đang giữ. Kiểm tra cạn pool, sai màu, dải sáng và chuyển màn hình.
- [ ] **V08** Khi tạo texture thất bại hoặc driver không hỗ trợ, quay về copy D3D11 hiện tại. Nếu phần cứng không khả dụng, kiểm tra đường software với chế độ auto. Tôn trọng yêu cầu người dùng khi họ ép decoder cụ thể.

## Điều kiện qua M2

- [ ] Chạy lại A, C, D, E, G video-only theo M1. So cùng độ phân giải thực, ghi p95, CPU, GPU và tỷ lệ frame bị thay. Kiểm tra video đã ghi phát được, hình ảnh và thời lượng đúng; đồng bộ A/V ngoài phạm vi hiện tại.
- [ ] Chạy 30 phút chuyển động, 20 lần xoay và 10 lần ngắt kết nối. Không treo, sai màu hoặc tăng bộ nhớ liên tục. Ghi giới hạn phần cứng nếu 120 FPS không đạt.
- [ ] Bàn giao bảng profile theo model, patch độc lập và cách tắt từng tối ưu. Nếu không vượt tiêu chí M1, giữ đường xử lý 5.2. Không buộc thay renderer để hoàn tất M2.
