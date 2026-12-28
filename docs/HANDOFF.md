# Nhật ký bàn giao giữa các phiên AI

## Điểm bắt đầu ban đầu (đối chiếu nhật ký mới nhất dưới đây)

Chưa triển khai task nào của lộ trình. Bắt đầu với [B01](01-benchmark.md), kiểm tra B02, sau đó làm B04a nếu thiếu thiết bị. Mốc tham chiếu là `ac19d5fc`. Kiểm tra lại HEAD ở mỗi phiên. Các bảng task trong file 01–07 là nguồn trạng thái hiện tại.

## Nhật ký mới nhất trước

Chèn một mục ngay dưới tiêu đề này khi kết thúc phiên hoặc chuyển task. Khi đã có nhật ký, ưu tiên mục mới nhất và đối chiếu mã thực tế.

### 2026-12-24 · O06 đa ngôn ngữ offline · model đã convert, chờ chuyển về PC

- User chọn M2M100 418M nhiều ngôn ngữ offline. Native private UI F9
  chọn source Windows/100 target M2M100 (vi mặc định), F10 kéo nhanh;
  Windows đã có en-US và zh-Hans-CN, OCR giả thực tế cả hai PASS. Không
  đổi/cài gói Windows; không tự nhận diện nguồn. Session software decode
  opt-in như cũ, không đồng thời Presentation, không capture riêng tư.
- Host chạy adapter Python riêng pipe UTF8, max input/output 32/64KiB,
  10s timeout dịch, OCR 3s; trả OCR gốc khi model thiếu/lỗi. CTranslate2
  4.9.4 + SentencePiece 0.2.3 repo-local CPU INT8; cache LRU 128 mục tối đa
  2 MiB RAM mỗi phiên, xóa khi hủy/đổi ngôn ngữ/chế độ, giữ số/URL/code
  /Unicode NFC/xuống dòng kiểm bằng 7/7 test. Không cloud inference/log text.
- Ứng viên model nguồn chính thức revision
  55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636 và weights 1.935.796.948 B
  SHA256 d907ea45e4e4b9db163382a6674f6218b3c59566fe06d77f4055c208b4e87ed1;
  Windows mạng CDN reset, nguồn public-only tải và convert trên máy tạm,
  đã xác minh đầy đủ MIT model card/sha. Archive INT8
  m2m100-418m-ct2-int8-55c2e61.zip 499.605.413 B SHA256
  8ab8f7e3d363e089ee13d67bc712f07baa48d14b8856add0af70d43244eddce5
  (không gồm raw weights). Đã lưu archive riêng nhưng chuyển về Windows
  thất bại connection; chưa có model local. Không tự retry hoặc đổi mạng.
- **Tiếp ngay khi có file ZIP local**: chạy bằng Python3.13 x64
  `app/ocr-worker/install_translation.py ZIP SHA256 build-ocr-translation/model`
  (đích chưa tồn tại), kiểm source+archive+files. Sau đó
  `benchmarks/ocr/test_translation_real.py --model build-ocr-translation/model
  --runtime build-ocr-translation/runtime --out build-ocr-translation/real-smoke.json`.
  Test host native với SCRCPY_TEST_OCR_WORKER, SCRCPY_TEST_OCR_IMAGE
  (test-hello.gray8), SCRCPY_TEST_OCR_IMAGE_ZH (test-hello-zh.gray8),
  SCRCPY_TRANSLATE_PYTHON/ SCRIPT/ RUNTIME/ MODEL đúng paths và
  SCRCPY_TEST_OCR_EXPECT_TRANSLATION=1; no real phone. Cập nhật trạng thái
  theo kết quả; O06 còn BLOCKED vì chưa test model thật trên Windows.
- Build `build-ocr-multilingual-native/app/scrcpy.exe` + same server hash;
  `build-ui-ocr-multilingual/scrcpy-dashboard.exe` + matched manager,
  worker `build-ocr-worker/scrcpy-ocr-worker.exe`. Launcher
  `desktop/run-dashboard.cmd` tự chọn bản mới, chỉ dùng model khi manifest
  đã có. App cũ giữ nguyên; đóng/mở lại thủ công, chọn Dùng bản native mới
  (Trình chiếu / OCR), Lưu profile và khởi tạo phiên software decode.
- Native 23/23, Qt5/5, worker EN/ZH, adapter7/7, OCR+translation-host
  no_model đúng; smoke launcher exit0, icon 10 cỡ. Không commit/push
  hoặc sửa ZIP M6; không xóa dependency/cache cũ hoặc file người dùng.
  Báo cáo [O01–O10](reports/O01-O10-local-ocr.md). Chưa nghiệm thu GPU,
  real-device, human bilingual/p95/soak; O08 thủ công đến khi có số liệu.

### 2026-12-24 · O01–O10 · OCR EN cục bộ thủ công, dịch BLOCKED

- HEAD 0f254fe + P/D và Fluent đã làm. O01 corpus 60 synthetic (40 dev/20
  holdout, bbox/text/reference). Worker C++/WinRT Windows.Media.Ocr en-US
  cài sẵn, source trong app/ocr-worker, build-ocr-worker exe local. Không
  Tesseract/model ONNX phù hợp/tokenizer dịch được cấu hình. Chưa tải gì.
- 54 cảnh EN (6 VI không hỗ trợ), OCR CER 0,412% / holdout 0,633%, 6/6 ảnh
  rỗng không chữ, giữ 22/25 token và cần review URL/mã. Fresh-process p95
  sau lượt đầu 65,39 ms, peak WS 16,09 MiB; không đo latency mirror hoặc
  dịch, không công bố độ chính xác bản dịch.
