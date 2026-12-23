# V01 · Profile video-only scrcpy 5.2

| Tên | Codec | FPS tối đa | Bitrate |
|---|---|---:|---:|
| `interactive` | H.264 | 60 | 12 Mbps |
| `quality` | HEVC | 60 | 16 Mbps |
| `high-refresh` | H.264 | 120 | 24 Mbps |

Cả ba dùng cạnh dài tối đa 1920, buffer 0 ms, hardware auto, log debug,
không âm thanh/điều khiển. Đây là cấu hình **đo**, không ghi vào thiết lập
ứng dụng. FPS và kích thước yêu cầu không phải kết quả thực tế.

Từ gốc repo, dùng đúng DLL/toolchain của binary:

```powershell
# Không kết nối: in argv; kiểm tra bằng parser thật của CLI.
python -B benchmarks/profiles/native_video.py interactive
python -B benchmarks/profiles/native_video.py quality --check build-native-release/app/scrcpy.exe
# In các bước, mỗi bước chỉ đổi một biến; không tự chạy trên thiết bị.
python -B benchmarks/profiles/native_video.py high-refresh --from-profile interactive
```

Chỉ khi thiết bị, lịch và server đã sẵn sàng, chọn nguồn ADB thông thường
và dùng `--run <đường-dẫn-scrcpy>` thay `--check`. Không dựng tunnel hay
bật debug không dây tự động. Dùng server 5.2 đi cùng checkout, gồm đường dẫn
`SCRCPY_SERVER_PATH` nếu là bản build rời; script không tự cài server hay
thay đổi môi trường. Khi chạy thật, scrcpy vẫn chép và chạy server theo cơ chế
chuẩn. Với server M2 và thiết bị sẵn sàng, thêm `--serial SERIAL --try-encoder NAME`
vào `--run` để thử **một** encoder. Nếu thiếu encoder hoặc configure thất bại
trước khi encoder khởi động thành công, script quay lại đúng thiết bị và đúng
profile một lần, bỏ riêng `--video-encoder`. Ngắt kết nối, thoát bình thường,
lỗi runtime hay lỗi không rõ nguyên nhân không tự mở phiên thứ hai.
Bỏ profile để quay về CLI bình thường. Khi so A/B, giữ
workload, USB/LAN, decoder và kích thước **đã decode** như nhau; thay codec/FPS
riêng trước khi thay bitrate. Chú ý `Decoded video size: WxH` là kích thước
AVFrame, không dùng kích thước texture có padding của GPU.

Bản M2 local đã kiểm tra có client `build-native-release/app/scrcpy.exe` và server
`build-native-release/server/scrcpy-server`. Để chạy thử sau này, đặt
`$env:SCRCPY_SERVER_PATH=(Resolve-Path build-native-release/server/scrcpy-server).Path`
trong cửa sổ PowerShell đang dùng cùng bộ DLL UCRT64. Không dùng cặp này thay
binary đã khóa cho ma trận B07.

Xem [báo cáo và hướng dẫn build probe](../../docs/reports/V01-V08-native-host.md).

Để kiểm tra ngắn trên **clip tổng hợp** khi điện thoại được phép sử dụng,
dùng [runner USB](../fixture/README.md) với `--runs 1 --teardown-smoke` và
một trong `--case V01-interactive`, `--case V01-quality`, `--case V01-high-refresh`.
Dùng client và SHA-256 server **M2**, không thay cặp B07. Mỗi thư mục đầu ra
phải mới. Runner yêu cầu codec thực, tên encoder đã start, kích thước Android
trùng AVFrame thật, có texture/renderer, đủ hai footer và có PTS khớp. Đây
không phải phép đo 120 FPS hay so A/B một biến. Các ca `C/D/E` ở 12 Mbps
vẫn tách riêng. [Kết quả 3 profile và ca software C trên USB thật](../../docs/reports/V01-V08-usb-quick.md).
