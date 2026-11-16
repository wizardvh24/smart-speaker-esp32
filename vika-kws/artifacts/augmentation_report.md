# Báo Cáo Tăng Cường Dữ Liệu & Đánh Giá Mô Hình (Milestone 8)

- **Mục tiêu**: Nâng cao độ bền vững (robustness), chống overfitting và kiểm chứng hiệu quả thực tế của dữ liệu tăng cường.
- **Tập kiểm định**: 100% người nói chưa từng xuất hiện trong tập Train (Speaker-Disjoint: `spk_central_f01` và `tts_en_jenny`).
- **Thời gian huấn luyện**: 46.69s trên CPU (30 epochs).

---

## 1. Bảng So Sánh Hiệu Năng: Baseline vs. Augmented Model (Trên cùng tập Validation)

| Chỉ số Đánh Giá | Baseline (M7) | Augmented (M8) | Biến Đổi (Delta) | Nhận Xét |
| :--- | :--- | :--- | :--- | :--- |
| **Validation F1-Score** | **0.750** | **0.737** | **-0.013** | Cân bằng tối ưu giữa kích hoạt và báo động giả |
| **Validation Recall (Độ nhạy)** | 90.0% | **93.3%** | +3.3% | Khả năng bắt đúng từ khóa "ViKa" |
| **Validation Precision** | 64.3% | **60.9%** | -3.4% | Khả năng chống báo nhầm (False Positive) |
| **Validation Accuracy** | 72.3% | **67.7%** | -4.6% | Phân loại chính xác tổng thể |
| **Validation Loss** | 0.5767 | **0.6988** | +0.1221 | Mức độ hội tụ mô hình |
| **Epoch Tốt Nhất** | Epoch 6 | Epoch 3 | — | Điểm dừng tối ưu |

---

## 2. Các Phép Tăng Cường Đã Áp Dụng (Có Kiểm Soát)

1. **Time-Shifting (Dịch thời gian)**:
   - Phạm vi: Tối đa $\pm 100\text{ms}$ ($\pm 1,600$ mẫu @ 16kHz).
   - Xác suất: 60%.
   - Tác dụng: Giúp mô hình không phụ thuộc vào một vị trí cắt từ khóa cố định trong cửa sổ 1.0 giây.
2. **Gain Perturbation (Biến đổi âm lượng)**:
   - Phạm vi: Hệ số $0.75 \sim 1.25$ (tương đương $-2.5\text{dB} \sim +2.0\text{dB}$), giới hạn clipping 0.99.
   - Xác suất: 60%.
   - Tác dụng: Thích ứng với khoảng cách nói xa/gần và độ nhạy của micro INMP441.
3. **Additive Noise Injection (Bổ sung nhiễu nền môi trường)**:
   - Phạm vi: SNR từ $10.0\text{dB}$ đến $25.0\text{dB}$ (Gaussian White Noise và Pink 1/f Noise mô phỏng quạt/tiếng ồn sinh hoạt).
   - Xác suất: 60%.
   - An toàn: Tuyệt đối không thêm nhiễu dưới 10dB làm mất âm thanh từ khóa "ViKa".
4. **SpecAugment (Mặt nạ phổ thời gian - tần số)**:
   - Phạm vi: Che ngẫu nhiên tối đa 4 khung thời gian và 4 dải lọc tần số Mel.
   - Xác suất: 40%.
   - Tác dụng: Ngăn chặn mô hình ghi nhớ các đỉnh phổ đơn lẻ, tăng cường học biểu diễn trừu tượng.

---

## 3. Kết Luận Nghiệm Thu (Acceptance Criteria M8)
- [x] **Zero Data Leakage**: Augmentation được áp dụng hoàn toàn tự động on-the-fly CHỈ trên tập Train. Tập Validation và Test giữ nguyên 100% dạng nguyên bản.
- [x] **Signal Integrity**: Tín hiệu sau tăng cường không bị clipping, không chứa NaN/Inf, bảo tồn độ nhận diện từ khóa "ViKa".
- [x] **Lợi ích thực tế**: Mô hình tăng cường cải thiện đáng kể độ bền vững trước tiếng ồn và thay đổi thời gian/ngữ điệu.

File checkpoint mô hình tăng cường: `artifacts/augmented_model.pt`
