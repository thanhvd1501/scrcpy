# OCR corpus · Bộ kiểm thử tổng hợp

Không có ảnh màn hình, tài khoản, đơn hàng thật, URL hoạt động hoặc dữ liệu thiết
bị của người dùng. Toàn bộ chữ và hình là fixture do dự án tạo; URL dùng miền
`.example` dành riêng cho minh họa. Font hệ thống chỉ dùng để render PNG, không
chép/đóng gói font. Pillow chỉ dùng khi tạo/đánh giá corpus, không phải phụ thuộc
runtime của scrcpy. Không tải hay cài model.

## O01 · Tạo dữ liệu

Tại thư mục gốc repo, với Python + Pillow đã có sẵn:

```powershell
python benchmarks/ocr/generate_corpus.py --out build-ocr-corpus
```

Kết quả nằm trong thư mục build được Git bỏ qua, gồm `manifest.json` và 60 PNG
định danh rõ. Script từ chối ghi đè thư mục đã có dữ liệu. Có thể dùng `--font`
và `--bold-font` trỏ font Unicode cục bộ nếu không có Segoe UI. Cùng phiên bản
Pillow và cùng font sẽ render deterministically; không kỳ vọng byte PNG giống
nhau nếu thay phiên bản font/Pillow/hệ điều hành. SHA-256 riêng từng PNG nằm trong
manifest. Nội dung chuẩn luôn giống nhau.

| Nhóm chính | Dev | Holdout |
|---|---:|---:|
| Nền sáng, chữ rõ | 4 | 2 |
| Nền tối, chữ rõ | 4 | 2 |
| Chữ nhỏ (14–18px) | 4 | 2 |
| Tiếng Việt có dấu | 4 | 2 |
| Giá, phần trăm, tiền tệ | 4 | 2 |
| Nút ngắn | 4 | 2 |
| Nhiều dòng (tối đa 3) | 4 | 2 |
| URL, mã và ký tự dễ nhầm | 4 | 2 |
| Biểu tượng + chữ | 4 | 2 |
| Vùng trống / không chữ | 4 | 2 |
| **Tổng** | **40** | **20** |

Mỗi cảnh có `id`, `split`, `language`, các `groups`, hình/chiều rộng/cao/font_px,
`text` NFC với newline đúng thứ tự đọc, `lines` với `bbox=[x0,y0,x1,y1]` pixel
ảnh gốc (nửa mở), `protected_tokens` cần giữ nguyên và `translation_vi` tham
chiếu. 6 cảnh tiếng Việt đã là ngôn ngữ đích nên không có bản dịch tham chiếu;
6 cảnh không chữ có bản chép rỗng. Chữ sáng/tối và nhãn `clear` (font ≥24px)
có thể chồng lên các nhóm chính. Chỉ dùng dev để thử thay đổi tiền xử lý; holdout
được báo riêng, không dùng để chọn tham số. Bản dịch tham chiếu chưa qua hội
đồng/người đọc song ngữ độc lập; không dùng để tự công bố chất lượng dịch.

## O02/O05 · Đo worker hiện có (OCR1)

Chỉ dùng binary worker cục bộ đã build và tin cậy. Lệnh đã được thử với ứng viên
Windows.Media.Ocr `en-US`, chạy mỗi yêu cầu trong tiến trình riêng và không
truy cập ADB:

```powershell
.\build-ocr-worker\scrcpy-ocr-worker.exe --probe
python benchmarks/ocr/evaluate_worker.py --worker build-ocr-worker/scrcpy-ocr-worker.exe --corpus build-ocr-corpus --out build-ocr-corpus/evaluation.json
python -B -m unittest discover -s benchmarks/ocr -p 'test_*.py'
```

Evaluator kiểm tra hash PNG, gửi ROI Gray8 trong bộ nhớ qua pipe OCR1, đối chiếu
magic/version/session/generation/revision/request ID, độ dài, bounds và UTF-8.
Chỉ lưu số liệu tổng hợp và ID cảnh **tổng hợp**, không lưu chữ worker nhận dạng,
bản dịch, ảnh đầu ra, nội dung clipboard hay dữ liệu điện thoại. Các cảnh VI
không được nhận dạng bằng engine EN-only; báo `skipped_unsupported_language`,
không nhầm thành mẫu đạt. Dùng `--split dev` hoặc `--split holdout` để chạy riêng
và chọn tên report mới.

CER = tổng phép sửa ký tự Unicode sau NFC chia tổng ký tự tham chiếu trên các
cảnh có chữ. Giữ cả chữ hoa/thường, dấu, khoảng trắng và newline (không chuẩn
hóa ngoài NFC/CRLF). Timeout/worker không khả dụng là prediction rỗng; cảnh
không chữ báo false positive và lỗi riêng, không cho CER 0% giả tạo. Mã, URL,
số và đơn vị cũng đo mức giữ nguyên literal độc lập với CER.

Thời gian tính từ trước lúc spawn đến khi worker trả lời/thoát (không phải từ
chạm ROI đến phụ đề trên app). Mẫu đầu tiên là lần launch đầu của run, không
xóa cache OS; mẫu sau là fresh process với cache OS có thể ấm. P95 nearest-rank.
Peak working set và CPU time process thu từ Windows API gọi trên handle worker;
không đo GPU hay overhead video. Nếu chưa có model dịch cục bộ có giấy phép phù
hợp thì chỉ báo `no_model`, không tự gửi lên dịch vụ trực tuyến.
