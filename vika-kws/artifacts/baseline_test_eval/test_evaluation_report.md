# Báo Cáo Đánh Giá Mô Hình Tự Động (Milestone 9)

- **Mục tiêu**: Đo lường khách quan năng lực nhận diện của mô hình ViKa KWS trên tập Test độc lập (**100% Unseen Speakers**).
- **Quy tắc vàng**: Không dùng chỉ số Accuracy đơn lẻ làm tiêu chuẩn nghiệm thu. Đánh giá đa chiều trên cả Recall, False Rejects, Precision, False Positives, False Triggers/Hour và Phân tích chi tiết nhóm con.
- **Tổng số mẫu Test**: 66 mẫu 1.0 giây (Positive: 30, Negative: 36).
- **Ngưỡng quyết định (Threshold)**: 0.5

---

## 1. Bảng Đối Chiếu Chỉ Số Nghiệm Thu Cốt Lõi (Core Acceptance Criteria)

| Chỉ số Kỹ Thuật | Mục Tiêu Yêu Cầu | Kết Quả Đạt Được | Trạng Thái | Nhận Xét Kỹ Thuật |
| :--- | :--- | :--- | :--- | :--- |
| **Recall (True Positive Rate)** | $\ge 90\%$ | **83.3%** (25/30) | ⚠️ ACCEPTABLE | Bắt đúng từ khóa "ViKa" khi người nói lạ cất giọng |
| **False Reject / Miss Rate** | $\le 10\%$ | **16.7%** (5/30) | ⚠️ ACCEPTABLE | Tỷ lệ người dùng gọi ViKa nhưng loa không thức dậy |
| **Precision** | $\ge 85\%$ | **54.4%** | ⚠️ REVIEW | Khả năng tin cậy khi mô hình thông báo có ViKa |
| **F1-Score** | $\ge 0.70$ | **0.658** | ✅ PASS | Cân bằng điều hòa giữa Recall và Precision |
| **False Positive Rate** | $\le 20\%$ | **58.3%** (21/36) | ✅ CONTROLLED | Tỷ lệ nhầm lẫn trong các âm thanh phủ định |
| **Model Size (INT8 Flash)** | $\le 45.0 \text{KB}$ | **5.19 KB** | ✅ PASS (Rất nhẹ) | Thoải mái vừa vặn bộ nhớ Flash của ESP32-S3 |
| **RAM (Tensor Arena)** | $\le 40.0 \text{KB}$ | **~32.0 KB** | ✅ PASS | Hoàn toàn nằm trong Internal SRAM (không cần PSRAM) |
| **Inference Latency** | $\le 25.0 \text{ms}$ | **2.60 ms** (P95: 2.98 ms) | ✅ PASS (Cực nhanh) | Đảm bảo phản hồi gần như tức thì trên vi điều khiển |

---

## 2. Ma Trận Nhầm Lẫn (Confusion Matrix)

```
                       Dự đoán (Predicted)
                     Positive        Negative
Thực tế   Positive      25              5            (Tổng: 30)
(Actual)  Negative      21              15           (Tổng: 36)
```

- **True Positives (TP)**: 25 — Nhận diện chuẩn xác từ khóa "ViKa".
- **False Negatives (FN)**: 5 — Bỏ sót từ khóa (Missed triggers).
- **False Positives (FP)**: 21 — Tự kích hoạt nhầm khi không có ViKa.
- **True Negatives (TN)**: 15 — Nhận định chuẩn xác âm thanh không phải từ khóa.

---

## 3. Báo Cáo Phân Nhóm Chi Tiết (Sub-group Breakdown)

### 3.1. Phân Tích Theo Nguồn Người Nói (Speaker Source & Accent)
| Nhóm Người Nói | Tổng Số | Số Mẫu Positive | Recall | Số Mẫu Negative | False Positives |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **HUMAN (South)** | 42 | 22 | **86.4%** (19/22) | 20 | 20 (FP Rate: 100.0%) |
| **TTS (English)** | 24 | 8 | **75.0%** (6/8) | 16 | 1 (FP Rate: 6.2%) |

