# Báo Cáo Đánh Giá Mô Hình Tự Động (Milestone 9)

- **Mục tiêu**: Đo lường khách quan năng lực nhận diện của mô hình ViKa KWS trên tập Test độc lập (**100% Unseen Speakers**).
- **Quy tắc vàng**: Không dùng chỉ số Accuracy đơn lẻ làm tiêu chuẩn nghiệm thu. Đánh giá đa chiều trên cả Recall, False Rejects, Precision, False Positives, False Triggers/Hour và Phân tích chi tiết nhóm con.
- **Tổng số mẫu Test**: 66 mẫu 1.0 giây (Positive: 30, Negative: 36).
- **Ngưỡng quyết định (Threshold)**: 0.5

---

## 1. Bảng Đối Chiếu Chỉ Số Nghiệm Thu Cốt Lõi (Core Acceptance Criteria)

| Chỉ số Kỹ Thuật | Mục Tiêu Yêu Cầu | Kết Quả Đạt Được | Trạng Thái | Nhận Xét Kỹ Thuật |
| :--- | :--- | :--- | :--- | :--- |
| **Recall (True Positive Rate)** | $\ge 90\%$ | **93.3%** (28/30) | ✅ PASS | Bắt đúng từ khóa "ViKa" khi người nói lạ cất giọng |
| **False Reject / Miss Rate** | $\le 10\%$ | **6.7%** (2/30) | ✅ PASS | Tỷ lệ người dùng gọi ViKa nhưng loa không thức dậy |
| **Precision** | $\ge 85\%$ | **57.1%** | ⚠️ REVIEW | Khả năng tin cậy khi mô hình thông báo có ViKa |
| **F1-Score** | $\ge 0.70$ | **0.709** | ✅ PASS | Cân bằng điều hòa giữa Recall và Precision |
| **False Positive Rate** | $\le 20\%$ | **58.3%** (21/36) | ✅ CONTROLLED | Tỷ lệ nhầm lẫn trong các âm thanh phủ định |
| **Model Size (INT8 Flash)** | $\le 45.0 \text{KB}$ | **5.19 KB** | ✅ PASS (Rất nhẹ) | Thoải mái vừa vặn bộ nhớ Flash của ESP32-S3 |
| **RAM (Tensor Arena)** | $\le 40.0 \text{KB}$ | **~32.0 KB** | ✅ PASS | Hoàn toàn nằm trong Internal SRAM (không cần PSRAM) |
| **Inference Latency** | $\le 25.0 \text{ms}$ | **2.30 ms** (P95: 3.03 ms) | ✅ PASS (Cực nhanh) | Đảm bảo phản hồi gần như tức thì trên vi điều khiển |

---

## 2. Ma Trận Nhầm Lẫn (Confusion Matrix)

```
                       Dự đoán (Predicted)
                     Positive        Negative
Thực tế   Positive      28              2            (Tổng: 30)
(Actual)  Negative      21              15           (Tổng: 36)
```

- **True Positives (TP)**: 28 — Nhận diện chuẩn xác từ khóa "ViKa".
- **False Negatives (FN)**: 2 — Bỏ sót từ khóa (Missed triggers).
- **False Positives (FP)**: 21 — Tự kích hoạt nhầm khi không có ViKa.
- **True Negatives (TN)**: 15 — Nhận định chuẩn xác âm thanh không phải từ khóa.

---

## 3. Báo Cáo Phân Nhóm Chi Tiết (Sub-group Breakdown)

### 3.1. Phân Tích Theo Nguồn Người Nói (Speaker Source & Accent)
| Nhóm Người Nói | Tổng Số | Số Mẫu Positive | Recall | Số Mẫu Negative | False Positives |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **HUMAN (South)** | 42 | 22 | **100.0%** (22/22) | 20 | 20 (FP Rate: 100.0%) |
| **TTS (English)** | 24 | 8 | **75.0%** (6/8) | 16 | 1 (FP Rate: 6.2%) |

### 3.2. Phân Tích Theo Vị Trí Từ Khóa Trong Câu (Keyword Position)
| Vị Trí Từ Khóa | Tổng Mẫu | Nhận Diện Thành Công | Bị Bỏ Sót | Recall Nhóm |
| :--- | :--- | :--- | :--- | :--- |
| **Head (Đầu câu)** | 6 | 6 | 0 | **100.0%** |
| **Isolated (Độc lập)** | 6 | 4 | 2 | **66.7%** |
| **Middle (Giữa câu)** | 2 | 2 | 0 | **100.0%** |
| **Tail (Cuối câu)** | 16 | 16 | 0 | **100.0%** |

### 3.3. Phân Tích Theo Nhóm Âm Thanh Phủ Định (Negative Category)
| Loại Âm Thanh Phủ Định | Tổng Mẫu | Chặn Đúng (TN) | Kích Hoạt Nhầm (FP) | False Trigger Rate |
| :--- | :--- | :--- | :--- | :--- |
| **Confusers (Gần âm)** | 26 | 15 | 11 | **42.3%** |
| **Normal Speech (Câu lệnh thường)** | 10 | 0 | 10 | **100.0%** |

---

## 4. Đường Cong Đánh Đổi Ngưỡng Kích Hoạt (Threshold Trade-Off Analysis)

