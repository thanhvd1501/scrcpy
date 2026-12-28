# Presentation Mode · Trình chiếu có kiểm soát

[Chỉ mục](README.md) · [Quy trình AI](AI.md) · Ước lượng 3–5 tuần, một lập trình viên. Bản đầu dùng cửa sổ SDL trên Windows. Có thể bắt đầu độc lập với Profiler.

## Trải nghiệm cần đạt

1. Người trình bày mở phiên, chọn Trình chiếu, chọn màn hình đích. Cửa sổ điều khiển riêng vẫn hiển thị hình gốc. Cửa sổ khán giả mở với nền đen và tiêu đề dễ nhận biết.
2. Trên cửa sổ riêng, chọn vùng che hình chữ nhật, xem trước kết quả đã che, chọn đánh dấu click hoặc bút vẽ. Xác nhận mới cho khán giả xem. Khi chia sẻ qua phần mềm họp, chỉ chọn cửa sổ khán giả.
3. Có nút che toàn bộ ngay lập tức, phím tắt kiểm tra xung đột với [shortcuts](../doc/shortcuts.md), xóa nét cuối, xóa toàn bộ nét và thoát trình chiếu mà vẫn giữ phiên điều khiển.
4. Vùng che cố định theo vị trí trên nội dung video. Dữ liệu có thể di chuyển ra ngoài vùng khi cuộn. Hiển thị cảnh báo này trước khi phát. Không cam kết nhận biết bí mật tự động.

## Hàng đợi cho AI

| ID | Trạng thái | Cần hoàn tất | Đầu ra | Bằng chứng nghiệm thu |
|---|---|---|---|---|
| D01 | DONE | - | Đặc tả trạng thái, sơ đồ các đầu ra và prototype hai cửa sổ | Cửa sổ khán giả luôn đen trước xác nhận kể cả frame đầu |
| D02 | DONE | D01 | Hàm biến đổi tọa độ có chiều thuận và nghịch | Test góc, tâm, crop, mirror, xoay, DPI và dải đen |
| D03 | DONE | D01 | Bộ dựng hình riêng cho khán giả | Render màu thử khi chưa có nguồn, không lộ texture cũ khi lỗi |
| D04 | DONE | D02 D03 | Mask đục, chỉnh sửa riêng và phím che toàn bộ | So pixel biên từng frame trên fixture chữ nhạy cảm giả |
| D05 | DONE | D02 | Vòng sáng thao tác, bút, mũi tên, undo, clear | Vẽ không gửi touch tới Android, click điều khiển chỉ gửi một lần |
| D06 | DONE | D04 D05 | Ghép lớp, kiểm soát mất kết nối, đổi màn hình và resume | Test race khi đổi phiên, xoay và GPU reset |
| D07 | DONE | D06 | Điều khiển native và tùy chọn khởi chạy từ Qt | Kiểm tra CLI, focus, lựa chọn màn hình và cảnh báo ghi hình |
| D08 | VERIFY | D07 | Kiểm thử rò rỉ hình ảnh và chi phí hiển thị | Báo cáo capture cửa sổ thực, so p95 và rollback |

## Tuần 1 · Trạng thái và hình học

Tại [screen.c](../app/src/screen.c) đọc sc_screen_render, sc_screen_convert_window_to_frame_coords và cách tính content rect. Kiểm tra [input_manager.c](../app/src/input_manager.c), [texture.c](../app/src/texture.c) và vòng lặp [scrcpy.c](../app/src/scrcpy.c). Tách helper hình học dùng được cho OCR. Đề xuất mã mới trong app/src/presentation/ và test trong app/tests, đăng ký [Meson](../app/meson.build).

| Trạng thái | Nội dung khán giả | Chuyển tiếp |
|---|---|---|
| OFF | Không có cửa sổ | Bật → PREVIEW |
| PREVIEW | Đen | Xác nhận đúng màn hình và hình học → LIVE |
| LIVE | Chỉ khung đã ghép đủ các lớp | Che ngay, sửa mask hoặc mất nguồn → BLACKOUT |
| BLACKOUT | Đen, xóa mọi lớp cũ | Xem lại → PREVIEW, xác nhận lại mới LIVE |
| ERROR | Đen hoặc đóng cửa sổ khán giả nếu không thể vẽ đen | Tạo lại tài nguyên → PREVIEW |

Lưu vùng bằng tọa độ chuẩn hóa trên frame nguồn sau crop, trước biến đổi hiển thị. Mỗi frame mang session, generation và geometry_revision. Ánh xạ cửa sổ → pixel theo DPI → bỏ dải đen → đảo scale, xoay và mirror → tọa độ nguồn. Khi vẽ mask dùng phép thuận, làm tròn biên ra ngoài và giới hạn ở khung. Test cả 4 hướng, ảnh dọc/ngang, fit, stretched và unscaled.

## Tuần 2–3 · Kết xuất và thao tác

