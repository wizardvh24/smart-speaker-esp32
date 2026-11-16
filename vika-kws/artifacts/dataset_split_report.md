# Báo Cáo Phân Chia Tập Dữ Liệu Speaker-Disjoint (Milestone 6)

- **Phương pháp**: Phân chia theo `speaker_id` (Không chia ngẫu nhiên theo file)
- **Kiểm định Rò rỉ**: **100% DISJOINT (Không có giao nhau giữa các tập)**
- **Tổng số mẫu**: 362 mẫu

---

## 1. Bảng Tổng Quan Các Tập Dữ Liệu
| Tập dữ liệu | Số mẫu | Tỷ lệ | Người nói (Speaker IDs) | Nguồn (Human / TTS) |
| :--- | :--- | :--- | :--- | :--- |
| **Train** | 237 | 65.5% | `spk_north_m01, tts_vn_hoaimy, tts_vn_namminh, user_inmp` | Human: 59, TTS: 178 |
| **Validation** | 62 | 17.1% | `spk_central_f01, tts_en_jenny` | Human: 40, TTS: 22 |
| **Test** | 63 | 17.4% | `spk_south_m02, tts_en_guy` | Human: 40, TTS: 23 |

---

## 2. Cân Bằng Nhãn & Vùng Miền Từng Tập
| Tập | Positive (ViKa) | Negative | Vùng miền / Ngôn ngữ đại diện |
| :--- | :--- | :--- | :--- |
| **Train** | 114 (48.1%) | 123 (51.9%) | north |
| **Validation** | 30 (48.4%) | 32 (51.6%) | central, english |
| **Test** | 30 (47.6%) | 33 (52.4%) | english, south |

---

## 3. Xác Thực Tiêu Chí Nghiệm Thu (Acceptance Checks)
- [x] **Zero Speaker Leakage**:
  * $\text{Train} \cap \text{Val} = \emptyset$ (Đạt chuẩn)
  * $\text{Train} \cap \text{Test} = \emptyset$ (Đạt chuẩn)
  * $\text{Val} \cap \text{Test} = \emptyset$ (Đạt chuẩn)
- [x] **Unseen Speakers trong Test Set**:
  * Người nói miền Nam (`spk_south_m02`) hoàn toàn chưa từng xuất hiện trong tập Train.
  * Giúp kiểm tra trung thực năng lực nhận diện của mô hình đối với người dùng mới.
- [x] **Cân bằng Nhãn**: Cả 3 tập đều có tỷ lệ Positive ~40 - 45% và Negative ~55 - 60%.