- Native app/src/ocr/{protocol,host,frame,result_window}.* + screen/CLI:
  OCR1 Gray8 pipe, giới hạn ảnh/reply/line, one active+latest,
  hủy/timeout/ID, frame software ROI 960x540 copy trong biên, không GPU
  transfer/ảnh tạm/telemetry text. Private Unicode UI, copy PC chỉ sau
  bấm nút, hủy khi bật Presentation. Giữ manual Alt+Shift+F10 kéo, Esc
  hủy, kết quả thiếu model hiện rõ. Không phát bản dịch giả.
- Thêm optional profile software_decode (người dùng phải tự bật/lưu/mở
  phiên mới, --hwdec=disabled, có thể tăng CPU), không tự đổi decoder.
  Không sửa profile đã lưu; dùng nút **Dùng bản native mới (Trình chiếu /
  OCR)**. Native release build-ocr-native/app/scrcpy.exe và worker build-ocr-worker
  riêng. Qt build-ui-ocr (bản cũ manager không ghi đè được); launcher đã
  ghép bản mới. Server cũ giữ byte-for-byte.
- Qt CTest 5/5, Rust 20/20 + Clippy, OCR worker/protocol/host/ROI/UI
  fixture đạt; native suite 23/23 đạt (bao gồm F10/Presentation). Không phone, không
  tải model, không media cá nhân, không commit/push hoặc đụng ZIP.
- **Trạng thái** O01, O03 DONE; O02/O04/O05/O07/O09/O10 VERIFY,
  O06 BLOCKED (local EN→VI model/tokenizer/quyền phân phối), O08 DEFERRED
  (giữ thủ công khi chưa đo chi phí thực). [Báo cáo O01–O10](reports/O01-O10-local-ocr.md).
- **Tiếp:** có model/rights thì đo dịch và xử lý format/cache; GPU staging
  bất đồng bộ và thử EN/video Android thật với dữ liệu tổng hợp, A/B p95,
  soak theo kế hoạch. Chưa phát hành.

### 2026-12-24 · D01–D08 · DONE D01–D07, VERIFY D08

- HEAD 0f254fe + working tree P01–P07/Fluent. Triển khai native Windows
  Presentation Mode trong app/src/presentation/{geometry,presentation}.*
  cùng screen.c/.h + options/CLI; hai SDL renderer độc lập software (editor
  và audience), giữ cửa sổ điều khiển gốc. Frame RGBA, mask đen đục cuối,
  nearest, revision, manual LIVE, cấp đen ngay, mất nguồn/geometry/đích
  bắt xác nhận lại. Phím Alt+Shift+F11 mở/thoát, F12 cùng modifier blackout.
- Rust/Qt profile boolean tùy chọn presentation + chặn ghi gốc, CLI chặn
  V4L2/camera/OTG/không video, giữ profile cũ. Thêm nút **Dùng bản native
  trình chiếu**, lưu profile mới; không sửa file profile người dùng.
- Native release mới build-presentation-native, đường cũ không relink
  được do Windows Permission denied; giữ nguyên. Copy đúng server sẵn có.
  Qt launcher build-ui-profiler + manager mới; swscale cục bộ sẵn có.
- Native suite 19/19 (fixture kiểm 149 lần present, 127 đen, 22 masked,
  4 chú thích, 0 pixel cấm, 20 open/close), Rust 20/20 + Clippy, Qt CTest
  5/5. Native --version exit 0; CLI presentation+raw recording exit 1,
  không tạo file. Test route input local qua real decoder + fake controller.
- [Báo cáo D01–D08](reports/D01-D08-presentation-mode.md). D08 còn capture
  DWM/app họp ảnh synthetic, nhiều DPI/USB/LAN/hardware reset, A/B p95 và
  kiểm CPU/RAM. Chưa nghiệm thu bảo mật cho nội dung thật. Không ghép
  replay gốc, không đụng Android/ZIP, không commit/push/release.

### 2026-12-24 · P01–P08 · DONE P01–P07, VERIFY P08

- HEAD 0f254fe. Giữ các thay đổi Fluent Light, icon WebP người dùng,
  bảy tùy chọn màn hình và tài liệu prompt 10/11 đang có; không làm 08/10/11.
- Đọc đường FPS native → metrics.json → NativeMetrics → get_metrics →
  Bridge → QML. Thêm capability profiler_v1, sampler Windows/ADB tùy
  chọn lease 4 giây, giới hạn một job/serial/manager, tuổi mẫu theo clock PC,
  hủy khi stop và nối tiếp độ mới/generation. Native, ADB server, codec,
  renderer, recording không đổi.
- Qt có tab **Hiệu năng**, lịch sử 900 mẫu/phiên, tối đa 8 phiên, 4 trục
  FPS/%/MiB/°C, giữ biểu đồ và CSV không ghi đè/serial/path. Tắt sampler
  vẫn giữ đường FPS cũ. Không xem/chụp màn hình điện thoại thật.
- Sửa lỗi nhấp nháy thẻ: trước đó full snapshot từ Bridge tạo lại model JS
  của GridView khi FPS hoặc streamingMs đổi. Giữ ListModel theo serial, chỉ
  đổi role hiển thị, không tạo lại delegate do metrics. Regression kiểm
  delegate/ảnh tồn tại qua snapshot, reorder, trạng thái, lọc.
