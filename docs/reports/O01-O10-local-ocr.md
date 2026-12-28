# O01–O10 · OCR cục bộ Windows / adapter dịch (thủ công thử nghiệm)

[Chỉ mục](../README.md) · [Kế hoạch](../11-ocr-translation.md) ·
[Mẫu báo cáo](../08-report-template.md) · [Bàn giao](../HANDOFF.md)

## Phạm vi và môi trường

24/12/2026, HEAD 0f254fe + working tree Fluent, P01–P07, D01–D07.
Windows x64, SDL 3.4.22/FFmpeg 9.1 UCRT64/GCC16.2, Qt6.12.1; worker
MSVC 19.44 và SDK 10.0.26100.0, Windows.Media.Ocr en-US sẵn có.
Tesseract không tìm thấy trong PATH/thư mục cài chuẩn; onnxruntime có
runtime nhưng không có model OCR/dịch và tokenizer tương thích được
cấu hình. Không tự cài/tải model, không dùng dịch vụ trực tuyến.
Không gửi ảnh/văn bản ra ngoài, không mở/đọc màn hình điện thoại, không
quay video/thu âm thật. Không sửa ZIP, không commit/push/release.

O01: generator tạo 60 ảnh tổng hợp (40 dev, 20 holdout), 10 nhóm gồm
chữ sáng/tối, font nhỏ, dấu Tiếng Việt, số tiền, mã/URL, nút, nhiều dòng,
icon, ảnh không chữ. Manifest bbox, source/NFC, bản dịch tham chiếu tự
soạn (chưa có người đánh giá song ngữ), token giữ nguyên. Không chuyển
file font Windows. Tệp phát sinh ở build-ocr-corpus/ (<1 MiB, ignored).

O02: thử ứng viên hệ điều hành WinRT OCR en-US đang cài, không phân phối
lại tài nguyên model hệ điều hành. Phiên bản model riêng không được API
công bố. Chưa so được đối thủ Tesseract/ONNX model do thiếu engine/model,
chưa lựa chọn model dịch chính thức hoặc xác nhận quyền phân phối.
Worker chỉ được chọn cho bản OCR thủ công local, không kết luận model
dịch hoàn chỉnh. Worker /MD dùng runtime MSVC đã có trên máy; chưa review
quyền phân phối runtime, không đóng gói portable mới.

## Khả năng tái hiện

| Task | Lệnh | Exit | Kết quả |
|---|---|---:|---|
| O01 | `python benchmarks/ocr/generate_corpus.py` | 0 | 60 PNG + manifest |
| O01/O02 | `python benchmarks/ocr/evaluate_worker.py --worker build-ocr-worker/scrcpy-ocr-worker.exe --corpus build-ocr-corpus --out build-ocr-corpus/evaluation-final.json` | 0 | 54 cảnh EN đo thực; 6 VI ngoài phạm vi |
| O01/O02 | evaluator unit tests | 0 | 3/3 |
| O02/O03 | `cmake -S app/ocr-worker -B build-ocr-worker -G "Visual Studio 17 2022" -A x64 -DCMAKE_SYSTEM_VERSION=10.0.26100.0`; `cmake --build build-ocr-worker --config Release` | 0 | worker Release |
| O02/O03/O05 | `build-ocr-worker\scrcpy-ocr-worker.exe --probe`; `python app/ocr-worker/test_worker.py build-ocr-worker/scrcpy-ocr-worker.exe --text-smoke` | 0 | nhận dạng en-US có thật; blank, malformed, fixture timeout/exit; 0,994 s; lặp cuối 1,867 s |
| O03/O04/O07 | `test_ocr_protocol`, `test_ocr_host`, `test_ocr_frame`, `test_ocr_result_window` | 0 | header/limits/stale, owned process timeout/cancel, ROI, Unicode/clear; không đọc clipboard thật |
| O04/O09 | `$env:SCRCPY_TEST_OCR_WORKER=(Resolve-Path build-ocr-worker/scrcpy-ocr-worker.exe).Path; meson test -C build-debug --print-errorlogs --num-processes 3` | 0 | 23/23 native, 0 lỗi |
| O07/O10 | Rust workspace test/Clippy/Release manager | 0 | 20/20; Clippy sạch |
| O07/O10 | `ctest --test-dir build-ui-ocr --output-on-failure --no-tests=error` | 0 | 5/5, 15,03 s |
| O10 | `meson setup build-ocr-native --buildtype=release -Dcompile_server=false -Dportable=true`; `meson compile -C build-ocr-native -j 5` | 0 | native Release; server hash giữ nguyên |
| O10 | native `--version`; `--ocr-worker=relative.exe` | 0/1 | path tương đối bị từ chối trước ADB |

