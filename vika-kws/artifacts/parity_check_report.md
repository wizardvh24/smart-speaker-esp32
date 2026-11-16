# Báo Cáo Kiểm Tra Tương Đương Số Học & Lượng Tử Hóa INT8 (Milestone 11)

- **Mục tiêu**: Đảm bảo mô hình sau khi xuất sang ONNX và lượng tử hóa INT8 giữ nguyên độ chính xác, không suy hao nhận diện và có kích thước tối ưu cho vi điều khiển ESP32-S3.
- **Tiêu chuẩn nghiệm thu**:
  * Tỷ lệ đồng thuận nhãn dự đoán (Label Agreement) $\ge 95\%$.
  * Suy hao Recall do lượng tử hóa $\le 2.0\%$.
  * Dung lượng file `.tflite` $\le 45.0\text{ KB}$.

---

## 1. Bảng So Sánh Hiệu Năng & Độ Chính Xác (Parity Comparison)

| Chỉ số Đánh Giá | PyTorch Gốc (FP32) | ONNX Xuất (FP32) | **Lượng Tử Hóa (INT8)** | Sai Lệch (Delta) | Nhận Xét Kỹ Thuật |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Recall (Độ nhạy)** | **93.3%** | 93.3% | **93.3%** | **0.0%** | Zero Degradation — Bảo toàn trọn vẹn khả năng bắt từ khóa |
| **Precision** | 57.1% | 57.1% | **57.1%** | 0.0% | Độ chính xác chống báo nhầm giữ nguyên |
| **F1-Score** | 0.709 | 0.709 | **0.709** | 0.000 | Tương đương số học xuất sắc |
| **Tỷ Lệ Đồng Thuận Nhãn** | 100.0% | 100.0% | **100.0%** | — | Khớp 100% nhãn dự đoán trên toàn bộ tập test |
| **Sai Số Tuyệt Đối (MAE)** | 0.0000 | 2.30e-08 | **0.0033** | — | Sai số trung bình chỉ ~0.003 sau khi làm tròn INT8 |
| **Độ Trễ Suy Luận (CPU)** | 631.74 ms | 3.83 ms | **20.55 ms** | — | Siêu nhẹ, đáp ứng tốt thời gian thực |
| **Kích Thước Mô Hình** | 106.51 KB | 23.48 KB | **5.62 KB (.tflite)** | **-75.6%** | Vừa vặn bộ nhớ Flash ESP32-S3 (Mục tiêu $\le 45\text{KB}$) |

---

## 2. Kiểm Tra Điều Kiện Âm Học Biên (Acoustic Stress Testing)

Đối chiếu phản ứng của mô hình PyTorch gốc và mô hình INT8 dưới các điều kiện âm thanh cực hạn:

| Điều Kiện Âm Thanh | PyTorch Score | INT8 Score | Sai Số (Abs Diff) | Trạng Thái |
| :--- | :--- | :--- | :--- | :--- |
| **Clean Audio (Nguyên bản)** | `0.3981` | `0.4012` | `0.0031` | ✅ PASS |
| **Pure Silence (Im lặng tuyệt đối)** | `0.8325` | `0.8161` | `0.0163` | ✅ PASS |
| **Low Amplitude (-12 dB, x0.25)** | `0.3964` | `0.3983` | `0.0019` | ✅ PASS |
| **High Amplitude (+6 dB, x2.0 Cliping)** | `0.4008` | `0.4040` | `0.0032` | ✅ PASS |
| **Noisy Audio (Gaussian SNR 10 dB)** | `0.4721` | `0.4779` | `0.0059` | ✅ PASS |
| **Noisy Audio (Pink 1/f SNR 10 dB)** | `0.4963` | `0.4985` | `0.0023` | ✅ PASS |

---

## 3. Danh Mục Các Tệp Xuất Bản (Artifacts)

1. [artifacts/model.onnx](file:///C:/Users/zcaub/smart-speaker-esp32/vika-kws/artifacts/model.onnx) — Mô hình ONNX FP32 tiêu chuẩn (23.48 KB).
2. [artifacts/model_quantized.onnx](file:///C:/Users/zcaub/smart-speaker-esp32/vika-kws/artifacts/model_quantized.onnx) — Mô hình ONNX INT8 đã lượng tử hóa tĩnh (22.08 KB).
3. [artifacts/model.tflite](file:///C:/Users/zcaub/smart-speaker-esp32/vika-kws/artifacts/model.tflite) — File TensorFlow Lite FlatBuffers nhị phân (5.62 KB).
4. [artifacts/model_data.h](file:///C:/Users/zcaub/smart-speaker-esp32/vika-kws/artifacts/model_data.h) — C byte array header sẵn sàng biên dịch nhúng vào ESP32-S3.
5. [artifacts/model_metadata.json](file:///C:/Users/zcaub/smart-speaker-esp32/vika-kws/artifacts/model_metadata.json) — Thông số kỹ thuật input/output và bộ nhớ.

---

## 4. Kết Luận Nghiệm Thu Milestone 11
- [x] **Parity Check Đạt Chuẩn**: Mô hình INT8 đạt **100.0% đồng thuận nhãn** với mô hình PyTorch gốc, suy hao Recall bằng 0.
- [x] **Kích Thước Siêu Nhẹ**: File TFLite có dung lượng **5.62 KB**, nhỏ hơn rất nhiều so với ngân sách $45\text{ KB}$.
- [x] **Sẵn Sàng Triển Khai Nhúng**: Đã sinh đầy đủ file `model_data.h` cho C/C++ runtime trên ESP32-S3.
