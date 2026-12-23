# X07 · Replay 30 giây trên clip tổng hợp

**Quyết định: giữ nguyên mẫu offline để đánh giá; chưa tích hợp vào scrcpy.**
23/12/2026, Windows x64, bản gốc `ac19d5fc` cộng các thay đổi local. Người dùng
chọn riêng X07 và thao tác thử nhanh. Không thử X01–X06, không đổi CLI mặc định,
không tạo session ADB, không bật ghi màn hình, không truy cập điện thoại hay
dùng dữ liệu cá nhân. ZIP M6 không thay đổi. Chủ sở hữu thử nghiệm: nhóm phát
triển checkout; quyết định sản phẩm vẫn chờ người dùng cùng số đo M1.

## Cách dùng

Từ gốc repo:

```bat
experiments\replay\build.cmd release
experiments\replay\run.cmd demo
```

Lệnh cuối sinh clip test và in đường dẫn tới MKV trong một thư mục mới. Dùng
`run.cmd --help` để xem cách chỉ định input/output, hạn mức byte, thời điểm
chụp và epoch mới. [Hướng dẫn và ví dụ](../../experiments/replay/README.md).

## Thiết kế và giới hạn

Giả thuyết: chỉ giữ packet nén, không pixel; khi yêu cầu xuất một ảnh chụp
của vòng đệm, chọn khung IDR có SPS/PPS hợp lệ, dùng cùng gốc thời gian cho
video/audio và không vượt hạn tuổi/byte. So với đọc cùng file mà không bật
ring; dừng nếu lộ packet sai thế hệ, audio có độ lệch mới, file không tự giải
mã, mất giới hạn bộ nhớ hoặc ghi đè. Đối chứng tính đúng: hash các frame
video sau decode, hash packet AAC, timestamp của từng packet trên nguồn và MKV.
Không nhầm dữ liệu này với phép đo camera hoặc chất lượng máy Android.

- C11/FFmpeg, target Meson riêng. Mặc định tối đa 30 s, 64 MiB và 4.096
  slot; cất payload, side data, padding và tính chi phí metadata. Ring không
  tự ghi ra đĩa trong khi nhận. Không tuyên bố khống chế toàn bộ RSS của
  FFmpeg/muxer. Khi thiếu byte/tuổi thì bỏ GOP cũ và căn tới IDR.
- Bản thử hỗ trợ H.264 closed-GOP không có B-frame, AAC hoặc chỉ video,
  nguồn MP4/MKV cục bộ. Không nhận URL, thiết bị, track video bổ sung,
  stream thiếu mốc hoặc codec chưa hỗ trợ. `--next` tạo epoch file mới;
  từ chối thay đổi codec/rotation trong stream thay vì xuất sai. Chưa hứa
  hiểu mọi thay đổi SPS/PPS nội bộ của H.264 thực tế.
- Chưa nối vào `sc_packet_sink` thực. Code recorder/demux hiện có chỉ được
  đọc để chọn điểm nối về sau: bên cạnh recorder tại nguồn packet, nhận thông
  báo session/config trước khi chọn lại IDR; không làm I/O hoặc mux trong
  luồng nhận. Thiết kế snapshot cho nhiều luồng, đồng bộ với thao tác thật,
  phân bổ toàn pipeline và giao diện kích hoạt còn ngoài nguyên mẫu.

## Đối chứng chi phí (không phải độ trễ scrcpy)

[JSON số đo thô](../../experiments/replay/measurement-windows.json). Cùng 1 file
36 s, 96×64@6, H.264 + AAC 48 kHz, 1.905 packet/741.067 byte payload; 1
warmup mỗi chế độ, 5 cặp xen kẽ, đọc file nhanh hơn thời gian thực.
Không gồm startup/tra stream/ghi MKV. GCC 16.2; FFmpeg libavformat 63.16.100,
libavcodec 63.24.100, libavutil 61.19.100.

| Trung vị 5 lượt | Chỉ demux | Demux + ring |
|---|---:|---:|
| Tổng vòng đọc 1.905 packet | 1,7443 ms | 3,3830 ms |
| p95 phép đo call / push, gồm gọi clock | 0,1 µs | 0,8 µs |
| Working set đỉnh tiến trình | 24.104.960 B | 24.903.680 B |
| Ngân sách ring sử dụng cao nhất | 0 | 2.300.298 B |

