# R07–R08 · Kiểm tra khôi phục cục bộ bằng ZIP ứng viên

Ngày 23/12/2026, Windows x64. **PASS smoke offline; R07/R08 vẫn VERIFY cho
nghiệm thu thiết bị thật, không phải chứng nhận M6.** Không kết nối điện thoại
hay chạy ADB thật, không cài ứng dụng hoặc sửa profile/bản ghi sẵn có.

## Phạm vi và định danh

HEAD đối chứng sạch từ `git archive ac19d5fc`; bản 5.2 đã build và thử từ B02.
Server gốc prebuilt chính thức đúng SHA-256 đã pin. Hai bản giải nén/sao chép
trong hai đường dẫn riêng của thư mục tạm. ZIP ứng viên được thử từ đúng gói,
không thay thế bằng executable từ build tree.

| Sản phẩm | SHA-256 |
|---|---|
| `release/local/out/scrcpy-win64-5.2-local-candidate.zip` | `e308b46ba578464faf9252a52bde2602e2af8545e6b21f52f3f0dd6a41e76834` |
| scrcpy.exe ứng viên | `e5de2cc8c80c6be81fb0bc75b18512c5134c78ce06f7f3b83b83336b07cf35b4` |
| scrcpy-server ứng viên | `9627ee27f0fa93e191bc7647ec0f3eb933d7edea05431d98abc6a44c52814d03` |
| scrcpy-session.exe ứng viên | `87486c0342875bb30e1c6e7ab13b140547097dd6b2ad5b641f7f3c614d34a0e6` |
| scrcpy.exe đối chứng 5.2 | `abafff68c165a07fbf1f880a23bbdbadc17a6640d53fa9841aeba9093b6f4818` |
| scrcpy-server đối chứng 5.2 | `24c077cb675b72adfa759e9d46a561585201a999fba172e196de85c71aae7e56` |

Cả hai `--version` báo 5.2. Đối với ứng viên ZIP, PATH con chỉ còn
System32/SystemRoot, không nạp DLL từ toolchain; giữ UCRT64 PATH riêng cho
bản gốc sạch build ở B02. Xóa override server cho ứng viên, còn đối chứng
trỏ tường minh server chính thức bên cạnh bản sao đối chứng. ADB là một
executable fixture mới biên dịch bằng Rust, chỉ hiểu serial tổng hợp
`rollback-test`; mọi kết nối video chỉ tới listener do client mở trên localhost.

## Kết quả thực tế (đúng ZIP)

| Ca | Kết quả |
|---|---|
| Profile gốc v1 do engine xuất chuẩn → đổi tới ứng viên → backup → khôi phục | Byte gốc = backup = profile sau khôi phục. `export-args` sau rollback trỏ đúng executable đối chứng với 60 FPS. Không hạ schema. |
| Manager ứng viên thật, 2 lần start/stop, record | 2 thư mục take khác nhau, file Matroska đủ trailer và giải mã khớp 12/12 khung mỗi tệp; SHA-256 take đầu không đổi sau take thứ hai. |
| CLI ứng viên riêng, adaptive off, không dùng Dashboard/Rust | Exit 0, 12/12 hash frame giải mã khớp; fake ADB bắt được push đúng server trong ZIP, không có tham số adaptive. |
| CLI ứng viên riêng, adaptive observe | Exit 0, 12/12 khung giải mã; tham số server `adaptive_bit_rate=observe`, phiên bản `5.2-adb-adaptive-v1`. Server tổng hợp không có MediaCodec nên không xác minh quyết định thích ứng vật lý. |
| CLI đối chứng 5.2 sau khôi phục | Exit 0, cùng payload, record giải mã khớp 12/12 khung; push đúng server chính thức; không dùng Dashboard/Rust. |

Phép thử tạo H.264 testsrc2 96×64, 10 FPS, 12 khung, không audio; so sánh
framehash từ FFmpeg, không dùng thông tin hình ảnh/âm thanh người dùng.
Gói manager chạy client thật, kết nối và ghi MKV thật, dừng qua IPC mềm.
Ba ca CLI truyền riêng `--hwdec=disabled --render-driver=software`; đặt SDL
dummy và yêu cầu renderer software. Đây là kiểm tra luồng decode/recorder
với SDL headless, **không** đo hình ảnh trình chiếu, màu, hiệu năng GPU hoặc
khẳng định renderer vật lý. QUIC không có trong gói, không có tùy chọn tắt
cần thử. Telemetry không bật trong ca fallback.

## Tái hiện

Chạy ở gốc repo; dùng FFmpeg/ffprobe, Rust và UCRT64 đã cài cục bộ. Không
thay profile người dùng. Script trích ZIP vào thư mục tạm, so khớp đường
dẫn server thực tế qua lệnh fake ADB push, chỉ dùng socket localhost và
thu hồi thư mục sau phép thử.

```powershell
$base = Join-Path $HOME 'scrcpy-benchmark-toolchain\baseline-ac19d5fc'
$env:Path = "$HOME\scrcpy-benchmark-toolchain\msys64\ucrt64\bin;$env:Path"
python -B benchmarks/release/rollback.py --zip release/local/out/scrcpy-win64-5.2-local-candidate.zip --baseline-client "$base/build-perf/app/scrcpy.exe" --baseline-server "$base/build-perf/server/scrcpy-server" --baseline-icon-dir "$base/app/data"
```

Exit 0. Probe ban đầu sandbox không khởi tạo được fake ADB subprocess
(0xC0000142); dùng quyền thực thi cục bộ đã được cấp cho fixture localhost,
không truy cập thiết bị. Probe trên build tree thành công trước phép thử
ZIP; kết quả bảng chỉ dùng ZIP cuối.

## Chưa nghiệm thu

A/B/F vật lý trên thiết bị, Android chạy server ứng viên thật, MediaCodec
apply/rollback theo mạng bị nghẽn, audio, xoay màn hình, rút cáp, mất điện,
ổ đầy, kiểm tra màu/driver GPU, Windows VM sạch và tải dài chưa thực hiện.
Không thay thế các cổng M1–M6 bằng fixture. Có thể dùng CLI 5.2 cũ và profile
cũ nếu gặp lỗi; giữ hai thư mục, không ghi đè bản ghi hoặc tự hạ schema.