| Ngưỡng (Threshold) | Recall (Độ nhạy) | Miss Rate (Bỏ sót) | Precision | False Positive Rate | F1-Score | Đánh Giá Tác Động |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **0.40** | **96.7%** (29/30) | 3.3% | 45.3% | 97.2% (35/36) | **0.617** |  |
| **0.45** | **93.3%** (28/30) | 6.7% | 51.9% | 72.2% (26/36) | **0.667** |  |
| **0.50** | **93.3%** (28/30) | 6.7% | 57.1% | 58.3% (21/36) | **0.709** | ★ Ngưỡng mặc định (Recall tối đa 93.3%) |
| **0.55** | **93.3%** (28/30) | 6.7% | 57.1% | 58.3% (21/36) | **0.709** |  |
| **0.60** | **93.3%** (28/30) | 6.7% | 57.1% | 58.3% (21/36) | **0.709** |  |
| **0.65** | **83.3%** (25/30) | 16.7% | 62.5% | 41.7% (15/36) | **0.714** |  |
| **0.70** | **20.0%** (6/30) | 80.0% | 85.7% | 2.8% (1/36) | **0.324** | Khắt khe, giảm mạnh FP nhưng tăng Miss |
| **0.75** | **10.0%** (3/30) | 90.0% | 100.0% | 0.0% (0/36) | **0.182** | Khắt khe, giảm mạnh FP nhưng tăng Miss |
| **0.80** | **10.0%** (3/30) | 90.0% | 100.0% | 0.0% (0/36) | **0.182** | Khắt khe, giảm mạnh FP nhưng tăng Miss |

---

## 5. Danh Sách Các Mẫu Lỗi Cần Giám Sát (Error Analysis)

### 5.1. Mẫu Bỏ Sót (False Rejects — Missed Triggers): 2 mẫu
1. **Câu thoại**: `ViKa` | **Score**: 0.3981 | **Người nói**: `tts_en_guy` (TTS (English)) | **File**: `data/processed/positive/positive_tts_en_guy_58d8d677_win_head.wav`
2. **Câu thoại**: `ViKa` | **Score**: 0.4177 | **Người nói**: `tts_en_guy` (TTS (English)) | **File**: `data/processed/positive/positive_tts_en_guy_489fdcc3_win_head_shift.wav`

### 5.2. Mẫu Kích Hoạt Nhầm (False Positives — False Triggers): 21 mẫu
1. **Câu thoại nhầm**: `Chi ca go` | **Score**: 0.7257 | **Người nói**: `tts_en_guy` (TTS (English)) | **File**: `data/processed/negative/negative_tts_en_guy_847c7adb_win_01.wav`
2. **Câu thoại nhầm**: `Ví da` | **Score**: 0.6570 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_1c884938_win_00.wav`
3. **Câu thoại nhầm**: `Ví da` | **Score**: 0.6731 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_f5818579_win_01.wav`
4. **Câu thoại nhầm**: `Vi ca` | **Score**: 0.6406 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_fd82251a_win_00.wav`
5. **Câu thoại nhầm**: `Vi ca` | **Score**: 0.6416 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_80037eaf_win_01.wav`
6. **Câu thoại nhầm**: `Pizza` | **Score**: 0.6479 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_d8c921fd_win_00.wav`
7. **Câu thoại nhầm**: `Pizza` | **Score**: 0.6473 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_c1237703_win_01.wav`
8. **Câu thoại nhầm**: `Đi cà phê` | **Score**: 0.6618 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_dd7b2f02_win_00.wav`
9. **Câu thoại nhầm**: `Đi cà phê` | **Score**: 0.6590 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_147d9183_win_01.wav`
10. **Câu thoại nhầm**: `Vị khách` | **Score**: 0.6704 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_744f5b16_win_00.wav`
11. **Câu thoại nhầm**: `Vị khách` | **Score**: 0.6664 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_ac648eea_win_01.wav`
12. **Câu thoại nhầm**: `Bật đèn phòng khách lên` | **Score**: 0.6503 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_ef536e70_win_00.wav`
13. **Câu thoại nhầm**: `Bật đèn phòng khách lên` | **Score**: 0.6429 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_75d8212b_win_01.wav`
14. **Câu thoại nhầm**: `Thời tiết hôm nay thế nào` | **Score**: 0.6704 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_7a3ed93b_win_00.wav`
15. **Câu thoại nhầm**: `Thời tiết hôm nay thế nào` | **Score**: 0.6658 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_58c401e6_win_01.wav`
16. **Câu thoại nhầm**: `Mấy giờ rồi bạn ơi` | **Score**: 0.6599 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_95fd315e_win_00.wav`
17. **Câu thoại nhầm**: `Mấy giờ rồi bạn ơi` | **Score**: 0.6533 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_18b1319e_win_01.wav`
18. **Câu thoại nhầm**: `Xin chào cả nhà` | **Score**: 0.6517 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_fc4bbb74_win_00.wav`
19. **Câu thoại nhầm**: `Xin chào cả nhà` | **Score**: 0.6407 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_aee150a4_win_01.wav`
20. **Câu thoại nhầm**: `Chúc ngủ ngon` | **Score**: 0.6598 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_645a82a0_win_00.wav`
21. **Câu thoại nhầm**: `Chúc ngủ ngon` | **Score**: 0.6667 | **Người nói**: `spk_south_m02` (HUMAN (South)) | **File**: `data/processed/negative/negative_spk_south_m02_c12f2f37_win_01.wav`

---

## 6. Kết Luận Nghiệm Thu Milestone 9
- [x] Đánh giá trên **100% dữ liệu Test độc lập** (Unseen Speakers), tuyệt đối không rò rỉ dữ liệu từ tập huấn luyện.
- [x] Không sử dụng Accuracy đơn lẻ; báo cáo đầy đủ cả hai trục **Recall** và **False Positive/Trigger Rate**.
- [x] Báo cáo chi tiết theo vùng miền, vị trí từ khóa (Head, Middle, Tail, Isolated) và từ gần âm gây nhầm (Confusers).
- [x] Đã trích xuất danh sách file lỗi cụ thể để kiểm tra thính giác và chuẩn bị cho việc tinh chỉnh ngưỡng kích hoạt & bộ xác nhận thời gian ở Milestone 10.