Môi trường build dùng đúng toolchain đã cài, không cài runtime/mô hình.
Không can thiệp trình đang chạy. Qt stage manager trong build-ui-profiler
bị Windows chặn ghi đè; build riêng build-ui-ocr giữ lại bản trước.

Worker final SHA-256
8d6416db87f363c1e323297df68acbe60e5aea57a73bc6231ff41e1097075177.
Nguồn worker/cách dùng: [app/ocr-worker](../../app/ocr-worker/README.md);
[cách tạo corpus, đo CER](../../benchmarks/ocr/README.md).

## Kết quả OCR thật trên corpus tổng hợp

NFC CER = tổng edit distance / tổng ký tự tham chiếu, chỉ với English
supported; 6 cảnh tiếng Việt không chạy bằng engine en-US, không tính là
pass hoặc fail. 48 cảnh có chữ, 6 không chữ. JSON lưu số liệu/tên case
tổng hợp, không lưu OCR text hoặc hash văn bản.

| Chỉ số | Kết quả |
|---|---:|
| Toàn bộ EN có chữ | 7/1698 ký tự sai; CER 0,412% |
| Dev EN | 3/1066; 0,281% |
| Holdout EN | 4/632; 0,633% |
| Clear holdout | 4/576; 0,694% |
| Ảnh không chữ | 0/6 có chữ nhận nhầm |
| Token mã/URL/số giữ nguyên | 22/25 (holdout 7/9; URL/code holdout 2/4) |
| Lần đầu trên máy, cache OS không kiểm soát | 59,02 ms |
| Sau lượt đầu, mỗi lần tiến trình mới, p95 / median | 65,39 ms / 58,42 ms |
| Working set peak worker | 16,09 MiB |
| CPU worker median | 46,875 ms |
| Dịch EN→VI, đánh giá song ngữ | N/A – thiếu model/tokenizer |
| Capture ROI GPU / p95 video A/B, latency end-to-end | N/A – không đo trên thiết bị thật |

CER synthetic rõ đạt ngưỡng đề xuất 5% cho corpus này, không suy ra CER
điện thoại thật. Các mã/URL vẫn có sai, người dùng phải xem lại.
Latency là spawn+OCR trên ảnh fixture, không tính drag/GPU/render/translation;
không gọi là độ trễ dịch hoặc cam kết p95 1,5 s trên mirror.

## An toàn và trạng thái

Worker riêng OCR1 Gray8 pipe, giới hạn, ID phiên/thế hệ/revision/request,
không dùng Rust JSONL, không ảnh/text/log/hash/clipboard tự động. WinRT
engine trả dòng, bbox và confidence không có; text NFC. Nếu thiếu model
dịch chỉ hiện OCR gốc, không mạo nhận bản dịch. Fake adapter chỉ trong
fixture. Native software ROI inward crop/orientation, không thêm pixel
ngoài vùng; GPU unsupported, chỉ chủ động software profile, không auto.
Native và Qt giữ các chức năng trước. OCR/Presentation loại trừ: đóng
private panel và hủy job/ROI trước audience. Một lần chọn là snapshot,
không tự thu liên tục. Clipboard chỉ do người dùng bấm Copy.

O01 DONE, O03 DONE; O02/O04/O05/O07/O09/O10 VERIFY (thiếu model hoặc
kiểm thật), O06 BLOCKED (model/tokenizer/quyền phân phối), O08 DEFERRED
(giữ thủ công trước khi đo chi phí và có model). Cần người dùng cung cấp
local model có quyền dùng/phân phối và tokenizer phù hợp, đánh giá
song ngữ, test GPU staging/USB/LAN/30 phút/latency A/B. Không khẳng định
tính năng dịch hoàn chỉnh hoặc ngưỡng video +5% đạt.

**Quyết định:** chỉ bật thủ công. Build worker tùy chọn; CLI mặc định
không cần worker. Không đóng gói/release cho đến khi nghiệm thu.


Fixture native cuối: OCR result_window 0,13 s; host 1,13 s (worker giả, gồm
deadline test/cancel), native_video 1,33 s (software decoder synthetic +
fake input, lựa chọn ROI bị chặn khỏi input Android, ESC hủy, F10 khi
presenting bị chặn), protocol 0,03 s, frame 0,08 s, Presentation 3,14 s;
23/23 pass. Fixture ban đầu bị lỗi khởi tạo thiếu bytes SDL_Event union
khi sinh phím F10 giả; đã sửa SDL_zero và repeat=false, không nới guard.
Worker thật chưa chạy liền mạch từ một phiên điện thoại thực.


## 2026-12-24 · Bổ sung dịch offline nhiều ngôn ngữ (M2M100)

### Setup, nguồn và an toàn

