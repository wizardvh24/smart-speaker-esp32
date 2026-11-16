import json
import numpy as np
import sys
sys.path.insert(0, '.')

from deployment.step1_golden_baseline import GoldenFeatureExtractor, read_wav_mono_16k

with open('model/run_001/config.json', 'r') as f:
    config = json.load(f)

fe = GoldenFeatureExtractor(config)
wave = read_wav_mono_16k('esp32s3_vika_calibration_20261106/audio/0000.wav')

fe.reset()
for i in range(50):
    hop = wave[i*320 : (i+1)*320]
    f = fe.process_hop(hop)
    q = np.clip(np.round(f / 0.125), -128, 127).astype(np.int8)
    rms = np.sqrt(np.mean(hop**2))
    if rms > 0.05:
        print(f"Frame {i:2d}: rms={rms:.4f} q_bins={q[:8].tolist()} min={q.min()} max={q.max()}")

