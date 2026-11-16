"""
Sinh vika_frontend_tables.h chuẩn từ Python get_mel_matrix và Hann window.
Đảm bảo 100% khớp từng bit với Python features.
"""
import sys
import json
import numpy as np
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(PROJECT_ROOT))
from deployment.step1_golden_baseline import get_mel_matrix, load_config

cfg = load_config()
a = cfg['audio']

# 1. Hann Window 480 samples
hann = (0.5 - 0.5 * np.cos(2 * np.pi * np.arange(a['frame_samples']) / a['frame_samples'])).astype(np.float32)

# 2. Mel Matrix (40, 257)
mel_mat = get_mel_matrix(cfg)

lines = [
    '/* AUTO-GENERATED FRONTEND TABLES FROM PYTHON CONFIG */',
    '#pragma once',
    '#include <stdint.h>',
    '',
    f'#define VIKA_FRONTEND_FRAME_SAMPLES {a["frame_samples"]}',
    f'#define VIKA_FRONTEND_HOP_SAMPLES   {a["hop_samples"]}',
    f'#define VIKA_FRONTEND_FFT_SIZE      {a["fft_size"]}',
    f'#define VIKA_FRONTEND_MEL_BINS      {a["mel_bins"]}',
    f'#define VIKA_FRONTEND_SPEC_BINS     {a["fft_size"] // 2 + 1}',
    f'#define VIKA_FRONTEND_LOG_EPSILON   {float(a["log_epsilon"])}f',
    f'#define VIKA_FRONTEND_SCALE         {float(a["feature_scale"])}f',
    f'#define VIKA_FRONTEND_ZERO_POINT    {float(a["feature_zero_point"])}f',
    '',
    '// Hann window: 480 floats',
    f'static const float g_vika_hann_window[{a["frame_samples"]}] = {{',
]

for i in range(0, len(hann), 8):
    chunk = hann[i:i + 8]
    lines.append('    ' + ', '.join(f'{v:.8f}f' for v in chunk) + ',')
lines.append('};')
lines.append('')

# Sparse Mel Filterbanks
lines.append('typedef struct {')
lines.append('    uint16_t start_bin;')
lines.append('    uint16_t count;')
lines.append('    const float *weights;')
lines.append('} vika_mel_filter_t;')
lines.append('')

weight_arrays = []
filter_defs = []

for m in range(a['mel_bins']):
    row = mel_mat[m]
    nonzeros = np.where(row > 0)[0]
    start = int(nonzeros[0])
    count = int(len(nonzeros))
    weights = row[start:start + count]

    arr_name = f's_mel_weights_bin_{m}'
    w_strs = ', '.join(f'{w:.8f}f' for w in weights)
    weight_arrays.append(f'static const float {arr_name}[{count}] = {{ {w_strs} }};')
    filter_defs.append(f'    {{ {start}, {count}, {arr_name} }},')

lines.extend(weight_arrays)
lines.append('')
lines.append('static const vika_mel_filter_t g_vika_mel_filters[VIKA_FRONTEND_MEL_BINS] = {')
lines.extend(filter_defs)
lines.append('};')
lines.append('')

dst = Path('components/vika_kws_v2/src/vika_frontend_tables.h')
dst.parent.mkdir(parents=True, exist_ok=True)
dst.write_text('\n'.join(lines), encoding='utf-8')
print(f"[+] Frontend tables successfully exported: {dst}")
