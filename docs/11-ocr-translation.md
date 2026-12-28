# OCR + Translation · Dịch trực tiếp trên màn hình

[Chỉ mục](README.md) · [Quy trình AI](AI.md) · Ước lượng 4–6 tuần, một lập trình viên. Ưu tiên Windows x64, tiếng Anh → tiếng Việt, xử lý cục bộ. Cặp ngôn ngữ và ngưỡng dưới đây là đề xuất để thử nghiệm.

## Luồng sử dụng

Người dùng chọn Dịch một lần hoặc Theo dõi vùng. Kéo chọn một vùng trong cửa sổ SDL, chọn ngôn ngữ nguồn và đích. Hiển thị bản gốc và bản dịch trong bảng riêng hoặc phụ đề gần vùng chọn, không chặn click Android. Cho phép tạm dừng, dịch lại, sao chép chủ động và xóa kết quả. Nếu thiếu model, vẫn hiển thị văn bản OCR khi có thể. Không tự tải model hoặc chuyển sang dịch trực tuyến.

## Hàng đợi cho AI

| ID | Trạng thái | Cần hoàn tất | Đầu ra | Bằng chứng nghiệm thu |
|---|---|---|---|---|
| O01 | DONE | - | Bộ ảnh tổng hợp, bản chép chuẩn và bản dịch tham chiếu | Ít nhất 60 cảnh có phân nhóm và tập kiểm tra riêng |
| O02 | VERIFY | O01 | So sánh OCR và dịch cục bộ, chọn bộ chạy cho máy đích | Bảng độ chính xác, p95, RAM, kích thước, giấy phép và đường lui |
| O03 | DONE | O01 | Adapter OCR và dịch giả lập, worker với giới hạn bộ nhớ | Test timeout, worker thoát, sai định dạng và hủy phiên |
| O04 | VERIFY | O03 | Chọn ROI, lấy ảnh mẫu và biến đổi tọa độ | Test xoay, crop, DPI, dải đen, frame GPU và software |
| O05 | VERIFY | O02 O03 | Nhận dạng vùng, chuẩn hóa, ghép dòng | Đo lỗi ký tự theo nhóm, xử lý ảnh rỗng và độ tin cậy thấp |
| O06 | BLOCKED (chuyển model về Windows; adapter/cache đã làm) | O02 O03 | Dịch cục bộ, cache trong RAM và giữ định dạng | Test số, URL, xuống dòng, Unicode, thiếu model và đổi ngôn ngữ |
| O07 | VERIFY | O04 O05 O06 | Dịch một lần và phụ đề riêng | Test font tiếng Việt, focus, vùng ngoài ảnh và clipboard |
| O08 | DEFERRED | O07 | Theo dõi thay đổi, loại kết quả muộn và giảm tải | Đo số lần gọi worker khi màn hình đứng yên, cuộn nhanh và quá tải |
| O09 | VERIFY | O08 | Bảo vệ dữ liệu và tương tác với Presentation | Test fixture vùng che, sự kiện blackout và đổi thiết bị |
| O10 | VERIFY | O09 | Đóng gói, hướng dẫn và đánh giá trên thiết bị thật | Báo cáo chất lượng, latency, bộ nhớ và chi phí render |

## Tuần 1 · Chọn công nghệ bằng thử nghiệm

- O01. Tạo dữ liệu kiểm thử có quyền sử dụng, không lấy màn hình cá nhân. Chia 40 cảnh phát triển và 20 cảnh giữ riêng. Bao gồm nền tối/sáng, chữ nhỏ, chữ có dấu, số tiền, nút ngắn, nhiều dòng, biểu tượng và vùng không chữ. Lưu bounding box, nội dung chuẩn và các cụm cần bảo toàn.
- O02. Thử tối đa hai ứng viên OCR ban đầu như Tesseract và mô hình OCR chạy bằng ONNX Runtime. Với dịch, đánh giá model Anh–Việt cục bộ có tokenizer tương thích và quyền phân phối rõ ràng. Xác minh từng model, runtime, font và tài nguyên ngôn ngữ riêng. Chưa chọn phụ thuộc chính thức trước khi có số liệu.
- Đo khởi động lạnh, thời gian sau làm nóng, RAM cực đại và mức dùng CPU/GPU khi đang mirror. Bắt đầu với CPU, chỉ bật tăng tốc GPU nếu không làm decode video giật hơn. Nếu chưa có model, tiếp tục adapter và fixture, giữ O02 ở VERIFY hoặc BLOCKED theo lý do.

