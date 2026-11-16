"""
BƯỚC 1: Sinh golden baseline scores từ Keras stream_model & clip_model.
Chạy từ thư mục gốc dự án:
  C:/Espressif/tools/python/v6.0/venv/Scripts/python.exe deployment/step1_golden_baseline.py
Output:
  deployment/golden_scores.json
"""
import os
import sys
import wave
import json
from pathlib import Path
import h5py
import numpy as np
import tensorflow as tf

PROJECT_ROOT = Path(__file__).resolve().parent.parent
os.chdir(PROJECT_ROOT)

def load_config():
    with open('model/run_001/config.json', 'r', encoding='utf-8') as f:
        config = json.load(f)
    return config

def read_wav_mono_16k(path):
    with wave.open(str(path), 'rb') as f:
        assert f.getnchannels() == 1, f"Expected 1 channel, got {f.getnchannels()}"
        assert f.getframerate() == 16000, f"Expected 16kHz, got {f.getframerate()}"
        frames = f.readframes(f.getnframes())
        pcm16 = np.frombuffer(frames, dtype=np.int16)
        wave_float = pcm16.astype(np.float32) / 32768.0
    return wave_float

def mel_hz(mel):
    return 700.0 * (10.0 ** (mel / 2595.0) - 1.0)

def hz_mel(hz):
    return 2595.0 * np.log10(1.0 + hz / 700.0)

