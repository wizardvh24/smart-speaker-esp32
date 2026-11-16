# Tiêu chí Đánh giá & Chỉ số Nghiệm thu (Metrics & Acceptance Criteria)

Tài liệu này xác định bộ tiêu chuẩn đo lường chất lượng mô hình Keyword Spotting (KWS), giải thích ý nghĩa từng chỉ số, quy định phương pháp đo lường độc lập và lý do **nghiêm cấm sử dụng chỉ số Accuracy đơn lẻ** để kết luận chất lượng mô hình.

---

## 1. Bảng Chỉ số Đo lường Bắt buộc (Core Metrics)

| Chỉ số | Ý nghĩa kỹ thuật | Cách đo lường | Mục tiêu Pilot |
| :--- | :--- | :--- | :--- |
| **Recall (True Positive Rate)** | Tỷ lệ nhận diện thành công khi người dùng thực sự nói "ViKa". | $\frac{\text{True Positives}}{\text{True Positives} + \text{False Negatives}}$ trên tập Test độc lập. | **$\ge 90\%$** |
| **False Reject (Miss Rate)** | Tỷ lệ người dùng gọi ViKa nhưng thiết bị "điếc", không thức dậy. | $1 - \text{Recall}$. | **$\le 10\%$** |
| **False Triggers / Hour (FA/Hr)**| Số lần loa tự động bật nhầm trong mỗi 1 giờ nghe âm thanh không có ViKa (TV, trò chuyện, tạp âm). | Đo trên luồng audio dài liên tục (ít nhất 2–5 giờ audio âm tính thực tế). | **$\le 1\text{ lần / 2 giờ}$** |
| **Precision** | Trong số những lần mô hình báo phát hiện ViKa, có bao nhiêu phần trăm là đúng thật. | $\frac{\text{True Positives}}{\text{True Positives} + \text{False Positives}}$. | **$\ge 85\%$** |
| **Inference Latency** | Thời gian tính toán đặc trưng và chạy mô hình trên ESP32-S3 cho 1 cửa sổ 1.0s. | Đo bằng đồng hồ chu kỳ phần cứng `esp_timer_get_time()` trên chip. | **$\le 25\text{ ms}$** |
| **Model Size (Flash)** | Dung lượng file mô hình `.tflite` sau khi lượng tử hóa INT8. | Dung lượng file nhị phân lưu trữ trong bộ nhớ Flash. | **$\le 45\text{ KB}$** |
| **RAM Peak (Tensor Arena)** | Lượng RAM nội bộ tối đa cần cấp phát cho TFLite Micro khi chạy inference. | Kích thước mảng `tensor_arena` khai báo trong mã nguồn C++. | **$\le 40\text{ KB}$** |

---

## 2. Vì sao Cấm dùng Chỉ số "Accuracy" Đơn lẻ?

Trong bài toán nhận diện từ khóa (Wake Word), dữ liệu âm thanh luôn bị **lệch lớp nghiêm trọng (Severe Class Imbalance)**:
- Trong 24 giờ sử dụng, người dùng chỉ gọi từ khóa "ViKa" khoảng 50–100 lần (tương đương khoảng 1–2 phút nói).
- Còn lại $99.8\%$ thời gian là khoảng lặng, tiếng thở, tiếng ồn hoặc nói chuyện bình thường.

> [!CAUTION]
> **Nghịch lý Accuracy**:  
> Nếu một mô hình "ngu ngốc" luôn luôn trả lời `"KHÔNG PHẢI VIKA"` trong mọi trường hợp:  
> $\rightarrow$ Mô hình đó vẫn đạt độ chính xác **$99.8\%$ Accuracy**!  
> Tuy nhiên, mô hình đó **hoàn toàn vô dụng ($0\%$ Recall)** vì người dùng gọi bao nhiêu lần loa cũng không bao giờ thức dậy.
>
> **Do đó**: Báo cáo nghiệm thu ở mọi milestone bắt buộc phải trình bày đồng thời cả hai trục: **Recall** (độ nhạy) và **False Triggers / Hour** (độ chống nhiễu).

---

## 3. Quy chuẩn Báo cáo Phân nhóm Độc lập (Sub-group Breakdown)

Mô hình không được phép chỉ đạt điểm trung bình chung tốt mà phải được kiểm chứng chi tiết qua các nhóm thử nghiệm tách biệt:

1. **Phân nhóm theo Vùng miền (Accents)**:
   - Giọng miền Bắc (Hà Nội, đồng bằng Bắc Bộ).
   - Giọng miền Trung (Thanh Hóa, Nghệ An, Huế, Đà Nẵng).
   - Giọng miền Nam (Sài Gòn, miền Tây).
   - *Nguyên tắc*: Không được lấy số lượng mẫu miền Bắc quá áp đảo để che giấu việc mô hình không nhận diện được giọng miền Trung.
2. **Phân nhóm theo Người nói chưa từng xuất hiện (Unseen Speakers)**:
   - Toàn bộ tập Test phải gồm những người nói **hoàn toàn không có mặt trong tập Train**.
3. **Phân nhóm theo Vị trí Từ khóa**:
   - Từ khóa ở đầu câu (*"ViKa bật đèn"*).
   - Từ khóa ở giữa câu (*"Này ViKa bật đèn nhé"*).
   - Từ khóa ở cuối câu (*"Bật đèn đi ViKa"*).
   - Từ khóa đứng độc lập (*"ViKa ơi"*).
4. **Phân nhóm theo Môi trường Tạp âm**:
   - Âm thanh sạch trong phòng yên tĩnh.
   - Âm thanh có tiếng quạt thổi cạnh micro.
   - Âm thanh có tiếng người khác nói chuyện hoặc tivi mở phía xa.

---

## 4. Cơ chế Đánh đổi Ngưỡng (Threshold Trade-off)

- **Nếu tăng ngưỡng xác suất ($P_{\text{threshold}} > 0.90$)**:
  - Ưu điểm: False Triggers giảm mạnh (gần như không bao giờ tự bật nhầm).
  - Nhược điểm: Recall giảm (người dùng nói nhỏ hoặc giọng hơi khác là loa không nghe thấy).
- **Nếu giảm ngưỡng xác suất ($P_{\text{threshold}} < 0.70$)**:
  - Ưu điểm: Rất nhạy, nói thì thầm loa cũng bắt được.
  - Nhược điểm: False Triggers tăng cao, tiếng TV nói chuyện cũng tự bật loa.

👉 **Điểm cân bằng tối ưu**: Kết hợp ngưỡng xác suất vừa phải ($P \approx 0.82$) với **bộ làm mượt thời gian (Temporal Confirmation)**: Cần xuất hiện xác suất cao ở 2 cửa sổ trượt liên tiếp mới kích hoạt lệnh đánh thức.