## Tuần 2 · Tách xử lý khỏi luồng video

Đọc [screen.c](../app/src/screen.c), [frame_buffer.c](../app/src/frame_buffer.c), [interop](../app/src/interop/interop.c), [input_manager.c](../app/src/input_manager.c). Dự kiến thêm app/src/ocr/ và worker cục bộ riêng. Không gửi ảnh qua JSON của Rust Manager. Nếu [D02](10-presentation-mode.md) đã tồn tại, tái dùng helper hình học. Nếu làm OCR trước, viết helper dùng chung có test để D02 kế thừa.

1. O03. Một worker cục bộ cho phiên được chọn, tối đa một tác vụ chạy và một ảnh chờ mới nhất. IPC bằng pipe riêng của tiến trình, header có phiên bản, độ dài, loại pixel, kích thước và stride. Kiểm tra tràn số, chiều dài và giới hạn byte trước cấp phát. Kết quả gồm session, generation, revision, request_id, dòng chữ, vùng bao, độ tin cậy khi có và trạng thái lỗi. Không ghi ảnh ra file tạm.
2. O04. Ánh xạ ROI về frame nguồn, cắt trong biên và bỏ chọn ngoài vùng hình. Với software, sao chép riêng vùng cần đọc. Với GPU, thử đọc bất đồng bộ qua staging phù hợp backend, đo thời gian chờ. Không giữ frame decoder suốt thời gian suy luận. Nếu không thể đọc an toàn thì báo không hỗ trợ hoặc chỉ cho dịch thủ công, không tự đổi decoder toàn phiên.
3. Kiểm tra frame có sẵn khi màn hình tĩnh. Chọn vùng và dịch từ frame gần nhất hợp lệ của đúng phiên. Khi đổi thiết bị, thế hệ, hướng hoặc vùng chọn, xóa phụ đề cũ và vô hiệu yêu cầu trước.

## Tuần 3–4 · Chất lượng và giao diện

- O05. Thử grayscale, tăng tương phản hoặc phóng chữ nhỏ trên tập phát triển. Sắp dòng theo thứ tự đọc. Với text không chắc chắn, đánh dấu để người dùng xem lại. Không bịa nội dung khi ảnh rỗng.
- O06. Chuẩn hóa Unicode NFC, bảo toàn URL, mã và số bằng placeholder có kiểm tra phục hồi. Cache LRU theo phiên, ngôn ngữ, phiên bản model và văn bản, giới hạn ban đầu 128 mục. Xóa khi đổi máy, tắt hoặc chuyển chế độ bảo mật. Dịch lỗi vẫn cho xem nguyên văn.
- O07. Dùng lớp chữ riêng của người điều khiển, hỗ trợ dấu tiếng Việt, xuống dòng và di chuyển khi gần mép. So sánh cách render chữ hiện có với nhu cầu font trước khi thêm thư viện. Không ghi bản dịch lên Android. Sao chép vào clipboard PC chỉ sau thao tác người dùng, kiểm tra tương tác với đồng bộ clipboard của scrcpy.
- O08. Mặc định lấy tối đa 2 mẫu/giây khi bật theo dõi. So vùng thu nhỏ, bỏ qua vùng không đổi, chờ ổn định sau cuộn và bỏ kết quả có revision cũ. Khi chậm giảm xuống 1 mẫu/giây rồi chuyển dịch thủ công nếu còn nghẽn. Tắt tính năng phải dừng worker và mọi lần đọc GPU bổ sung.

## Tuần 5–6 · Quyền riêng tư và nghiệm thu

O09. Bản đầu mặc định giữ bản dịch ở cửa sổ riêng. Khi Presentation bật, hủy job, xóa kết quả và tạm dừng OCR. Chỉ cho bật lại trong chế độ riêng nếu có thể loại vùng che trước khi lấy ảnh, đồng bộ revision và bảo đảm không xuất phụ đề cho khán giả. Nếu chưa tích hợp D06, giữ hai chế độ loại trừ nhau. Không ghi nội dung nhận dạng, ảnh, hash văn bản hoặc clipboard vào log, báo cáo và telemetry. Kiểm tra worker bằng dữ liệu giả và môi trường không mạng.

