# 02 · Profile và kiểm tra video native khi B07 tạm hoãn

**23/12/2026 · Windows x64/UCRT64 · master `ac19d5fc` + thay đổi M1 sẵn có.**
Người dùng yêu cầu triển khai 02 ngay nhưng hoãn chạy lại B07. Phần này không
mở ADB, không ghi màn hình thật, không sử dụng điện thoại, không thay đổi dữ
liệu M1 hoặc đưa một tối ưu chưa đo vào đường chạy mặc định.

## Sản phẩm theo task

| ID | Đã làm / kết quả | Còn thiếu |
|---|---|---|
| V01 | [3 profile](../../benchmarks/profiles/README.md), kiểm tra bằng parser của binary release qua `--version`; sinh dãy so sánh chỉ đổi 1 biến mỗi lần. Log debug ở decoder lấy kích thước AVFrame, không nhầm với kích thước texture. | Kích thước/FPS thực tế của cả 3 trên điện thoại, đặc biệt HEVC và 120 Hz; không suy từ cờ. |
| V02 | Giữ `KEY_PRIORITY` và `KEY_LATENCY` cũ. Server log rõ lỗi configure, tạo surface, khởi động capture/codec hay runtime; log debug báo encoder và kích thước sau khi start thành công, kể cả sau retry. Xây server bằng SDK 37.2/Build Tools 37.0.0. | A/B encoder cùng codec trên máy thật, gồm retry và lỗi runtime. Không ép encoder hoặc thay mặc định. Trong launcher thử nghiệm, `--try-encoder` + `--serial` cho quay về mặc định đúng một lần khi xác định thất bại chọn/configure trước lúc start. Không tự thử lại sau ngắt kết nối, sự cố runtime hoặc lỗi không rõ. Đã kiểm tra chính sách bằng fixture, chưa xác minh trên điện thoại. |
| V03 | Build chọn riêng `-Ddecoder_probe=true`: đếm peak số packet/byte đang đợi (loại marker phiên), tuổi khi lấy và khi hủy lúc stop, chờ/làm việc trong khóa producer, đoạn giữ khóa lúc dequeue (loại thời gian ngủ cond), chờ sink và thời gian từng lệnh FFmpeg send/receive. Không log trong khóa, không đổi thứ tự packet/phiên, không tạo JSONL mới trên từng frame. Test chậm/stop/đổi phiên, đếm ref. | Phân bố trên thiết bị, so A/B overhead; các thời điểm host không phải thời gian thực thi phần cứng GPU. |
| V05 | Fixture thật trên SDL driver **dummy** + renderer **software**: bỏ qua event 100 ms, 12 frame đến, 11 frame cũ được báo thay đúng PTS/epoch; sau pause/resume hiển thị frame số 11. Đổi phiên 64×32 → 32×64, xoay 90°, resize, stop khi đang chờ hoặc khi còn 11 packet, tất cả buffer về 1 ref do test giữ rồi nhả. | Xoay thiết bị thật/resize cửa sổ với driver thật, kiểm tra dài hạn. |
| V08 | Khi software renderer không hỗ trợ D3D11, auto chọn software; ép D3D11VA bị từ chối. Chặn một lần tại biên import texture: không ghi present cho frame lỗi, frame kế tiếp hiển thị và có present. | Đây là lỗi chèn trong fixture, không phải lỗi driver vật lý; chưa thử shared texture hay chuyển adapter. |
| V04 / V06 / V07 | Giữ nguyên hàng đợi, recorder, đường D3D11 copy trong 5.2. | Không có dữ liệu M1 cho thấy cần bỏ packet, đo GPU sâu hay chia sẻ bề mặt; không bật thử để rồi coi fixture là tăng tốc. |

**Cách tắt:** không dùng script profile; `decoder_probe=false` là mặc định
(không biên dịch đồng hồ/bộ đếm bổ sung vào đường decode). Log kích thước và
encoder thành công chỉ ở mức debug. Các log phân loại lỗi không thay các bước
retry hay ép fallback. Không có tùy chọn mới bắt buộc trên điện thoại.

## Tái hiện tại gốc checkout

