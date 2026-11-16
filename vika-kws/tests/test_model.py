"""
Unit tests cho kiến trúc mô hình DS-CNN (vika_kws.model).
"""

import os
import sys

_SRC_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "src"))
if _SRC_DIR not in sys.path:
    sys.path.insert(0, _SRC_DIR)


import unittest
import torch
from vika_kws.model import DSCNNSmall, count_parameters


class TestModelModule(unittest.TestCase):
    def setUp(self):
        self.model = DSCNNSmall(
            num_classes=3,
            first_conv_filters=16,
            separable_conv_filters=32,
            dropout_rate=0.2,
        )

    def test_parameter_count(self):
        """Kiểm tra số lượng tham số của mô hình DS-CNN siêu nhẹ."""
        params = count_parameters(self.model)
        # Mô hình DS-CNN nhỏ phải < 10,000 tham số để phù hợp với ESP32-S3
        self.assertLess(params, 10000)
        self.assertGreater(params, 3000)
        self.assertEqual(params, 5347)

    def test_forward_output_shape(self):
        """Kiểm tra kích thước đầu ra của mô hình."""
        # Batch size = 4, Channels = 1, Frames = 49, Mel = 40
        dummy_input = torch.randn(4, 1, 49, 40)
        output = self.model(dummy_input)
        self.assertEqual(output.shape, (4, 3))
        self.assertFalse(torch.isnan(output).any())

    def test_predict_proba(self):
        """Kiểm tra hàm tính xác suất Softmax: Tổng xác suất mỗi mẫu phải bằng 1.0."""
        dummy_input = torch.randn(2, 1, 49, 40)
        probs = self.model.predict_proba(dummy_input)
        self.assertEqual(probs.shape, (2, 3))

        # Kiểm tra tổng xác suất
        sums = torch.sum(probs, dim=1).detach().numpy()
        for s in sums:
            self.assertAlmostEqual(float(s), 1.0, places=5)

    def test_gradient_flow(self):
        """Kiểm tra luồng lan truyền ngược (Backward pass) cập nhật trọng số bình thường."""
        dummy_input = torch.randn(2, 1, 49, 40)
        target = torch.tensor([0, 2], dtype=torch.long)
        criterion = torch.nn.CrossEntropyLoss()

        output = self.model(dummy_input)
        loss = criterion(output, target)
        loss.backward()

        for name, param in self.model.named_parameters():
            if param.requires_grad:
                self.assertIsNotNone(param.grad, f"Trọng số {name} không nhận được gradient!")


if __name__ == "__main__":
    unittest.main()
