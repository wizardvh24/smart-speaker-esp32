"""Single NumPy reference for the firmware's 16 kHz log-mel contract."""
from pathlib import Path
import math
import numpy as np
import soundfile as sf

from config import load_config


def mel_hz(mel):
    return 700.0 * (10.0 ** (mel / 2595.0) - 1.0)


def hz_mel(hz):
    return 2595.0 * math.log10(1.0 + hz / 700.0)


def mel_matrix(config):
    a = config['audio']
    edges = np.array([mel_hz(x) for x in np.linspace(hz_mel(a['mel_min_hz']),
                    hz_mel(a['mel_max_hz']), a['mel_bins'] + 2)], np.float32)
    hz = np.arange(a['fft_size'] // 2 + 1, dtype=np.float32) * (a['sample_rate'] / a['fft_size'])
    lower = (hz[None, :] - edges[:-2, None]) / (edges[1:-1] - edges[:-2])[:, None]
    upper = (edges[2:, None] - hz[None, :]) / (edges[2:] - edges[1:-1])[:, None]
    return np.maximum(0.0, np.minimum(lower, upper)).astype(np.float32)


class FeatureExtractor:
    def __init__(self, config):
        self.config = config
        a = config['audio']
        self.window = (0.5 - 0.5 * np.cos(2 * np.pi * np.arange(a['frame_samples']) / a['frame_samples'])).astype(np.float32)
        self.mel = mel_matrix(config)
        self.history = np.zeros(a['frame_samples'] - a['hop_samples'], np.float32)

    def reset(self):
        self.history.fill(0)

    def frame(self, hop):
        a = self.config['audio']
        hop = np.asarray(hop, np.float32)
        if hop.shape != (a['hop_samples'],):
            raise ValueError('One call requires exactly one hop')
        samples = np.concatenate([self.history, hop])
        self.history[:] = samples[-len(self.history):]
        spectrum = np.fft.rfft(samples * self.window, n=a['fft_size'])
        power = spectrum.real.astype(np.float32) ** 2 + spectrum.imag.astype(np.float32) ** 2
        values = self.mel @ power
        return np.log(values + float(a['log_epsilon'])).astype(np.float32)

    def clip(self, waveform):
        a = self.config['audio']
        wave = np.asarray(waveform, np.float32)
        if len(wave) > a['window_samples']:
            start = (len(wave) - a['window_samples']) // 2
            wave = wave[start:start + a['window_samples']]
        elif len(wave) < a['window_samples']:
            pad = a['window_samples'] - len(wave)
            wave = np.pad(wave, (pad // 2, pad - pad // 2))
        self.reset()
        return np.stack([self.frame(wave[i:i + a['hop_samples']])
                         for i in range(0, a['window_samples'], a['hop_samples'])])


def quantize(features, config):
    a = config['audio']
    return np.clip(np.rint(np.asarray(features) / a['feature_scale'] + a['feature_zero_point']), -128, 127).astype(np.int8)


def dequantize(features, config):
    a = config['audio']
    return (np.asarray(features, np.float32) - a['feature_zero_point']) * a['feature_scale']


def read_wav(path):
    wave, rate = sf.read(Path(path), dtype='float32')
    if rate != 16000 or wave.ndim != 1:
        raise ValueError('Expected mono 16 kHz WAV')
    return wave


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument('wav')
    parser.add_argument('--config', default='configs/wakeword.yaml')
    parser.add_argument('--out', default='features.npy')
    args = parser.parse_args()
    np.save(args.out, FeatureExtractor(load_config(args.config)).clip(read_wav(args.wav)))
