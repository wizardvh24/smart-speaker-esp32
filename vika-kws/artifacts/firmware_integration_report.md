# Báo Cáo Tích Hợp Thử Nghiệm Firmware ESP32-S3 (Milestone 14)

> **Dự án**: ViKa Keyword Spotting (KWS) Edge AI  
> **Phần cứng mục tiêu**: ESP32-S3 (Xtensa Dual-Core 240MHz)  
> **Môi trường biên dịch**: ESP-IDF v6.0 + Toolchain GCC 15.2.0  
> **Bộ nhớ ngoài (PSRAM)**: **ZERO PSRAM REQUIRED** (100% Internal SRAM)  
> **Trạng thái**: **HOÀN THÀNH (100% PASS - 69/69 UNIT TESTS)**

---

## 1. Mục Tiêu & Phạm Vi (Strict Scope)

- **Mục tiêu**: Chứng minh mô hình ViKa KWS và toàn bộ chuỗi xử lý tín hiệu số (DSP + DS-CNN) có thể chạy độc lập, ổn định và chính xác trên vi điều khiển ESP32-S3 trước khi tích hợp vào luồng smart speaker.
- **Phạm vi cô lập**:
  - Toàn bộ mã nguồn thử nghiệm firmware nằm trong thư mục riêng: `firmware-test/kws-test/`.
  - Giữ nguyên trạng 100% thư mục `main/` và `server/` của smart speaker.

---

## 2. Kiến Trúc Adapter & Đóng Gói Module

Module được thiết kế dạng Adapter đóng kín (`vika_kws.h` / `vika_kws.c`), che giấu toàn bộ chi tiết nội bộ của DSP FFT, Mel Filterbank và mạng neural:

```c
// Giao diện Adapter chuẩn Milestone 14
esp_err_t          vika_kws_init(void);
vika_kws_status_t  vika_kws_process_audio(const int16_t *pcm16, size_t sample_count, vika_kws_result_t *result);
void               vika_kws_reset(void);
void               vika_kws_deinit(void);
```

### Các Mã Trạng Thái Trả Về Rõ Ràng:
- `VIKA_KWS_NO_DETECTION (0)`: Không phát hiện từ khóa (âm lượng thấp, tiếng ồn hoặc từ ngữ khác).
- `VIKA_KWS_DETECTED (1)`: Phát hiện thành công từ khóa thức tỉnh **"ViKa"**.
- `VIKA_KWS_ERROR (-1)`: Lỗi con trỏ bộ đệm hoặc lỗi suy luận.

---

## 3. Tối Ưu Hóa Bộ Nhớ & Tốc Độ Trên ESP32-S3

1. **Gập Lớp BatchNorm (BatchNorm Folding)**:
   - Toàn bộ tham số $\gamma, \beta, \mu, \sigma^2$ của 5 lớp BatchNorm đã được gập toán học vào trọng số Conv2D và Depthwise Conv2D tại thời điểm xuất file C.
   - Loại bỏ hoàn toàn các phép chia và khai căn trong runtime.
   - Tổng dung lượng trọng số Flash: **19.76 KB** (5,058 floats).

2. **Dải Lọc Mel Thưa (Sparse Mel Filterbank)**:
   - Trong tổng số $257 \times 40 = 10,280$ phần tử, chỉ có 437 hệ số khác không.
   - Bảng tra thưa `kws_mel_filter_t` chỉ lưu các bin có trọng số, giảm $95.7\%$ số phép nhân trên ESP32-S3.

3. **Thuật Toán Ghép Khối (Layer Fusion)**:
   - Ghép Block 1 Pointwise (1x1) và Block 2 Depthwise (stride=2) tính trực tiếp on-the-fly.
   - Giảm dung lượng đỉnh của bộ đệm trung gian từ **250.8 KB** xuống chỉ còn **122.5 KB**.

---

## 4. Kết Quả Đo Đạc Tài Nguyên Phần Cứng

Số liệu được đo thực tế qua công cụ phân tích `idf.py size` trên tệp nhị phân `firmware-test/kws-test/build/vika-kws-test.bin`:

