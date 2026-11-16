# Báo Cáo Sinh Dữ Liệu Tổng Hợp TTS (Milestone 3)

- **Thời gian thực hiện**: 2026-10-16 10:39:28
- **Thời gian xử lý**: 349.0 giây
- **Tổng số mẫu âm thanh**: 159
- **Mẫu mới sinh**: 129
- **Mẫu bỏ qua (đã tồn tại)**: 30
- **Mẫu lỗi**: 1

## 1. Phân bổ theo Nhãn (Label Distribution)
| Nhãn | Số lượng | Tỷ lệ |
| :--- | :--- | :--- |
| **Positive** (Chứa 'ViKa') | 52 | 32.7% |
| **Negative** (Không chứa 'ViKa') | 107 | 67.3% |

## 2. Phân bổ Vị trí Từ khóa (Keyword Position & Confusers)
| Nhóm dữ liệu | Vị trí / Mục đích | Số lượng |
| :--- | :--- | :--- |
| **isolated** | Từ khóa độc lập (ViKa, ViKa ơi) | 20 |
| **head** | Từ khóa ở đầu câu | 12 |
| **middle** | Từ khóa ở giữa câu | 10 |
| **tail** | Từ khóa ở cuối câu | 10 |
| **phonetic_confusers** | Từ gần âm gây nhiễu (ví da, vi ca, pizza...) | 80 |
| **conversational** | Câu thoại đời sống không chứa từ khóa | 27 |

## 3. Phân bổ theo Giọng đọc (Speaker Distribution)
| Speaker ID | Giọng đọc TTS | Vùng miền / Ngôn ngữ | Số lượng |
| :--- | :--- | :--- | :--- |
| `tts_en_guy` | Edge-TTS Neural | English | 19 |
| `tts_en_jenny` | Edge-TTS Neural | English | 19 |
| `tts_vn_hoaimy` | Edge-TTS Neural | Bắc | 61 |
| `tts_vn_namminh` | Edge-TTS Neural | Bắc | 60 |
