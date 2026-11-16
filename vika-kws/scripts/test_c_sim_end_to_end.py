"""
Simulate complete C NN inference and compare with PyTorch DSCNNSmall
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
from vika_kws.features import extract_features
from vika_kws.audio import load_wav
from vika_kws.dataset import load_manifest

# Load PyTorch model
model = DSCNNSmall(num_classes=2, first_conv_filters=16, separable_conv_filters=32)
checkpoint = torch.load(os.path.join(VIKA_ROOT, "artifacts", "augmented_model.pt"), map_location="cpu", weights_only=True)
sd = checkpoint["model_state_dict"] if "model_state_dict" in checkpoint else checkpoint
model.load_state_dict(sd)
model.eval()

# Folded weights
w0, b0 = fold_conv_bn(model.init_conv[0].weight, model.init_conv[1].weight, model.init_conv[1].bias, model.init_conv[1].running_mean, model.init_conv[1].running_var)
w1_dw, b1_dw = fold_dw_bn(model.block1.depthwise.weight, model.block1.bn1.weight, model.block1.bn1.bias, model.block1.bn1.running_mean, model.block1.bn1.running_var)
w1_pw, b1_pw = fold_conv_bn(model.block1.pointwise.weight, model.block1.bn2.weight, model.block1.bn2.bias, model.block1.bn2.running_mean, model.block1.bn2.running_var)
w2_dw, b2_dw = fold_dw_bn(model.block2.depthwise.weight, model.block2.bn1.weight, model.block2.bn1.bias, model.block2.bn1.running_mean, model.block2.bn1.running_var)
w2_pw, b2_pw = fold_conv_bn(model.block2.pointwise.weight, model.block2.bn2.weight, model.block2.bn2.bias, model.block2.bn2.running_mean, model.block2.bn2.running_var)
w3_dw, b3_dw = fold_dw_bn(model.block3.depthwise.weight, model.block3.bn1.weight, model.block3.bn1.bias, model.block3.bn1.running_mean, model.block3.bn1.running_var)
w3_pw, b3_pw = fold_conv_bn(model.block3.pointwise.weight, model.block3.bn2.weight, model.block3.bn2.bias, model.block3.bn2.running_mean, model.block3.bn2.running_var)
w4_dw, b4_dw = fold_dw_bn(model.block4.depthwise.weight, model.block4.bn1.weight, model.block4.bn1.bias, model.block4.bn1.running_mean, model.block4.bn1.running_var)
w4_pw, b4_pw = fold_conv_bn(model.block4.pointwise.weight, model.block4.bn2.weight, model.block4.bn2.bias, model.block4.bn2.running_mean, model.block4.bn2.running_var)
fc_w = model.fc.weight.detach().numpy()
fc_b = model.fc.bias.detach().numpy()

def c_forward_inference(logmel_49x40):
    # Layer 1: Init Conv2D (1 -> 16, k=3, s=1, p=1) + ReLU
    x0 = np.zeros((16, 49, 40), dtype=np.float32)
    for oc in range(16):
        for h in range(49):
            for w in range(40):
                val = b0[oc]
                for kh in range(3):
                    ih = h - 1 + kh
                    if ih < 0 or ih >= 49: continue
                    for kw in range(3):
                        iw = w - 1 + kw
                        if iw < 0 or iw >= 40: continue
                        val += logmel_49x40[ih, iw] * w0[oc, 0, kh, kw]
                x0[oc, h, w] = max(0.0, val)

    # Layer 2: Block 1 DW (16 -> 16, k=3, s=1, p=1) + ReLU
    x1_dw = np.zeros((16, 49, 40), dtype=np.float32)
    for c in range(16):
        for h in range(49):
            for w in range(40):
                val = b1_dw[c]
                for kh in range(3):
                    ih = h - 1 + kh
                    if ih < 0 or ih >= 49: continue
                    for kw in range(3):
                        iw = w - 1 + kw
                        if iw < 0 or iw >= 40: continue
                        val += x0[c, ih, iw] * w1_dw[c, 0, kh, kw]
                x1_dw[c, h, w] = max(0.0, val)

    # Layer 3 & 4: Fused Block 1 PW (16 -> 32) + Block 2 DW (stride=2, 32 -> 32) + ReLU
    w1_pw_s = w1_pw.squeeze() # (32, 16)
    w2_dw_s = w2_dw.squeeze() # (32, 3, 3)
    x2_dw = np.zeros((32, 25, 20), dtype=np.float32)
    for c in range(32):
        for oh in range(25):
            for ow in range(20):
                val = b2_dw[c]
                for kh in range(3):
                    ih = oh * 2 - 1 + kh
                    if ih < 0 or ih >= 49: continue
                    for kw in range(3):
                        iw = ow * 2 - 1 + kw
                        if iw < 0 or iw >= 40: continue
                        pw_val = b1_pw[c] + np.dot(w1_pw_s[c], x1_dw[:, ih, iw])
                        if pw_val > 0.0:
                            val += pw_val * w2_dw_s[c, kh, kw]
                x2_dw[c, oh, ow] = max(0.0, val)

    # Layer 5: Block 2 PW (32 -> 32, k=1) + ReLU
    w2_pw_s = w2_pw.squeeze() # (32, 32)
    x2_pw = np.zeros((32, 25, 20), dtype=np.float32)
    for oh in range(25):
        for ow in range(20):
            pixel_in = x2_dw[:, oh, ow]
            x2_pw[:, oh, ow] = np.maximum(0.0, np.dot(w2_pw_s, pixel_in) + b2_pw)

    # Layer 6: Block 3 DW (32 -> 32, k=3, s=1, p=1) + ReLU
    w3_dw_s = w3_dw.squeeze()
    x3_dw = np.zeros((32, 25, 20), dtype=np.float32)
    for c in range(32):
        for h in range(25):
            for w in range(20):
                val = b3_dw[c]
                for kh in range(3):
                    ih = h - 1 + kh
                    if ih < 0 or ih >= 25: continue
                    for kw in range(3):
                        iw = w - 1 + kw
                        if iw < 0 or iw >= 20: continue
                        val += x2_pw[c, ih, iw] * w3_dw_s[c, kh, kw]
                x3_dw[c, h, w] = max(0.0, val)

    # Layer 7: Block 3 PW (32 -> 32, k=1) + ReLU
    w3_pw_s = w3_pw.squeeze()
    x3_pw = np.zeros((32, 25, 20), dtype=np.float32)
    for h in range(25):
        for w in range(20):
            x3_pw[:, h, w] = np.maximum(0.0, np.dot(w3_pw_s, x3_dw[:, h, w]) + b3_pw)

    # Layer 8: Block 4 DW (32 -> 32, k=3, s=1, p=1) + ReLU
    w4_dw_s = w4_dw.squeeze()
    x4_dw = np.zeros((32, 25, 20), dtype=np.float32)
    for c in range(32):
        for h in range(25):
            for w in range(20):
                val = b4_dw[c]
                for kh in range(3):
                    ih = h - 1 + kh
                    if ih < 0 or ih >= 25: continue
                    for kw in range(3):
                        iw = w - 1 + kw
                        if iw < 0 or iw >= 20: continue
                        val += x3_pw[c, ih, iw] * w4_dw_s[c, kh, kw]
                x4_dw[c, h, w] = max(0.0, val)

    # Layer 9: Block 4 PW (32 -> 32, k=1) + ReLU
    w4_pw_s = w4_pw.squeeze()
    x4_pw = np.zeros((32, 25, 20), dtype=np.float32)
    for h in range(25):
        for w in range(20):
            x4_pw[:, h, w] = np.maximum(0.0, np.dot(w4_pw_s, x4_dw[:, h, w]) + b4_pw)

    # Layer 10: Global Average Pooling (32, 25, 20) -> (32,)
    gap = np.mean(x4_pw, axis=(1, 2))

    # Layer 11: Linear (32 -> 2)
    logits = np.dot(fc_w, gap) + fc_b

    # Softmax
    max_l = np.max(logits)
    exp_l = np.exp(logits - max_l)
    probs = exp_l / np.sum(exp_l)
    return probs

# Test on positive & negative samples
manifest_p = os.path.join(VIKA_ROOT, "data", "splits", "test_manifest.csv")
entries = load_manifest(manifest_p)
pos_entry = [e for e in entries if e.label == "positive" and "south" in e.speaker_id][0]
neg_entry = [e for e in entries if e.label == "negative"][0]

pos_audio, _ = load_wav(os.path.join(VIKA_ROOT, pos_entry.path), target_sr=16000)
neg_audio, _ = load_wav(os.path.join(VIKA_ROOT, neg_entry.path), target_sr=16000)

pos_feat = extract_features(pos_audio)
neg_feat = extract_features(neg_audio)

t_pos = torch.from_numpy(pos_feat).unsqueeze(0).unsqueeze(0)
t_neg = torch.from_numpy(neg_feat).unsqueeze(0).unsqueeze(0)

with torch.no_grad():
    pos_prob_py = model.predict_proba(t_pos).numpy()[0]
    neg_prob_py = model.predict_proba(t_neg).numpy()[0]

pos_prob_c = c_forward_inference(pos_feat)
neg_prob_c = c_forward_inference(neg_feat)

print(f"Positive Sample ('{pos_entry.phrase}'):")
print(f"  PyTorch: other={pos_prob_py[0]:.6f}, vika={pos_prob_py[1]:.6f}")
print(f"  C Engine: other={pos_prob_c[0]:.6f}, vika={pos_prob_c[1]:.6f}")
diff_pos = np.max(np.abs(pos_prob_py - pos_prob_c))
print(f"  Max Diff: {diff_pos:.2e}")
assert diff_pos < 1e-4

print(f"\nNegative Sample ('{neg_entry.phrase}'):")
print(f"  PyTorch: other={neg_prob_py[0]:.6f}, vika={neg_prob_py[1]:.6f}")
print(f"  C Engine: other={neg_prob_c[0]:.6f}, vika={neg_prob_c[1]:.6f}")
diff_neg = np.max(np.abs(neg_prob_py - neg_prob_c))
print(f"  Max Diff: {diff_neg:.2e}")
assert diff_neg < 1e-4

print("\nALL SAMPLES VERIFIED: Pure C Simulation matches PyTorch down to single-precision float!")