def get_mel_matrix(config):
    a = config['audio']
    edges = np.array([mel_hz(x) for x in np.linspace(hz_mel(a['mel_min_hz']),
                     hz_mel(a['mel_max_hz']), a['mel_bins'] + 2)], dtype=np.float32)
    hz = np.arange(a['fft_size'] // 2 + 1, dtype=np.float32) * (a['sample_rate'] / a['fft_size'])
    lower = (hz[None, :] - edges[:-2, None]) / (edges[1:-1] - edges[:-2])[:, None]
    upper = (edges[2:, None] - hz[None, :]) / (edges[2:] - edges[1:-1])[:, None]
    return np.maximum(0.0, np.minimum(lower, upper)).astype(np.float32)

class GoldenFeatureExtractor:
    def __init__(self, config):
        self.config = config
        a = config['audio']
        self.frame_samples = a['frame_samples']
        self.hop_samples = a['hop_samples']
        self.fft_size = a['fft_size']
        self.log_eps = float(a['log_epsilon'])
        self.scale = float(a['feature_scale'])
        self.zp = float(a['feature_zero_point'])
        self.window = (0.5 - 0.5 * np.cos(2 * np.pi * np.arange(self.frame_samples) / self.frame_samples)).astype(np.float32)
        self.mel = get_mel_matrix(config)
        self.history = np.zeros(self.frame_samples - self.hop_samples, dtype=np.float32)

    def reset(self):
        self.history.fill(0)

    def process_hop(self, hop_samples):
        samples = np.concatenate([self.history, hop_samples])
        self.history[:] = samples[-len(self.history):]
        spectrum = np.fft.rfft(samples * self.window, n=self.fft_size)
        power = (spectrum.real.astype(np.float32) ** 2 + spectrum.imag.astype(np.float32) ** 2)
        values = self.mel @ power
        return np.log(values + self.log_eps).astype(np.float32)

    def extract_clip(self, waveform):
        self.reset()
        a = self.config['audio']
        win_samples = a['window_samples']
        wave_arr = np.asarray(waveform, dtype=np.float32)
        if len(wave_arr) > win_samples:
            start = (len(wave_arr) - win_samples) // 2
            wave_arr = wave_arr[start:start + win_samples]
        elif len(wave_arr) < win_samples:
            pad = win_samples - len(wave_arr)
            wave_arr = np.pad(wave_arr, (pad // 2, pad - pad // 2))

        frames = []
        for i in range(0, win_samples, self.hop_samples):
            hop = wave_arr[i:i + self.hop_samples]
            frames.append(self.process_hop(hop))
        return np.stack(frames, axis=0)  # [75, 40]

def build_models(config):
    t = config['frames_per_clip']
    m = config['audio']['mel_bins']
    stem_f = config['model']['stem_filters']
    blocks_f = config['model']['block_filters']
    dilations = config['model']['dilations']
    width = (m - 3) // 2 + 1

    # 1. Clip Model
    inp = tf.keras.Input((t, m, 1), name='features')
    x = tf.keras.layers.ZeroPadding2D(padding=((2, 0), (0, 0)), name='stem_left_pad')(inp)
    x = tf.keras.layers.Conv2D(stem_f, (3, 3), strides=(1, 2), padding='valid', use_bias=False, name='stem')(x)
    x = tf.keras.layers.BatchNormalization(name='stem_bn')(x)
    x = tf.keras.layers.ReLU(name='stem_relu')(x)

    for i, (ch, d) in enumerate(zip(blocks_f, dilations)):
        x = tf.keras.layers.ZeroPadding2D(padding=((2 * d, 0), (0, 0)), name=f'left_pad_{d}')(x)
        x = tf.keras.layers.DepthwiseConv2D((3, 1), dilation_rate=(d, 1), padding='valid', use_bias=False, name=f'dw_{i}')(x)
        x = tf.keras.layers.Conv2D(ch, 1, use_bias=False, name=f'pw_{i}')(x)
        x = tf.keras.layers.BatchNormalization(name=f'bn_{i}')(x)
        x = tf.keras.layers.ReLU(name=f'relu_{i}')(x)

    x = tf.keras.layers.Cropping2D(cropping=((t - 1, 0), (0, 0)), name='last_frame')(x)
    x = tf.keras.layers.GlobalAveragePooling2D(name='frequency_mean')(x)
    out = tf.keras.layers.Dense(1, activation='sigmoid', name='probability')(x)
    clip_model = tf.keras.Model(inp, out, name='vika_clip')

    # Load weights
    f = h5py.File('model/run_001/best.weights.h5', 'r')
    clip_model.get_layer('stem').set_weights([np.array(f['layers/conv2d/vars/0'])])
    clip_model.get_layer('stem_bn').set_weights([np.array(f[f'layers/batch_normalization/vars/{k}']) for k in range(4)])

    for i in range(len(blocks_f)):
        dw_key = 'depthwise_conv2d' if i == 0 else f'depthwise_conv2d_{i}'
        pw_key = f'conv2d_{i+1}'
        bn_key = f'batch_normalization_{i+1}'
        clip_model.get_layer(f'dw_{i}').set_weights([np.array(f[f'layers/{dw_key}/vars/0'])])
        clip_model.get_layer(f'pw_{i}').set_weights([np.array(f[f'layers/{pw_key}/vars/0'])])
        clip_model.get_layer(f'bn_{i}').set_weights([np.array(f[f'layers/{bn_key}/vars/{k}']) for k in range(4)])

    clip_model.get_layer('probability').set_weights([np.array(f['layers/dense/vars/0']), np.array(f['layers/dense/vars/1'])])

    return clip_model

def main():
    print("==================================================")
    print(" BƯỚC 1: PYTHON GOLDEN BASELINE EXTRACTION")
    print("==================================================")
    config = load_config()
    fe = GoldenFeatureExtractor(config)
    clip_model = build_models(config)
    print(f"Model parameters: {clip_model.count_params()}")

    audio_dir = Path('esp32s3_vika_calibration_20261106/audio')
    wav_files = sorted(audio_dir.glob('*.wav'))
    print(f"Found {len(wav_files)} calibration WAV files in {audio_dir}")

    results = {}
    pos_count = 0
    neg_rejected = 0

    for wav_path in wav_files:
        wav_name = wav_path.name
        wave_data = read_wav_mono_16k(wav_path)
        feat = fe.extract_clip(wave_data)  # [75, 40]
        inp = feat[np.newaxis, :, :, np.newaxis]  # [1, 75, 40, 1]
        score = float(clip_model(inp, training=False)[0, 0])
        results[wav_name] = round(score, 6)

        is_positive = int(wav_path.stem) < 64
        if is_positive and score >= 0.5:
            pos_count += 1
        elif (not is_positive) and score < 0.5:
            neg_rejected += 1

    out_dir = Path('deployment')
    out_dir.mkdir(exist_ok=True)
    out_path = out_dir / 'golden_scores.json'
    with open(out_path, 'w', encoding='utf-8') as f:
        json.dump(results, f, indent=2)

    print(f"\n[+] Golden baseline successfully generated: {out_path}")
    print(f"    Total samples: {len(results)}")
    print(f"    Positive detected (>= 0.5): {pos_count}/64 ({pos_count/64*100:.1f}%)")
    print(f"    Negative rejected (< 0.5):  {neg_rejected}/64 ({neg_rejected/64*100:.1f}%)")
    print("==================================================")

if __name__ == '__main__':
    main()

