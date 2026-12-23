# Liquid Glass trên Qt Quick

Dashboard là ứng dụng **Qt/QML**, không nạp CSS hoặc WebView. `../qml/GlassTheme.qml` là nguồn token chính; `liquid-glass.css` là bản xuất cho công cụ thiết kế/web. Tạo lại và đối chiếu từ gốc repo:

```powershell
python desktop/theme/export_tokens.py
python desktop/theme/export_tokens.py --check
```

| Lớp | Vật liệu |
|---|---|
| Canvas | Nền #070B14 → #0F172A, ba vùng sáng cyan, xanh đậm và chàm; các vệt khúc xạ tĩnh |
| Panel thiết bị và inspector | Lớp trắng 6%, mép trắng 16%, bo 22 px; ánh bạc ở mép trên và góc đối diện |
| Card & thẻ thiết bị | Bo 16 px, nền xuyên màu; khi được chọn có viền cyan #2DD4BF ở alpha 55%, hào quang mỏng |
| Nút, ô nhập, hộp chọn | Bo 14 px; trạng thái rê/bấm, khóa, focus bàn phím; ô nhập lõm thay vì tỏa sáng |
| Nội dung | Chữ chính #F8FAFC, phụ #B3C3D7, gợi ý #94A3B8; trạng thái vẫn có nhãn chữ |

### Cách tạo bề mặt mờ

Chỉ nền sau panel là artwork tĩnh. Hai bản cùng kích thước được đóng gói: canvas và phiên bản Gaussian blur 24 px + saturation 160% tại kích thước thiết kế 1240×800. Hai panel ngoài lấy **đúng phần nền theo tọa độ cửa sổ** từ bản đã lọc và vẽ lại khi canvas/khung thay đổi. Khi resize, artwork cũng scale cùng cửa sổ. Card, thanh tiêu đề, ô nhập, popup và nút dùng các lớp tint, viền và ánh phản chiếu nine-slice; không chạy shader blur chồng lên nội dung, không chụp desktop hay pixel điện thoại. Đây không phải hiệu ứng làm mờ màn hình hệ điều hành. Không có vòng animation khi đứng yên; chỉ đổi màu/độ sáng khi trạng thái thay đổi. Thay đổi thuật vẽ không đụng luồng ADB, manager hoặc video.

Hai JPG và các viền PNG là tài nguyên cục bộ; không cần Python khi chạy app. Nếu chỉnh artwork, chạy `python desktop/theme/bake_canvas.py` bằng môi trường phát triển có Pillow và NumPy. Xem [hướng dẫn build](../README.md).

### Icon Windows

Ảnh người dùng cung cấp được giữ nguyên tại `../branding/scrcpy-studio-original.png`; các tài nguyên 16–256 px chỉ được thu nhỏ từ ảnh này, không vẽ lại/cắt nền. Chạy `python desktop/branding/build_icons.py` nếu đổi ảnh nguồn. Tệp RC nhúng biểu tượng vào EXE, Qt đặt biểu tượng cho cửa sổ và QML dùng cùng ảnh trên header. Kiểm tra Windows PE:

```powershell
python desktop/branding/verify_windows_icon.py build-ui-glass/scrcpy-dashboard.exe
```