| Phép thử | Mục tiêu đề xuất sau khi làm nóng |
|---|---|
| OCR trên chữ rõ | CER ≤ 5%, tính tổng số phép sửa ký tự chia tổng ký tự chuẩn sau NFC. Cảnh rỗng báo riêng số nhận sai |
| Bản dịch | Người đọc song ngữ đánh giá ít nhất 90% câu kiểm tra giữ đúng ý. Không tự chấm đạt nếu chưa có người đánh giá |
| Độ trễ | p95 từ lúc yêu cầu đến phụ đề ≤ 1,5 giây với ROI 960×540 tối đa 3 dòng, báo riêng thời gian chờ lấy mẫu tự động |
| Video | p95 khoảng cách frame tăng tối đa 5% ngoài sai số so với tắt OCR cùng tải |
| Độ bền | 30 phút cuộn và đổi vùng, không tích lũy hàng đợi, không hiển thị kết quả sai phiên |

O10. Dùng [mẫu báo cáo](08-report-template.md), ghi phiên bản model, kích thước, máy thử, ngôn ngữ, số mẫu và kết quả từng nhóm. Cung cấp hướng dẫn chọn thư mục model cục bộ, tắt tính năng và dọn cache. CLI cũ phải chạy được khi không cài worker. Nếu chưa đạt chất lượng hoặc chi phí xử lý, giữ chế độ thủ công và ghi giới hạn thay vì bật theo dõi mặc định.


## 2026-12-24 · Mốc ban đầu: OCR cục bộ thủ công

Windows.Media.Ocr en-US có sẵn trên máy, worker C++/WinRT dùng engine hệ
điều hành, không tự tải/tích hợp model dịch. Không có Tesseract sẵn và
chưa có model ONNX/dịch/tokenizer tương thích được cấu hình; O02 còn VERIFY.
[Báo cáo và phép đo](reports/O01-O10-local-ocr.md). O01 corpus 60 cảnh (40 dev,
20 holdout), O03 IPC + timeout/queue/fake adapter có kiểm thử.

- Native shortcut cố định Alt+Shift+F10 → kéo ROI trong SDL. Copy grayscale
  riêng vùng sau crop, hướng hiển thị, làm tròn vào trong, tối đa 960×540.
  Không đọc frame GPU/ép decoder; người dùng có thể chủ động chọn riêng
  software_decode trong profile cho lần mở video mới. Không giữ AVFrame
  qua suy luận.
- Worker tuyệt đối cục bộ, pipe OCR1 header 64 byte version 1, giới hạn
  518400 byte ảnh / 65536 byte reply / 32 dòng; kiểm tra ID, bbox, Unicode,
  confidence unavailable. Luồng nền một active + một latest; timeout
  3 s, hủy/kill owned worker, xóa kết quả stale. Không gửi ảnh qua Rust JSONL.
- Cửa sổ Unicode PRIVATE, status-only khi thiếu worker/model, nút copy
  rõ ràng, dọn khi hủy/đổi epoch/orientation/đóng hoặc bật trình chiếu.
  Chỉ nhận OCR gốc, không phát sinh dịch giả. Không tự tải/dịch trực tuyến.
- O06 bị chặn: thiếu model và tokenizer Anh–Việt/cấu hình + quyền phân phối,
  chưa thực hiện benchmark dịch, placeholder restoration và LRU dịch. Không
  giả một model bằng bản dịch fixture.
- O08 chủ động giữ thủ công đến khi có số liệu GPU/video thật và model,
  không thu liên tục. O04/O05/O07/O09/O10 còn VERIFY cho GPU staging,
  độ ổn định/latency/độ chính xác khi mirror và kiểm ứng dụng thật.


## 2026-12-24 · Dịch đa ngôn ngữ offline theo yêu cầu người dùng