- Bổ sung **Quản lý mẫu đã lưu → Xóa mẫu** có xác nhận theo path, bảo vệ
  preset có sẵn, profile bên ngoài/đang chọn/được manager giữ, kiểm tra
  directory/file canonical + link, chặn xóa khi còn app Windows khác.
  Không sửa/xóa profile người dùng khi test; test chỉ trên thư mục tạm.
- Rust 19/19, Clippy sạch; CTest 5/5 và QtTest 27/27 (assertion tạo hardlink
  chưa chạy được do Win32 access denied). Hai lượt smoke 2 peer synthetic
  xác minh ADB treo không chặn stop và 5 snapshot của peer còn lại, FPS 0
  hợp lệ. Chi tiết: [P01–P08](reports/P01-P08-performance-profiler.md).
- **Tiếp:** P08 kiểm USB & LAN thật, camera/đối chiếu frame A/B, 30 phút
  và memory plateau, CPU/RAM cùng PID, khác model Android/permission;
  không suy diễn ngưỡng p95 <5% từ fixture. Không commit, push hoặc repack ZIP.
- Bản chạy mới build-ui-profiler có manager ghép cùng; launcher
  desktop/run-dashboard.cmd, thêm demo để chạy không thiết bị.

### 2026-12-23 · Prompt 07: X07 Replay 30 giây, nguyên mẫu offline

- Chọn riêng X07. Từ repo: `experiments\replay\run.cmd demo` (build nếu cần bằng `experiments\replay\build.cmd release`). Replay thử dùng file tổng hợp, không tự ghi màn hình/bật ADB; không thay sản phẩm, dashboard, gói M6 hoặc nhánh thử khác.
- Ring C11/FFmpeg giới hạn byte và tuổi, IDR đóng GOP, audio cùng gốc thời gian, reset epoch. Debug/Release và smoke qua: 180/180 frame từ nguồn 36 giây, dài 29,999 s; 256 KiB chỉ giữ 3,999 s nhưng không vượt ngân sách; A/V lệch thêm tối đa 0,333 ms trong fixture; đổi epoch 48/48. Sửa hai lỗi lúc thử: không giữ frame vượt thời điểm trigger và không áp lại AAC encoder priming lên clip đã cắt.
- [Báo cáo/đối chứng](reports/X07-offline-replay.md), [lệnh thử](../experiments/replay/README.md). X07 **VERIFY**: nguyên mẫu khả dụng; hoãn tích hợp native cho đến khi đo p95 và A/V trên phần cứng có duyệt. Không cam kết độ trễ từ số liệu demux-only; M1/M2/M6 chưa nghiệm thu, không commit/push.

### 2026-12-23 · Prompt 06: gói portable thử cục bộ, quyết định NO-GO

- R01/R03 có CI riêng cho PR, tách lab phần cứng; chưa chạy CI hosted. R02 đạt 17/17 native, 49/49 JUnit, 8/8 controller và 8/8 tương thích. 8/8 Rust, 4/4 Qt và 52/52 fixture Python. R04/R05 có sampler và lịch A/B/F gắn hash; không chạy ma trận dài hay dùng điện thoại.
- R06: `release/local/out/scrcpy-win64-5.2-local-candidate.zip`, SHA-256 `e308b46ba578464faf9252a52bde2602e2af8545e6b21f52f3f0dd6a41e76834`, 470 file, đóng lại cùng đầu vào khớp hash. Cặp CLI/server **mới R02**, manager remap đường dẫn nguồn, Qt M5. CLI/ADB/manager/dashboard demo hoạt động sau khi giải nén ngoài repo với PATH Windows tối thiểu.
- R07/R08: 5 MKV trên peer tổng hợp, 12/12 khung mỗi bản; 2 take không trùng, backup/restore profile byte-identical, xác nhận đường dẫn server ứng viên và stock. R09 **chưa phát hành**: thiếu máy sạch, rà soát notice/nguồn trước phân phối, A/B/F trên phần cứng, chạy 24–72 h và CI đa nền tảng. Không cài/ký/tag/push. [Báo cáo tổng](reports/R01-R09-local-candidate.md), [biên bản khôi phục](reports/R07-R08-rollback-smoke.md). Không chuyển sang prompt 07 khi chưa giao.

### 2026-12-23 · Prompt 05: Dashboard Qt/QML, dùng cửa sổ SDL riêng

- U01–U04/U11 đã build và xác minh cục bộ trên Windows. Chạy từ gốc repo bằng `desktop\run-dashboard.cmd demo` (không cần điện thoại) hoặc `desktop\run-dashboard.cmd` để liệt kê thiết bị; chỉ bấm **Mở phiên SDL** mới mở phiên. Cấu hình không ghi đè profile đang chạy; đóng dashboard có xác nhận nếu đang chạy/ghi, sau đó đợi manager đóng. Không đổi đường CLI standalone.
- CTest 4/4 (bridge, profile, QML và entrypoint thực với Rust manager thật + peer mẫu). Đường media synthetic kiểm tra codec H.264 dù yêu cầu HEVC, FPS đo 2,00 → 0 → null khi dừng; 17/17 native, 8/8 Rust, Clippy đạt. Hai native/manager release mới cô lập với bản native cũ; M4 không thay đổi giao thức.
- [Báo cáo, ảnh UI và giới hạn](reports/U01-U11-qt-dashboard.md), [hướng dẫn](../desktop/README.md). Không truy cập điện thoại, không commit/push, không chuyển sang 06. U05–U10 hoãn vì không chọn nhúng; chưa đo p95/RAM/GPU trên điện thoại so với CLI nên M5 chưa nghiệm thu phần cứng. Nếu cần, đối chứng ngắn cùng cấu hình + clip mẫu khi được đồng ý.

