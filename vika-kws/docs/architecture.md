# Kiến trúc Kỹ thuật ViKa KWS (System Architecture)

Tài liệu này mô tả chi tiết đường đi của luồng âm thanh, cấu hình phần cứng đã xác minh từ firmware hiện tại, kiến trúc mô hình học sâu (Deep Learning Model) và cơ chế phân phối dữ liệu không xung đột (Single I2S Reader).

---

## 1. Hiện trạng Phần cứng & Firmware Đã Xác Minh (Verified Baseline)

Dựa trên việc kiểm tra trực tiếp mã nguồn firmware tại `main/` và cấu hình build `sdkconfig`:

| Hạng mục | Thông số đã kiểm chứng từ code | Vị trí file trong dự án |
| :--- | :--- | :--- |
| **Vi điều khiển** | ESP32-S3 (Xtensa dual-core LX7 @ 240MHz, có tập lệnh vector SIMD PIE) | `sdkconfig`: `CONFIG_IDF_TARGET="esp32s3"` |
| **Cấu hình PSRAM** | **Không sử dụng PSRAM** (`# CONFIG_SPIRAM is not set`), chạy hoàn toàn trên Internal SRAM | `sdkconfig` |
| **Bộ nhớ Flash & Phân vùng** | Cấu hình Flash 2MB, phân vùng `singleapp` (Factory app tối đa **1,048,576 bytes**) | `sdkconfig`: `partitions_singleapp.csv` |
| **Kích thước Firmware hiện tại** | File `smart-speaker-esp32.bin` nặng **923,888 bytes** (~902 KB, chiếm **88.1%** phân vùng app) | `build/smart-speaker-esp32.bin` |
| **Microphone** | INMP441 MEMS giao tiếp I2S số | `main/board/board_pins.h` (GPIO 4, 5, 6) |
| **Cấu hình I2S RX** | 16,000 Hz, Philips mode, 32-bit slot, Hardware Mono Left (`slot_mask = I2S_STD_SLOT_LEFT`) | `main/audio/audio_input.c` |
| **Xử lý tín hiệu trước** | Lấy 16-bit cao (`>> 16`), lọc thông cao IIR 80Hz (`alpha = 0.9695f`), Gain x5.0, Soft Limiter | `main/audio/audio_input.c` |
| **Xả nhiễu khởi động** | Đọc bỏ 6 frame (~120ms) lúc mở I2S để triệt tiêu tiếng bụp (DC transient pop) | `main/audio/audio_input.c` |
| **Đầu ra âm thanh của Mic** | PCM Signed 16-bit Mono (`int16_t`), mỗi frame 20ms = 320 mẫu = 640 bytes | `main/audio/audio_input.c` |

> [!WARNING]
> **Rủi ro kích thước Flash**: Phân vùng ứng dụng hiện tại chỉ còn trống khoảng **$124\text{ KB}$** ($1048576 - 923888$). Do đó, mô hình ViKa KWS sau khi lượng tử hóa INT8 bắt buộc phải $\le 45\text{ KB}$ và mã nguồn runtime TFLM không được vượt quá $70\text{ KB}$, HOẶC cần nâng cấp cấu hình flash lên 4MB/16MB trong `sdkconfig` trước khi tích hợp vào firmware chính.

---

## 2. Đường đi của Luồng Âm thanh (Audio Pipeline Architecture)

Khi tích hợp Wake Word ViKa, vi điều khiển phải luôn luôn lắng nghe mà **không được phép tạo xung đột I2S DMA**. Thiết kế tuân thủ nguyên tắc **Single I2S Reader**:

```text
                           [Micro INMP441]
                                  │
                                  ▼
                   [i2s_channel_read (rx_chan)]
                   (Luồng đọc duy nhất - Priority 6)
                                  │
                 ┌────────────────┴────────────────┐
                 ▼                                 ▼
      [KWS Sliding Buffer]               [Pre-roll RingBuffer]
     (1.0 giây = 16,000 mẫu)             (400ms = 6,400 mẫu)
                 │                                 │
                 ▼                                 │
       [Feature Extraction]                        │
       (Tính 40 dải MFCC)                          │
                 │                                 │
                 ▼                                 │
       [DS-CNN Model INT8]                         │
                 │                                 │
                 ▼                                 │
       [Trigger Logic >= 0.82]                     │
                 │                                 │
         (Phát hiện ViKa!)                         │
                 │                                 │
                 ├─────────────────────────────────┘
                 ▼
       [Phát âm Ting Chime C6]
                 │
                 ▼
       [Chuyển State sang LISTENING]
                 │
                 ▼
       (Gửi 400ms Pre-roll + Stream dữ liệu tiếp theo lên Server)
```

### Chi tiết 2 bộ đệm:
1. **KWS Sliding Buffer (Cửa sổ trượt nhận diện)**:
   - Chứa đúng **16,000 mẫu âm thanh (1.0 giây)** liên tục gần nhất.
   - Mỗi chu kỳ 100ms (1,600 mẫu mới), cửa sổ trượt dịch chuyển và gọi inference một lần.
