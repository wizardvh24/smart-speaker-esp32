import json
from pathlib import Path
import numpy as np
import tensorflow as tf

with open('model/run_001/config.json', 'r') as f:
    config = json.load(f)

# Đọc sample từ test_audio_samples.h
samples = []
with open('firmware-test/kws-test-v2/main/test_audio_samples.h', 'r') as f:
    recording = False
    for line in f:
        if 'g_test_positive_sample' in line:
            recording = True
            continue
        if recording:
            if '};' in line:
                break
            parts = line.strip().rstrip(',').split(',')
            for p in parts:
                p = p.strip()
                if p:
                    samples.append(int(p))

samples = np.array(samples[:16000], dtype=np.int16)
print(f"Loaded samples: {len(samples)}")

import sys
sys.path.insert(0, '.')
from deployment.step1_golden_baseline import GoldenFeatureExtractor
fe = GoldenFeatureExtractor(config)

interp = tf.lite.Interpreter('deployment/vika_kws_stream_int8.tflite')
interp.allocate_tensors()

inp_details = interp.get_input_details()
out_details = interp.get_output_details()

prob_out = next(d for d in out_details if d['shape'].tolist() == [1, 1])
frame_inp = next(d for d in inp_details if d['shape'].tolist() == [1, 1, 40, 1])

# Map states
state_pairs = []
for out_d in out_details:
    if out_d['index'] == prob_out['index']:
        continue
    matching_inp = next(inp_d for inp_d in inp_details if inp_d['shape'].tolist() == out_d['shape'].tolist())
    state_pairs.append((matching_inp, out_d))

# Reset states
for inp_d, _ in state_pairs:
    interp.set_tensor(inp_d['index'], np.full(inp_d['shape'], inp_d['quantization'][1], dtype=np.int8))

scores = []
fe.reset()

for f in range(50):
    hop_raw = samples[f * 320 : (f + 1) * 320]
    hop_f = hop_raw.astype(np.float32) / 32768.0

    # Mel feature
    feat = fe.process_hop(hop_f) # [40]
    q_frame = np.clip(np.round(feat / 0.125), -128, 127).astype(np.int8).reshape(1, 1, 40, 1)

    interp.set_tensor(frame_inp['index'], q_frame)
    interp.invoke()

    q_p = interp.get_tensor(prob_out['index'])[0, 0]
    p = (float(q_p) - float(prob_out['quantization'][1])) * float(prob_out['quantization'][0])
    scores.append(p)

    for inp_d, out_d in state_pairs:
        interp.set_tensor(inp_d['index'], interp.get_tensor(out_d['index']))

print(f"Max score on positive sample: {max(scores):.4f}")
print("Top 5 scores:", sorted(scores, reverse=True)[:5])
