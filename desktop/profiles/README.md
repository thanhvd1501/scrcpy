# Persistent session profiles

The dashboard reads existing manager profile schema v1 files. The optional, strictly typed
`session_options` object extends v1 without changing legacy defaults.
It selects independent JSON files: H.264 60 FPS / 8 Mbps (interactive),
H.264 120 FPS / 12 Mbps (high-refresh), H.265 60 FPS / 12 Mbps (quality), and
audio-only (requires an active playback output). Settings request a maximum
FPS and codec; they do not claim the observed source FPS or codec.

Only the engine's supported fields are editable: absolute path to the native
scrcpy binary, existing absolute recording directory, FPS 1–240, bitrate
100000–200000000 bit/s, codec h264/h265/av1, and audio-only, plus the session switches below. In audio-only mode
the video settings are saved but not passed to the native client. Select only
trusted binaries. Loading an external profile stages it; the UI does not launch
anything from that file. Saving produces a distinct profile instead of
rewriting an active profile. Existing sessions keep their prior path. Stop and
start a session to switch its profile; a recording restart creates a new take,
never an append to an old recording.

### Màn hình & điều khiển

Trong **Cấu hình phiên**, chọn tùy chọn, **Lưu profile**, rồi **Mở phiên SDL**.
Các lựa chọn đều tắt mặc định. Chỉnh sửa chỉ tạo bản nháp; không thay đổi điện
thoại hoặc phiên đang chạy. Khi đổi profile cho một thiết bị đang mở, hãy dừng
rồi mở một phiên mới. **Thử lại** dùng cấu hình của phiên cũ.

| Trong giao diện | Khóa JSON | Tham số scrcpy |
| --- | --- | --- |
| Tắt màn hình điện thoại khi mở, vẫn xem hình trên PC | `turn_screen_off` | `--turn-screen-off` |
| Giữ máy thức khi cắm nguồn | `stay_awake` | `--stay-awake` |
| Tắt màn hình khi kết thúc (không tắt nguồn điện thoại) | `power_off_on_close` | `--power-off-on-close` |
| Hiện điểm chạm vật lý trên điện thoại | `show_touches` | `--show-touches` |
| Chỉ xem, không điều khiển | `no_control` | `--no-control` |
| Mở toàn màn hình trên PC | `fullscreen` | `--fullscreen` |
| Luôn nổi trên cửa sổ khác | `always_on_top` | `--always-on-top` |

Ví dụ trường tùy chọn: `"session_options": {"turn_screen_off": true, "stay_awake": true}`.
Không nhận chuỗi lệnh hoặc cờ tùy ý. Chế độ chỉ xem loại trừ bốn tùy chọn
điều khiển thiết bị đầu bảng. Hai lựa chọn cửa sổ vẫn được lưu nhưng không đưa
vào argv trong phiên chỉ âm thanh. Profile cũ không cần chuyển đổi; nếu tắt mọi
tùy chọn, khi lưu sẽ không ghi trường này. Manager bản cũ không đọc được
profile có tùy chọn mới: dùng manager và dashboard cùng bản.

Có thể bật/tắt màn hình vật lý ngay trong cửa sổ SDL của phiên **có điều khiển**:
[phím tắt scrcpy](../../doc/shortcuts.md) `MOD+O` để tắt, `MOD+Shift+O` để bật.
Mặc định trên Windows, `MOD` là Alt trái hoặc phím Windows trái.
Các tùy chọn nguồn/chạm phụ thuộc hệ điều hành thiết bị. Xem thêm [hành vi thiết bị](../../doc/device.md).

Export obtains exact JSON executable + argument array from the Rust manager,
not a command constructed for a shell. With recording enabled it adds
`"--record"` and a marked `<NEW_UNIQUE_DIR>` placeholder; replace it with a
new private directory and unique MKV path before using it outside the manager.
No exported command starts by itself.

Profile validation invokes the same manager's `save-profile` on a private
temporary copy, rejecting duplicate or unknown JSON keys and invalid paths
before selection. Loading and saving execute only this trusted helper; they
never execute the native binary. Qt owns the helper and times it out without
touching any active session or ADB server.
