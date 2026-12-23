# B01/B02 · Môi trường benchmark scrcpy (2026-12-23)

## B01 — Cấu hình đã kiểm tra

| Mục | Kết quả |
|---|---|
| Commit đối chứng | `ac19d5fc07d4fa6c14afd90c9f882952f7a5b59b`, scrcpy 5.2, nhánh `master` |
| Windows | 26H2, build 26300.10251 (x64) |
| CPU | Intel Core i5-10400 @ 2.90 GHz, 12 logical CPUs |
| GPU/driver | Intel UHD Graphics 630, 30.0.101.1273 |
| Màn hình PC | 1920 × 1080, 119 Hz theo WMI |
| Dung lượng đĩa trước chuẩn bị | C: còn khoảng 6.5 GiB |
| Android | Xiaomi 23116PN5BC, Android 17 (API 37) |
| Màn hình Android | Kích thước vật lý 1440 × 3200; setting peak_refresh_rate 120; chưa đo tần số hiện tại |
| ADB | 1 thiết bị ở trạng thái device, nhận dạng dạng USB, USB powered true; không ghi serial |
| Pin/nhiệt tại thời điểm kiểm tra | Tiết kiệm pin tắt (low_power=0); nhiệt độ pin 33.8°C; AC powered false |
| Cáp, cổng USB, Wi-Fi | Chưa xác định loại cáp/cổng hay điều kiện LAN; chưa có baseline Wi-Fi |
| Máy 60 Hz thứ hai | Chưa có; PC hiện tại báo 119 Hz |

Chỉ đọc thuộc tính hệ thống và Android; không thay đổi cài đặt điện thoại. Dữ liệu trên là kiểm kê môi trường, không phải đo độ trễ hay hiệu năng.

Cách đọc: `git rev-parse HEAD`, `git status --short`, `Get-CimInstance Win32_VideoController`, `adb version`, `adb devices` (lọc đầu ra, không ghi serial), `adb shell getprop ro.product.model`/version, `adb shell wm size`, `adb shell dumpsys battery` (chỉ các trường về nguồn/nhiệt), `adb shell settings get global low_power`, `adb shell settings get system peak_refresh_rate`. WMI và ADB cần thực thi ngoài sandbox; các lệnh chỉ đọc đã thực hiện thành công.

## B02 — Toolchain và baseline

- Git 2.55.0.3; Python hệ thống 3.13; adb 1.0.41 (37.0.4-17106620) ở bản scrcpy 5.1 trong Downloads. **Chỉ dùng adb**, không dùng executable scrcpy 5.1 để thay thế bản đối chứng 5.2.
- Java JBR 25.0.4 từ IntelliJ; chưa tìm thấy SDK Android hoặc MSYS2/Meson/Ninja trong PATH/vị trí thông dụng.
- Chuẩn bị portable MSYS2 tại `%USERPROFILE%\scrcpy-benchmark-toolchain\msys64` (không chỉnh PATH hệ thống). Archive từ release chính thức, SHA-256 `a31053f011ec1871a39315bbf2c3b47c6ecf35d6064cdef6b4a3e754f3421a4c` khớp digest GitHub.
- Danh mục MINGW64 hiện không có package libusb mong đợi, chọn MinGW-w64 UCRT64 để giữ USB và D3D11VA. Đối chứng và ứng viên phải dùng cùng toolchain.
- Server prebuilt 5.2 từ release chính thức, SHA-256 `24c077cb675b72adfa759e9d46a561585201a999fba172e196de85c71aae7e56` khớp doc/build.md. Không cần cài Android SDK để build client đối chứng; không xác nhận được server sửa đổi bằng gói này.
- Đối chứng sạch được tạo từ `git archive ac19d5fc` vào `%USERPROFILE%\scrcpy-benchmark-toolchain\baseline-ac19d5fc` để giữ nguyên thay đổi hiện có trong checkout chính.
- UCRT64 đã cài thành công 132 gói có kiểm tra chữ ký; Meson 1.12.1, Ninja 1.13.2, GCC 16.2.0, binutils 2.47.20260726, pkg-config 3.0.11, SDL3 3.4.22, FFmpeg 9.1 (libavformat 63.16.100, libavcodec 63.24.100, libavutil 61.19.100, libswresample 7.6.100), libusb 1.0.30. SDL3/FFmpeg/libusb trùng phiên bản pin của repo; bản MSYS2 có cấu hình build thư viện khác gói release chính thức nên đối chứng và ứng viên phải dùng cùng bộ thư viện.

### Kết quả thật (B02 DONE)

Chạy trong thư mục baseline gốc đã tạo từ commit, với `MSYSTEM=UCRT64`. MSYS2 không khởi động trong sandbox (IPC NtCreateDirectoryObject 0xC0000022); build ngoài sandbox thành công. Không cài ứng dụng scrcpy lên hệ thống.

| Lệnh | Kết quả |
|---|---|
| `meson setup build-debug --buildtype=debug -Dprebuilt_server=server-prebuilt-v5.2` | Exit 0; 16 targets; tất cả dependency C tìm thấy |
| `meson compile -C build-debug -j 4` | Exit 0; hoàn tất 151/151 steps |
| `meson test -C build-debug --print-errorlogs` | Exit 0; 13 pass, 0 fail, 0 skip |
| `meson setup build-perf --buildtype=release -Db_lto=true -Dprebuilt_server=server-prebuilt-v5.2` | Exit 0; 3 targets |
| `meson compile -C build-perf -j 4` | Exit 0; hoàn tất 84/84 steps; cảnh báo GCC LTO 3 LTRANS jobs tuần tự (không lỗi) |
| `./build-perf/app/scrcpy.exe --version` | Exit 0; scrcpy 5.2, dependency compiled/linked khớp |

Kết quả 13 test debug: test_adb_parser, test_binary, test_audiobuf, test_cli, test_command_windows, test_control_msg_serialize, test_device_msg_deserialize, test_orientation, test_strbuf, test_str, test_timeout, test_vecdeque, test_vector. File log: `%USERPROFILE%\scrcpy-benchmark-toolchain\baseline-ac19d5fc\build-debug\meson-logs\testlog.txt`.

Bản đối chứng B03:
- Client: `%USERPROFILE%\scrcpy-benchmark-toolchain\baseline-ac19d5fc\build-perf\app\scrcpy.exe`.
- Server: cạnh thư mục app, `build-perf\server\scrcpy-server`; lấy từ đúng prebuilt 5.2 đã hash.
- Thực thi bằng PATH phiên UCRT64 (`%USERPROFILE%\scrcpy-benchmark-toolchain\msys64\ucrt64\bin`) và ADB 37.0.4 đã có; thiết lập `SCRCPY_SERVER_PATH`/ `SCRCPY_ICON_DIR` cục bộ trỏ đúng bản baseline. Không dùng binary cũ trên PATH.
- Sau khi build portable còn khoảng 3.7 GiB ổ C. Giữ cache và các dependency để tái sử dụng; không dọn tệp người dùng.

B02 chỉ xác minh client debug/release và server prebuilt khớp. Các phép đo thời gian/quality B03–B09, sửa server Java và M1 chưa được xác minh bởi kết quả build này.
