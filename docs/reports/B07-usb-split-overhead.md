# B07 · USB video-only, thử lại với split-stdio-v2

Ngày 23/12/2026, từ 13:37 đến khoảng 13:45 (UTC+7). Clip thử tổng hợp 150 s,
không thu âm hoặc ghi màn hình. HEAD `ac19d5fc` + working tree; cùng binary
ở cả hai nhánh. Cấu hình và ngưỡng nêu trong [phép thử trước](B07-usb-overhead-incomplete.md).
Client B07 SHA-256 `7cfeadc1e97b752d8c6c281c2f26418dccceb17787908e12344d43c42bc49837`;
server EOF `9bf74e18a386ad9e1b96275b339c86d6c99350de817bb09cb0cb9e9641ecba86`;
clip `cab1296b5b37aecaf93815be9d707aa1a1711315d8c41bd9877c64e16004a8d7`.
USB A: H.264, 12 Mbps, cap 60, 864×1920, `c2.qti.avc.encoder`, D3D11VA / direct3d11.

| Lượt | Chi tiết | p95 khoảng present (ms) | Khung trong cửa sổ động | Xác nhận |
|---|---|---:|---:|---|
| 1 | OFF | 21,861 | 6.238 | Hợp lệ |
| 2 | ON | 21,999 | 6.205 | Hợp lệ |
| 3 | ON | N/A | N/A | Có footer; 1 lỗi ghi cuối, không chứng minh được ngoại lệ khi đóng kết nối |
| 4–10 | — | — | — | Không chạy |

Một cặp cho chênh lệch **+0,63%**, không phải trung vị 5 cặp và không kết luận overhead đạt 3%.
Trong đoạn động của lượt ON hợp lệ: **59,09 FPS**, 6.205 PTS khớp, 0 frame bị thay.
P95 Android chờ output **21,072 ms** (gồm chờ nguồn), ghi socket **0,280 ms**;
PC chờ queue **0,048 ms**, dequeue→decode **0,480 ms**, nhận→present **1,390 ms**.
Không cộng các khoảng lồng nhau hoặc suy ra latency vật lý/GPU/tiến bộ M2.

**Lượt 3:** client tự thoát 0, hai dấu EOF đúng thứ tự, không bị kill. Android
35.567 mốc / 0 mất, PC 53.330 / 0 mất, present 8.885 / 0 mất. Lỗi duy nhất
ở lần ghi cuối. PTS dữ liệu cuối bên PC `52567365900` đến sau cuối đoạn động
15,008 s. Android ghi thành công thêm PTS `52567382957`, rồi lỗi ghi PTS
`52567422400`; PC không có hai PTS này. Ghép toàn phiên: 8.888 khớp, 1
write thành công thiếu packet ở PC, 0 mơ hồ. Không đủ bằng chứng để chấp nhận
ngoại lệ đóng kết nối đã chốt; **loại cả lượt, không sửa dữ liệu**. Đây không
phải lỗi mất footer của lần trước, cũng không chứng minh mất hình trong đoạn động.
Đã đóng endpoint/tunnel của lượt thử và xác minh 0 tiến trình scrcpy trên PC.

Lệnh: [harness](../../benchmarks/fixture/README.md), `--case A --compare-overhead --runs 5`
với SHA server ở trên; đầu ra riêng `build-perf/benchmarks/b07-split-usb-20261223-133701`.
Runner exit 1 theo thiết kế; `overhead_ab.py` exit 2 ([JSON tổng hợp](../../benchmarks/baseline/B07-usb-split-overhead.json));
`diagnose_ab.py` exit 0 cho lượt ON hợp lệ.

**Chuẩn bị lượt sau, chưa dùng lại điện thoại:** controller từng vẽ animation
ngay sau EOF trong lúc host đóng socket. Bản fixture mới giữ khung tổng hợp
cuối đứng yên 1,25 s sau EOF, đợi marker `settled` riêng rồi mới đóng client.
Áp dụng cùng cách cho hai nhánh có server source; không đổi binary B07,
đồng hồ, 150 s phát, đoạn động, yêu cầu footer/ghép PTS hay ngưỡng 3%.
Không thể đảm bảo encoder hệ thống không lặp frame. Fingerprint
`split-stdio-v3-quiet-end` không được ghép với v1/v2. Fixture JS + 104 test
Python đạt trên PC; báo cáo v2 tái tạo giống hệt từng byte. Chưa kiểm chứng cách
kết thúc mới trên USB. Bước nhỏ nhất: một probe teardown 13 s rồi mới cấp
điện thoại cho 5 cặp v3 mới. LAN, camera/độ trễ vật lý và M2 phần cứng còn thiếu.
Không đổi queue/D3D11/encoder mặc định hoặc đánh dấu M1/M2 đạt.

### Probe USB 13 giây sau sửa: đạt (13:51 UTC+7)

Theo duyệt riêng, chạy đúng một `--case A --runs 1 --teardown-smoke`, SHA
client/server/clip không đổi, `split-stdio-v3-quiet-end`. Clip bắt đầu tại
137,025 s; kết thúc 150,000 s. Marker đứng yên sau EOF **1.251,4 ms**.
PC 4.628 mốc/0 mất; Android 3.093/0 mất, 0 lỗi ghi/đợi encoder. **771/771**
gói media ghép duy nhất hai đầu; gói cuối cùng cùng session/epoch/PTS
`52988147359` và 921 byte. Không có gói dư ở hai đuôi. Client thoát 0,
không ép dừng; thấy EOF rồi server dừng stream; tunnel/endpoint đã đóng và
0 tiến trình scrcpy. Không ghi màn hình hay âm thanh. Dữ liệu cục bộ:
`build-perf/benchmarks/b07-quiet-probe-20261223-135127/`.
Đây chỉ là phép xác minh kết thúc phiên; **không tính vào 5 cặp** và chưa
đo p95 overhead v3. Không dùng lại điện thoại sau một probe này.

Lần duyệt riêng kế tiếp đã chạy [5/5 cặp USB A v3](B07-usb-v3-5pairs.md);
kết quả trên vẫn là phép thử độc lập trước đó.
