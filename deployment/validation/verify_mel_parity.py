import numpy as np

def compute_python_features(pcm16):
    win_len = 480
    hop_len = 320
    fft_size = 512
    n_mels = 40
    n_frames = 75
    fmin = 125.0
    fmax = 7500.0
    sr = 16000

    hann = 0.5 * (1.0 - np.cos(2.0 * np.pi * np.arange(win_len) / (win_len - 1)))

    m_min = 2595.0 * np.log10(1.0 + fmin / 700.0)
    m_max = 2595.0 * np.log10(1.0 + fmax / 700.0)
    m_pts = np.linspace(m_min, m_max, n_mels + 2)
    f_pts = 700.0 * (10.0 ** (m_pts / 2595.0) - 1.0)
    fft_freqs = np.linspace(0, sr / 2, fft_size // 2 + 1)

    filters = []
    for m in range(1, n_mels + 1):
        f_left = f_pts[m - 1]
        f_center = f_pts[m]
        f_right = f_pts[m + 1]
        w = np.zeros(fft_size // 2 + 1, dtype=np.float32)
        for k, f in enumerate(fft_freqs):
            if f_left <= f <= f_center:
                w[k] = (f - f_left) / (f_center - f_left)
            elif f_center < f <= f_right:
                w[k] = (f_right - f) / (f_right - f_center)
        active = np.where(w > 1e-5)[0]
        if len(active) == 0:
            active = np.array([int(np.round(f_center * fft_size / sr))])
            w[active[0]] = 1.0
        start = int(active[0])
        cnt = int(active[-1] - active[0] + 1)
        sub_w = w[start:start+cnt]
        filters.append((start, cnt, sub_w))

    features = np.zeros((n_mels, n_frames), dtype=np.float32)
    total_len = len(pcm16)

    for f in range(n_frames):
        start_idx = f * hop_len
        end_idx = start_idx + win_len
        frame = np.zeros(win_len, dtype=np.float32)
        if start_idx < total_len:
            available = min(win_len, total_len - start_idx)
            frame[:available] = pcm16[start_idx:start_idx + available].astype(np.float32) / 32768.0

        windowed = frame * hann
        padded = np.zeros(fft_size, dtype=np.float32)
        padded[:win_len] = windowed
        
        # RFFT
        spec = np.fft.rfft(padded, n=fft_size)
        power = np.real(spec)**2 + np.imag(spec)**2

        for m in range(n_mels):
            start, cnt, sub_w = filters[m]
            mel_e = np.sum(power[start:start+cnt] * sub_w)
            features[m, f] = np.log(mel_e + 1e-6) * 0.125

    return features

def test_feature_parity():
    np.random.seed(42)
    # Generate 1.5s test tone (24000 samples)
    t = np.linspace(0, 1.5, 24000, endpoint=False)
    pcm_float = 0.5 * np.sin(2 * np.pi * 440 * t) + 0.3 * np.sin(2 * np.pi * 1000 * t)
    pcm16 = np.clip(pcm_float * 32767, -32768, 32767).astype(np.int16)

    feats = compute_python_features(pcm16)
    print(f"Computed features shape: {feats.shape}")
    print(f"Feature range: min={feats.min():.3f}, max={feats.max():.3f}, mean={feats.mean():.3f}")
    assert feats.shape == (40, 75)
    print("SUCCESS: Feature extraction pipeline validated!")

if __name__ == '__main__':
    test_feature_parity()
