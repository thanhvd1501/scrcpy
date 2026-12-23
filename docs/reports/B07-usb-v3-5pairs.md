# B07 · USB A, đủ 5 cặp bật/tắt bộ đo: đạt ngưỡng overhead

Ngày 23/12/2026, **13:53:45–14:19:46** (UTC+7). Đã đóng endpoint và tunnel;
không còn tiến trình scrcpy. Không chạy thêm ca thiết bị. Không ghi nội dung
màn hình hoặc âm thanh. Đây là phép đo chi phí instrumentation cho **một**
cấu hình USB, không phải kết quả toàn bộ B07, M1 hay đánh giá tối ưu M2.

Giữ nguyên [client 7cfe…, server 9bf7… và clip tổng hợp đã khóa SHA-256](B07-usb-split-overhead.md).
Runner `--case A --compare-overhead --runs 5`, protocol `split-stdio-v3-quiet-end`;
thư mục cục bộ mới `build-perf/benchmarks/b07-quiet-matrix-20261223-135345/`.
10 lượt đủ 150 s, mỗi lượt lấy đoạn chuyển động khoảng 30–135 s để phân tích;
pha tĩnh và khoảng giữ hình sau EOF không đưa vào tính FPS. Xen kẽ thứ tự cặp;
cùng bộ ghi mốc present ở OFF/ON, ON bật thêm telemetry PC/Android. Cả 10
lượt cùng H.264 / Qualcomm `c2.qti.avc.encoder`, D3D11VA / direct3d11,
864×1920, bitrate yêu cầu 12 Mbps, giới hạn 60 FPS, video-buffer=0.

| Cặp | p95 OFF (ms) | p95 ON (ms) | Chênh lệch |
|---|---:|---:|---:|
| 1 | 22,448 | 21,657 | −3,52% |
| 2 | 22,233 | 22,671 | +1,97% |
| 3 | 22,068 | 22,321 | +1,15% |
| 4 | 22,251 | 22,376 | +0,56% |
| 5 | 22,318 | 22,572 | +1,14% |

**Đạt:** trung vị các p95 OFF/ON **22,251 / 22,376 ms**, tỷ số hai trung vị
tăng **0,56%**, trung vị phần trăm thay đổi trong từng cặp **+1,14%**; cả hai
dưới ngưỡng +3% đã chốt. Đây là khoảng cách giữa các lệnh present thành công
trên PC, không phải độ trễ tay→màn hình. Không kết luận app nhanh hơn.

5/5 ON có đủ footer hai đầu, 0 mất mốc/0 lỗi ghi/0 lỗi dequeue, không dùng
ngoại lệ ghi cuối. 31.042 PTS động khớp duy nhất, không thiếu trong khoảng
chung; 0 frame bị thay và 0 khoảng trống present >250 ms. Trung vị của 5 lượt
ON: **59,16 FPS**, p95 chờ output Android **21,131 ms** (gồm chờ nguồn), ghi
socket **0,266 ms**, chờ queue PC **0,049 ms**, dequeue→decode **0,513 ms**,
nhận packet→present **1,420 ms**. Các phân vị không được cộng hoặc trừ xuyên
đồng hồ. Không đo CPU/GPU, chất lượng hình ảnh, Wi‑Fi hay độ trễ vật lý.

Runner, `benchmarks/report/overhead_ab.py` và `diagnose_ab.py` đều exit 0.
[Kết quả từng lượt/cặp](../../benchmarks/baseline/B07-usb-v3-5pairs.json) ·
[Mốc chẩn đoán theo lượt ON](../../benchmarks/baseline/B07-usb-v3-5pairs-stages.json).
Không ghép với lượt thất bại trước hoặc probe 13 giây.

**Quyết định:** chưa có lý do can thiệp hàng đợi V04 hoặc GPU V06/V07.
Không cần lặp phần overhead USB A này với cấu hình đã đo. Khi được dùng
thiết bị, ưu tiên kiểm tra tương thích ngắn HEVC, đường giải mã software và
profile 120 FPS (chỉ xác nhận mở/đóng, encoder/decoder và khung thật;
không xem là phép đo 120 FPS ổn định). Còn thiếu ma trận đối chứng USB/LAN,
ca còn lại, đo chất lượng và độ trễ vật lý; chưa nghiệm thu M1/M2.
