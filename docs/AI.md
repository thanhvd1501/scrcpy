# Hướng dẫn AI triển khai scrcpy

## 1. Khôi phục ngữ cảnh

1. Đọc yêu cầu hiện tại, hướng dẫn repo áp dụng, [mốc nghiệm thu](README.md) và [bàn giao](HANDOFF.md). Chỉ mở kế hoạch liên quan và các dependency chưa rõ. Thực hiện trong phạm vi người dùng giao.
2. Từ root repo chạy các lệnh sau. Ghi lại thay đổi đã có để bảo toàn công việc của người dùng.

```powershell
git rev-parse --short HEAD
git status --short --branch
git diff --stat
git diff --cached --stat
Get-Command meson,ninja,adb,java,git -ErrorAction SilentlyContinue
```

3. Đọc diff và file untracked liên quan. Kiểm tra symbol thực tế bằng `rg` trước khi chỉnh. Repo gốc có `app/`, `server/`, `doc/`. Thư mục `docs/` là kế hoạch. Chỉ tạo engine, desktop hoặc module thử nghiệm khi task cần.

## 2. Chọn việc

- Với tính năng bổ sung, P01–P08 thuộc [Profiler](09-performance-profiler.md), D01–D08 thuộc [Presentation](10-presentation-mode.md), O01–O10 thuộc [OCR](11-ocr-translation.md). Chọn đúng bảng của yêu cầu, không chạy lại kế hoạch lõi theo thứ tự số. Đóng task bằng trạng thái trong bảng và bằng chứng trong HANDOFF. Đối chiếu kiểm thử kết hợp trong README khi chuẩn bị tích hợp.

- ID người dùng chỉ định được ưu tiên. Nếu không chỉ định, tiếp tục task DOING trong phạm vi, sau đó chọn TODO đủ điều kiện theo thứ tự file và dòng. Dấu `-` nghĩa là không cần task trước. Các ID cùng ô đều phải DONE. Mã M lấy từ bảng cuối README.
- Khi thiếu điều kiện, ghi rõ trở ngại và làm task độc lập tiếp theo trong phạm vi. B04 và B09 có thể phát triển bằng fixture khi chưa có Android. Nếu thiếu compiler, vẫn viết test nhưng để VERIFY cho đến khi chạy được. Không suy diễn hiệu năng từ fixture.
- TODO → DOING → VERIFY → DONE. VERIFY dùng khi đã có sản phẩm nhưng thiếu kiểm chứng. BLOCKED dùng khi chưa thể tiếp tục triển khai. Khi môi trường thay đổi, kiểm tra lại hai trạng thái này. DEFERRED dành cho nhánh có điều kiện chưa được chọn, kèm lý do trong bàn giao. X01–X07 chỉ mở khi được giao.
- Đổi trạng thái tại bảng đầu file. Khi DONE, đánh dấu checkbox cùng ID nếu có. Nếu hai nơi lệch, đối chiếu bằng chứng trước khi sửa. Không cần hoàn thành các nhánh tùy chọn đã hoãn để nghiệm thu phần chính.
- V04 cần số liệu tồn đọng, V06–V07 cần nghi vấn GPU. T05 chỉ chạy với phản hồi hai chiều và phải xong trước T06 trong trường hợp đó. T08 và T09–T12 là các nhánh độc lập sau T07. U05–U10 chỉ chạy khi chọn nhúng video. R01 có thể bắt đầu sớm. R04–R09 chỉ dùng ứng viên đã chốt phạm vi.

## 3. Thực hiện và kiểm chứng

1. Đọc mô tả cùng ID dưới bảng và điều kiện cuối giai đoạn. Xác định hành vi hiện tại, test xác nhận, phần sẽ sửa và cách tắt. Với lỗi, tái hiện trước khi sửa nếu có thể.
2. Làm từng thay đổi nhỏ có thể kiểm tra riêng. Giữ CLI mặc định, định dạng ghi và giao thức hiện có trừ task chủ động thay đổi chúng. Tách đo đạc khỏi tối ưu để có đối chứng. Không tạo module rỗng cho giai đoạn sau.
3. Chạy test gần nhất rồi suite liên quan. Dùng lệnh setup B02 cho build mới. Nếu đã có build dir, kiểm tra bằng `meson configure build-debug` và dùng lại khi đúng cấu hình. Các lệnh dưới chạy tại root, chọn theo phần đã sửa.