Thêm gần 94% vào **vòng đọc file rất ngắn này**, không phải thêm 94% vào
scrcpy. Chênh theo từng cặp từ 0,1812 tới 2,4559 ms; không lấy một con số
làm bảo đảm trên thiết bị. Working set tăng khoảng 0,76 MiB không thay cho
ước lượng byte ring; allocator, chia sẻ trang và runtime cũng ảnh hưởng RSS.

## Kết quả xác minh trên bản Release cuối

Binary SHA-256 `d2d2d41f36bf30b21d68477fb0d14a750322580bbc0de68c819d641573a82fd9`.
`experiments\replay\build.cmd debug` và `build.cmd release` đều exit 0;
mỗi bản qua 1 target Meson / 5 nhóm test ring (gồm reset, byte/tuổi, GOP,
jitter giữa hai stream). `run.cmd --help` exit 0. Chạy
`python -B experiments/replay/smoke.py build-x07-release/scrcpy-replay-probe.exe`
khi FFmpeg/ffprobe có trên PATH: **exit 0**. Các số duration ở bảng là điểm
cuối packet FFprobe trên MKV; định dạng container có thể làm tròn mốc.

| Ca | Bằng chứng |
|---|---|
| 36 s nguồn, 30 s mặc định | Mở ở IDR 6,000 s, giữ 180/180 frame video dự kiến, dài 29,999 s; điểm cao nhất ring 2.060.044 B/64 MiB. Toàn bộ packet AAC so được bằng hash; timestamp audio/video sai khác tối đa 0,333 ms so với cùng đoạn nguồn. |
| Chụp ở 5 s | Chỉ giữ packet **kết thúc trước hoặc đúng trigger**; 30/30 frame, 4,999 s. Nguồn bắt đầu audio sau 228,667 ms; file ra 229 ms, sai số ở frame âm thanh đầu 0,333 ms. |
| Giới hạn 256 KiB | Từ IDR ở 32 s: 24/24 frame, 3,999 s, peak 261.949 B < 262.144 B; đúng hơn việc chép vượt ngân sách để đủ 30 s. |
| Chỉ video / đổi epoch | 48/48 frame ở 8 s; thử thêm file portrait 64×96 bằng `--next`: chỉ 48/48 frame thế hệ mới, không lẫn landscape; không giả là xoay trên Android thật. |
| AAC có encoder priming | Fixture 10 s không cố ý làm trễ âm có skip 1.024 sample ở đầu nguồn; cắt 4 s ở mốc 6 s. Sửa lỗi kế thừa initial padding: packet nguồn ở 6,016 s không có skip. Packet/file/khung PCM đầu sau cắt đều bắt đầu ở 0,016 s, không mất thêm 1.024 sample, sai số 0 ms ở điểm này. |
| Bảo vệ dữ liệu | Byte cap 128 B và đoạn 44 packet không IDR đều trả lỗi, không tạo MKV dở; file đích đã có giữ nguyên byte. |
| Lệnh cho người dùng | `experiments\replay\run.cmd demo` (biến thể có thư mục đích mới) exit 0. Trên 34 s nguồn, tạo replay H.264 192×108 + AAC 48 kHz, **28,005 s**. Không ép dài 30 s: packet âm cuối nguồn vượt 34 s một phần, nên IDR 4 s nằm ngoài cửa sổ nghiêm ngặt và phải chọn IDR 6 s. |

Mã thử độc lập: `experiments/replay/{main.c,ring.c,ring.h,ring_test.c,meson.build}`;
launcher/demo `build.cmd, run.cmd, demo.py`; xác minh/đo `smoke.py, replay_bench.c,
measure.py, measurement-windows.json`; hướng dẫn `README.md`.
Kiểm tra lại hash ZIP M6 sau thử vẫn là
`e308b46ba578464faf9252a52bde2602e2af8545e6b21f52f3f0dd6a41e76834`.

## Nghiệm thu

Các kết quả offline ở dưới là điều kiện để tiếp tục khảo sát, **không phải
mốc M1/M2/M6 hay chấp thuận tính năng phát hành**. Chưa đo trên điện thoại,
trên cùng cảnh USB/LAN, ở bitrate lớn, khi thật sự xoay màn hình hoặc xuất
trong lúc đang điều khiển; chưa thử âm thanh từ thiết bị/đồng bộ bằng cảm nhận.
Nếu muốn nối vào native sau này: duyệt riêng phạm vi, ưu tiên opt-in, đo
p95 frame/input khi tắt/bật theo M1, kiểm tra A/V và áp lực RAM/IO; dừng nếu
xấu hơn ngưỡng hoặc gây gián đoạn đường truyền. Không làm việc đó trong X07.
