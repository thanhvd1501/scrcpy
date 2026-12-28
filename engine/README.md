# Bộ quản lý phiên scrcpy (JSONL v1)

Chạy cục bộ qua stdin/stdout. Có thể dùng [dashboard Qt](../desktop/README.md) hoặc dùng CLI độc lập. Chương trình chỉ quản lý tiến trình theo serial đã chọn: **không truyền pixel hoặc tiếng qua Rust**. Chạy trực tiếp scrcpy 5.2 vẫn dùng đường cũ. Không có listener mạng, tự ghép đôi ADB, lệnh shell tùy ý hay thao tác trên điện thoại khi chỉ dùng `list`.

## Dùng trên Windows

Từ thư mục gốc repo:

```powershell
cargo build --release --locked --manifest-path engine/Cargo.toml
$manager = (Resolve-Path engine/target/release/scrcpy-session.exe).Path
# Dùng bản native vừa build từ checkout này, không dùng scrcpy phiên bản cũ trên PATH.
$client = (Resolve-Path build-session-release/app/scrcpy.exe).Path
$env:SCRCPY_SERVER_PATH = (Resolve-Path build-native-release/server/scrcpy-server).Path
$env:SCRCPY_ICON_DIR = (Resolve-Path app/data).Path
# Với toolchain UCRT64 portable của checkout: chỉ thay PATH của cửa sổ hiện tại.
$env:Path = "$HOME\scrcpy-benchmark-toolchain\msys64\ucrt64\bin;$env:Path"
$adb = (Get-Command adb.exe -ErrorAction SilentlyContinue).Source
if (!$adb) { $adb = (Resolve-Path "$HOME\Downloads\scrcpy-win64-v5.1\scrcpy-win64-v5.1\adb.exe").Path } # thay đường dẫn nếu dùng SDK platform-tools
$workspace = Join-Path $env:LOCALAPPDATA "scrcpy-session"
New-Item -ItemType Directory -Force $workspace | Out-Null
$profile = Join-Path $workspace "profile.json"
# Chỉ tạo file mới; đừng thay profile sẵn có.
if (!(Test-Path -LiteralPath $profile)) {
    $draft = Join-Path $workspace ("draft-" + [guid]::NewGuid() + ".json")
    $json = @{version=1; binary=$client; record_dir=$workspace; fps=60; bitrate=8000000; codec="h264"} | ConvertTo-Json
    [IO.File]::WriteAllText($draft, $json, [Text.UTF8Encoding]::new($false))
    & $manager save-profile $draft $profile
}
& $manager serve $profile $adb
```

Dán từng dòng dưới đây, thay `SERIAL_TU_LIST` bằng serial thực do chính mình chọn.
`list` chỉ hiển thị danh sách. Lệnh `start` mới làm xuất hiện cửa sổ scrcpy; không chọn theo model.
Dùng stdin lâu dài; nếu pipe đóng (ví dụ gửi hết một file JSONL), các phiên đang mở cũng sẽ dừng.

```jsonl
{"version":1,"request_id":"r1","session_id":"","type":"list"}
{"version":1,"request_id":"r2","session_id":"desk","type":"start","serial":"SERIAL_TU_LIST","auto_retry":true,"record":false}
{"version":1,"request_id":"r3","session_id":"desk","type":"get_metrics"}
{"version":1,"request_id":"r4","session_id":"desk","type":"stop"}
{"version":1,"request_id":"r5","session_id":"desk","type":"retry"}
```

Không cần Rust UI để quay về CLI: `scrcpy-session export-args PROFILE SERIAL` in JSON gồm `binary` và mảng `args` để gọi trực tiếp bằng API tiến trình (không ghép chuỗi lệnh). Trong PowerShell: `$spec = & $manager export-args $profile 'SERIAL' | ConvertFrom-Json; $argvNative=@($spec.args); & $spec.binary @argvNative`. Codecs: h264/h265/av1. FPS 1–240, bitrate 100.000–200.000.000 bit/s. Mặc định video-only 60 FPS/8 Mbit/s; `"audio_only":true` yêu cầu audio thay cho video. Dashboard Qt cũng dùng lệnh này; bấm xuất chỉ hiển thị argv, không chạy chuỗi lệnh.

## Hợp đồng và vòng đời

