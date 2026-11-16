# ViKa KWS (Keyword Spotting) — Edge AI cho ESP32-S3

Dự án nghiên cứu, huấn luyện và triển khai mô hình học sâu nhận diện từ đánh thức (Wake Word) **"ViKa"** chạy hoàn toàn cục bộ (On-Device Edge AI) trên vi điều khiển **ESP32-S3**.

Dự án được thiết kế dưới dạng một module độc lập (Decoupled Sub-project), tách biệt hoàn toàn với mã nguồn firmware chính (`main/`) của Loa thông minh, đảm bảo quy trình MLOps khép kín: **Thu thập ➔ Chuẩn hóa ➔ Huấn luyện ➔ Đánh giá ➔ Lượng tử hóa INT8 ➔ Kiểm thử Runtime ➔ Tích hợp Firmware**.

---

## 1. Mục tiêu Kỹ thuật

| Tiêu chí | Mục tiêu thiết kế |
| :--- | :--- |
| **Từ khóa mục tiêu** | **"ViKa"** (nhận diện cả khi đứng độc lập hoặc nằm ở đầu/giữa/cuối câu) |
| **Tần số âm thanh** | 16,000 Hz, 1 kênh (Mono), PCM Signed 16-bit |
| **Cửa sổ phân tích (Window)** | 1.0 giây (16,000 mẫu âm thanh) |
| **Bước trượt (Stride)** | 100ms – 150ms / lần inference |
| **Kiến trúc mô hình** | **DS-CNN (Depthwise Separable CNN)** siêu nhẹ |
| **Định dạng triển khai** | **TensorFlow Lite for Microcontrollers (TFLite INT8)** |
| **Kích thước Model (Flash)**| $\le 45\text{ KB}$ |
| **Bộ nhớ RAM (Tensor Arena)**| $\le 40\text{ KB}$ (chạy hoàn toàn trong Internal SRAM) |
| **Độ trễ Inference (ESP32-S3)**| $\le 30\text{ ms}$ (tận dụng phần cứng tăng tốc vector ESP-NN) |
| **Độ nhạy (Recall)** | $\ge 90\%$ trên tập người nói chưa từng gặp (Unseen Speakers) |
| **Tỉ lệ kích hoạt nhầm** | Phải đo lường thực tế bằng tiêu chí **False Triggers / Hour** |

---

## 2. Cấu trúc Thư mục Module `vika-kws/`

```text
vika-kws/
├── README.md                     # Tài liệu tổng quan dự án ViKa KWS
├── configs/                      # Cấu hình huấn luyện, dữ liệu, đánh giá (YAML)
│   ├── data.yaml
│   ├── train.yaml
│   ├── evaluation.yaml
│   └── deployment.yaml
├── docs/                         # Tài liệu thiết kế kỹ thuật chi tiết
│   ├── architecture.md           # Kiến trúc pipeline âm thanh & mô hình
│   ├── data_collection.md        # Quy chuẩn thu thập & gắn nhãn dữ liệu
│   ├── metrics.md                # Tiêu chí đánh giá & chỉ số nghiệm thu
│   └── deployment.md             # Phương án triển khai nhúng trên ESP32-S3
├── data/                         # Thư mục dữ liệu (Đã cấu hình .gitignore)
│   ├── manifests/                # File CSV/JSON metadata
│   ├── raw/                      # Audio gốc chưa qua xử lý
│   ├── processed/                # Audio đã cắt chuẩn hóa 1.0s 16kHz
│   └── splits/                   # Danh sách phân chia train/val/test
├── scripts/                      # Scripts thực thi tự động (Python)
│   ├── setup_env.py
│   ├── generate_tts.py
│   ├── record_audio.py
│   ├── validate_audio.py
│   ├── collect_manifest.py
│   ├── prepare_dataset.py
│   ├── split_dataset.py
│   ├── train.py
│   ├── train_augmented.py
│   ├── augment_data.py
│   ├── evaluate.py
│   ├── tune_trigger.py
│   ├── export_onnx.py
│   ├── quantize_model.py
│   ├── export_tflite.py
│   ├── verify_parity.py
│   ├── verify_runtime.py
│   └── run_pipeline.py
├── src/vika_kws/                 # Gói mã nguồn Python chính
│   ├── __init__.py
│   ├── audio.py                  # Đọc, lọc và chuẩn hóa WAV
│   ├── features.py               # Trích xuất đặc trưng MFCC / Mel-Spectrogram
│   ├── dataset.py                # DataLoader & Augmentation
│   ├── model.py                  # Định nghĩa mạng DS-CNN / CNN
│   ├── inference.py              # Engine suy luận TFLite / ONNX Runtime trên PC
│   ├── augment.py                # Pipeline tăng cường dữ liệu âm thanh
│   └── trigger.py                # Logic cửa sổ trượt và ngưỡng kích hoạt
├── tests/                        # Automated Unit Tests (63 tests pass 100%)
├── artifacts/                    # Gói model phát hành (vika-v1.0.0, release_v1.0.0.zip, model_data.h)
└── runs/                         # Logs huấn luyện và checkpoints
```

