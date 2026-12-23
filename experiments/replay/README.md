# X07 · Thử Replay 30 giây trên Windows

Đây là **công cụ thử riêng của repo**, không phải tính năng đang chạy trong scrcpy
và không có trong gói portable M6. Công cụ đọc một video tổng hợp trên đĩa
như dòng packet nén đang tới, giữ phần mới nhất trong RAM, rồi xuất MKV có thể
mở riêng. Không dùng ADB, không quay điện thoại, không đọc màn hình, không bật
micro và không tự mở trình phát.

## Dùng ngay

Từ gốc repo trên Windows (máy đã có bộ UCRT/FFmpeg dùng cho M2–M6):

```bat
experiments\replay\build.cmd release
experiments\replay\run.cmd demo
```

Lệnh demo tạo **một thư mục mới**, sinh 34 giây hình test + âm mẫu nhỏ và in
đường dẫn tới `replay.mkv`. Thời gian xử lý không cần chờ đủ 34 giây thật.
Muốn tự chọn nơi lưu: `experiments\replay\run.cmd demo "D:\ThuX07Moi"`
(thư mục phải **chưa tồn tại**). Có thể xóa toàn bộ thư mục demo sau khi thử.
Không dùng clip cá nhân để tái hiện các bài test của dự án.

Nếu đã có clip thử H.264 trong file cục bộ:

```bat
experiments\replay\run.cmd --help
experiments\replay\run.cmd "test.mp4" "last-30s.mkv"
experiments\replay\run.cmd --seconds 10 --max-bytes 4194304 "test.mp4" "last-10s.mkv"
```

Đường dẫn kết quả phải mới. Không cài đặt hay thay đổi biến PATH hệ thống;
nếu UCRT nằm chỗ khác đặt `REPLAY_TOOLCHAIN` cho phiên CMD hiện tại. Demo cần
Python 3, FFmpeg/ffprobe (libx264 + AAC). Khi làm việc từ checkout khác,
build lại công cụ độc lập; không copy riêng `.exe` ra ngoài bộ FFmpeg tương ứng.

## Ý nghĩa của “30 giây”

- Mặc định giữ *tối đa* 30 giây và 64 MiB. Tập packet được ghép lại thành MKV,
  không thu/xử lý hình đã giải mã và không mã hóa lại video/audio.
- Đầu replay phải là **IDR hợp lệ của H.264**, không đơn giản dựa vào nhãn
  “keyframe” của container. Nếu thời điểm cắt nằm giữa GOP, bắt đầu ở IDR
  kế tiếp; nếu ngân sách byte quá nhỏ có thể ngắn hơn nữa. Nếu không còn
  điểm bắt đầu giải mã được, báo lỗi thay vì xuất clip hỏng.
- Replay chỉ giữ một thế hệ cấu hình: không nối nội dung hai phiên có độ phân
  giải/config khác nhau. Audio AAC được cắt theo cùng mốc video, có thể bắt
  đầu trễ tối đa một packet AAC hoặc giữ nguyên độ trễ vốn có của nguồn.
- “Hạn mức byte” là hạn mức bộ đệm packet, **không phải tổng RAM của cả tiến
  trình**. Demuxer/muxer FFmpeg và runtime còn dùng bộ nhớ riêng. Chạy offline
  trên một luồng không đo được độ trễ input-to-display của scrcpy.

[Xem báo cáo và giới hạn](../../docs/reports/X07-offline-replay.md).
