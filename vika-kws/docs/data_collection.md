# Quy chuẩn Thu thập & Gắn nhãn Dữ liệu (Data Collection Guidelines)

Tài liệu này quy định cấu trúc dữ liệu, định dạng file âm thanh, quy tắc gắn nhãn và chiến lược kết hợp giữa **Dữ liệu tổng hợp (Synthetic TTS)** và **Giọng người thật (Real Human Voices)** cho mô hình nhận diện từ khóa "ViKa".

---

## 1. Cấu trúc Metadata Manifest

Mọi tệp âm thanh đưa vào huấn luyện hoặc kiểm thử đều phải được đăng ký trong tệp manifest CSV (hoặc JSONL) tại `vika-kws/data/manifests/dataset_manifest.csv` với định dạng 8 trường chuẩn:

```csv
path,label,speaker_id,accent,source,phrase,contains_vika,split
data/processed/pos_spk001_0001.wav,positive,spk_001,north,human,"ViKa bật đèn",true,train
data/processed/pos_tts002_0015.wav,positive,tts_hoaimy,north,tts,"Này ViKa mấy giờ rồi",true,train
data/processed/neg_musan_0042.wav,negative,env_noise,none,musan,"fan_noise_high",false,train
data/processed/neg_spk005_0012.wav,negative,spk_005,south,human,"Visa của tôi đâu",false,test
```

### Giải thích chi tiết các trường:
1. **`path`**: Đường dẫn tương đối tính từ thư mục gốc của dự án `vika-kws/`.
2. **`label`**: Nhãn phân loại chính, gồm 3 lớp:
   - `positive`: Cửa sổ âm thanh chứa từ khóa "ViKa".
   - `negative`: Tiếng nói thông thường hoặc từ gây nhầm lẫn không chứa "ViKa".
   - `noise`: Tạp âm nền, tiếng quạt, tiếng tivi, khoảng lặng.
3. **`speaker_id`**: Mã định danh người nói giả danh (ví dụ: `spk_001`, `tts_hoaimy`, `tts_namminh`). **Tuyệt đối không lưu tên thật để đảm bảo quyền riêng tư**.
4. **`accent`**: Giọng vùng miền:
   - `north`: Giọng miền Bắc.
   - `central`: Giọng miền Trung.
   - `south`: Giọng miền Nam.
   - `none`: Âm thanh môi trường, không có giọng nói.
5. **`source`**: Nguồn gốc mẫu âm thanh:
   - `human`: Giọng người thật ghi âm.
   - `tts`: Giọng tổng hợp máy sinh ra bằng Edge-TTS.
   - `public_dataset`: Tiếng ồn nền từ tập dữ liệu mở (MUSAN, ESC-50).
6. **`phrase`**: Câu thoại hoặc nội dung văn bản được đọc.
7. **`contains_vika`**: Giá trị Boolean (`true` / `false`).
8. **`split`**: Phân vùng dữ liệu: `train`, `validation`, hoặc `test`.

---

## 2. Quy chuẩn Thu thập Mẫu Dương tính (Positive Samples)

Mục tiêu là mô hình phải nhận diện được âm thanh "ViKa" trong mọi ngữ cảnh câu nói, chứ không phải chỉ học vẹt duy nhất một câu "Hello ViKa".

### 1. Vị trí của từ khóa trong câu:
- **Đầu câu (Head)**: *"ViKa, bật đèn phòng khách"*, *"ViKa ơi, thời tiết thế nào"*, *"ViKa mở nhạc đi"*.
- **Giữa câu (Middle)**: *"Này ViKa, bây giờ là mấy giờ"*, *"Bạn ơi ViKa, hôm nay thứ mấy"*, *"Alo ViKa nghe rõ không"*.
- **Cuối câu (Tail)**: *"Bật máy lạnh lên đi ViKa"*, *"Tắt đèn phòng ngủ giùm nhé ViKa"*, *"Dừng phát nhạc lại ViKa"*.
- **Từ khóa đứng độc lập (Isolated)**: *"ViKa"*, *"ViKa ơi"*, *"Xin chào ViKa"*, *"Hello ViKa"*.

