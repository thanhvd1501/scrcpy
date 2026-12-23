# R01–R09 · Gói thử Windows và quyết định chưa phát hành

**23/12/2026 · Windows x64 · HEAD `ac19d5fc` + thay đổi local. Quyết định: CHƯA PHÁT HÀNH.**
Đây là ứng viên tích hợp để kiểm tra trên máy phát triển. Không có mốc
M1–M5 nào được tự nâng thành đã nghiệm thu phần cứng. Không dùng điện thoại,
cài hệ thống, bật Wi-Fi, ký, gắn tag, push hoặc publish. Không chạy ma trận dài.

## Dùng thử và nhận diện đúng gói

Từ gốc repo: `release/local/out/scrcpy-win64-5.2-local-candidate.zip` (**97.025.717 byte**).
Giải nén vào **thư mục mới**. Trong thư mục con cùng tên chạy
`scrcpy-dashboard.exe --demo` (thiết bị mẫu, không cần điện thoại) hoặc
`scrcpy.exe --version`. Không chép đè bản 5.2 đang dùng. Không commit ZIP.
Gói chứa CLI + server đúng cặp, ADB, FFmpeg, SDL3, Rust manager, Qt/QML và
demo; CLI chạy không cần mở dashboard. Chỉ bật adaptive khi chủ động chọn;
QUIC và nhúng video vào Qt không nằm trong gói. Mở dashboard thật có thể đọc
danh sách ADB; lệnh demo trên không làm vậy.

| Thành phần | SHA-256 |
|---|---|
| ZIP ứng viên | `e308b46ba578464faf9252a52bde2602e2af8545e6b21f52f3f0dd6a41e76834` |
| Native CLI | `e5de2cc8c80c6be81fb0bc75b18512c5134c78ce06f7f3b83b83336b07cf35b4` |
| Server Android | `9627ee27f0fa93e191bc7647ec0f3eb933d7edea05431d98abc6a44c52814d03` |
| Manager | `87486c0342875bb30e1c6e7ab13b140547097dd6b2ad5b641f7f3c614d34a0e6` |
| Dashboard | `868c132e7a36f19a17d98ba63b39104122b1d8613d7ad62bce0a357fcca50f09` |

Native và DEX dựng lại sau thay đổi R02 ở `build-release-r02/app/`;
manager biên dịch offline với đường dẫn source trong binary được làm ẩn;
Qt giữ binary M5. Mã phiên bản CLI vẫn là 5.2: banner một mình không chứng
minh đúng bộ. Sử dụng checksum/truy vết server, không chọn CLI qua PATH.

## Bằng chứng và phần thiếu

| Task | Kiểm tra đã thực hiện và kết quả |
|---|---|
| R01 | [Workflow PR](../../.github/workflows/candidate-ci.yml) read-only: Meson debug có test, release riêng, Gradle Android, Rust và Qt. Không đổi release workflow và không nhận secrets/thiết bị. PyYAML + phân tích cấu trúc/quyền + Bash syntax đạt cục bộ; chưa có lượt hosted thực tế. |
| R02 | Sửa kiểm tra độ dài trước khi nhận/cấp phát payload; byte hợp lệ và mặc định không đổi. `meson test -C build-native-probe --print-errorlogs` **17/17**; JDK 21, SDK 37.2 và JUnit 4.13.2 chạy trực tiếp **49/49** (4 test mới), controller **8/8**, đàm phán argv qua CLI/fake ADB tới parser Java cũ/mới **8/8**. Không gọi đó là lượt Gradle hosted. |
| R03 | [Ma trận và biểu mẫu phần cứng](../../benchmarks/release/ci-hardware.md) tách khỏi CI thường. Host Windows: `cargo test --manifest-path engine/Cargo.toml --workspace --offline --locked` **8/8**; `ctest --test-dir build-ui --output-on-failure --no-tests=error` **4/4**, 6,80 s (bao gồm entrypoint demo). Python host **52/52** gồm network 14, Android 8, report 20, soak 5, A/B/F 5. Linux/macOS thực và hosted Windows chưa chạy. |
| R04 | [Bộ lấy mẫu một PID](../../benchmarks/soak/README.md) và so sánh hai cửa sổ ổn định. Smoke 2 mẫu của PowerShell thử, khoảng 0,93 s: trả `insufficient_window`, không ghi đè log đã có. Không đo dài trên ứng viên/thiết bị; thiếu nhiệt và VRAM thực trong smoke. |
| R06 (trước R05) | Portable ZIP **470 file**, tổng 251.379.916 byte sau giải nén; danh mục SHA và toàn bộ tệp khớp ZIP. Đóng lại cùng tập đầu vào cho **cùng SHA-256**, không tuyên bố biên dịch từ đầu trên máy khác bit-identical. Giải nén ngoài repo, CWD ngoài gói, PATH chỉ Windows/System32 + Windows: CLI help/version; ADB version; manager help/save/export; **dashboard thực `--demo --smoke-test` đều exit 0**. SDL 3.4.22, libavcodec 63.24.100, Qt 6.12.1. Đây không phải Windows VM sạch. |
| R05 | [Kế hoạch A/B/F gắn hash](../../benchmarks/release/README.md) chạy trên chính ZIP và cặp B02: 35 cặp dự kiến cho một máy/codec, **0 lượt đo**. Không lấy số liệu B07 từ binary khác thay cho R05. |
| R07–R08 | [Biên bản rollback, lệnh tái hiện](R07-R08-rollback-smoke.md): ZIP giải nén và stock 5.2 chạy song song ở hai thư mục; đúng server đẩy đi cho từng CLI. Manager tạo 2 take và phục hồi profile chuẩn từng byte. 2 MKV manager + CLI ứng viên off/observe + CLI stock = **5 bản ghi**, mỗi bản khớp **12/12** hash khung H.264 khi giải mã; không có ghi đè. Synthetic ADB/SDL dummy; không nghiệm thu Android thực, hiển thị GPU, âm thanh hoặc tắc nghẽn LAN. |
| R09 | Có báo cáo và cách thử/rollback; phát hành vẫn bị chặn. `git diff --check`, `git diff --cached --check` exit 0; không thay đổi lịch sử Git. |

