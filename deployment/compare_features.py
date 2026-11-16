import json
import numpy as np
from pathlib import Path
import sys
sys.path.insert(0, '.')

from deployment.step1_golden_baseline import GoldenFeatureExtractor, read_wav_mono_16k

with open('model/run_001/config.json', 'r') as f:
    config = json.load(f)

fe = GoldenFeatureExtractor(config)

# Lấy 1 file wav chuẩn
wave = read_wav_mono_16k('esp32s3_vika_calibration_20261106/audio/0000.wav')

# Trích xuất 10 frame đầu tiên bằng Python
fe.reset()
py_feats = []
for i in range(10):
    hop = wave[i*320 : (i+1)*320]
    f = fe.process_hop(hop)
    q = np.clip(np.round(f / 0.125), -128, 127).astype(np.int8)
    py_feats.append(q)

print("Python Frame 0 (first 10 bins):", py_feats[0][:10].tolist())
print("Python Frame 5 (first 10 bins):", py_feats[5][:10].tolist())