- UTF-8 JSON, mỗi dòng kết thúc LF, tối đa 16 KiB. Version = 1. ID do caller tự đặt: chữ/số ASCII, dấu chấm, gạch dưới/gạch ngang, dài 1–64 ký tự; session_id có thể rỗng cho list. Version lạ hoặc dòng lỗi nhận `error`, các dòng sau vẫn xử lý. stdout chỉ dành cho giao thức; log chẩn đoán đi stderr.
- Sự kiện: `devices`, `devices_changed`, `state_changed`, `recording`, `metrics`, `error`. `request_id=""` cho thay đổi danh sách không do một lệnh; `generation` tăng mỗi lần mở. `metrics` chứa số liệu vòng đời (PID child, thời gian streaming, retry count/countdown) và số liệu native tùy chọn: `codec_actual` (h264/h265/av1 hoặc null), `fps_actual` (số khung hình mới submit thành công trên SDL mỗi giây, không phải FPS encoder hay đo photon), `sample_age_ms`. Mỗi mẫu dài xấp xỉ 500ms; mẫu không đổi sequence trong hơn 2s, audio-only hoặc phiên chưa streaming trả null. Native cũ không có file snapshot vẫn chạy, trả null. Không suy ra codec/FPS từ profile; không có độ trễ vật lý. Fixture tích hợp cho Qt ở [fixtures](fixtures/).
- CLI `serve` đọc profile lúc khởi động và đọc/kiểm tra lại trước mỗi lần start/retry. `save-profile` kiểm tra toàn bộ trước khi thay; cùng thư mục, file tạm độc lập và rename, giữ bản cũ trong `.bak`. Muốn rollback: `save-profile PATH.bak PATH` sau khi xác nhận nội dung. Binary/ADB và thư mục ghi phải là đường dẫn tuyệt đối, do người dùng tin cậy. Các máy cùng model không thay thế nhau. `adb devices -l` chạy định kỳ khoảng 1 s, timeout 2 s, ngoài vòng lặp quản lý.
- Một child cho mỗi session hoạt động (tối đa 32). Dashboard truyền `SCRCPY_SESSION_METRICS` chỉ trong môi trường child, cùng thư mục generation với ready. Luồng lấy mẫu riêng ghi snapshot JSON nhỏ bằng thay thế nguyên tử 2 Hz, Rust đọc tối đa 4 Hz; đường render chỉ tăng đếm atomic (khi bật), không ghi file mỗi frame. Chỉ chuyển opening → streaming khi native thực sự present hình đầu/nhận block audio đầu. Mỗi thế hệ dùng tệp ready riêng trong thư mục tạm; human log không quyết định trạng thái. Đóng đầu ghi của pipe riêng yêu cầu SDL thoát bình thường kể cả khi đang kết nối. Không tắt ADB server chung.
- Startup timeout 15 s. Sau mất kết nối, chỉ khi bật auto_retry: 1, 2, 4, 8, rồi 15 s + jitter 0–250 ms, tối đa 10; reset sau 60 s ổn định. Session hiện tại giữ đúng serial USB. Với TCP/mDNS, yêu cầu chọn lại sau ngắt thay vì đoán máy hoặc tự bật debugging. Stop hủy cả backoff lẫn retry đang chờ khi child đang dừng. Snapshot ADB lỗi không phải là bằng chứng mất USB.
- `record:true`: thư mục take mới do hệ điều hành cấp nguyên tử dưới record_dir, tệp `capture.mkv` mới cho mỗi lần kết nối. Stop/đóng dashboard cho recorder tới 3 s để ghi trailer; nếu phải cưỡng bức chỉ kết thúc child đang sở hữu và báo `recording_may_be_incomplete`. EOF chuẩn khác với tắt nguồn máy, không đảm bảo cứu bản ghi khi hệ điều hành sập.
- Kiểm thử nhanh, giới hạn vật lý và kết quả: [S01–S09](../docs/reports/S01-S09-session-manager.md).

### Optional session switches

Schema v1 accepts an optional strict `session_options` object. Booleans default
to false; absent options preserve the original native argv. `export-args` and
a launched session use the same argument vector. The manager rejects unknown
fields, non-booleans and conflicting control flags. See the [full matrix and
audio-only behavior](../desktop/profiles/README.md).


## Performance Profiler (P01–P08)

Manager giữ nguyên JSONL v1, quảng bá capability `profiler_v1`. Dashboard
cũ không cần thay đổi; chỉ client đã nhận capability mới gửi trường boolean
`profiler` trong `get_metrics`. Bật đo theo phiên với lease 4 giây, không
mặc định thu CPU/RAM/ADB. Tắt/stop/reconnect thu hồi lease, worker nền chỉ
giữ tối đa một ADB job/serial và không chặn luồng stop. Mỗi lệnh đọc có timeout
2 giây, giới hạn 128 KiB và không gọi root; lỗi giảm tần suất riêng.

`profiler` trong metrics là snapshot 1 Hz, có generation, seq, elapsed_ms
và danh sách metric với key/value/unit/age_ms/status; battery có source_unit
cho số nguyên phần mười °C. CPU Windows là thời gian CPU của đúng Child
chuẩn hóa số CPU logic, RAM là working set; Android là tài nguyên toàn máy,
nhiệt độ pin không phải CPU. Thông số cấu hình không thay số đo thực.
History ring thuộc Qt, không lưu ra profile/manager.

`cargo test --offline --locked --workspace --manifest-path engine/Cargo.toml`;
từ dashboard đã build có thể chạy `python -B benchmarks/fixture/profiler_smoke.py
build-ui-profiler` với đúng manager + peer synthetic. Xem
[phạm vi, hợp đồng và kết quả](../docs/09-performance-profiler.md).


Profile v1 thêm boolean tùy chọn `session_options.presentation` (mặc
định false; phát video mới truyền --presentation). Manager chặn
`presentation_record_conflict` cả lúc nhận start và trước spawn sau reload,
không tạo thư mục ghi. Audio-only bỏ flag cửa sổ như các option window cũ.
Không lưu mask/vị trí, không tự LIVE khi retry. Native CLI chặn mọi đầu
ra raw không được bảo vệ theo [D01–D08](../docs/10-presentation-mode.md).


Profile thêm `session_options.software_decode` (mặc định false); khi được
người dùng bật và lưu trước phiên video mới mới truyền `--hwdec=disabled`.
Audio-only bỏ tùy chọn tương tự fullscreen. Đây là lựa chọn thủ công để
thử OCR trên frame software, có thể tăng CPU. Rust không nhận ảnh/text OCR
và không can thiệp decoder đã chạy.
