# Bộ cài scrcpy Studio cho Windows x64

Chạy **scrcpy-Studio-5.2-Windows-x64-Setup.exe** trong [release/output](../output).
Ứng dụng cài vào thư mục `%LOCALAPPDATA%\Programs\scrcpy Studio` của người dùng.
Lối tắt xuất hiện trên Desktop và trong menu Start. Có thể gỡ từ Cài đặt
Windows. Profile và bản ghi trong `%LOCALAPPDATA%\scrcpy\Studio` được giữ lại.

ADB, server Android, SDL, FFmpeg, Qt, trình quản lý phiên, công cụ OCR và
thư viện Visual C++ chạy từ thư mục cài. Máy đích không cần cài bộ công cụ
lập trình. OCR phụ thuộc ngôn ngữ nhận dạng có sẵn của Windows. Không kèm
model dịch ngoại tuyến. Xem [hướng dẫn sử dụng](HUONG-DAN.txt).

Đây là bản thử nội bộ chưa ký số. Trước khi phân phối, xem danh mục
`licenses/INVENTORY-GAPS.txt` trong bản cài và quy trình
[đóng gói thư viện](../local/README.md).

## Tạo lại bộ cài

Chạy từ gốc repo trong PowerShell với Python 3.11+, CMake, Ninja, NSIS 3
Unicode và Qt 6.12.1 MSYS2 UCRT64. Chuẩn bị sẵn bản build native và server
cùng phiên bản, manager, OCR worker và archive từ release/local. Tệp
[package.py](package.py) kiểm tra SHA256 của archive tại checkout này và
gói [FFmpeg 9.1-3](https://repo.msys2.org/mingw/ucrt64/mingw-w64-ucrt-x86_64-ffmpeg-9.1-3-any.pkg.tar.zst)
trong `build-studio-setup/deps`. Khi đổi bản runtime cần kiểm tra lại các
thư viện và cập nhật mã kiểm tra đầu vào tương ứng.

```powershell
$qt = (Resolve-Path build-studio-setup/toolchain/ucrt64).Path
$env:Path = "$qt\bin;$env:Path"
$env:CC = "$qt\bin\gcc.exe"
$env:CXX = "$qt\bin\g++.exe"
cmake -S desktop -B build-studio-setup/ui -G Ninja "-DCMAKE_PREFIX_PATH=$qt" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DSCRCPY_STUDIO_STANDALONE=ON
cmake --build build-studio-setup/ui --parallel 3
python -B release/windows-studio/package.py
```

Xem các tùy chọn đường dẫn bằng `python -B release/windows-studio/package.py --help`.
Tệp .sha256 đặt cạnh bộ cài dùng để đối chiếu. Chỉ cần mang tệp .exe sang máy đích.

Sau khi cài, lệnh sau xác minh mã kiểm tra từng tệp, phiên bản native, ADB,
manager, profile, OCR và phiên demo bằng dữ liệu giả lập, không mở điện thoại.

```powershell
python -B release/windows-studio/verify.py "$env:LOCALAPPDATA\Programs\scrcpy Studio"
```