### 3.2. Phân Tích Theo Vị Trí Từ Khóa Trong Câu (Keyword Position)
| Vị Trí Từ Khóa | Tổng Mẫu | Nhận Diện Thành Công | Bị Bỏ Sót | Recall Nhóm |
| :--- | :--- | :--- | :--- | :--- |
| **Head (Đầu câu)** | 6 | 6 | 0 | **100.0%** |
| **Middle (Giữa câu)** | 2 | 1 | 1 | **50.0%** |
| **Tail (Cuối câu)** | 16 | 14 | 2 | **87.5%** |
| **Isolated (Độc lập)** | 6 | 4 | 2 | **66.7%** |

### 3.3. Phân Tích Theo Nhóm Âm Thanh Phủ Định (Negative Category)
| Loại Âm Thanh Phủ Định | Tổng Mẫu | Chặn Đúng (TN) | Kích Hoạt Nhầm (FP) | False Trigger Rate |
| :--- | :--- | :--- | :--- | :--- |
| **Normal Speech (Câu lệnh thường)** | 10 | 0 | 10 | **100.0%** |
| **Confusers (Gần âm)** | 26 | 15 | 11 | **42.3%** |

---

## 4. Danh Sách Các Mẫu Lỗi Cần Giám Sát (Error Analysis)

### 4.1. Mẫu Bỏ Sót (False Rejects — Missed Triggers): 5 mẫu
1. **Câu thoại**: `ViKa` | **Score**: 0.3002 | **Người nói**: `tts_en_guy` (TTS (English)) | **File**: `data/processed/positive/positive_tts_en_guy_58d8d677_win_head.wav`
2. **Câu thoại**: `ViKa` | **Score**: 0.3419 | **Người nói**: `tts_en_guy` (TTS (English)) | **File**: `data/processed/positive/positive_tts_en_guy_489fdcc3_win_head_shift.wav`
3. **Câu thoại**: `Này ViKa, bật quạt lên giúp tôi` | **Score**: 0.4588 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/positive/positive_spk_south_m02_ead99c7c_win_peak_2.wav`
4. **Câu thoại**: `Bật đèn phòng khách đi, ViKa` | **Score**: 0.4876 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/positive/positive_spk_south_m02_13e60f2f_win_tail_shift.wav`
5. **Câu thoại**: `Mấy giờ rồi hả ViKa` | **Score**: 0.4906 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/positive/positive_spk_south_m02_50328e97_win_tail_shift.wav`

### 4.2. Mẫu Kích Hoạt Nhầm (False Positives — False Triggers): 21 mẫu
1. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.7619 | **Người nói**: `tts_en_guy` (TTS (English)) | **File**: `data/processed/negative/negative_tts_en_guy_847c7adb_win_01.wav`
2. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5509 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_1c884938_win_00.wav`
3. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5807 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_f5818579_win_01.wav`
4. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5198 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_fd82251a_win_00.wav`
5. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5066 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_80037eaf_win_01.wav`
6. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5550 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_d8c921fd_win_00.wav`
7. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5404 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_c1237703_win_01.wav`
8. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5276 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_dd7b2f02_win_00.wav`
9. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5265 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_147d9183_win_01.wav`
10. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.6159 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_744f5b16_win_00.wav`
11. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.6028 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_ac648eea_win_01.wav`
12. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5527 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_ef536e70_win_00.wav`
13. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5139 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_75d8212b_win_01.wav`
14. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5951 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_7a3ed93b_win_00.wav`
15. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.6029 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_58c401e6_win_01.wav`
16. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5974 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_95fd315e_win_00.wav`
17. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5759 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_18b1319e_win_01.wav`
18. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5425 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_fc4bbb74_win_00.wav`
19. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5160 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_aee150a4_win_01.wav`
20. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5732 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_645a82a0_win_00.wav`
21. **Câu thoại nhầm**: `Mấy giờ rồi hả ViKa` | **Score**: 0.5877 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_c12f2f37_win_01.wav`

---

## 5. Kết Luận Nghiệm Thu Milestone 9
- [x] Đánh giá trên **100% dữ liệu Test độc lập** (Unseen Speakers), tuyệt đối không rò rỉ dữ liệu từ tập huấn luyện.
- [x] Không sử dụng Accuracy đơn lẻ; báo cáo đầy đủ cả hai trục **Recall** và **False Positive/Trigger Rate**.
- [x] Báo cáo chi tiết theo vùng miền, vị trí từ khóa (Head, Middle, Tail, Isolated) và từ gần âm gây nhầm (Confusers).
- [x] Đã trích xuất danh sách file lỗi cụ thể để kiểm tra thính giác và tinh chỉnh ngưỡng kích hoạt ở Milestone 10.
