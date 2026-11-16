"""
Kiến trúc mô hình học sâu DS-CNN (Depthwise Separable Convolutional Neural Network)
dành riêng cho bài toán Keyword Spotting trên vi điều khiển nhúng.
"""

from typing import Tuple, Dict, Any
import numpy as np

try:
    import torch
    import torch.nn as nn
    import torch.nn.functional as F
    HAS_TORCH = True
except ImportError:
    HAS_TORCH = False


if HAS_TORCH:
    class DepthwiseSeparableConv2d(nn.Module):
        """Lớp tích chập tách biệt theo chiều sâu (Depthwise + Pointwise Conv)."""
        def __init__(self, in_channels: int, out_channels: int, stride: int = 1):
            super().__init__()
            # Depthwise: tích chập không gian trên từng kênh riêng biệt
            self.depthwise = nn.Conv2d(
                in_channels,
                in_channels,
                kernel_size=3,
                stride=stride,
                padding=1,
                groups=in_channels,
                bias=False,
            )
            self.bn1 = nn.BatchNorm2d(in_channels)
            # Pointwise: tích chập 1x1 hòa trộn các kênh
            self.pointwise = nn.Conv2d(
                in_channels,
                out_channels,
                kernel_size=1,
                stride=1,
                padding=0,
                bias=False,
            )
            self.bn2 = nn.BatchNorm2d(out_channels)
            self.relu = nn.ReLU()

        def forward(self, x: torch.Tensor) -> torch.Tensor:
            x = self.relu(self.bn1(self.depthwise(x)))
            x = self.relu(self.bn2(self.pointwise(x)))
            return x

    class DSCNNSmall(nn.Module):
        """
        Mô hình DS-CNN siêu nhẹ tối ưu cho ESP32-S3.
        Đầu vào: Tensor (Batch, 1, 49, 40) - 49 khung thời gian x 40 dải Mel.
        Đầu ra: Xác suất Softmax của 3 nhãn: [silence, unknown, vika].
        """
        def __init__(
            self,
            num_classes: int = 3,
            first_conv_filters: int = 16,
            separable_conv_filters: int = 32,
            dropout_rate: float = 0.2,
        ):
            super().__init__()
            # 1 lớp Standard Conv2D ban đầu trích xuất đặc trưng cơ sở
            self.init_conv = nn.Sequential(
                nn.Conv2d(1, first_conv_filters, kernel_size=3, stride=1, padding=1, bias=False),
                nn.BatchNorm2d(first_conv_filters),
                nn.ReLU(),
            )

            # 4 khối Depthwise Separable Conv
            self.block1 = DepthwiseSeparableConv2d(first_conv_filters, separable_conv_filters, stride=1)
            self.block2 = DepthwiseSeparableConv2d(separable_conv_filters, separable_conv_filters, stride=2)
            self.block3 = DepthwiseSeparableConv2d(separable_conv_filters, separable_conv_filters, stride=1)
            self.block4 = DepthwiseSeparableConv2d(separable_conv_filters, separable_conv_filters, stride=1)

            # Global Average Pooling thu gọn về 1 vector
            self.global_pool = nn.AdaptiveAvgPool2d((1, 1))
            self.dropout = nn.Dropout(dropout_rate)
            self.fc = nn.Linear(separable_conv_filters, num_classes)

        def forward(self, x: torch.Tensor) -> torch.Tensor:
            x = self.init_conv(x)
            x = self.block1(x)
            x = self.block2(x)
            x = self.block3(x)
            x = self.block4(x)
            x = self.global_pool(x)
            x = torch.flatten(x, 1)
            x = self.dropout(x)
            logits = self.fc(x)
            return logits

        def predict_proba(self, x: torch.Tensor) -> torch.Tensor:
            logits = self.forward(x)
            return F.softmax(logits, dim=1)


def count_parameters(model: Any) -> int:
    """Đếm tổng số tham số có thể huấn luyện của mô hình."""
    if HAS_TORCH and isinstance(model, torch.nn.Module):
        return sum(p.numel() for p in model.parameters() if p.requires_grad)
    return 0
