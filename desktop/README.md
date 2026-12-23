# scrcpy Dashboard · Qt 6 / QML

Dashboard tiếng Việt quản lý các phiên scrcpy qua **Rust manager M3**. Bấm
**Mở phiên SDL** mới mở thiết bị; mở dashboard chỉ liệt kê. Mỗi phiên có cửa
sổ scrcpy riêng. Không hiển thị pixel trong QML, không chuyển phím toàn cục
hoặc tự ghép đôi thiết bị. Không thay thế CLI scrcpy hiện có.

### Chạy tại checkout Windows hiện tại

Từ gốc repository, CMD hoặc PowerShell:

```bat
desktop\run-dashboard.cmd demo
desktop\run-dashboard.cmd
```

- `demo`: năm máy mô phỏng với hai máy cùng model, một máy offline và một máy
  chưa cấp quyền. Dùng **chính Rust manager** và danh sách fixture của M3, không
  chạy adb thật. Không có ảnh/video thật trong chế độ mẫu; bản ghi mẫu là dấu
  kiểm thử tạm, không phải tệp media để phát. Sau khi đóng thì dọn bộ mẫu.
- Không tham số: hiển thị các thiết bị ADB của người dùng. Chọn **serial**,
  profile, rồi mới bấm mở. Với một thiết bị thiếu ủy quyền, xem hướng dẫn ghép
  nối trong app và xác nhận trên điện thoại; UI không tự thay cấu hình mạng.
- Bản native mới trả **codec đang giải mã**, **FPS khung mới thực sự được trình
  bày**. Đây không phải FPS giới hạn trong profile, số lần vẽ lại hay độ trễ
  vật lý. Phiên chưa có mẫu/phiên cũ/không có video: hiển thị chưa có số.
- Thay cấu hình tạo profile mới; phiên đang chạy không bị đổi hay tự khởi động
  lại. Muốn áp dụng cho phiên đang chạy: dừng sau khi kiểm tra trạng thái ghi,
  chọn profile, rồi mở lại; lần ghi tiếp theo dùng tệp khác. Xuất argv bảo toàn
  đường dẫn/khoảng trắng, **không chạy** chuỗi lệnh. Chỉ nhập profile từ nguồn
  tin cậy: file profile chỉ định **chương trình sẽ chạy**. Xem [chi tiết](profiles/README.md).
- Khi đóng cửa sổ có phiên đang hoạt động, người dùng xác nhận. Dashboard
  yêu cầu các manager dừng qua EOF; không tắt ADB server dùng chung. Nếu
  manager không phản hồi, buộc dừng có thể mất phần cuối bản ghi; không coi
  cưỡng bức là đóng an toàn.

### Tắt màn hình điện thoại khi phản chiếu

Trong **Cấu hình phiên → Màn hình & điều khiển**, bật **Tắt màn hình điện thoại khi mở**,
bấm **Lưu profile** rồi **Mở phiên SDL**. Hình vẫn hiển thị trên máy tính.
Các chế độ giữ máy thức, chỉ xem, điểm chạm và cửa sổ video được giải thích
trong [tùy chọn phiên](profiles/README.md). Thay đổi một bản nháp không gửi lệnh tới điện thoại.

### Giao diện Liquid Glass

Xem [theme token, CSS và icon Windows](theme/README.md). Launcher ưu tiên
`build-ui-options` khi có đủ dashboard và manager đi kèm, sau đó đến
`build-ui-glass`, rồi `build-ui`. Không cần thay thế một phiên bản đang chạy. Xem [ảnh demo](theme/scrcpy-studio-liquid-glass.png).
Không thay đổi gói portable đã tạo trước đó.

### Build độc lập

Cần Qt **6.5+**, Qt Core/Gui/QML/Quick/Quick Controls 2 (Basic)/Quick Layouts,
Qt Test (test), CMake 3.21+, Ninja và một compiler C++17 tương thích với bản
Qt. Dashboard và engine/native không cùng ABI: tích hợp qua QProcess + JSONL,
không link FFmpeg, SDL hay Rust vào Qt. Native/manager đã build riêng vẫn chạy
mà không cài Qt.

```powershell
cargo build --release --locked --manifest-path engine/Cargo.toml --target-dir engine/target/session-options
$manager = (Resolve-Path engine/target/session-options/release/scrcpy-session.exe).Path
# checkout hiện tại dùng Qt/GCC MSYS2 UCRT64, CMake có sẵn của Visual Studio.
$qt = "$HOME/scrcpy-benchmark-toolchain/msys64/ucrt64"
$cm = "$env:ProgramFiles/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin"
$env:Path = "$qt/bin;$cm;$env:Path"
$env:CC = "$qt/bin/gcc.exe"; $env:CXX = "$qt/bin/g++.exe"
cmake -S desktop -B build-ui-options -G Ninja "-DCMAKE_PREFIX_PATH=$qt" "-DDASH_RUNTIME_MANAGER=$manager" -DCMAKE_BUILD_TYPE=Release
cmake --build build-ui-options --parallel 3
ctest --test-dir build-ui-options --output-on-failure --no-tests=error
.\build-ui-options\scrcpy-dashboard.exe --demo --smoke-test
```

Trên toolchain khác, đặt `CMAKE_PREFIX_PATH` tới Qt tương ứng và build Meson/
Rust như thường. Nếu manager ở vị trí khác, đặt `-DDASH_MANAGER=<path>` khi
cấu hình CTest; lúc sử dụng, đưa các đường dẫn tin cậy cho executable:

```text
scrcpy-dashboard --manager <scrcpy-session> --adb <adb> --native <scrcpy>
scrcpy-dashboard --manager <scrcpy-session> --adb <adb> --profile <a.json> --profile <b.json>
```

Checkout ưu tiên `build-desktop-native/app/scrcpy.exe` đi cùng server M4, rồi
`build-streaming-release` / `build-session-release` khi không có bản mới.
Nếu dùng cặp client/server không colocated phải đặt `SCRCPY_SERVER_PATH` đúng.
Profile mặc định đầu tiên lưu dưới AppLocalData của dashboard (không ghi đè);
bản ghi mặc định trong thư mục `recordings` cùng vùng dữ liệu. Bố cục lưu bằng
Qt Settings. Chọn `--help` để xem các tùy chọn; `--demo-snapshot NEW.png`
chỉ được dùng kèm `--demo`; không chụp/ghi màn hình điện thoại.

### Qt và phân phối

Bản phát triển link động Qt Core/Gui/QML/Quick/QuickControls2. Kiểm tra giấy
phép **từng module, plugin, font/thư viện phụ thuộc và driver được giao** trước
khi làm gói phân phối. Test dùng QtTest, không phải lý do đưa nó vào runtime.
Đối chiếu [Qt Licensing](https://doc.qt.io/qt-6/licensing.html), danh mục
phụ thuộc nguồn mở và văn bản giấy phép của gói cụ thể. Build chạy trên máy
phát triển **không phải** bộ cài. Trên Windows có thể kiểm kê dependency bằng
`windeployqt6 --dry-run --qmldir desktop/qml build-ui/scrcpy-dashboard.exe`:
cần Qt DLL, plugin platform Windows và các import QML (cùng runtime compiler
khớp). Manager, binary native, server và phụ thuộc SDL/FFmpeg/adb phải được
đóng gói/xác minh riêng. Xem [Qt Windows Deployment](https://doc.qt.io/qt-6/windows-deployment.html).
Chưa phát hành, chưa làm nhánh nhúng/lưới video hay chạy phép so p95 M1.