Dùng UCRT64 Meson 1.12.1/Ninja 1.13.2, FFmpeg 9.1 và SDL 3.4.22.
Hai thư mục build mới để nguyên client B07 đã khóa hash
`7CFEADC1E97B752D8C6C281C2F26418DCCCEB17787908E12344D43C42BC49837`.
Không gộp trace của bản M2 vào ma trận B07 cũ.

```powershell
meson setup build-native-probe --buildtype=debug -Ddecoder_probe=true -Dcompile_server=false
meson compile -C build-native-probe -j 4
meson test -C build-native-probe --print-errorlogs
meson test -C build-native-probe test_native_video --repeat=5 --print-errorlogs
meson setup build-native-release --buildtype=release -Db_lto=true -Dcompile_server=false
meson compile -C build-native-release -j 4
foreach ($p in 'interactive','quality','high-refresh') {
    python -B benchmarks/profiles/native_video.py $p --check build-native-release/app/scrcpy.exe
}
python -B benchmarks/profiles/check_recording.py build-native-probe/app/test_native_video.exe
foreach ($p in 'profiles','android','fixture','present','report','preflight') {
    python -B -m unittest discover -s ("benchmarks/" + $p)
}
```

- Exit 0: build debug chẩn đoán và release LTO; **17/17** Meson và **5/5**
  lần lặp riêng fixture native. Ba profile qua parser CLI release, **101** test
  Python (4 profile/encoder + 97 M1). Test hard link của Windows cần thư mục tạm có
  quyền tạo hard link; lần đầu bị sandbox chặn, chạy lại nguyên suite fixture đạt.
- Exit 0: server build riêng bằng `benchmarks/android/build-server.ps1`
  trong thư mục con mới của `build-native-probe` với Android SDK và JDK 21;
  SHA-256 server M2 `8EBC8A06EE9171ACD9830174F3F56DA83D39980438F7ADDA44742744C4415A18`.
  Đã chép riêng bản này sang `build-native-release/server/scrcpy-server`; không thay server chuẩn B07.
  JUnit 4.13.2: **45/45**. Chưa cài/chạy server này trên điện thoại.
- Exit 0: nguồn H.264 testsrc2 chuyển động được phát vào **cùng** packet source
  của decoder và recorder thật, preview cố ý không xử lý event trong 100 ms.
  MP4 đọc lại qua ffprobe: H.264, **96×64, 1,200 s**, không audio; **12/12**
  frame giải mã có SHA-256 giống đầu vào. Fixture 10 Hz khớp quy ước sẵn có
  của recorder (gán 100 ms cho frame cuối); không suy rộng sang mọi frame rate.
- `git diff --check` và `git diff --cached --check`: sạch. Không commit/push.

## Số đo và giới hạn

Trên file H.264 fixture ở một lượt debug: peak 12 packet / 8617 byte,
p95 thời gian chờ trong queue **≤2047 µs**, từng lệnh FFmpeg **≤255 µs**
(theo bucket); có 12 mẫu queue, 36 lần gọi codec. Thiết kế probe chỉ giữ
histogram kích thước cố định; `p95_upper_us` là cận trên bucket theo nearest
rank, `max_us` là max đo trực tiếp. Khi `samples=0`, không có phân vị.
Không so debug fixture với latency điện thoại hay gọi các số này là mức tăng tốc.

Trên điện thoại chỉ có số cũ trước thay đổi: [1 cặp B07 sạch](B07-usb-overhead-incomplete.md),
p95 khoảng cách present **23,035 ms OFF / 22,562 ms ON**. Không đủ để kết
luận overhead hoặc cải thiện p95, chất lượng hình ảnh màn hình hay độ trễ vật lý
của M2. Giữ M1/M2 chưa nghiệm thu. Khi người dùng sẵn sàng: hoàn thành B07,
các ca USB/LAN còn thiếu, rồi A/B từng biến với cùng độ phân giải thực; 30 phút
chuyển động, 20 lần xoay và 10 lần ngắt kết nối trên phần cứng. Không mở nhánh
queue/GPU trước khi có bằng chứng. Audio vẫn ngoài phạm vi đã thống nhất.
