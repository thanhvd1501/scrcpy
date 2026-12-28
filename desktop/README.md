# scrcpy Studio · Qt 6 / QML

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
- Không tham số: hiển thị các thiết bị ADB của người dùng. Bấm thẻ thiết bị
  hoặc biểu tượng bánh răng để mở cấu hình theo đúng **serial**, chọn profile,
  rồi mới bấm **Mở phiên SDL**. Với một thiết bị thiếu ủy quyền, xem hướng dẫn
  ghép nối trong app và xác nhận trên điện thoại; UI không tự thay cấu hình mạng.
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

### Giao diện Windows 11 Fluent Light

- Trang **Thiết bị** có tìm kiếm theo tên hoặc serial, bộ lọc trạng thái, lưới
  thiết bị đáp ứng theo kích thước cửa sổ và hướng dẫn kết nối USB / Wi-Fi.
  Hình điện thoại trên thẻ là minh họa trừu tượng, không phải ảnh màn hình từ
  thiết bị. Rê chuột hoặc dùng phím Tab đến biểu tượng trạng thái để đọc chú thích.
- Bấm thẻ hoặc bánh răng để vào trang chi tiết: **Thông số phiên** (codec/FPS
  yêu cầu và thực tế, thời gian truyền, PID/thế hệ), cấu hình, profile và các nút
  điều khiển. Dùng nút quay lại hoặc `Alt+←` để trở về danh sách. Các tùy chọn màn
  hình và điều khiển, lưu/xuất/nhập profile và cơ chế xác nhận vẫn được giữ nguyên.
- Thanh điều hướng chỉ cung cấp các trang có chức năng thực. Giao diện dùng nền
  sáng Mica mô phỏng với brush tĩnh, thẻ trắng mờ và các control Fluent; không
  chụp nền desktop, không blur theo từng khung hình và không nhúng video.
- Token sử dụng trong app ở [`qml/FluentTheme.qml`](qml/FluentTheme.qml);
  [CSS tham chiếu](theme/fluent-light.css) chỉ dùng cho tài liệu thiết kế, Qt/QML
  không chạy CSS. [Icon WebP người dùng cung cấp](branding/README.md) được dùng
  chung cho Windows EXE, cửa sổ và logo trong giao diện.

Launcher ưu tiên `build-ui-ocr` khi có dashboard và manager phù hợp nằm
cạnh nhau; sau đó `build-ui-profiler`, `build-ui-fluent`, `build-ui-options` (cũng cần manager đi kèm), `build-ui-glass`
và `build-ui`. Không cần sửa hoặc tắt executable cũ đang hoạt động. Gói portable
đã tạo trước đó không được thay đổi.

Xem nhanh hoặc chụp chính cửa sổ demo với dữ liệu mô phỏng (không dùng ADB/điện
thoại thật). Các lệnh dưới đây chạy từ gốc repo, sau khi đã cấu hình `PATH` Qt
như mục build độc lập. Tên tệp đầu ra phải chưa tồn tại:

```powershell
desktop\run-dashboard.cmd --smoke-test
.\build-ui-ocr\scrcpy-dashboard.exe --demo --demo-snapshot devices.png --snapshot-view devices
.\build-ui-ocr\scrcpy-dashboard.exe --demo --demo-snapshot detail.png --snapshot-view detail
.\build-ui-ocr\scrcpy-dashboard.exe --demo --demo-snapshot streaming.png --snapshot-view streaming
.\build-ui-ocr\scrcpy-dashboard.exe --demo --demo-snapshot profiler.png --snapshot-view profiler
.\build-ui-ocr\scrcpy-dashboard.exe --demo --demo-snapshot compact.png --snapshot-view devices --snapshot-compact
```

`--snapshot-view streaming` dùng phiên mô phỏng của fixture, không mở điện
thoại; `--snapshot-compact` dùng kích thước cửa sổ tối thiểu (850 × 580).

### Build độc lập

Cần Qt **6.5+**, Qt Core/Gui/QML/Quick/Quick Controls 2 (Basic)/Quick Layouts,
Qt Test (test), CMake 3.21+, Ninja và một compiler C++17 tương thích với bản
Qt. Dashboard và engine/native không cùng ABI: tích hợp qua QProcess + JSONL,
không link FFmpeg, SDL hay Rust vào Qt. Native/manager đã build riêng vẫn chạy
mà không cài Qt.