## File và công cụ

- CI: `.github/workflows/candidate-ci.yml`, `benchmarks/release/ci-native.sh`, `ci-hardware.md`.
- Native: `app/src/device_msg.c`, `app/tests/test_cli.c`, `test_control_msg_serialize.c`, `test_device_msg_deserialize.c`.
- Android: `server/src/main/java/com/genymobile/scrcpy/control/ControlMessageReader.java`, `server/src/test/java/com/genymobile/scrcpy/OptionsCompatibilityTest.java`, `control/ControlMessageReaderTest.java`.
- Đóng gói/kiểm tra: [release/local](../../release/local), `package.py`, `verify-portable.py`, hướng dẫn cùng thư mục; có `BUILD-MANIFEST.json`, `FILES.json`, `SHA256SUMS.txt` và `licenses/` trong ZIP.
- Soak và lịch chạy/khôi phục: [benchmarks/soak](../../benchmarks/soak), [benchmarks/release](../../benchmarks/release). Các script riêng không tự kích hoạt phần cứng, shaping mạng hoặc release.
- Bàn giao/mốc: [06](../06-release.md), [README](../README.md), [HANDOFF](../HANDOFF.md). Mỗi lần thử lại dùng thư mục mới, giữ bản 5.2 và profile ban đầu.

## Điều kiện mở chặn

1. **Gói và nguồn phụ thuộc:** danh mục 85 package MSYS2 và 26 crate Cargo; 17 package không có notice riêng tìm thấy. Còn thiếu bộ NOTICE/biên nhận ADB tương ứng, đối chiếu source/notice của FFmpeg và Qt cùng điều kiện VC runtime. Chỉ giữ gói cục bộ tới khi rà soát xong. Không hứa zip này có thể phân phối.
2. **Windows sạch và CI:** giải nén bản này trên Windows sạch không SDK; xác minh CLI/ADB/Qt từ đường dẫn tách biệt. Thực chạy các job PR trên Windows/Linux/macOS; không tự push để kích hoạt.
3. **Phần cứng và độ ổn định:** sau khi được phép, thử ngắn clip tổng hợp và rollback đúng cặp trước; dành lịch riêng cho A/B/F, soak 24–72 h, kiểm tra RAM/handle/VRAM/nhiệt, Android/codec/GPU, nhiều thiết bị, rút cáp và sự cố ghi. Ngừng nếu crash, mất dữ liệu, nhầm thiết bị hay lỗi hiệu năng. Các phép đo p95, chất lượng ảnh/âm thanh, latency và tương thích thiết bị **chưa có trên ZIP này**.
4. **Quyết định riêng:** chỉ sau khi đủ bằng chứng mới xem xét phân phối. Không tự bật mặc định mới hay chuyển sang prompt 07.
