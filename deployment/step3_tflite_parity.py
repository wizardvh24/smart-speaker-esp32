"""
BƯỚC 3: Kiểm tra parity giữa TFLite INT8 stream model và Keras golden baseline.
Chạy:
  C:/Espressif/tools/python/v6.0/venv/Scripts/python.exe deployment/step3_tflite_parity.py
"""
import os
import sys
import json
from pathlib import Path
import numpy as np
import tensorflow as tf
PROJECT_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(PROJECT_ROOT))
os.chdir(PROJECT_ROOT)

from deployment.step1_golden_baseline import GoldenFeatureExtractor, read_wav_mono_16k

def main():
    print("==================================================")
    print(" BƯỚC 3: TFLITE INT8 STREAM PARITY VERIFICATION")
    print("==================================================")
    with open('model/run_001/config.json', 'r', encoding='utf-8') as f:
        config = json.load(f)

    with open('deployment/golden_scores.json', 'r', encoding='utf-8') as f:
        golden_scores = json.load(f)

    model_path = Path('deployment/vika_kws_stream_int8.tflite')
    assert model_path.exists(), "TFLite model not found!"
    interpreter = tf.lite.Interpreter(model_path=str(model_path))
    interpreter.allocate_tensors()

    inp_details = interpreter.get_input_details()
    out_details = interpreter.get_output_details()

    # Create mapping by shape & name
    inp_map = {d['name']: d for d in inp_details}
    out_map = {d['name']: d for d in out_details}

    # Identify probability output
    prob_out_detail = next(d for d in out_details if d['shape'].tolist() == [1, 1])
    prob_scale = prob_out_detail['quantization'][0]
    prob_zp = prob_out_detail['quantization'][1]

    # Map output next states to corresponding input states by shape
    state_io_pairs = []
    for out_d in out_details:
        if out_d['index'] == prob_out_detail['index']:
            continue
        # Find matching input detail with identical shape
        matching_inp = next(inp_d for inp_d in inp_details if inp_d['shape'].tolist() == out_d['shape'].tolist())
        state_io_pairs.append((matching_inp, out_d))
        print(f"Mapped state: {matching_inp['name']} <- {out_d['name']} (shape: {out_d['shape']})")

    frame_inp_detail = next(d for d in inp_details if d['shape'].tolist() == [1, 1, 40, 1])
    frame_scale = frame_inp_detail['quantization'][0]
    frame_zp = frame_inp_detail['quantization'][1]

    fe = GoldenFeatureExtractor(config)
    audio_dir = Path('esp32s3_vika_calibration_20261106/audio')
    wav_files = sorted(audio_dir.glob('*.wav'))

    errors = []
    label_flips = 0
    tflite_results = {}
    total = len(wav_files)

    for idx, wav_path in enumerate(wav_files):
        wav_name = wav_path.name
        golden_score = golden_scores[wav_name]
        wave_data = read_wav_mono_16k(wav_path)
        clip_feat = fe.extract_clip(wave_data)  # [75, 40] float32

        # 1. Reset all state inputs to zero (quantized using zero-point)
        for inp_d, _ in state_io_pairs:
            zp = inp_d['quantization'][1]
            zero_tensor = np.full(inp_d['shape'], zp, dtype=np.int8)
            interpreter.set_tensor(inp_d['index'], zero_tensor)

        final_prob = 0.0

        # 2. Stream 75 frames through TFLite
        for t in range(config['frames_per_clip']):
            frame_mel = clip_feat[t]  # [40]
            q_frame = np.clip(np.round(frame_mel / frame_scale + frame_zp), -128, 127).astype(np.int8)
            q_frame = q_frame.reshape(1, 1, 40, 1)
            interpreter.set_tensor(frame_inp_detail['index'], q_frame)

            interpreter.invoke()

            # Read probability
            q_prob = interpreter.get_tensor(prob_out_detail['index'])[0, 0]
            final_prob = (float(q_prob) - float(prob_zp)) * float(prob_scale)

            # Cascade next_states to input states for the next frame
            if t < config['frames_per_clip'] - 1:
                for inp_d, out_d in state_io_pairs:
                    next_st = interpreter.get_tensor(out_d['index'])
                    interpreter.set_tensor(inp_d['index'], next_st)

        err = abs(final_prob - golden_score)
        errors.append(err)
        tflite_results[wav_name] = round(final_prob, 6)

        is_pos = int(wav_path.stem) < 64
        gold_decision = (golden_score >= 0.5)
        tflite_decision = (final_prob >= 0.5)
        if gold_decision != tflite_decision:
            label_flips += 1
            print(f"  [!] Label flip at {wav_name}: Golden={golden_score:.4f}, TFLite={final_prob:.4f}")

    mean_err = float(np.mean(errors))
    max_err = float(np.max(errors))
    print("\n--------------------------------------------------")
    print(" PARITY REPORT:")
    print(f"  Total samples tested:  {total}")
    print(f"  Mean absolute error:   {mean_err:.6f} ({mean_err*100:.2f}%)")
    print(f"  Max absolute error:    {max_err:.6f} ({max_err*100:.2f}%)")
    print(f"  Label flips (flip 0.5): {label_flips}/{total}")

    pos_detected = sum(1 for k, v in tflite_results.items() if int(Path(k).stem) < 64 and v >= 0.5)
    neg_rejected = sum(1 for k, v in tflite_results.items() if int(Path(k).stem) >= 64 and v < 0.5)
    print(f"  TFLite Positive Recall:    {pos_detected}/64 ({pos_detected/64*100:.1f}%)")
    print(f"  TFLite Negative Rejection: {neg_rejected}/64 ({neg_rejected/64*100:.1f}%)")

    with open('deployment/tflite_scores.json', 'w', encoding='utf-8') as f:
        json.dump(tflite_results, f, indent=2)

    if label_flips <= 2 and mean_err < 0.05:
        print("\n[+] BƯỚC 3 PASSED! TFLite INT8 stream model exhibits high parity with Keras.")
    else:
        print("\n[-] BƯỚC 3 WARNING: Parity error exceeds thresholds.")
    print("==================================================")

if __name__ == '__main__':
    main()
