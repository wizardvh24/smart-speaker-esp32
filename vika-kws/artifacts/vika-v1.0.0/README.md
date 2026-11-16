# ViKa KWS Model Release v1.0.0

Gói mô hình Edge AI Keyword Spotting **"ViKa"** triển khai cho vi điều khiển **ESP32-S3**.

## 1. Thông số Kỹ thuật
- **Kiến trúc**: Depthwise Separable CNN (`DSCNNSmall`, 5,314 tham số)
- **Định dạng**: TensorFlow Lite FlatBuffers (`model.tflite`, Magic `TFL3`, INT8)
- **Dung lượng**: 5.62 KB (Flash) | Tensor Arena ~32 KB (SRAM, Zero PSRAM)
- **Đầu vào**: 1.0 giây âm thanh 16,000 Hz, 1 kênh Mono, 16-bit PCM Signed
- **Đặc trưng**: 49 frames x 40 Mel filterbanks (Log-Mel Spectrogram)
- **Độ nhạy (Recall)**: 93.3% trên tập người nói chưa từng gặp (Unseen Speakers)

## 2. Hướng dẫn Tích hợp Firmware ESP-IDF
1. Sao chép [model_data.h](file:///C:/Users/zcaub/smart-speaker-esp32/vika-kws/artifacts/vika-v1.0.0/model_data.h) vào thư mục `main/` của dự án ESP-IDF.
2. Cấu hình TensorFlow Lite Micro:
   ```c
   #include "model_data.h"
   #include "tensorflow/lite/micro/micro_interpreter.h"

   // Khởi tạo model từ mảng byte
   const tflite::Model* model = tflite::GetModel(g_model_data);
   if (model->version() != TFLITE_SCHEMA_VERSION) {
       ESP_LOGE("KWS", "Schema mismatch!");
   }

   // Khởi tạo Tensor Arena trong Internal SRAM (không cần PSRAM)
   constexpr int kTensorArenaSize = 36 * 1024;
   uint8_t tensor_arena[kTensorArenaSize];
   ```
3. Xem chi tiết cấu hình kích hoạt tại `thresholds.json`.