### 2026-12-23 · Prompt 04: thích ứng bitrate qua ADB, giữ nguyên mặc định

- Đã thêm `--adaptive-bit-rate=observe|apply` cho cặp Windows/Android; build trong `build-streaming-release/app`, không ghi đè binary M1–M3. `observe` chỉ báo quyết định, `apply` đổi bitrate trên luồng encoder và có đường lùi về bitrate cố định. Không thay wire format hoặc thêm feedback; hoạt động với `--no-control`. Không mở điện thoại, thay cấu hình mạng, commit/push hay chuyển sang 05.
- 17/17 test native, 8/8 kịch bản Java mới và 45/45 JUnit cũ, 14/14 Python, 8/8 kiểm tra argv từ CLI thật qua ADB giả tới hai bản Options. Phân tích lại USB đã có: 501/524 cửa sổ ổn định, 23 chưa rõ; replay trực tiếp controller với 44.470 packet, 0 lần đề xuất đổi ở cả hai giả định keyframe. Không suy ra cải thiện Wi-Fi từ USB.
- T02/T03 DONE cục bộ; T01/T04/T06/T07 VERIFY; T05 không áp dụng, T08–T12 hoãn. [Báo cáo](reports/T01-T12-adaptive-adb.md), [cách chạy](../benchmarks/network/README.md). Còn phép thử ngắn observe trên LAN có kiểm soát, rồi chỉ chạy ma trận Wi-Fi/dự phòng encoder khi phù hợp. M1/M2/M3/M4 vẫn chưa nghiệm thu toàn bộ.

### 2026-12-23 · Prompt 03: quản lý phiên Rust, không ghi màn hình điện thoại

- S01–S07: hợp đồng JSONL + fixtures, ADB theo serial, profile có backup, start/stop/retry, mã thoát, generation, dừng mềm và tên bản ghi mới; xây dựng độc lập trước khi M1 nghiệm thu theo yêu cầu. Manager release và client Windows release mới: `engine/target/release/scrcpy-session.exe`, `build-session-release/app/scrcpy.exe`. Không thay client/server B07 hay release M2.
- 7/7 Rust, 17/17 Meson, fmt/clippy, 20 disconnect trên 4 peer giả và hai MKV native (12/12 frame khớp từng tệp). Một lần list thật qua manager nhận 1 thiết bị được cấp quyền. Không xem/ghi màn hình, không dùng thời gian điện thoại cho stress. [Lệnh, thông số và giới hạn](reports/S01-S09-session-manager.md).
- S08 VERIFY: thiếu thử nhiều máy thật/20 rút cáp, hồi quy M1; S09 VERIFY: chờ lượt CI Windows/Linux, không tự push để kích hoạt. Nếu muốn tiếp tục kiểm chứng vật lý, chỉ thử một phiên ngắn trên clip riêng với stop khi đang ghi trước; không sang prompt 04 nếu chưa giao.

### 2026-12-23 · Prompt 02: 4 probe USB ngắn, đã nhả máy 14:23

- [Báo cáo M2 trên thiết bị](reports/V01-V08-usb-quick.md): 3 profile V01 thật + software C, 13 giây mỗi ca. Cả bốn decode đúng 864×1920; hơn 3.300 PTS khớp, không mất. Mỗi ca có một lần ghi cuối sau EOF, kiểm tra riêng từng trace; cap 120 không đạt 120 FPS trong mẫu ngắn.
- Sửa báo cáo kích thước bởi texture HEVC rộng 896 nhưng frame thật rộng 864; bắt buộc chứng minh lỗi kết thúc nếu probe có lỗi ghi. 55/55 + 20/20 test PC. Không chạy test dài, không dùng lại điện thoại. M1/M2 chưa nghiệm thu, V04/V06/V07 không có bằng chứng để đổi.

### 2026-12-23 · B07 USB A: 5/5 cặp v3 đạt overhead; nhả máy lúc 14:19

- [Kết quả đã xác minh](reports/B07-usb-v3-5pairs.md): đạt 10/10 lượt, p95 trung vị OFF/ON 22,251/22,376 ms; tăng 0,56% theo tỷ số trung vị, 1,14% theo chênh lệch cặp, dưới 3%. Không ghép với dữ liệu cũ. Endpoint/tunnel đã đóng, không còn scrcpy hay phép đo thiết bị đang chạy.
- Đã hoàn tất riêng overhead của ca A. M1/M2 chưa nghiệm thu. Không đổi hàng đợi hay đường GPU. Người dùng muốn lần sau ưu tiên kiểm tra ngắn; không tự bắt đầu ma trận dài mới.

### 2026-12-23 · B07: probe USB 13 s v3 đạt; đã nhả điện thoại

- [Kiểm tra end/settled và PTS](reports/B07-usb-split-overhead.md): PC 4.628 mốc, Android 3.093, đều 0 mất/lỗi, khớp 771/771 packet kể cả PTS và bytes gói cuối. Exit 0, tunnel đóng, 0 scrcpy còn lại. Chỉ dùng một probe; **chưa bắt đầu 5 cặp v3**. B07/M1 tiếp tục BLOCKED, không tự chạy lại theo duyệt 13 giây.

### 2026-12-23 · B07 USB thử lại, giải phóng máy sau lượt 3

