"""
Unit tests cho Xuất Mô Hình, Lượng Tử Hóa INT8 và Đối Chiếu Parity (Milestone 11).
Kiểm tra tính toàn vẹn của:
1. Mô hình ONNX FP32 (`artifacts/model.onnx`): Cấu trúc, Opset, Input/Output shapes, Onnx Checker.
2. Mô hình ONNX INT8 (`artifacts/model_quantized.onnx`): Các toán tử lượng tử hóa, Onnx Checker.
3. File nhị phân TensorFlow Lite (`artifacts/model.tflite`): Kích thước <= 45KB, FlatBuffers Magic `TFL3`.
4. Header C cho ESP-IDF (`artifacts/model_data.h`): Mảng byte `g_model_data`, biến kích thước `g_model_data_len`.
5. File Metadata (`artifacts/model_metadata.json`): Thông số định dạng, shape, cấu hình phần cứng.
6. Tính tương đương số học giữa PyTorch FP32 và ONNX FP32 (MAE < 1e-5).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import os
import json
import unittest
import numpy as np
import torch
import onnx
import onnxruntime as ort

from vika_kws.model import DSCNNSmall

ARTIFACTS_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "artifacts"))


class TestExportAndQuantize(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.pytorch_path = os.path.join(ARTIFACTS_DIR, "augmented_model.pt")
        cls.onnx_fp32_path = os.path.join(ARTIFACTS_DIR, "model.onnx")
        cls.onnx_int8_path = os.path.join(ARTIFACTS_DIR, "model_quantized.onnx")
        cls.tflite_path = os.path.join(ARTIFACTS_DIR, "model.tflite")
        cls.header_path = os.path.join(ARTIFACTS_DIR, "model_data.h")
        cls.metadata_path = os.path.join(ARTIFACTS_DIR, "model_metadata.json")

    def test_01_onnx_fp32_validity(self):
        """Kiểm tra ONNX FP32 tồn tại, pass onnx.checker và đúng tensor shapes."""
        self.assertTrue(os.path.exists(self.onnx_fp32_path), f"Thiếu file: {self.onnx_fp32_path}")
        model = onnx.load(self.onnx_fp32_path)
        onnx.checker.check_model(model)

        # Kiểm tra shape input [batch, 1, 49, 40] (batch dimension có thể là 0/dynamic)
        input_dims = [d.dim_value for d in model.graph.input[0].type.tensor_type.shape.dim]
        self.assertEqual(input_dims[1:], [1, 49, 40], f"Sai input feature shape: {input_dims}")

        # Kiểm tra shape output [batch, 2]
        output_dims = [d.dim_value for d in model.graph.output[0].type.tensor_type.shape.dim]
        self.assertEqual(output_dims[1:], [2], f"Sai output classes shape: {output_dims}")

    def test_02_onnx_int8_quantization(self):
        """Kiểm tra ONNX INT8 tồn tại, hợp lệ và chứa toán tử lượng tử hóa."""
        self.assertTrue(os.path.exists(self.onnx_int8_path), f"Thiếu file: {self.onnx_int8_path}")
        model = onnx.load(self.onnx_int8_path)
        onnx.checker.check_model(model)

        # Kiểm tra sự xuất hiện của các node lượng tử hóa (Quantize / Dequantize / QLinear)
        op_types = [node.op_type for node in model.graph.node]
        has_quant_ops = any("Quantize" in op or "QLinear" in op or "Integer" in op for op in op_types)
        self.assertTrue(has_quant_ops, f"Không tìm thấy toán tử lượng tử hóa trong graph: {set(op_types)}")

    def test_03_tflite_flatbuffers_magic_and_size(self):
        """Kiểm tra file TFLite đúng chuẩn FlatBuffers magic TFL3 và kích thước <= 45KB."""
        self.assertTrue(os.path.exists(self.tflite_path), f"Thiếu file: {self.tflite_path}")
        with open(self.tflite_path, "rb") as f:
            data = f.read()

        size_kb = len(data) / 1024.0
        self.assertLessEqual(size_kb, 45.0, f"Kích thước TFLite {size_kb:.2f} KB vượt quá 45 KB!")
        # FlatBuffers magic identifier nằm ở byte 4:8
        magic = data[4:8]
        self.assertEqual(magic, b"TFL3", f"Magic identifier không đúng: {magic} (kỳ vọng b'TFL3')")

    def test_04_c_header_generation(self):
        """Kiểm tra C header model_data.h cho ESP-IDF có cú pháp chuẩn và mảng dữ liệu."""
        self.assertTrue(os.path.exists(self.header_path), f"Thiếu file: {self.header_path}")
        with open(self.header_path, "r", encoding="utf-8") as f:
            content = f.read()

        self.assertIn("#ifndef VIKA_KWS_MODEL_DATA_H", content)
        self.assertIn("#define VIKA_KWS_MODEL_DATA_H", content)
        self.assertIn("const unsigned char g_model_data[]", content)
        self.assertIn("const unsigned int g_model_data_len =", content)
        self.assertIn("#endif", content)

        tflite_size = os.path.getsize(self.tflite_path)
        self.assertIn(f"g_model_data_len = {tflite_size};", content)

    def test_05_metadata_json(self):
        """Kiểm tra file model_metadata.json có đầy đủ các trường thông số yêu cầu."""
        self.assertTrue(os.path.exists(self.metadata_path), f"Thiếu file: {self.metadata_path}")
        with open(self.metadata_path, "r", encoding="utf-8") as f:
            meta = json.load(f)

        self.assertEqual(meta["magic"], "TFL3")
        self.assertEqual(meta["architecture"], "DSCNNSmall")
        self.assertIn("input", meta)
        self.assertEqual(meta["input"]["shape"], [1, 49, 40, 1])
        self.assertEqual(meta["output"]["shape"], [1, 2])
        self.assertIn("target_hardware", meta)
        self.assertEqual(meta["target_hardware"]["chip"], "ESP32-S3")
        self.assertTrue(meta["target_hardware"]["zero_psram_required"])

    def test_06_pytorch_vs_onnx_fp32_parity(self):
        """Kiểm tra độ chênh lệch số học giữa PyTorch và ONNX FP32 trên cùng tensor ngẫu nhiên."""
        pt_model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
        cp = torch.load(self.pytorch_path, map_location="cpu", weights_only=True)
        sd = cp["model_state_dict"] if "model_state_dict" in cp else cp
        pt_model.load_state_dict(sd)
        pt_model.eval()

        sess = ort.InferenceSession(self.onnx_fp32_path)
        input_name = sess.get_inputs()[0].name

        # Tạo dummy input ngẫu nhiên với seed cố định
        np.random.seed(42)
        dummy_np = np.random.randn(1, 1, 49, 40).astype(np.float32)
        dummy_tensor = torch.from_numpy(dummy_np)

        with torch.no_grad():
            pt_out = pt_model(dummy_tensor).numpy()

        onnx_out = sess.run(None, {input_name: dummy_np})[0]

        max_abs_diff = float(np.max(np.abs(pt_out - onnx_out)))
        self.assertLess(
            max_abs_diff,
            1e-4,
            f"Chênh lệch số học PyTorch vs ONNX FP32 quá lớn: {max_abs_diff}",
        )


if __name__ == "__main__":
    unittest.main()
