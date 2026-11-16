# Báo Cáo Phân Tích Độ Phủ Dữ Liệu (Data Coverage Report)

- **Tổng số mẫu âm thanh**: 225 mẫu
- **Tổng số người nói (Speakers)**: 7 (Người thật: 3)
- **Tệp Manifest nguồn**:
  * `vika-kws/data/manifests/tts_manifest.csv`: 159 mẫu
  * `vika-kws/data/manifests/human_manifest.csv`: 66 mẫu

## 1. Phân bổ Nguồn dữ liệu (Source Distribution)
| Nguồn | Số lượng | Tỷ lệ |
| :--- | :--- | :--- |
| `human` | 66 | 29.3% |
| `tts` | 159 | 70.7% |

## 2. Phân bổ Nhãn (Label Distribution)
| Nhãn | Số lượng | Tỷ lệ |
| :--- | :--- | :--- |
| **negative** | 137 | 60.9% |
| **positive** | 88 | 39.1% |

## 3. Phân bổ Vùng miền Giọng Người thật (Human Accent Breakdown)
| Vùng miền | Số mẫu người thật | Tỷ lệ trong tập Human |
| :--- | :--- | :--- |
| **Miền North** | 22 | 33.3% |
| **Miền Central** | 22 | 33.3% |
| **Miền South** | 22 | 33.3% |
| **Miền Unknown** | 0 | 0.0% |

## 4. Phân tích Lỗ hổng & Đánh giá Rủi ro (Gap Analysis)
> [!NOTE]
> **Tập dữ liệu đạt chuẩn cân bằng rất tốt!** Đủ tỷ lệ 3 miền Bắc - Trung - Nam và tỷ lệ nhãn hài hòa.