- [Kết quả và SHA-256](reports/B07-usb-split-overhead.md). Cùng client 7cfe… / server 9bf7…, 1 cặp hợp lệ; p95 OFF/ON 21,861/21,999 ms. Lượt 3 không mất mốc và có đủ footer, nhưng không nối được lần ghi thành công cuối vào PC trước một lỗi ghi cuối; giữ nguyên quy tắc và loại lượt. Không ghép với lần đo trước.
- Máy đã nhả (~13:45 UTC+7). Chuẩn bị fixture đứng yên trước khi đóng và kiểm tra marker; test PC đạt. Chưa chạy probe của bộ đo mới hay smoke M2 trên máy thật. Chưa nghiệm thu B07/M1/M2, chưa có bằng chứng cho V04/V06/V07. Không commit/push.

### 2026-12-23 · Prompt 02 · triển khai độc lập trên PC trong khi hoãn B07

- V01/V02/V03/V05/V08: **VERIFY**; [thay đổi, lệnh, số liệu và giới hạn](reports/V01-V08-native-host.md). 3 profile được CLI thật chấp nhận; thêm log phân đoạn encoder, kích thước frame thật, probe decoder tùy chọn (mặc định tắt). Fixture đi qua decoder, SDL software, event loop và recorder thật, không dùng điện thoại.
- Test Windows 17/17 Meson; test native lặp thêm 5/5; 101 test Python; server Android build/D8 và 45/45 JUnit; MP4 H.264 12/12 frame khớp SHA-256 sau decode. V04/V06/V07 vẫn BLOCKED; không thay thuật toán bỏ packet, D3D11 copy hay mặc định encoder. Không commit/push.
- Build M2 tại `build-native-probe` / `build-native-release`, không ghi đè binary B07. B07 vẫn hoãn; không tự chạy ADB/USB/LAN. Khi được duyệt dùng điện thoại lại, dùng đúng cặp client/server của báo cáo B07, hoàn thành M1 rồi A/B từng biến. Chưa có số liệu để kết luận giảm p95 trên thiết bị.

### 2026-12-23 · B07: đã thử ma trận overhead USB, dừng ở lượt 3

- [Báo cáo phép thử đầy đủ](reports/B07-usb-overhead-incomplete.md):
  lượt 1 OFF và 2 ON đạt, p95 present 23,035 và 22,562 ms. Lượt 3 có
  35.516 dòng Android nhưng thiếu footer hợp lệ, dù client thoát bình thường.
  Bộ chạy tự dừng và giải phóng điện thoại. Không nghiệm thu B07 hay M1.
- Xác minh ngoại tuyến với `benchmarks/report/overhead_ab.py` (exit 2 vì thiếu
  cặp) và `benchmarks/report/diagnose_ab.py` (exit 0; 6.216 PTS động khớp
  ở lượt ON hợp lệ). [LAN](../benchmarks/fixture/LAN.md) mới kiểm thử giả lập.
  B05/B06 vẫn có bằng chứng chức năng; không lấy một cặp sạch làm đường chuẩn.
