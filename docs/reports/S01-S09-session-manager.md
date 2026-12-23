# S01–S09 · Quản lý phiên scrcpy bằng Rust

**23/12/2026, Windows x64, HEAD `ac19d5fc` trên `master`, chưa commit.** Chỉ triển khai prompt 03. Phần Rust tách khỏi đường video 5.2. M1/M2 chưa nghiệm thu: theo yêu cầu tiếp tục của người dùng, làm phần quản lý có thể kiểm chứng bằng fixture/CLI, không coi benchmark USB của prompt 02 là bằng chứng hiệu năng mới.

## Sản phẩm và cách tắt

- [engine](../../engine/README.md): workspace Cargo, JSONL v1 cho Qt sau này, ADB theo serial, profile có phiên bản/backup, retry, recording và cleanup. CLI `serve`, `save-profile`, `export-args`.
- `app/src/session_ipc.{c,h}`, `scrcpy.c`, `screen.{c,h}`, `audio_player.{c,h}`, `app/meson.build`: khi **chính manager** khởi tạo, child gửi một marker đầu tiên trong thư mục riêng theo generation, theo dõi EOF của pipe riêng và dừng bằng SDL quit. Khi gọi scrcpy bình thường không có marker/timer. Video, encode, decode và ghi media vẫn native; không thay Android server.
- `app/tests/test_native_video.c` và [benchmarks/sessions](../../benchmarks/sessions/): input H.264 tổng hợp, kiểm tra marker/EOF, fixture ADB và tiến trình đa phiên, script list thật chỉ đếm trạng thái. [Workflow CI](../../.github/workflows/session-engine.yml) chạy fmt/clippy/test và kiểm tra đen trên Windows/Linux khi push/PR khớp đường dẫn.
- Không cần dùng manager: chạy scrcpy trực tiếp, hoặc lấy mảng tham số bằng `export-args`. Không bật tính năng nào vào lệnh mặc định hay đổi cấu hình hệ thống.

## Kiểm chứng cục bộ

Chạy từ root, toolchain Cargo 1.100.1 và UCRT64 đã dùng cho prompt 02. Dùng Cargo.lock và cache; lần đầu cần `cargo fetch`. Các file build và clip thử tạo cục bộ không nằm trong source.

| ID | Lệnh/fixture | Kết quả |
|---|---|---|
| S01–S03 | `cargo test --workspace --locked --manifest-path engine/Cargo.toml` | 7 test Rust (toàn workspace): đọc dòng quá dài rồi phục hồi ranh giới dòng, fixture tương thích, version lạ, ADB offline/unauthorized/trùng model/TCP, kiểm tra cấu hình, lỗi khi ghi backup vẫn giữ file hiện tại. |
| S04–S07 | `python -B benchmarks/sessions/check.py engine/target/release/scrcpy-session.exe` | CLI JSONL qua stdio, executable, profile và đường dẫn ghi có khoảng trắng. Exit 0/1/2; timeout khởi động thật 15 s; stop trong backoff; không thay serial; lấy sự kiện trễ sau stop; profile hỏng, spawn sai; dừng mềm/cưỡng bức không tác động peer còn lại. Đồng hồ giả ở unit test đi đủ 10 khoảng chờ, hủy timer đến hạn, reset sau 60 s; không chờ 2 phút bằng đồng hồ thật. |
| S04/S06 | `meson test -C build-native-probe --print-errorlogs` | 17/17, không skip. Event video chỉ xuất hiện sau present, không phải lúc mở cửa sổ. Một block PCM tổng hợp đi qua đúng audio sink tạo event audio đầu; không mở loa/mic. |
| S06 | `python -B benchmarks/sessions/recording.py engine/target/debug/scrcpy-session.exe build-native-probe/app/test_native_video.exe` | Hai lần start/stop qua manager tạo hai MKV khác nhau. SDL pipe watcher nhận stop thực, FFmpeg/recorder native đóng file thành công; ffprobe nhận Matroska/H.264, mỗi file giải mã khớp 12/12 frame với nguồn 96×64. Input tổng hợp, không phải ghi màn hình hay tiếng điện thoại. |
| S08 (mô phỏng) | Cùng `check.py` | Tối đa 4 peer, 20 disconnect mô phỏng trên một peer; 3 PID còn lại giữ nguyên, owner đóng rồi mở lại không khôi phục nhầm. Ở lượt release: handle manager 70 → 70; RSS 5.533.696 → 5.677.056 byte; đây là mẫu fixture ngắn, **không** chứng minh không có leak vật lý/chạy lâu. |
| S02 (thiết bị thật) | `python -B benchmarks/sessions/list_only.py MANAGER CLIENT ADB` | `devices -l` thật qua manager: 1 thiết bị ở trạng thái `device`; không lưu serial/model, không mở phiên, không capture hình/tiếng. ADB localhost không khả dụng trong sandbox; lần kiểm tra được phép dùng ADB host đã đạt. |
| S09 | `cargo fmt --all --manifest-path engine/Cargo.toml -- --check` và `cargo clippy --workspace --all-targets --locked --manifest-path engine/Cargo.toml -- -D warnings` | Đạt tại Windows; binary manager debug/release build thành công. CI ở GitHub chưa chạy; không push để kích hoạt. |

## Phần chưa xác minh

- Chưa start/stop, ghi video hoặc rút cáp trên điện thoại thật bằng manager này; không có 2/4 điện thoại đã cấp quyền, không thực hiện 20 lần rút thật. Chưa đo lại p95 một phiên qua manager so với M1. Không suy FPS/latency từ fixture; không kết luận M3 đạt. Bước phần cứng ngắn kế tiếp khi được phép: một phiên video-only đúng clip tổng hợp, stop qua JSON và so sánh PID/trailer với log đã lọc; để bộ nhiều máy/rút cáp cho đợt nghiệm thu riêng.
- Không khẳng định Qt đã hoàn thành, audio vật lý đã phát hay bộ cài đã phát hành. Nếu manager không dùng đúng client có hỗ trợ marker, sẽ báo timeout thay vì báo streaming giả.

