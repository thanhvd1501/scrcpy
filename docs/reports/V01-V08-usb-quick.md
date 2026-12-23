# M2 · Kiểm tra nhanh trên điện thoại USB

23/12/2026, 14:21:34–14:23:04 (UTC+7), clip tổng hợp, không âm thanh, không
ghi màn hình. Mỗi cấu hình chỉ phát 13 giây (137→150 s); sau lượt cuối đã đóng
tunnel/endpoint và kiểm tra 0 tiến trình scrcpy. Không chạy thử dài. Đây là
client/server **M2** riêng, không dùng để tính overhead M1.

| Ca | Cấu hình yêu cầu | Encoder Android / decoder PC thực tế | PTS khớp | Present động ngắn* |
|---|---|---|---:|---:|
| V01 interactive | H.264, 60 FPS, 12 Mbps | c2.qti.avc.encoder / h264 D3D11VA | 825 | 60,7/s |
| V01 quality | HEVC, 60 FPS, 16 Mbps | c2.qti.hevc.encoder / hevc D3D11VA | 847 | 59,0/s |
| V01 high-refresh | H.264, 120 FPS, 24 Mbps | c2.qti.avc.encoder / h264 D3D11VA | 852 | 59,6/s |
| C (software) | H.264, 60 FPS, 12 Mbps, hwdec disabled | c2.qti.avc.encoder / h264 software | 838 | 60,0/s |

\* Đếm các lần gọi present của PC trong khoảng xấp xỉ 2 s ở giữa đoạn động:
marker bắt đầu +0,5 s đến marker tĩnh −0,5 s. Đây không phải FPS màn hình,
số liệu dài hạn hay A/B hiệu năng. Cap 120 được chấp nhận, **không đo được
120 FPS**. Vì vậy chưa đề xuất đổi mặc định: dùng interactive cho máy này,
hoặc quality khi muốn HEVC; chưa đo lợi ích chất lượng hình ảnh của HEVC.

**Kích thước thật:** cả bốn ca encode/decode 864×1920; texture D3D11VA của
HEVC 896×1920 do padding. Renderer hiện tại đã dùng khung nguồn theo AVFrame.
Đã sửa báo cáo benchmark để dùng kích thước decode nếu có, vẫn kiểm riêng
kích thước texture, từ chối ca cố định bị đổi kích thước. Client cũ không có
log AVFrame thì giữ cách đo cũ; báo cáo 5 cặp B07 tái tạo giống từng byte.

**Kết thúc:** 4/4 exit 0 không ép dừng, đủ footer, 0 dropped, 0 lỗi dequeue.
Mỗi ca có **một** lỗi ghi khi đóng socket; không giấu lỗi này. 3.362 gói ghi
thành công đều ghép PTS, không thiếu/trùng. Đối chiếu lại bằng tiêu chí EOF
của B07: gói thành công ngay trước lỗi xuất hiện ở PC sau đoạn tĩnh; lỗi là
lần ghi cuối, không thấy packet đó ở PC, không có lỗi giữa phiên. Bộ xác
minh probe ngắn giờ cũng bắt buộc bằng chứng này khi có lỗi ghi và từ chối
gói thành công không ghép được. Không đo latency một chiều hay vật lý.

[JSON kỹ thuật, SHA-256 và số mẫu theo cấu hình](../../benchmarks/baseline/V01-M2-usb-quick.json).
Lệnh: `python -B benchmarks/fixture/run_host_video.py --runs 1 --teardown-smoke`
với `--case V01-interactive|V01-quality|V01-high-refresh|C`, clip/ADB/UCRT,
build `build-native-release`, SHA server M2 và thư mục mới cho mỗi lần. Raw
trong `build-native-release/benchmarks/usb-20261223-142134-*`. 55/55 test
fixture và 20/20 test báo cáo đạt trên PC. Không commit/push.

**Trạng thái:** V01 xác nhận chức năng cả 3 profile trên chiếc máy này, V08
có bằng chứng software và hardware thật; V02 xác nhận encoder mặc định nhưng
chưa cố tình làm lỗi encoder trên máy thật. V03/V05 có [fixture native](V01-V08-native-host.md).
Không có dấu hiệu tồn đọng hoặc bằng chứng chi phí copy GPU để mở V04/V06/V07.
Không đồng nhất test ngắn với full M1/M2: còn thiếu LAN, stress/gián đoạn,
chất lượng thị giác, độ trễ vật lý và các ca đối chứng.