- D03. Tạo renderer đích riêng trên luồng SDL. Thử đường software trước rồi kiểm tra [interop](../app/src/interop/interop.c). Không chuyển texture trực tiếp giữa hai renderer khi chưa xác nhận tương thích. Nếu GPU không dùng chung được, thử copy giới hạn tốc độ. Khi không bảo đảm che đúng thì vô hiệu hóa đầu ra khán giả.
- D04. Dựng trên bề mặt trung gian xóa đen mỗi frame. Thứ tự là video → chú thích → lớp phụ được phép → mặt nạ đục cuối cùng → present một lần. Kiểm tra revision trước present. Lỗi bất kỳ thì vẽ đen hoặc đóng cửa sổ. Sự kiện che phải đánh thức vòng render ngay cả khi điện thoại đứng hình hoặc pause.
- D05. Vòng sáng mặc định 450 ms cho input từ PC, dùng thời gian đơn điệu. Bút vẽ chỉ tác động lớp cục bộ, giới hạn lịch sử undo. Không hiển thị phím đã gõ hay clipboard. Phân biệt với tùy chọn Android --show-touches vốn có thể xuất hiện trên video nguồn. Không hứa nhận diện chạm vật lý từ luồng input PC.
- D06. Khi đổi độ phân giải nguồn, crop, hướng, màn hình đích, thiết bị hay mất kết nối, chuyển đen trước khi thay tài nguyên và bỏ nét cũ. Khi resize cửa sổ thông thường, tính lại mapping trước present. Nếu mapping không hợp lệ, giữ đen. Không tự bật lại khi reconnect.

## Tuần 4–5 · Phân phối và nghiệm thu

D07. Bản đầu đặt thao tác trực tiếp trong SDL để không phụ thuộc Qt. Nếu thêm cấu hình mở từ dashboard, truyền lựa chọn qua [profiles.cpp](../desktop/src/profiles.cpp) và [profiles.rs](../engine/manager/src/profiles.rs) sau khi kiểm tra schema. Không lưu vị trí vùng che theo mặc định. Không tự phát trực tiếp khi nạp profile.

| Đầu ra | Bảo vệ trong bản đầu |
|---|---|
| Cửa sổ khán giả | Có lớp che và blackout |
| Cửa sổ điều khiển, màn hình điện thoại | Vẫn có dữ liệu gốc |
| Ghi hình gốc, V4L2, replay từ packet | Không có lớp che. Chặn tổ hợp với chế độ trình chiếu bảo mật trong bản đầu, giải thích lý do khi khởi động và lúc bật giữa phiên |
| Chia sẻ toàn desktop, công cụ ngoài và âm thanh | Ngoài phạm vi che. Cảnh báo chọn đúng cửa sổ và nguồn âm thanh |

D08. Tạo fixture có mẫu màu định danh ở biên vùng che. Đọc lại đầu ra trung gian từng frame và thử capture riêng cửa sổ khán giả trên máy thật. Lặp 20 lần bật/tắt, pause, kéo qua hai màn hình DPI khác nhau, mất cáp và đổi hướng. Không frame nào có mẫu bị cấm trong mask hoặc trước xác nhận. Lệnh blackout phải có hiệu lực ở lần present kế tiếp từ lúc xử lý lệnh. Nếu có rò rỉ, chặn phát hành. Đo p95 luồng điều khiển bằng [quy trình benchmark](01-benchmark.md), mục tiêu tăng tối đa 5% ngoài sai số. Khi tắt, hủy duy nhất tài nguyên trình chiếu, giữ phiên SDL chính.


## 2026-12-24 · Bản Windows thử nghiệm

D01–D07 có code và fixture đạt. [Báo cáo D01–D08](reports/D01-D08-presentation-mode.md).
D08 còn phải kiểm chứng capture riêng cửa sổ thật (DWM/ứng dụng họp), GPU,
đổi cáp/màn hình DPI thật và p95 A/B. Không dùng nội dung nhạy cảm để thử.

- Giữ một cửa sổ SDL điều khiển gốc; trình chiếu mở **PRIVATE editor** và
  **Presentation audience #PID** riêng, tiêu đề cùng mã PID để chọn đúng
  cửa sổ; khán giả đen trước xác nhận. Editor dùng hình đã ghép để chỉnh mask.
- M: mask, P: bút, A: mũi tên, kéo chuột trái; U: undo, C: clear,
  D: chuyển màn hình đích, Enter: rõ đích/vùng che và xác nhận phát.
  Space hoặc F12 trong editor, hay Alt+Shift+F12: che đen ngay, kể cả khi
  không có frame mới. Esc hoặc Alt+Shift+F11: đóng presenter, giữ SDL gốc.
  Alt+Shift+F11 trên cửa sổ gốc cũng mở được khi phiên tương thích.
- Sửa vùng/nét/đổi màn hình/resize, pause/resume, mất nguồn hoặc đổi
  epoch/orientation/crop đều cần xác nhận lại; lỗi không rõ mapping luôn
  đen hoặc đóng cửa sổ khán giả. Không có tự LIVE, không lưu mask vào profile.
- Software RGBA, tối đa khoảng 12,5 fps, giới hạn cạnh nguồn 4096 px;
  chuyển frame phần cứng thử qua API transfer, lỗi thì fail closed.
  Chú thích trước, mask đen đục làm tròn ra ngoài sau cùng; texture audience
  chỉ nhận buffer đã compose và dùng nearest để tránh lọc xuyên biên mask.
- Guard chung CLI + shortcut + Rust/Qt: trình chiếu yêu cầu display video
  playback Windows, không ghi gốc/V4L2/OTG/camera/audio-only. X07 replay
  packet không tích hợp. Tính năng không che audio, cửa sổ gốc, desktop
  hay công cụ chia sẻ ngoài app. Khi cuộn, nội dung có thể ra khỏi vùng che.
- Launcher mới: `desktop\run-dashboard.cmd`. Với profile cũ đang dùng
  native cũ, trong **Thiết lập nâng cao → Màn hình & điều khiển**, chọn
  **Dùng bản native trình chiếu**, tick **Mở trình chiếu (khán giả đen)**,
  bỏ Ghi video/audio, lưu profile mới rồi mở SDL. Không sửa profile đã
  lưu hoặc đường dẫn binary của người dùng một cách âm thầm.