- Nguồn OCR chọn thủ công theo mã Windows; launcher lấy gói đã cài qua
  `--list-languages` và worker kiểm tra lại mỗi lần nhận dạng. Ưu tiên
  locale chính xác, fallback cùng primary/script (không tự nhận diện
  ngôn ngữ, không đổi hệ điều hành). Máy kiểm thử có en-US, zh-Hans-CN;
  cả hai đã nhận dạng được ảnh text tổng hợp. Chọn ngôn ngữ đích trong
  100 mã M2M100, mặc định vi; 100 mã dịch không có nghĩa 100 gói OCR.
- **Alt+Shift+F9** mở bảng chọn nguồn/đích, Chọn vùng → kéo trái trong SDL;
  F10 giữ lối tắt chọn vùng nhanh. Đổi ngôn ngữ xóa kết quả/hủy tác vụ,
  không tự nhận dạng lại. Chỉ frame software, không OCR cùng Presentation.
- `app/ocr-worker/translate.py` chạy riêng trên Python 3.13 x64, CTranslate2
  4.9.4 INT8 CPU hai luồng + SentencePiece 0.2.3. Không gọi dịch vụ, không
  nạp Transformers/PyTorch ở runtime, không tự tải model. Host đóng
  stdin, đọc tối đa 65536 byte UTF-8, source tối đa 32768 byte. OCR vẫn
  deadline 3 s; dịch deadline 10 s, tách riêng. Giữ nguyên OCR khi thiếu
  model, lỗi ngôn ngữ, timeout, đầu ra sai. Cache LRU tối đa 128 mục và
  2 MiB mỗi phiên, phân biệt source/target và cấu hình model cố định;
  xóa khi hủy, đổi ngôn ngữ/chế độ bảo mật/phiên.
- Adapter bảo toàn URL, số, mã, code, tab/xuống dòng với placeholder đã
  kiểm chứng; fallback dịch các phần chữ xung quanh nếu model không
  giữ placeholder. NFC, không ghi text/ảnh vào log/file, không qua Rust
  JSONL. Phép kiểm chỉ sử dụng fixture, không phải màn hình người dùng.
- Ứng viên: [M2M100 418M](https://huggingface.co/facebook/m2m100_418M/tree/55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636),
  revision cố định 55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636, model card
  MIT; weights PyTorch 1.935.796.948 B, SHA-256
  d907ea45e4e4b9db163382a6674f6218b3c59566fe06d77f4055c208b4e87ed1;
  chỉ tải một bộ, không tải bản Rust trùng. Tokenizer cùng revision,
  quyền phân phối các phụ thuộc/fonts/model cần review trước release.
  Script chuẩn bị/xác minh/chuyển đổi chỉ chạy thủ công sau khi cho phép
  tải, không chạy theo launcher.
- Lối chạy mới `desktop\run-dashboard.cmd`, native
  `build-ocr-multilingual-native/app/scrcpy.exe`, Qt
  `build-ui-ocr-multilingual/scrcpy-dashboard.exe` + manager matched;
  profile cũ dùng nút Dùng bản native mới, Lưu profile, mở phiên mới.
- OCR worker source/model chưa bundle vào ZIP M6. Kết quả tải/model thật
  và phép đo mới nhất xem báo cáo O01–O10. Chưa có dữ liệu real-device,
  chưa nghiệm thu tự theo dõi, không cam kết mọi ngôn ngữ hay p95 video.

**Tình trạng bàn giao:** model CT2 INT8 công khai đã được tạo, kiểm hash và
lưu archive có tokenizer/provenance. Windows chưa nhận được archive do
lỗi kết nối ở transfer; vì vậy model thật chưa chạy trên Windows và O06
còn BLOCKED ở bước cài/đo thực. Chỉ cần chuyển đúng archive đã chuẩn bị
`m2m100-418m-ct2-int8-55c2e61.zip` (499.605.413 B; SHA256
8ab8f7e3d363e089ee13d67bc712f07baa48d14b8856add0af70d43244eddce5) về
máy, dùng `app/ocr-worker/install_translation.py` để xác minh/giải nén vào
`build-ocr-translation/model` mới, sau đó chạy smoke local. Không tự tải
lại weights, không dùng cloud dịch. O02/O04/O05/O07/O09/O10 VERIFY,
O08 DEFERRED; chưa nghiệm thu chất lượng song ngữ, GPU, A/B video và stress.