Người dùng đã chọn dịch đa ngôn ngữ offline, cho phép chuẩn bị model
M2M100. Trước tải: C: còn ~13,4 GiB. Nguồn chính thức:
[facebook/m2m100_418M revision 55c2e61](https://huggingface.co/facebook/m2m100_418M/tree/55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636),
model card MIT; kiểm đủ file metadata/tokenizer, duy nhất một weights
PyTorch 1.935.796.948 B với SHA256 d907ea45e4e4b9db163382a6674f6218b3c59566fe06d77f4055c208b4e87ed1.
Không lấy rust_model.ot. Tokenizer SPM 2.423.393 B với SHA256
 d8f7c76ed2a5e0822be39f0a4f95a55eb19c78f4593ce609e2edbc2aea4d380a.
Windows nguồn HF CDN/TLS (WinError 10054), HF Xet CAS và CDN gốc Meta đều
bị lỗi kết nối ở bước weights; dependency chính thức cài cục bộ được.
Đã chuẩn bị model công khai trên máy tạm riêng khi được cho phép, xác
minh toàn SHA trước chuyển đổi với CT2 4.9.4/Transformers 4.57.6/PyTorch
2.8.0+cpu/SentencePiece 0.2.3, offline conversion, không dùng dữ liệu OCR
hoặc inference trên máy tạm. Sau conversion: model.bin 490.667.752 B SHA
4eb7e085bd0f9fb1815ebfcbecea5f7f636a22d918d44c826ddef8f61d91dae3;
archive 499.605.413 B SHA 8ab8f7e3d363e089ee13d67bc712f07baa48d14b8856add0af70d43244eddce5.
Chỉ chuyển archive model đã INT8 và provenance, không tải trùng weights
lên máy Windows. Không tự cài gói OCR Windows, không đụng thiết bị thật.

### Kết quả code/build trước phép thử model thật

| Phép thử | Kết quả |
|---|---|
| Windows.Media.Ocr en-US, zh-Hans-CN | PASS ảnh text giả tiếng Anh và Trung giản thể; danh sách gói thật |
| Worker protocol/fixture, language malformed, unavailable, list | PASS (1,218 s) |
| Adapter bảo toàn số/URL/mã/xuống dòng/NFC, errored fixture | 7/7 PASS (0,236 s), chưa phải dịch thật |
| Native 23 tests kể cả Presentation/OCR | 23/23 PASS, actual OCR host với adapter thiếu model giữ OCR gốc (185 ms) |
| Qt dashboard | 5/5 PASS (8,88 s), launcher --smoke-test exit 0 |
| Runtime CTranslate2 | 4.9.4, SP 0.2.3, CPU hỗ trợ int8; Python 3.13 x64 |
| Native release + server | build-ocr-multilingual-native/app/scrcpy.exe; server SHA 08CF870C8363370836186BDAB5B37E59D2411C18D932038DF12E824F2B840224 khớp cũ |
| Qt release + manager | build-ui-ocr-multilingual; manager SHA 93F624252F0FB7174C7FA194E633BB07DFAFCD92C10E6EE7E2323F0E191C7A03 khớp; icon 10 cỡ xác minh |

Native giữ giới hạn một tác vụ chạy + latest chờ; model chạy subprocess
riêng CPU 2 luồng, timeout 10s sau OCR timeout 3s. Khóa cache theo
phiên/cấu hình model + source/target + text, 128 mục/2MiB RAM, xóa khi
hủy/đổi nguồn/đổi ngôn ngữ/Presentation. Không log text/ảnh, không tệp
trung gian, không internet lúc nhận dạng/dịch. Giữ manual F9/F10 và
software decode, không tự đổi decoder. Không ghi đè exe cũ bị khóa,
không commit/push hoặc sửa ZIP M6.

**Blocker bàn giao:** một archive INT8 đã lưu thành công trong kho file
riêng, nhưng luồng tải chính thức về Windows bị lỗi kết nối; không có
archive/partial tại máy, không retry link ký hoặc thay đổi mạng. Không có
phiên browser ChatGPT đã xác minh trên máy. Cần tải đúng archive
m2m100-418m-ct2-int8-55c2e61.zip một lần, đưa đường dẫn local, xác minh
499.605.413 B + SHA256 đã ghi ở trên rồi cài bằng install_translation.py.
CTranslate2 + SentencePiece runtime đã có (123,38 MiB); dependencies
chuyển đổi Windows riêng ~856,71 MiB không cần lúc chạy, giữ nguyên không xóa
khi chưa được duyệt. O06 còn BLOCKED ở transfer & phép thử model thật;
không tuyên bố dịch đa ngôn ngữ thật hoặc p95/RAM model đã đạt. Không
bật theo dõi tự động. Liên kết model kho riêng không ghi vào source repo.
