# ESP32-S3 Vika calibration data

128 WAV mono PCM16, 16 kHz, 1.5 s: 64 positive tổng hợp và 64 negative (32 gần âm, 16 speech, 16 background). Tất cả lấy từ split train; có mẫu sạch và mix noise 0/10/20 dB.

`clip_features_float32.npy`: [128,75,40,1], feature đã làm tròn theo lưới scale=0.125, zero_point=0 rồi dequantize về float32. Frontend: Hann periodic 480, hop320, FFT512, 40 HTK mel 125–7500 Hz, log(mel+1e-6), 160 mẫu padding trái ban đầu.

`representative/*.npz`: input dictionary frame + 6 external states của model streaming một frame/lần. State tính bằng best.weights.h5 của run_001, checksum trong manifest.json. Chỉ dùng trực tiếp các state này với đúng checkpoint/kiến trúc; khi đổi model phải tạo lại state từ các WAV đi kèm.

`boundary.npz` là mẫu biên tổng hợp để cố định input scale=0.125/zp=0, không phải mẫu audio hay mẫu để đánh giá. 128 record còn lại sinh từ audio train. Calibration này không chứng nhận parity/FAR trên thiết bị.

Trong script convert, thêm thư mục đã giải nén vào sys.path rồi dùng:

```python
from representative_dataset import representative
converter.optimizations = [tf.lite.Optimize.DEFAULT]
converter.representative_dataset = lambda: representative('/path/to/esp32s3_vika_calibration_20261106')
converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
converter.inference_input_type = tf.int8
converter.inference_output_type = tf.int8
model_bytes = converter.convert()
```

Các key input: frame, state_stem, state_0, state_1, state_2, state_3, state_4. Không đưa clip_features trực tiếp vào graph streaming một frame. Với model clip, representative generator phải yield từng feature [1,75,40,1].
