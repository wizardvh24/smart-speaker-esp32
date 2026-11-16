"""
Test fused PW1 + DW2 in Python against PyTorch
"""
import os, sys
import numpy as np
import torch
import torch.nn.functional as F

VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC_DIR = os.path.join(VIKA_ROOT, "src")
SCRIPTS_DIR = os.path.dirname(__file__)
for p in [SRC_DIR, SCRIPTS_DIR]:
    if p not in sys.path:
        sys.path.insert(0, p)

from export_c_model import fold_conv_bn, fold_dw_bn
from vika_kws.model import DSCNNSmall

model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
checkpoint = torch.load(os.path.join(VIKA_ROOT, "artifacts", "augmented_model.pt"), map_location="cpu", weights_only=True)
sd = checkpoint["model_state_dict"] if "model_state_dict" in checkpoint else checkpoint
model.load_state_dict(sd)
model.eval()

w1_pw, b1_pw = fold_conv_bn(model.block1.pointwise.weight, model.block1.bn2.weight, model.block1.bn2.bias, model.block1.bn2.running_mean, model.block1.bn2.running_var)
w2_dw, b2_dw = fold_dw_bn(model.block2.depthwise.weight, model.block2.bn1.weight, model.block2.bn1.bias, model.block2.bn1.running_mean, model.block2.bn1.running_var)

# Random input to block1 pointwise (1, 16, 49, 40)
x_in = np.random.randn(1, 16, 49, 40).astype(np.float32)

pw1_ref = F.relu(F.conv2d(torch.from_numpy(x_in), torch.from_numpy(w1_pw), torch.from_numpy(b1_pw))).numpy()
dw2_ref = F.relu(F.conv2d(torch.from_numpy(pw1_ref), torch.from_numpy(w2_dw), torch.from_numpy(b2_dw), stride=2, padding=1, groups=32)).numpy()

# Fused C-style computation:
w1_pw_flat = w1_pw.squeeze() # (32, 16)
w2_dw_flat = w2_dw.squeeze() # (32, 3, 3)
b1_pw_flat = b1_pw.squeeze() # (32,)
b2_dw_flat = b2_dw.squeeze() # (32,)
x_flat = x_in[0] # (16, 49, 40)

b2_dw_out = np.zeros((32, 25, 20), dtype=np.float32)

for c in range(32):
    for oh in range(25):
        for ow in range(20):
            val = b2_dw_flat[c]
            for kh in range(3):
                ih = oh * 2 - 1 + kh
                if ih < 0 or ih >= 49:
                    continue
                for kw in range(3):
                    iw = ow * 2 - 1 + kw
                    if iw < 0 or iw >= 40:
                        continue
                    pw_val = b1_pw_flat[c] + np.dot(w1_pw_flat[c], x_flat[:, ih, iw])
                    if pw_val < 0.0:
                        pw_val = 0.0
                    val += pw_val * w2_dw_flat[c, kh, kw]
            if val < 0.0:
                val = 0.0
            b2_dw_out[c, oh, ow] = val

diff = np.max(np.abs(dw2_ref[0] - b2_dw_out))
print(f"Max difference fused vs PyTorch: {diff:.2e}")
assert diff < 1e-5, f"Difference too high: {diff}"
print("FUSION VERIFICATION SUCCESS!")