| Phần | Lệnh |
|---|---|
| Client C | `meson compile -C build-debug` rồi `meson test -C build-debug --print-errorlogs` |
| CLI | `meson test -C build-debug test_cli --print-errorlogs` |
| Android trên Windows | `.\gradlew.bat :server:tasks --all` rồi `.\gradlew.bat :server:testDebugUnitTest :server:assembleDebug` nếu có các task đó |
| Rust sau S01 | `cargo test --workspace --manifest-path engine/Cargo.toml` |
| Qt sau U01 | `cmake -S desktop -B build-ui`, `cmake --build build-ui --config Debug`, `ctest --test-dir build-ui -C Debug --output-on-failure --no-tests=error` |
| Mọi thay đổi | `git diff --check`, `git diff --cached --check`, kiểm tra riêng file mới bằng `git status --short -uall` |

4. Ghi lỗi và kết quả thật, gồm số test, phiên bản công cụ, lệnh và exit code. Nếu thiếu tool trong PowerShell, kiểm tra môi trường MSYS2 theo [hướng dẫn build](../doc/build.md) trước khi kết luận. Không dùng bản scrcpy trên PATH thay cho binary đang đánh giá.
5. Cập nhật [bàn giao](HANDOFF.md) và trạng thái sau từng task. Chỉ đóng M khi đủ tiêu chí cuối file, đối chiếu [mẫu báo cáo](08-report-template.md) và ghi liên kết bằng chứng vào README. Nếu chưa xong, ghi bước tiếp theo cụ thể. Không tự commit, push hoặc phát hành khi chưa được giao.

## 4. Task lập trình đầu tiên — B04

Mục tiêu là xác định frame chờ ở đâu trên PC. B04 không phụ thuộc kết quả đo trên điện thoại. Các tên file và cờ mới dưới đây là đề xuất triển khai. Ghi tiến độ B04a–d vào bàn giao, chỉ đóng B04 khi hoàn thành cả bốn.

| Bước | Sản phẩm và vị trí | Kiểm chứng |
|---|---|---|
| B04a | Thêm bộ đệm sự kiện có giới hạn vào `app/src/telemetry.c` và header. Dùng [sc_tick](../app/src/util/tick.h), đồng hồ giả cho test. Đăng ký source và `test_telemetry` tại [Meson](../app/meson.build). | Test rỗng, đầy, vòng lại, đếm sự kiện mất, dừng khi còn dữ liệu. |
| B04b | Thêm tùy chọn dự kiến `--telemetry=FILE` tại cli.c, options.h/c, trợ giúp và tài liệu CLI. Quản lý vòng đời trong scrcpy.c. | Mặc định tắt, từ chối đường dẫn rỗng, xử lý lỗi mở file rõ ràng, test_cli không hồi quy. |
| B04c | Gắn mốc nhận packet, enqueue, dequeue, nhận frame, bỏ frame và present ở các file B04. Tái dùng quy ước luồng của dự án. | Fixture đổi phiên và PTS trùng, phân biệt packet cấu hình, không ghi pixel hay input. |
| B04d | Ghi theo lô ngoài luồng render. Dừng producer trước khi flush và join writer. Khi quá tải, bỏ mẫu đo và tăng bộ đếm. | Test ghi chậm, lỗi ghi, đóng sớm, file đọc lại được. Đo overhead thiết bị ở M1. |

Hợp đồng đề xuất cho B04–B09 dùng JSON Lines với phiên bản schema, mã phiên cục bộ, mã lần đổi cấu hình, PTS microsecond hoặc null, sự kiện, miền đồng hồ và thời điểm đơn điệu microsecond. Ví dụ fixture:

```json
{"v":1,"session":1,"epoch":0,"pts_us":123000,"event":"decode_out","clock":"host","t_us":900000}
```

Giữ giá trị PTS gốc và chuẩn hóa theo time base thực tế. Nếu không thể ghép duy nhất, ghi mẫu chưa ghép. Không mặc định một packet sinh đúng một frame. Khi tắt đo, không tạo writer và không cấp phát theo frame. Khi bật, không thực hiện I/O trong khóa decoder.
