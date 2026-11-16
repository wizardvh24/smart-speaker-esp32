# Báo cáo Kết quả Smoke Test ViKa KWS (Milestone 1)

- **Ngày thực hiện**: 2026-10-16 09:28:49
- **Nền tảng thực thi**: CPU (12 cores, Python 3.14.6)
- **Trạng thái**: **PASS (100% Thành công)**

## 1. Kết quả Huấn luyện Thử nghiệm
- Kiến trúc mô hình: `DSCNNSmall`
- Số lượng tham số: `5,347` parameters
- Batch size: 6 mẫu giả lập (2 ViKa, 2 Không phải ViKa, 2 Im lặng)
- Loss ban đầu: `1.1205`
- Loss sau 3 epoch: `0.7581`

## 2. Hiệu năng & Tài nguyên
- **Thời gian chạy toàn trình**: `1.58 giây`
- **Thời gian suy luận 1 mẫu (Inference)**: `4.71 ms`
- **RAM sử dụng cao nhất**: `314.2 MB` (Tăng thêm `107.5 MB`)
- **Độ phân giải đặc trưng**: `(49 khung, 40 dải Mel)` = 1.0 giây âm thanh

## 3. Kết luận
Dây chuyền kỹ thuật từ đọc WAV -> tính toán ma trận đặc trưng Log-Mel -> mô hình DS-CNN -> huấn luyện trên CPU -> dự đoán xác suất hoạt động hoàn hảo, không có bất kỳ lỗi xung đột hay thiếu thư viện nào.