### 2. Sự đa dạng về âm học:
- Tốc độ đọc: Nói nhanh (Fast), bình thường (Normal), nói chậm rãi (Slow).
- Cường độ âm lượng: Nói thì thầm (Whisper), nói vừa nghe (Normal), nói to dõng dạc (Loud).
- Khoảng cách tới micro: Gần mic (30cm), trung bình (1 mét), xa (2 – 3 mét).

---

## 3. Quy chuẩn Thu thập Mẫu Âm tính (Negative Samples)

Mẫu âm tính là yếu tố quyết định để mô hình **không bị kích hoạt nhầm (False Positive)** khi người dùng sinh hoạt hàng ngày.

### 1. Nhóm từ gây nhầm lẫn âm thanh (Phonetic Confusers):
Các từ có cấu trúc âm vị gần giống với /vi/ hoặc /ka/:
- Có âm /vi/: *"Vi"*, *"Visa"*, *"Video"*, *"Việt"*, *"Vị"*, *"Ví tiền"*, *"Vi tính"*.
- Có âm /ka/: *"Ca"*, *"Cá"*, *"Cà phê"*, *"Kỳ lân"*, *"Kem"*, *"Cửa"*, *"Cả nhà"*.
- Các từ có vần tương tự: *"Mika"*, *"Bika"*, *"Pika"*, *"Mai cờ"*, *"Xe máy"*.

### 2. Nhóm câu giao tiếp tiếng Việt thông dụng (Conversational Speech):
- Các câu điều khiển không có ViKa: *"Bật quạt lên"*, *"Hôm nay trời mưa không"*, *"Xin chào cả nhà"*, *"Bây giờ là 9 giờ"*.
- Đoạn hội thoại tự nhiên, tin tức radio, podcast tiếng Việt.

### 3. Nhóm tiếng ồn môi trường thực tế (Environmental Noise):
- Tiếng quạt gió thổi trực tiếp hoặc gần micro.
- Tiếng gõ bàn phím cơ, tiếng click chuột.
- Tiếng xe cộ ngoài đường, tiếng đóng mở cửa.
- Khoảng lặng phòng (Silence / Noise floor).

---

## 4. Chiến lược Tạo Dữ liệu Kết hợp (Hybrid Dataset Strategy)

```text
               TỔNG TẬP DỮ LIỆU DỰ KIẾN (~3,000 MẪU)
 ┌──────────────────────────────────┬─────────────────────────────────┐
 │       DỮ LIỆU TỰ ĐỘNG (TTS)      │      GIỌNG NGƯỜI THẬT (REAL)     │
 │              (~75%)              │              (~25%)             │
 ├──────────────────────────────────┼─────────────────────────────────┤
 │ • Sinh bằng Edge-TTS             │ • Thu âm pilot 10 - 20 người    │
 │ • Giọng Bắc (Hoài My), Nam (Nam  │ • Nam, nữ, đa lứa tuổi          │
 │   Minh), giọng Anh (Jenny, Guy)  │ • Đầy đủ 3 miền: Bắc, Trung, Nam│
 │ • Tự động đổi Pitch (-15%..+15%) │ • Thu trực tiếp từ mic INMP441  │
 │   và Speed (-20%..+25%)          │   hoặc điện thoại               │
 └──────────────────────────────────┴─────────────────────────────────┘
```

---

## 5. Nguyên tắc Bảo mật & Đạo đức Dữ liệu
1. **Không lưu trữ thông tin nhận dạng cá nhân (PII)**: Mọi file thu âm chỉ được đánh mã số ẩn danh `spk_xxx`. Không lưu họ tên, số điện thoại hay địa chỉ của người tham gia.
2. **Sự đồng thuận (Consent)**: Toàn bộ người tham gia thu âm phải được giải thích rõ mục đích sử dụng mẫu giọng nói thuần túy cho bài toán huấn luyện mô hình nhận diện từ khóa học tập.
3. **Chính sách Git**: Tuyệt đối **không commit các file audio nhị phân lớn (`.wav`) vào Git repository**. Chỉ commit code, file cấu hình và manifest CSV.