---

## 3. Trạng thái Tiến độ Hiện tại (Milestone Roadmap)

- [x] **Milestone 0: Khảo sát repository và chốt thiết kế kiến trúc baseline**
- [x] **Milestone 1: Tạo môi trường train CPU và smoke test**
- [x] **Milestone 2: Xây dựng quy tắc dữ liệu và manifest**
- [x] **Milestone 3: Tự động tạo dữ liệu TTS (Edge-TTS)**
- [x] **Milestone 4: Thu thập giọng người thật đa vùng miền**
- [x] **Milestone 5: Chuẩn hóa audio, cắt mẫu và kiểm soát chất lượng**
- [x] **Milestone 6: Phân chia tập dữ liệu theo người nói (Speaker-disjoint split)**
- [x] **Milestone 7: Tạo feature (MFCC/Log-Mel) và huấn luyện mô hình Baseline**
- [x] **Milestone 8: Tăng cường dữ liệu có kiểm soát (Augmentation)**
- [x] **Milestone 9: Đánh giá mô hình tự động (Recall: 93.3%, Latency: 2.48ms)**
- [x] **Milestone 10: Chọn ngưỡng kích hoạt và xử lý làm mượt theo thời gian (Zero Chattering)**
- [x] **Milestone 11: Lượng tử hóa INT8 và kiểm tra tương đương (100% Agreement, 5.62 KB TFLite)**
- [x] **Milestone 12: Đóng gói model phát hành (`run_pipeline.py`) (Full Pipeline 45s, vika-v1.0.0, SHA-256)**
- [x] **Milestone 13: Xác minh Runtime trên PC trước khi nạp vi điều khiển (Latency 0.50ms, Recall 93.3%, Zero Chattering)**
- [x] **Milestone 14: Tích hợp thử nghiệm Runtime trên ESP32-S3 (Project độc lập `firmware-test/kws-test/`, Flash 286KB, Free SRAM 281KB, Zero PSRAM, 69/69 Unit Tests PASS)**
- [x] **Milestone 15: Kết nối trực tiếp với micro INMP441 qua cơ chế Single Reader (Audio Dispatcher, Pre-roll 600ms, Free SRAM 174KB, 74/74 Unit Tests PASS)**
- [ ] **Milestone 16: Kích hoạt Loa thông minh bằng ViKa (thay thế nút BOOT)**
- [ ] **Milestone 17: Nghiệm thu toàn diện trên phần cứng thật và phát hành v1.0**

---

## 4. Hướng Dẫn Chạy Pipeline Tự Động (MLOps Pipeline CLI)

Toàn bộ vòng đời dự án ViKa KWS có thể được điều phối tự động chỉ với 1 câu lệnh qua [scripts/run_pipeline.py](file:///c:/Users/zcaub/smart-speaker-esp32/vika-kws/scripts/run_pipeline.py):

```bash
# 1. Chạy trọn vẹn toàn bộ 7 công đoạn (End-to-End Fail-Fast)
python scripts/run_pipeline.py --stage all

# 2. Hoặc thực thi từng công đoạn độc lập:
python scripts/run_pipeline.py --stage validate-data   # Kiểm tra âm học & speaker-disjoint
python scripts/run_pipeline.py --stage train           # Huấn luyện DS-CNN augmented
python scripts/run_pipeline.py --stage evaluate        # Đánh giá tự động trên Test set
python scripts/run_pipeline.py --stage tune-trigger    # Khóa trigger & mô phỏng stream chống rung
python scripts/run_pipeline.py --stage export          # Xuất ONNX, INT8, TFLite (5.62 KB)
python scripts/run_pipeline.py --stage verify          # Parity check 6 điều kiện âm học biên
python scripts/run_pipeline.py --stage package         # Tạo gói artifacts/vika-v1.0.0 & zip
```

### Cấu Trúc Gói Phát Hành (`artifacts/vika-v1.0.0/`)
```text
artifacts/vika-v1.0.0/
├── model.tflite          # FlatBuffers INT8 nhị phân (5.62 KB, Magic 'TFL3')
├── model_data.h          # C Header mảng byte cho ESP-IDF C/C++
├── model_metadata.json   # Thông số kiến trúc, shape [1, 49, 40, 1] và bộ nhớ
├── thresholds.json       # Ngưỡng kích hoạt 0.50, cooldown 1.5s, VAD gate
├── labels.txt            # Nhãn phân loại: other, vika
├── metrics.json          # Chỉ số nghiệm thu: Recall 93.3%, Latency 2.37ms
├── evaluation_report.md  # Báo cáo đánh giá chi tiết
├── README.md             # Hướng dẫn tích hợp cho kỹ sư firmware
└── SHA256SUMS            # Mã băm toàn vẹn SHA-256 cho từng file
```