```powershell
cargo build --release --locked --manifest-path engine/Cargo.toml --target-dir engine/target/session-profiler
$manager = (Resolve-Path engine/target/session-profiler/release/scrcpy-session.exe).Path
# checkout hiện tại dùng Qt/GCC MSYS2 UCRT64, CMake có sẵn của Visual Studio.
$qt = "$HOME/scrcpy-benchmark-toolchain/msys64/ucrt64"
$cm = "$env:ProgramFiles/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin"
$env:Path = "$qt/bin;$cm;$env:Path"
$env:CC = "$qt/bin/gcc.exe"; $env:CXX = "$qt/bin/g++.exe"
cmake -S desktop -B build-ui-ocr -G Ninja "-DCMAKE_PREFIX_PATH=$qt" "-DDASH_RUNTIME_MANAGER=$manager" -DCMAKE_BUILD_TYPE=Release
cmake --build build-ui-ocr --parallel 3
ctest --test-dir build-ui-ocr --output-on-failure --no-tests=error
.\build-ui-ocr\scrcpy-dashboard.exe --demo --smoke-test
python desktop/branding/verify_windows_icon.py build-ui-ocr/scrcpy-dashboard.exe
```

`DASH_RUNTIME_MANAGER` sao chép đúng Rust release vừa build cạnh dashboard;
launcher và runtime ưu tiên manager này, CTest cũng dùng manager được chỉ định.
Không ghi đè `build-ui-options`, `build-ui-glass` hoặc gói portable cũ.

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
`windeployqt6 --dry-run --qmldir desktop/qml build-ui-ocr/scrcpy-dashboard.exe`:
cần Qt DLL, plugin platform Windows và các import QML (cùng runtime compiler
khớp). Manager, binary native, server và phụ thuộc SDL/FFmpeg/adb phải được
đóng gói/xác minh riêng. Xem [Qt Windows Deployment](https://doc.qt.io/qt-6/windows-deployment.html).
Chưa phát hành, chưa làm nhánh nhúng/lưới video hay chạy phép so p95 M1.


## Performance Profiler và quản lý mẫu đã lưu

- Mở thẻ thiết bị → **Mở phiên SDL**, sau đó tab **Hiệu năng**. Đo FPS
  thực (đường tham chiếu FPS yêu cầu riêng), CPU/RAM tiến trình scrcpy
  Windows, CPU/RAM toàn Android và nhiệt độ pin. Không cần root. Mẫu thiếu
  hoặc lỗi có trạng thái riêng, không hiển thị nhầm thành 0; FPS thực bằng
  0 là hợp lệ. Mặc định 60 giây, có thêm 30 s/2 phút/5 phút/15 phút. Giữ
  biểu đồ để đọc không dừng phiên. Dùng theo dõi nền nếu muốn tiếp tục đo
  khi rời tab (tối đa 8 phiên); bộ nhớ tối đa 900 mẫu mỗi phiên, tự dọn khi
  đổi generation. Mặc định không tự lưu history. Chọn đường dẫn CSV mới
  để xuất cửa sổ đang xem; không ghi đè hoặc xuất serial/path.
- Mở **Cấu hình → Mẫu thiết lập / Quản lý mẫu đã lưu → Xóa mẫu**. Danh sách
  quản lý chỉ có các profile người dùng đã lưu trong thư mục ứng dụng.
  Chọn mẫu tự tạo cần xóa, đọc hộp thoại xác nhận. Profile có sẵn, tệp bên
  ngoài, mẫu đang chọn hoặc đang được manager sử dụng không được phép xóa.
  Hãy dừng phiên, chọn mẫu khác, đóng bản Studio khác và mở lại nếu profile
  vẫn đang được manager giữ. Không xóa bản ghi video/audio.
- Đo bằng fixture: `python -B benchmarks/fixture/profiler_smoke.py build-ui-ocr`.
  Báo cáo [P01–P08](../docs/reports/P01-P08-performance-profiler.md). Giới
  hạn: chưa đo overhead phần cứng hoặc kiểm chứng nguồn Android trên điện
  thoại thật; không diễn giải số đo demo thành số đo thiết bị.


## Presentation Mode (Windows — thử nghiệm)

- Mở thiết bị → **Thiết lập nâng cao / Màn hình & điều khiển**:
  **Dùng bản native mới (Trình chiếu / OCR)** (profile cũ), tick **Mở trình chiếu
  (khán giả đen)**, **Lưu profile**, bỏ tùy chọn Ghi video/audio rồi mở SDL.
  Bản native mới nhất ở `build-ocr-multilingual-native/app/scrcpy.exe`; bản trình chiếu cũ
  được giữ. Nạp profile không tự phát. Với native mới đang chạy video
  không ghi, dùng Alt+Shift+F11 để mở hoặc thoát trình chiếu.
- Trong **PRIVATE editor**: M mask / P bút / A mũi tên, kéo trái,
  U undo, C clear, D chọn màn hình; Enter xác nhận khi thấy vùng che
  và đích đúng. Cửa sổ **Presentation audience #PID** luôn đen ban đầu;
  chỉ chia sẻ cửa sổ này, tránh cửa sổ PRIVATE có cùng PID. Space/F12
  trong editor hoặc Alt+Shift+F12 là blackout ngay; Esc thoát.
- Trình chiếu không che cửa sổ điều khiển gốc, màn hình điện thoại,
  desktop hoặc âm thanh; vùng che cố định, khi cuộn có thể lộ dữ liệu.
  Mỗi lần sửa vùng/đổi nguồn cần xác nhận lại. Không dùng dữ liệu thật
  nhạy cảm trước khi nghiệm thu D08 capture/p95 trên máy thật.
- CLI native hỗ trợ `--presentation` và `--presentation-display=N`
  (chỉ số SDL 1..32, yêu cầu --presentation); không tương thích ghi
  gốc/V4L2/OTG/camera/không có video. Khi tắt giữ luồng video cũ.
- [Báo cáo D01–D08 và lệnh build/test](../docs/reports/D01-D08-presentation-mode.md).


## OCR và dịch đa ngôn ngữ cục bộ (Windows, thủ công thử nghiệm)

1. Đóng cửa sổ Studio cũ rồi chạy `desktop\run-dashboard.cmd`. Chọn
   thiết bị và **Thiết lập nâng cao / Màn hình & điều khiển → Dùng bản native
   mới (Trình chiếu / OCR)**. Worker trong checkout:
   `build-ocr-worker/scrcpy-ocr-worker.exe`. Launcher chỉ cung cấp đường dẫn
   cục bộ, không mở worker cho đến khi yêu cầu OCR.
2. Nếu phiên hardware decode, muốn thử OCR hãy chủ động chọn **Giải mã
   software (cần cho OCR thử nghiệm)** và lưu profile mới rồi mở phiên.
   Có thể tăng CPU. Không tự đổi decoder hoặc copy frame GPU trong bản này.
3. Trong cửa sổ SDL điều khiển: **Alt+Shift+F9** mở bảng chọn ngôn ngữ
   nguồn (gói OCR Windows) và ngôn ngữ đích (M2M100; mặc định vi).
   Chọn **Chọn vùng** rồi kéo trái vùng chữ; **Alt+Shift+F10** là lối tắt
   chọn vùng trực tiếp bằng thiết lập hiện tại. Kết quả trong cửa sổ
   **PRIVATE OCR**, không phải phụ đề khán giả. Esc hủy vùng,
   Thử lại/Xóa/Đóng trong cửa sổ kết quả. Đổi ngôn ngữ xóa kết quả cũ,
   chỉ chạy lại khi bấm Thử lại/Chọn vùng. Chỉ copy văn bản khi bấm
   Sao chép (PC clipboard); không tự dán vào Android.
4. OCR chỉ nhận dạng các gói thật sự cài trên Windows, không tự nhận diện
   ngôn ngữ. Launcher liệt kê gói lúc khởi động, worker kiểm tra lại
   khi nhận dạng. Model M2M100 có 100 mã ngôn ngữ dịch, không đồng nghĩa
   100 gói OCR. Model INT8 và runtime phải được chuẩn bị riêng, không tự
   tải lúc dùng. Thiếu hoặc lỗi model vẫn trả bản OCR gốc, không gọi cloud.
   Kiểm tra lại mã, URL, số và ý nghĩa bản dịch. Dịch thủ công không theo
   dõi vùng liên tục.
5. Khi bật Presentation, OCR bị hủy và cửa sổ PRIVATE được dọn; không
   chia sẻ cửa sổ PRIVATE OCR. Không lưu ảnh/txt/hash vào log hoặc profile.

Lệnh native nếu tự chạy CLI: tùy chọn `--ocr-worker=C:\...\scrcpy-ocr-worker.exe`
(trusted local .exe; đường dẫn tuyệt đối), `--hwdec=disabled` chỉ khi chủ
động chọn software. Không cần thay đổi CLI thông thường nếu không có worker.
Xem [hướng dẫn build worker](../app/ocr-worker/README.md), [corpus synthetic](../benchmarks/ocr/README.md)
và báo cáo [O01–O10](../docs/reports/O01-O10-local-ocr.md).