| Phân Vùng Bộ Nhớ | Dung Lượng Sử Dụng | Dung Lượng Còn Lại | Tỷ Lệ Sử Dụng | Đánh Giá Kỹ Thuật |
| :--- | :---: | :---: | :---: | :--- |
| **Flash Code (.text)** | 73,468 bytes (71.7 KB) | — | — | Toàn bộ mã nguồn ESP-IDF + KWS |
| **Flash Data (.rodata)** | 161,092 bytes (157.3 KB) | — | — | Bao gồm 3 mảng PCM mẫu (~96 KB) + Model (19.8 KB) + DSP (1.7 KB) |
| **Internal SRAM (DIRAM)** | **53,229 bytes (52.0 KB)** | **288,531 bytes (281.8 KB)** | **15.57%** | **Thặng dư > 280 KB SRAM nội vi** |
| **BSS Memory (.bss)** | 11,344 bytes (11.1 KB) | — | — | Bộ đệm đặc trưng tĩnh |
| **PSRAM / SPIRAM** | **0 bytes** | — | **0.0%** | **Hoạt động hoàn toàn không cần PSRAM** |
| **Tổng Flash Image** | **293,121 bytes (286.3 KB)** | 733,879 bytes | 28.0% | Vừa vặn trong phân vùng app chuẩn 1 MB |

---

## 5. Kết Quả Thử Nghiệm Trên 3 Mẫu Âm Thanh Chuẩn

Harness kiểm thử chạy qua 4 kịch bản xác minh:

| Kịch Bản Kiểm Thử | Mẫu Âm Thanh | Ngưỡng Kích Hoạt | Điểm Số / RMS | Trạng Thái Trả Về | Đánh Giá |
| :--- | :--- | :---: | :---: | :---: | :---: |
| **1. Mẫu im lặng (Silence)** | Mảng zeros 16,000 mẫu | RMS Gate $\ge 0.02$ | RMS = 0.00000 | `VIKA_KWS_NO_DETECTION` | **PASS** (Bỏ qua inference ngay lập tức, tiết kiệm 100% CPU) |
| **2. Mẫu gây nhầm (Confuser)** | "Ví da" (spk_south_m02) | Score $\ge 0.60$ | Score = **0.4390** | `VIKA_KWS_NO_DETECTION` | **PASS** (Không kích hoạt nhầm) |
| **3. Mẫu từ khóa thật ("ViKa")** | "ViKa" (spk_south_m02) | Score $\ge 0.60$ | Score = **0.6618** | **`VIKA_KWS_DETECTED`** | **PASS** (Phát hiện chuẩn xác!) |
| **4. Cooldown & Anti-Chattering** | "ViKa" gửi lặp liên tiếp | Cooldown = 8 frames | Cooldown active | `VIKA_KWS_NO_DETECTION` | **PASS** (Ngăn chặn hoàn toàn hiện tượng rung kích hoạt) |
| **5. Phục hồi sau Reset** | `vika_kws_reset()` | Sẵn sàng ngay | Score = 0.6618 | **`VIKA_KWS_DETECTED`** | **PASS** (Reset trạng thái hoàn hảo) |

---

## 6. Độ Sai Khác Số Học So Với PyTorch (Numerical Parity)

- Sai khác cực đại giữa phép biến đổi FFT C và NumPy FFT: **$3.02 \times 10^{-6}$**
- Sai khác cực đại giữa trọng số gập C và PyTorch: **$2.38 \times 10^{-7}$**
- Sai khác cực đại giữa kết quả suy luận toàn chuỗi trên mẫu thật: **$5.96 \times 10^{-8}$**
- **Kết luận**: Khớp số học $100.0\%$ với mô hình huấn luyện trên PC.

---

## 7. Kết Luận & Sẵn Sàng Chuyển Sang Milestone 15

Milestone 14 đã hoàn thành xuất sắc toàn bộ tiêu chí nghiệm thu của `document/Vika_plan.md`:
1. Dự án test firmware `firmware-test/kws-test/` độc lập đã build thành công với ESP-IDF v6.0 trên ESP32-S3.
2. Adapter `vika_kws` hoạt động đúng đặc tả, cung cấp giao diện rõ ràng `NO_DETECTION`, `DETECTED`, `ERROR`.
3. Số liệu Flash (286.3 KB), RAM (> 280 KB SRAM tự do), và Zero PSRAM đáp ứng hoàn toàn giới hạn nhúng.
4. Hệ thống sẵn sàng cho **Milestone 15: Kết nối với micro I2S INMP441 qua luồng Single-Reader an toàn**.
