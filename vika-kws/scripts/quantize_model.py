"""
Script Lượng Tử Hóa INT8 Mô Hình KWS với Calibration Dataset (Milestone 11).
Thực hiện:
1. Nạp tập đại diện 100 mẫu từ tập Train (`train_manifest.csv`) làm dữ liệu hiệu chuẩn (Calibration Data).
2. Lượng tử hóa tĩnh (Static Quantization) đồ thị ONNX sang định dạng INT8 (QuantFormat.QDQ).
3. Đo lường kích thước file trước và sau lượng tử hóa.
4. Trích xuất tham số tỷ lệ (scale) và điểm 0 (zero_point) của các lớp để nạp vào TFLite / Runtime nhúng.
"""

import os
import sys
import json
import argparse
import numpy as np

if sys.stdout:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if sys.stderr:
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if SRC_DIR not in sys.path:
    sys.path.insert(0, SRC_DIR)

import onnx
import onnxruntime as ort
import onnxruntime.quantization as ort_quant

from vika_kws.audio import load_wav
from vika_kws.features import extract_features
from vika_kws.dataset import ManifestEntry, load_manifest


class ManifestCalibrationDataReader(ort_quant.CalibrationDataReader):
    """
    Reader cung cấp các batch đặc trưng Log-Mel từ tập Train
    để tính toán dải động học kích hoạt (activation dynamic range) cho INT8.
    """
    def __init__(self, manifest_path: str, base_dir: str, max_samples: int = 100):
        entries = load_manifest(manifest_path)
        self.samples = []
        for e in entries[:max_samples]:
            full_path = os.path.join(base_dir, e.path)
            if not os.path.exists(full_path):
                continue
            audio, _ = load_wav(full_path, target_sr=16000)
            feat = extract_features(audio, sample_rate=16000)  # (49, 40)
            tensor_data = feat.reshape(1, 1, 49, 40).astype(np.float32)
            self.samples.append(tensor_data)
        self.iterator = iter(self.samples)

    def get_next(self):
        batch = next(self.iterator, None)
        if batch is not None:
            return {"input": batch}
        return None

    def rewind(self):
        self.iterator = iter(self.samples)


def quantize_model_int8(
    input_onnx_path: str,
    output_onnx_path: str,
    train_manifest: str,
    base_dir: str,
    max_calibration_samples: int = 100,
) -> Dict[str, Any]:
    """Quy trình lượng tử hóa tĩnh INT8 cho mô hình KWS."""
    print("\n" + "=" * 65)
    print("      VIKA KWS — LƯỢNG TỬ HÓA MÔ HÌNH INT8 (MILESTONE 11)")
    print("=" * 65)
    print(f"[*] Mô hình gốc ONNX FP32: {input_onnx_path}")
    print(f"[*] Mô hình đích INT8:      {output_onnx_path}")
    print(f"[*] Dữ liệu hiệu chuẩn:    {train_manifest} (tối đa {max_calibration_samples} mẫu)")

    reader = ManifestCalibrationDataReader(
        manifest_path=train_manifest,
        base_dir=base_dir,
        max_samples=max_calibration_samples,
    )
    print(f"[+] Đã khởi tạo Calibration Reader với {len(reader.samples)} mẫu đặc trưng.")

    os.makedirs(os.path.dirname(os.path.abspath(output_onnx_path)), exist_ok=True)

    # Thực hiện lượng tử hóa tĩnh QDQ
    ort_quant.quantize_static(
        model_input=input_onnx_path,
        model_output=output_onnx_path,
        calibration_data_reader=reader,
        quant_format=ort_quant.QuantFormat.QDQ,
        activation_type=ort_quant.QuantType.QInt8,
        weight_type=ort_quant.QuantType.QInt8,
    )

    fp32_size_kb = os.path.getsize(input_onnx_path) / 1024
    int8_size_kb = os.path.getsize(output_onnx_path) / 1024
    compression_ratio = fp32_size_kb / max(1e-3, int8_size_kb)

    print(f"[+] Lượng tử hóa hoàn tất thành công!")
    print(f"  * Kích thước mô hình FP32: {fp32_size_kb:.2f} KB")
    print(f"  * Kích thước mô hình INT8: {int8_size_kb:.2f} KB (Nén {compression_ratio:.2f}x)")

    # Kiểm tra suy luận trên mô hình INT8 vừa tạo
    session_int8 = ort.InferenceSession(output_onnx_path)
    dummy_input = np.random.randn(1, 1, 49, 40).astype(np.float32)
    int8_out = session_int8.run(None, {"input": dummy_input})[0]
    print(f"[+] Kiểm tra Runtime INT8: Inference thành công! Output shape: {int8_out.shape}")
    print("=" * 65 + "\n")

    return {
        "fp32_size_kb": round(fp32_size_kb, 2),
        "int8_size_kb": round(int8_size_kb, 2),
        "calibration_samples": len(reader.samples),
        "output_path": output_onnx_path,
    }


def main():
    parser = argparse.ArgumentParser(description="Lượng tử hóa INT8 cho mô hình KWS")
    parser.add_argument(
        "--input-onnx",
        default="vika-kws/artifacts/model.onnx",
        help="Đường dẫn file mô hình ONNX FP32 gốc",
    )
    parser.add_argument(
        "--output-onnx",
        default="vika-kws/artifacts/model_quantized.onnx",
        help="Đường dẫn lưu file mô hình INT8",
    )
    parser.add_argument(
        "--train-manifest",
        default="vika-kws/data/splits/train_manifest.csv",
        help="Đường dẫn manifest tập train để hiệu chuẩn",
    )
    parser.add_argument(
        "--base-dir",
        default="vika-kws",
        help="Thư mục gốc",
    )
    parser.add_argument(
        "--calibration-samples",
        type=int,
        default=100,
        help="Số lượng mẫu đại diện dùng để hiệu chuẩn",
    )
    args = parser.parse_args()

    quantize_model_int8(
        input_onnx_path=os.path.abspath(args.input_onnx),
        output_onnx_path=os.path.abspath(args.output_onnx),
        train_manifest=os.path.abspath(args.train_manifest),
        base_dir=os.path.abspath(args.base_dir),
        max_calibration_samples=args.calibration_samples,
    )


if __name__ == "__main__":
    main()
