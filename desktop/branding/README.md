# Icon scrcpy Studio — Windows và Qt

Nguồn đang dùng cho giao diện Fluent Light là `icon-app-scrcpy.webp`, bản sao
nguyên vẹn của ảnh người dùng chọn (1024 × 1024 RGBA, một khung). Không chỉnh
hình, cắt, vẽ lại hoặc thay thế nội dung. SHA-256 của WebP được nhập:

```text
3ff798d69c14840c5537c6e4172da52a4c3b7de738e9d890a5e68ded9192b1dc
```

- `scrcpy-studio-256.png`: bản RGBA thu nhỏ 256 px cho Qt/QML; giữ độ trong suốt.
- `scrcpy-studio.ico`: 10 kích thước Windows (16, 20, 24, 32, 40, 48, 64, 96,
  128, 256 px), nhúng trong `scrcpy-dashboard.exe` qua `dashboard.rc`.
- `scrcpy-studio-original.png`: ảnh nguồn lịch sử của giao diện Liquid Glass cũ;
  không phải ảnh nguồn hiện tại, được giữ nguyên để tránh mất tài sản lịch sử.

Tạo lại tài nguyên và kiểm tra khi đổi ảnh WebP (Pillow chỉ cần lúc tạo icon;
app không cần Pillow hoặc WebP decoder để đọc icon PNG):

```powershell
Get-FileHash desktop/branding/icon-app-scrcpy.webp -Algorithm SHA256
python desktop/branding/build_icons.py
cmake --build build-ui-fluent --parallel 3
python desktop/branding/verify_windows_icon.py build-ui-fluent/scrcpy-dashboard.exe
```

Lệnh kiểm tra đọc tài nguyên biểu tượng Windows trong EXE và đối chiếu từng
kích thước/byte ảnh với ICO vừa tạo. Xem [hướng dẫn build app](../README.md).
