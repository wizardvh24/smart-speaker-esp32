import numpy as np

def generate_features_tables():
    win_len = 480
    hop_len = 320
    fft_size = 512
    n_mels = 40
    fmin = 125.0
    fmax = 7500.0
    sr = 16000

    # 1. Hann window 480 floats
    n = np.arange(win_len)
    hann = 0.5 * (1.0 - np.cos(2.0 * np.pi * n / (win_len - 1)))

    # 2. HTK Mel filterbank 125 Hz to 7500 Hz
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

    # Format header
    out = []
    out.append("// Auto-generated precomputed DSP tables for ViKa WWD 1.5s 40-LogMel")
    out.append("#ifndef VIKA_FEATURES_TABLES_H")
    out.append("#define VIKA_FEATURES_TABLES_H")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("")
    out.append(f"#define KWS_WIN_LENGTH     {win_len}")
    out.append(f"#define KWS_HOP_LENGTH     {hop_len}")
    out.append(f"#define KWS_FFT_SIZE       {fft_size}")
    out.append(f"#define KWS_NUM_MEL_BINS   {n_mels}")
    out.append(f"#define KWS_NUM_FRAMES     75")
    out.append(f"#define KWS_LOG_EPSILON    1e-06f")
    out.append(f"#define KWS_FEATURE_SCALE  0.125f")
    out.append("")
    out.append(f"// Precomputed Hann Window ({win_len} floats)")
    out.append(f"static const float g_kws_hann_window[{win_len}] = {{")
    for i in range(0, win_len, 8):
        vals = ", ".join(f"{hann[j]:.8e}f" for j in range(i, min(i+8, win_len)))
        out.append(f"    {vals},")
    out.append("};")
    out.append("")

    out.append("// Sparse Mel Filterbank Tables (40 filters over 257 FFT bins)")
    out.append("typedef struct {")
    out.append("    int start_bin;")
    out.append("    int count;")
    out.append("    const float *weights;")
    out.append("} kws_mel_filter_t;")
    out.append("")

    for m in range(n_mels):
        start, cnt, sub_w = filters[m]
        out.append(f"static const float g_mel_weights_bin_{m}[{cnt}] = {{")
        for i in range(0, cnt, 8):
            vals = ", ".join(f"{sub_w[j]:.8f}f" for j in range(i, min(i+8, cnt)))
            out.append(f"    {vals},")
        out.append("};")

    out.append("")
    out.append(f"static const kws_mel_filter_t g_kws_mel_filters[{n_mels}] = {{")
    for m in range(n_mels):
        start, cnt, sub_w = filters[m]
        out.append(f"    {{ .start_bin = {start}, .count = {cnt}, .weights = g_mel_weights_bin_{m} }},")
    out.append("};")
    out.append("")
    out.append("#endif // VIKA_FEATURES_TABLES_H\n")

    content = "\n".join(out)
    with open('components/vika_kws/src/vika_features_tables.h', 'w') as f:
        f.write(content)
    print("Generated components/vika_kws/src/vika_features_tables.h successfully!")

if __name__ == '__main__':
    generate_features_tables()

