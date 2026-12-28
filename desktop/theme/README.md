# Theme scrcpy Studio trên Qt Quick

## Windows 11 Fluent Light (hiện tại)

Dashboard hiện tại dùng Qt/QML native, không nạp CSS hoặc WebView.
[`../qml/FluentTheme.qml`](../qml/FluentTheme.qml) là nguồn token khi chạy;
[`fluent-light.css`](fluent-light.css) là bản tham chiếu cho công cụ thiết kế.

Ảnh từ bản chạy với dữ liệu mô phỏng: [Danh sách thiết bị](fluent-devices.png) · [Cấu hình và điều khiển](fluent-device-details.png) · [Profiler với dữ liệu fixture](fluent-profiler-demo.png).

| Token / thành phần | Giá trị chính |
|---|---|
| Nền Mica mô phỏng | #F3F3F3, gradient sáng tĩnh; sidebar #F1F3F6 |
| Card | Trắng 85%, viền đen 6%, bo 8 px |
| Nút và ô nhập | Bo 5 px, input focus xanh, trạng thái hover/pressed/disabled |
| Chữ chính / phụ | #1A1A1A / #5D5D5D |
| Accent / hover | #0067C0 / #005FB8 |
| Thành công | #0F7B0F trên #DFF6DD |
| Cảnh báo | #9D5D00 trên #FFF4CE |
| Nguy hiểm | #C42B1C trên #FDE7E9 |
| Font | Segoe UI Variable Text → Segoe UI Variable → Segoe UI → Inter → sans-serif; biểu tượng Segoe Fluent Icons hoặc Segoe MDL2 Assets |

Trang danh sách thiết bị và trang chi tiết dùng brush tĩnh: không lấy mẫu nền
desktop, không render blur chồng lên nội dung, không chạy hiệu ứng liên tục khi
đứng yên. Hình điện thoại là minh họa tổng hợp bằng QML Canvas, không phải ảnh
trực tiếp từ máy. Các biểu tượng trạng thái có chú thích khi rê chuột/focus.
Hướng dẫn chạy/build/chụp hình demo: [desktop/README.md](../README.md).
Nguồn icon đang dùng: [branding/README.md](../branding/README.md).

## Liquid Glass (lịch sử, bản build trước)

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

### Icon Windows (nguồn ảnh lịch sử)

Ảnh cũ được giữ nguyên tại `../branding/scrcpy-studio-original.png`; các tài nguyên 16–256 px của Liquid Glass đã được thu nhỏ từ ảnh này. Nguồn mới của bản Fluent là WebP; script `build_icons.py` hiện sử dụng nguồn mới. Tệp RC nhúng biểu tượng vào EXE, Qt đặt biểu tượng cho cửa sổ và QML dùng cùng ảnh trên header. Kiểm tra bản Fluent hiện tại theo [branding/README.md](../branding/README.md). Không so sánh bản Liquid Glass cũ với ICO mới.
