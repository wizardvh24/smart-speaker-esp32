"""
Verify C NN forward pass against PyTorch DSCNNSmall
"""
import os
import sys
import numpy as np
import torch

VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC_DIR = os.path.join(VIKA_ROOT, "src")
SCRIPTS_DIR = os.path.dirname(__file__)
for p in [SRC_DIR, SCRIPTS_DIR]:
    if p not in sys.path:
        sys.path.insert(0, p)

from vika_kws.audio import load_wav
from vika_kws.dataset import load_manifest
from vika_kws.features import extract_features
from vika_kws.model import DSCNNSmall
from export_c_model import fold_conv_bn, fold_dw_bn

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

# Load positive sample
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
    pos_prob = model.predict_proba(t_pos).numpy()[0]
    neg_prob = model.predict_proba(t_neg).numpy()[0]

print(f"Positive sample ('{pos_entry.phrase}'): [other: {pos_prob[0]:.4f}, vika: {pos_prob[1]:.4f}]")
print(f"Negative sample ('{neg_entry.phrase}'): [other: {neg_prob[0]:.4f}, vika: {neg_prob[1]:.4f}]")