2. **Pre-roll RingBuffer (Bộ đệm chống nuốt từ đầu câu)**:
   - Chứa 400ms âm thanh gần nhất.
   - Khi người dùng nói *"ViKa, bật đèn lên"*, chữ *"ViKa"* kích hoạt model, và ngay sau đó từ *"bật đèn lên"* sẽ không bị mất mili-giây nào vì đoạn đầu đã nằm trong Pre-roll RingBuffer để đẩy thẳng lên Server.

---

## 3. So sánh & Lựa chọn Kiến trúc Mô hình (Model Comparison)

Chúng ta so sánh 3 kiến trúc học sâu phổ biến cho tác vụ Keyword Spotting (KWS):

| Tiêu chí | Standard 2D CNN | Depthwise Separable CNN (DS-CNN) | CRNN (CNN + GRU/LSTM) |
| :--- | :--- | :--- | :--- |
| **Số phép tính (MACs)** | Cao (~15 – 25 triệu) | **Rất thấp (~2 – 5 triệu)** (Giảm 80%) | Trung bình (~8 – 12 triệu) |
| **Kích thước trọng số (INT8)**| ~80 KB – 150 KB | **~25 KB – 45 KB** | ~50 KB – 90 KB |
| **Thời gian chạy trên ESP32-S3**| ~45 – 60 ms | **~12 – 22 ms (có ESP-NN)** | ~35 – 50 ms |
| **Bộ nhớ RAM Tensor Arena** | ~50 KB | **~28 KB – 38 KB** | ~60 KB – 80 KB (tốn bộ nhớ trạng thái ẩn) |
| **Độ nhạy nhận diện từ khóa** | Tốt | **Rất tốt (SOTA trên KWS nhúng)** | Rất tốt trên chuỗi dài |
| **Khả năng lượng tử hóa INT8** | Dễ dàng | **Cực kỳ thân thiện với INT8** | Dễ lỗi bão hòa cổng nhớ RNN |

👉 **LỰA CHỌN ĐỀ XUẤT: Depthwise Separable CNN (DS-CNN)**.  
Đây là kiến trúc tiêu chuẩn công nghiệp được Google và ARM chứng minh đạt độ chính xác tương đương CNN truyền thống nhưng giảm tới 80% dung lượng RAM và số phép tính toán.

---

## 4. So sánh & Lựa chọn Runtime Triển khai trên ESP32-S3

| Tiêu chí | TensorFlow Lite for Microcontrollers (esp-tflite-micro) | Edge Impulse C++ SDK | Custom Pure-C Inference Engine |
| :--- | :--- | :--- | :--- |
| **Hỗ trợ ESP-IDF v6.0** | Cần kiểm tra component compatibility | Thư viện C++ độc lập, tương thích tốt | 100% tương thích mọi phiên bản |
| **Tăng tốc phần cứng SIMD** | Hỗ trợ qua thư viện **ESP-NN** | Hỗ trợ qua ESP-NN tích hợp | Phải tự viết tay ASM/Intrinsics |
| **Độ phức tạp tích hợp** | Trung bình (đăng ký qua component registry) | Thấp (kéo thả folder mã nguồn C++) | Rất cao (dễ phát sinh lỗi toán tử) |
| **Bảo trì và cập nhật** | Được cộng đồng Espressif hỗ trợ chính thức | Phụ thuộc nền tảng Edge Impulse | Phải tự bảo trì toàn bộ |

👉 **CHIẾN LƯỢC TRIỂN KHAI**:
1. **Lựa chọn chính**: Sử dụng **TensorFlow Lite for Microcontrollers (TFLM)** kết hợp module tăng tốc vector **ESP-NN** của Espressif.
2. **Phương án dự phòng (Fallback)**: Nếu `esp-tflite-micro` gặp lỗi không tương thích với toolchain ESP-IDF v6.0, chúng ta sẽ chuyển sang xuất mã nguồn C++ qua **Edge Impulse SDK** mà không cần thay đổi kiến trúc mô hình hay dữ liệu.

---

## 5. Đảm bảo Tính Nhất quán Đặc trưng Âm học (Feature Parity)

Một trong những nguyên nhân phổ biến nhất khiến model KWS "chạy tốt trên PC nhưng điếc hoàn toàn trên vi điều khiển" là **sự sai lệch giữa thuật toán tính MFCC của Python và của C**.

### Kế hoạch kiểm soát chất lượng (Feature Parity Plan):
1. **Cấu hình trích xuất đặc trưng cố định**:
   - Tần số lấy mẫu: `16,000 Hz`.
   - Độ dài cửa sổ FFT: `480 mẫu` (30ms) với hàm cửa sổ `Hann`.
   - Bước nhảy khung (Hop length): `320 mẫu` (20ms).
   - Số dải lọc Mel (Mel Filterbanks): `40 dải`, dải tần số từ `100 Hz` đến `7,800 Hz`.
   - Lấy logarit tự nhiên: $\log(E + 10^{-6})$.
   - Kích thước ma trận đầu vào mô hình: $49 \times 40$ (49 khung thời gian $\times$ 40 kênh tần số).
2. **Xác minh số học**:
   - Viết test suite so sánh ma trận đặc trưng giữa script Python và module C với 5 file âm thanh mẫu chuẩn.
   - Sai số trung bình tuyệt đối (**Mean Absolute Error - MAE**) giữa Python và C bắt buộc phải $< 0.03$.