- Sau phép đo đã sửa bộ đọc và cô lập pipe log trong benchmark ở cả OFF/ON
  (`split-stdio-v2`), dựng lại release; [SHA-256, test và giới hạn](reports/B07-usb-overhead-incomplete.md#quyết-định).
  Không đụng đến điện thoại sau khi lượt 3 dừng. Lần kế tiếp cần 5 cặp mới
  đồng nhất; không ghép dữ liệu cũ/mới. Không commit/push.

### 2026-12-23 · B05/B06 DONE trên thiết bị USB, chưa qua M1

- Chỉ dùng **1/2 probe ngắn** được phép: client/server bản EOF tạo hai
  footer hợp lệ (4.664/3.123 sự kiện; 0 mất ở cả hai), không watchdog kill.
  777/777 PTS host ghép 1:1, 1 PTS Android dư ở đuôi; lỗi ghi socket
  cuối lúc đóng được tách riêng. [Kết quả, SHA và cách tái hiện](reports/B05-usb-paired-pilot.md#probe-eof-đạt-b05b06).
- Điện thoại đã nhả; không chạy probe thứ hai. Không nghiệm thu M1 từ
  đoạn clip ngắn. Cần được dùng điện thoại khoảng 27–30 phút cho phần
  USB B07 5 cặp OFF/ON rồi đánh giá điều kiện A/B USB/LAN, chất lượng và
  camera nếu có trước khi mở prompt 02. Không commit/push.

### 2026-12-23 · B05/B06: xác định watchdog dừng server, đã sửa và build

- [Probe USB 13 giây](reports/B05-usb-paired-pilot.md) trên server SPSC ghi
  được 4.652 mốc Windows (0 mất); 830 cặp Android cho mỗi chặng dequeue và
  ghi, 0 cặp thiếu trong phần đã nhận. 775/775 PTS phía PC khớp; 55 PTS chỉ
  có ở Android đều sau PTS cuối của PC. Có marker `host_killing_server`,
  thiếu footer Android. Chưa đủ để suy ra số sự kiện Android thực sự mất.
- Thay đổi sau probe: chỉ khi bật đo Android và không điều khiển, server
  theo dõi **EOF** trên chiều đọc vốn không dùng của socket video. Timeout,
  dữ liệu lạ và lỗi chưa xác định không được coi là EOF. Trên đường này,
  tiếp tục join/flush khi shutdown socket gặp lỗi. Client vẫn dùng 1 s
  như cũ nếu không bật đo Android; trường hợp opt-in chờ tối đa 5 s.
  Không gửi thêm byte giao thức, không mở cổng hay bật quyền điều khiển.
- **Bản mới chưa đo trên Android:** host release
  `c6f746ac13f1307fa3964fbbd1ae95fb531efd429325dbd5525ca661498a9765`;
  server
  `9bf74e18a386ad9e1b96275b339c86d6c99350de817bb09cb0cb9e9641ecba86`.
  Native 16/16; 4 tình huống watcher JDK/loopback; capture runner 13/13.
  Đã nhả điện thoại ngay sau lượt đã duyệt. Chờ một probe ngắn có footer
  thật trước khi dùng điện thoại cho bộ đo dài. B05/B06 vẫn VERIFY, M1
  chưa đạt; không thực hiện V01–V08.

### 2026-12-23 · B05/B06: lượt đo ghép đầu tiên, bộ đo sẵn sàng kiểm tra lại

- [Báo cáo máy thật, 1×150 s](reports/B05-usb-paired-pilot.md): đã nhận dữ
  liệu từ đúng MediaCodec trên Android và SDL/D3D11VA trên Windows. Thu 53.366
  mốc host (0 mất), 35.603 mốc Android và 8.882 PTS ghép duy nhất. Android
  chưa có footer; giữ nguyên raw file và không tính là phép đo qua M1.
- Cô lập lỗi của bộ đệm Android bằng fixture ép chồng producer/writer: bản
  có khóa mất 9.418/196.672 mẫu dù còn chỗ. Hàng đợi một producer/một
  consumer mới giữ đủ 590.016 mẫu qua ba lượt. Đây là phép thử **fixture**,
  không suy ra số mẫu đã mất trên điện thoại. Build server mới SHA-256
  `533e096f99056b588b6bb6dff999505c03a18e632478a20203cb469990e4482c`;
  45/45 test JUnit server đạt. Đã thêm tín hiệu hình ảnh chỉ sau giây 150
  để chẩn đoán shutdown khi nguồn đứng hình.
- B07: observer độc lập `--present-samples` dùng y hệt ở cả nhánh OFF/ON.
  Xem [cách đo](../benchmarks/present/README.md) và [driver](../benchmarks/fixture/README.md).
  Release LTO mới `a5c2fd0497601e14b68d6ea06f364ce028a1c1d8bf0a0eb997c9150fb923df25`.
  Native 16/16; Python fixture 35/35, present 9/9, report 15/15, collector
  7/7; kiểm tra trình phát bằng Node đạt. Chưa có 5 cặp OFF/ON trên thiết bị.
  Không bắt đầu V01–V08, không đổi thuật toán video mặc định.

### 2026-12-23 · B05/B06: đã build server Android từ source

- Sau khi người dùng duyệt văn bản 16/01/2019 cho hai gói, đã cài
  Android SDK Platform **37.2 revision 2**, Build Tools **37.0.0**
  bằng CLI chính thức vào `%LOCALAPPDATA%\Android\Sdk`.
  Không cài emulator, không đổi PATH hệ thống.
- AIDL → javac (JDK 21) → D8 đã build được server 5.2 từ working tree.
  Artifact 107.630 byte, SHA-256
  `934c9b095b39f1bdfb03491236f3c3670ed99700d4fd95fa9205cdd6e604d533`;
  mở ZIP xác minh có một `classes.dex` 239.536 byte với SurfaceEncoder,
  VideoTelemetry và StreamPacketWriter. Đây là kiểm tra build chứ chưa
  chứng minh đã chạy MediaCodec hay ghép PTS trên Android thật.
- Preflight chỉ đọc phát hiện một phiên scrcpy khác đang hoạt động và đã
  dừng **trước** khi truy cập điện thoại. Không tắt phiên của người dùng.
  B05/B06 giữ VERIFY; các phép thử âm thanh vẫn ngoài phạm vi.

### 2026-12-23 · Chuẩn bị build server và phép đo ghép

- Máy Windows đã cài **Android SDK Command Line Tools 24.0** tại
  `%LOCALAPPDATA%\Android\Sdk\cmdline-tools\latest`, dùng JDK 21 có sẵn.
  ZIP chính thức được đối chiếu kích thước và checksum trong danh mục Google;
  SHA-256 cục bộ `38b020bc7228564ced7ca5657410569f2528e1a64d4987d9a3eb5ca19c2fdf4a`.
  Không cài Android Studio, emulator hay đổi PATH hệ thống.
- Tại thời điểm chuẩn bị, chưa cài được Platform 37.2/Build Tools 37.0.0:
  cả hai manifest Google repository2-3/4 gắn hai package với
  `android-sdk-license` ngày 16/01/2019, khác văn bản 28/04/2026 trên trang tải
  CLI. Không ghi đè file license hoặc tự động chấp thuận một bản khác. Sau
  khi CLI unpack còn ~3,57 GiB trên C:.
- Công cụ `benchmarks/fixture/run_host_video.py` đã có mode
  `--source-server-sha256` cho phép đo USB host+Android cùng phiên từ server
  tự build, kiểm hai footer, không lưu raw console. 24/24 test fixture Python
  và 7/7 test collector đạt. Đây là kết quả kiểm công cụ, chưa phải xác minh
  B05/B06 trên điện thoại. Không sử dụng điện thoại ở bước chuẩn bị này.

### 2026-12-23 · USB video-only 5×150 s và sửa bộ đo B04

- Đã hoàn tất [5 phiên USB trên điện thoại thật](reports/B07-usb-host-video-only.md)
  với cùng binary release có telemetry cũ, server stock 5.2, chỉ phát clip
  tổng hợp. Tất cả exit 0; **chỉ lượt 4** có đúng 0 mốc mất: 58,70 FPS,
  p95 khoảng present 23,368 ms, p95 packet nhận → SDL present trả về 1,447 ms,
  không là độ trễ pixel. Bốn lượt còn lại mỗi lượt mất đúng một **sự kiện
  instrumentation**, không khẳng định mất frame video. Không có trung vị 5
  lượt đạt chuẩn. JSON và lệnh tái hiện trong báo cáo. Đã nhả điện thoại.
- Sửa **riêng hàng đợi telemetry tùy chọn** (`app/src/telemetry.c/.h`,
  `app/tests/test_telemetry.c`). Trước đây producer có thể bỏ mốc nếu writer
  giữ khóa dù còn chỗ. Hàng đợi mới đặt chỗ bằng CAS hữu hạn, writer chỉ đọc
  slot đã công bố; khi đầy hoặc hết số lần thử vẫn đếm mất mẫu. Không đổi
  thuật toán render/decode, mặc định ứng dụng, schema hay ngưỡng nghiệm thu.
  Fixture 4 producer, 100 × 1.024 mẫu trên CPU 12 luồng: giới hạn thử
  16/64/128 mất 936/54/0 ở debug và 300/0/0 ở build GCC -O2. Bản cuối chọn
  128; không suy ra từ fixture rằng USB thật sẽ luôn không mất mẫu.
- Xác minh mã cuối: build Meson debug, focused `test_telemetry` lặp 30/30
  đạt (30.720 mẫu stress), suite debug 15/15 đạt. Kiểm tra Python fixture
  17/17, preflight 8/8, collector Android 7/7, report 10/10; controller
  JS chạy mock đạt. Sau khi xong 5 phiên đã build lại release LTO exit 0,
  `build-perf/app/scrcpy.exe --version` báo 5.2, SHA-256
  `f65fd01491c85abef4ac7652dc8ea6e043a9165edfbb488e6caa8f59bc5ec276`.
  Binary mới này **chưa** được đo lại trên điện thoại. Không giữ các tiến trình thử hoặc tunnel sau khi đo;
  không dừng dịch vụ hay xóa dữ liệu người dùng.
- **Trạng thái:** B01, B02, B03 (video-only), B04, B09 DONE; B05/B06 VERIFY;
  B07/B08 BLOCKED; M1 chưa đạt, V01–V08 vẫn BLOCKED. Windows và máy cloud
  riêng chưa có SDK 37.2, Build Tools 37.0.0 hoặc license có sẵn. Windows có
  JDK 21, ổ C còn ~4,13 GiB sau thử nghiệm. Bước tiếp theo: người dùng chọn
  các package qua [SDK Manager](../benchmarks/android/README.md), tự xem và
  chấp nhận license hoặc chỉ đúng thư mục SDK sẵn có; sau đó build và đo thật
  Android + host, đo overhead bật/tắt độc lập với p95, rồi mới xét M1 và 02.
  Không cài SDK, không tự duyệt license, không thu trace GPU toàn hệ thống,
  không claim kết quả camera/độ trễ vật lý.

### 2026-12-23 · B03 · DONE trong phạm vi video-only đã duyệt

- Người dùng cho phép bỏ phụ thuộc âm thanh để thực hiện M1 rồi M2 video-only; audio/đồng bộ A/V ngoài phạm vi hiện tại. Không thay chức năng audio/mặc định ứng dụng, không hạ các tiêu chí đo video.
- Nghiệm thu B03 theo phạm vi mới dựa vào **phép thử đã chạy**: bản 5.2 sạch liệt kê encoder exit 0, phiên USB video-only exit 0 có D3D11VA 864×1920 và hình; bản B04 cùng cấu hình exit 0, 2.924 sự kiện không mất. Xem [báo cáo B03](reports/B03-usb-video-smoke.md). Ca A có audio ban đầu exit 1 vì Windows không có playback endpoint hoạt động vẫn là kết quả lịch sử, không phải kết quả pass.
- Không có phép đo mới ở lần cập nhật tài liệu này. B05/B06 vẫn VERIFY (server Android đã sửa chưa được kiểm chứng trên thiết bị); B07 và B08 vẫn BLOCKED do thiếu telemetry Android/ma trận và phép đo camera ngoài. M1 chưa đạt, V01–V08 vẫn BLOCKED. Không triển khai tối ưu video trước khi có đủ số liệu.
- **Tiếp:** hoàn tất SDK/build và xác minh B05/B06 thật, chạy ma trận video-only B07 (A–G với G chỉ ghi video) và đo camera B08 nếu có thiết bị. Ghi nguyên các số liệu còn thiếu.

### 2026-12-23 · B01–B09 · Chưa nghiệm thu M1

- **DONE B01/B02/B04/B09.** Baseline sạch 5.2: debug 13/13, release LTO OK. Working tree: debug 15/15, release LTO OK. B04 JSONL được kiểm tra bằng trace thật khi chạy video-only; 10/10 test Python report và 7/7 collector đạt. Các bài test host chạy trên Windows x64/UCRT64. Chạy `meson test -C build-debug --print-errorlogs`, `meson compile -C build-perf`, `python -B -m unittest discover -s benchmarks/report -v`, `python -B -m unittest discover -s benchmarks/android -v`. Cả hai lần `git diff --check` (working tree và staged) sạch. Không commit/push.
- **BLOCKED B03/B07/B08.** Bản gốc liệt kê encoder thành công, nhưng ca A dừng do Windows 0 playback endpoint active. Soi video-only trên đường USB có D3D11VA và ảnh ra; ghi riêng [báo cáo B03](reports/B03-usb-video-smoke.md) và [JSON tổng hợp](../benchmarks/baseline/B03-usb-video-only-smoke.json). Không gọi probe 8 giây là baseline, không coi thời gian gọi present là độ trễ pixel/thiết bị. Không chạy ma trận 5 lần, đo camera hoặc tự thay đổi thiết bị âm thanh.
- **VERIFY B05/B06.** `--telemetry-android` là cờ bổ sung, mặc định tắt. Chỉ đo thời gian Android khi dùng đúng server build từ source. Fixture Java trên JDK 21 kiểm tra 7 kịch bản, gồm byte packet, lỗi ghi và session thay đổi; test writer → collector → report đạt trên dữ liệu fixture. Chưa build APK thay đổi và chưa chạy telemetry Android trên máy thật vì thiếu SDK; hướng dẫn thực thi trong [benchmarks/android](../benchmarks/android/README.md).
- **Tiếp:** chọn một output thực sự phát tiếng ở Windows; cấu hình Android SDK 37.2 + Build Tools 37.0.0 đã được người dùng chấp nhận giấy phép. Sau đó chạy lại B03 / build & xác minh B05/B06, rồi B07/B08. Không có A/B/overhead hoặc bảng xếp hạng điểm nghẽn đủ chuẩn: V01–V08 vẫn BLOCKED; không thay thuật toán native.
- Khi kết thúc: không còn client benchmark hay server JAR của phiên thử trên Android; không đụng vào phiên scrcpy khác. Clip kiểm thử trong thư mục Movies riêng được giữ lại để tái hiện; không lưu ảnh/tiếng cá nhân hoặc serial.

### 2026-12-23 · B01/B02 và B04a–d · đo trước, chưa tối ưu

- Được giao thực hiện 01, sau đó chỉ tiếp tục 02 nếu đủ M1. Giữ nguyên HEAD `ac19d5fc`, mặc định không bật đo, không thay thuật toán decoder hay nội dung packet.
- B01 DONE: [kiểm kê máy](../benchmarks/environment.md), Intel UHD 630, Xiaomi Android 17 qua USB, màn hình PC 119 Hz. Thiếu kiểm chứng cáp/cổng, điều kiện LAN và thiết bị thứ hai. B02 đang dựng baseline Windows với đúng server 5.2 đã đối chiếu SHA-256; không dùng scrcpy 5.1 thay binary cần đo.
- B04a/d: hàng đợi telemetry có giới hạn, luồng ghi JSONL riêng, đếm mẫu mất, báo lỗi I/O và chờ ghi hết khi đóng. B04b: `--telemetry=FILE` tùy chọn. B04c: đo trước khi gộp config, lúc enqueue/dequeue, decode, nhận/thay frame trong bộ đệm hiển thị và present thành công; giữ đúng epoch của frame qua resize/pause. Xem [cách chạy](../doc/video.md).
- Công cụ [phân tích cục bộ](../benchmarks/report/README.md) có fixture riêng cho PTS trùng/thiếu, epoch, mẫu rỗng và p95. Đây chưa phải số đo điện thoại. Bảng 02 tiếp tục giữ chặn cho đến khi M1 có số liệu.

### 2026-12-23 · V01–V08 · BLOCKED: chưa có đường chuẩn M1

- Nhánh `master`, HEAD `ac19d5fc` (scrcpy 5.2). Trước khi làm, `git diff --stat` và `git diff --cached --stat` trống; `docs/` và `prompt/` đã có sẵn ngoài Git.
- Đã đối chiếu [M1](README.md), [B01–B09](01-benchmark.md) và [bảng phụ thuộc V01–V08](02-native-video.md). M1 còn “Chưa đo”, B01–B09 đều TODO; trong checkout không có `benchmarks/`, `docs/reports/`, `build-debug/` hay `build-perf/`.
- V01/V03/V05/V06 chờ M1; V02/V08 chờ V01, V04 chờ V03 và bằng chứng tồn đọng, V07 chờ kết quả đo GPU của V06. Không có task độc lập. Chỉ cập nhật trạng thái và bàn giao; giữ nguyên CLI, encoder, decoder, renderer, recorder và đường dự phòng 5.2. Không có thay đổi cần tắt.
- Chưa đo p95, chất lượng hình hoặc chi phí GPU; chưa chạy build, test, đo xoay màn hình, ghi hình hoặc so sánh phần cứng/software. Không đánh dấu DONE hoặc suy ra lợi ích hiệu năng.
- **Gỡ chặn:** đối chiếu báo cáo M1 nếu đã có ở nơi khác, hoặc giao riêng [prompt 01](../prompt/01-benchmark.prompt.md). Khi M1 đạt tiêu chí và có bảng xếp hạng điểm nghẽn theo cấu hình thật, chạy lại prompt 02, bắt đầu từ V01; chỉ mở nhánh thử nghiệm phù hợp với số liệu.

### Mẫu — YYYY-MM-DD · ID · trạng thái

- HEAD, nhánh, thay đổi có sẵn cần giữ
- Phần đã làm, file và hàm thay đổi
- Lệnh đã chạy, exit code, số test và liên kết báo cáo
- Chưa kiểm tra, lý do, cách tái hiện hoặc gỡ vướng
- Hành động cụ thể tiếp theo, ID và test cần chạy
