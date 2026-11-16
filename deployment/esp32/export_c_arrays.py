import os
import h5py
import numpy as np

def export_tflite_byte_array():
    tflite_path = 'deployment/converted/weakword_clip_float32.tflite'
    with open(tflite_path, 'rb') as f:
        data = f.read()

    header_content = """#ifndef WEAKWORD_MODEL_DATA_H
#define WEAKWORD_MODEL_DATA_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

extern const unsigned char g_weakword_model_data[];
extern const size_t g_weakword_model_data_len;

#ifdef __cplusplus
}
#endif

#endif // WEAKWORD_MODEL_DATA_H
"""

    c_content = f"""#include "weakword_model_data.h"

__attribute__((aligned(16))) const unsigned char g_weakword_model_data[] = {{
"""
    bytes_per_line = 12
    lines = []
    for i in range(0, len(data), bytes_per_line):
        chunk = data[i:i+bytes_per_line]
        hex_str = ', '.join(f'0x{b:02x}' for b in chunk)
        lines.append(f'    {hex_str},')
    c_content += '\n'.join(lines) + f"\n}};\nconst size_t g_weakword_model_data_len = {len(data)};\n"

    with open('deployment/esp32/weakword_model_data.h', 'w') as f:
        f.write(header_content)
    with open('deployment/esp32/weakword_model_data.c', 'w') as f:
        f.write(c_content)
    print(f"Exported TFLite C array: {len(data)} bytes")


def export_model_weights():
    f = h5py.File('deployment/source/run_001/best.weights.h5', 'r')
    eps = 0.001

    out = []
    out.append("/* Auto-generated weights for ViKa DS-CNN KWS */")
    out.append("#ifndef VIKA_MODEL_WEIGHTS_H")
    out.append("#define VIKA_MODEL_WEIGHTS_H")
    out.append("")
    out.append("#include <stdint.h>")
    out.append("#include <stddef.h>")
    out.append("")
    out.append("#define VIKA_STEM_FILTERS      24")
    out.append("#define VIKA_FREQ_BINS         40")
    out.append("#define VIKA_STEM_FREQ_OUT     19")
    out.append("#define VIKA_NUM_BLOCKS        5")
    out.append("#define VIKA_MAX_CHANNELS      64")
    out.append("")

    # 1. Stem Conv2D + BN fold
    stem_w = f['layers/conv2d/vars/0'][:] # (3, 3, 1, 24)
    stem_gamma = f['layers/batch_normalization/vars/0'][:]
    stem_beta = f['layers/batch_normalization/vars/1'][:]
    stem_mean = f['layers/batch_normalization/vars/2'][:]
    stem_var = f['layers/batch_normalization/vars/3'][:]

    stem_alpha = stem_gamma / np.sqrt(stem_var + eps)
    stem_bias = stem_beta - stem_alpha * stem_mean
    # Fold: W_folded[oc, kh, kw]
    stem_folded = (stem_w * stem_alpha.reshape(1, 1, 1, 24)).squeeze(-2) # (3, 3, 24)
    stem_folded = stem_folded.transpose(2, 0, 1) # (24, 3, 3)

    out.append(f"// Stem Conv2D weights: [24][3][3]")
    out.append("static const float g_stem_weights[24][3][3] = {")
    for oc in range(24):
        out.append("    {")
        for kh in range(3):
            vals = ", ".join(f"{stem_folded[oc, kh, kw]:.8f}f" for kw in range(3))
            out.append(f"        {{{vals}}},")
        out.append("    },")
    out.append("};")
    out.append("")

    out.append("// Stem Bias: [24]")
    vals = ", ".join(f"{stem_bias[oc]:.8f}f" for oc in range(24))
    out.append(f"static const float g_stem_bias[24] = {{{vals}}};")
    out.append("")

    # 2. 5 Blocks
    dilations = [1, 2, 4, 8, 16]
    for i, d in enumerate(dilations):
        dw_suffix = f"_{i}" if i > 0 else ""
        dw_w = f[f'layers/depthwise_conv2d{dw_suffix}/vars/0'][:] # (3, 1, C_in, 1)
        pw_w = f[f'layers/conv2d_{i+1}/vars/0'][:] # (1, 1, C_in, C_out)
        bn_gamma = f[f'layers/batch_normalization_{i+1}/vars/0'][:]
        bn_beta = f[f'layers/batch_normalization_{i+1}/vars/1'][:]
        bn_mean = f[f'layers/batch_normalization_{i+1}/vars/2'][:]
        bn_var = f[f'layers/batch_normalization_{i+1}/vars/3'][:]

        alpha = bn_gamma / np.sqrt(bn_var + eps)
        bias = bn_beta - alpha * bn_mean
        # Pointwise weights folded: pw_w is (1, 1, C_in, C_out)
        # Fold into: W_pw[oc, ic]
        pw_folded = (pw_w.squeeze((0, 1)) * alpha.reshape(1, -1)).transpose(1, 0) # (C_out, C_in)

        C_in = dw_w.shape[2]
        C_out = pw_w.shape[3]

        # Depthwise weights: [C_in][3]
        dw_t = dw_w.squeeze((1, 3)).transpose(1, 0) # (C_in, 3)

        out.append(f"// Block {i} (dilation={d}, C_in={C_in}, C_out={C_out})")
        out.append(f"static const float g_b{i}_dw_weights[{C_in}][3] = {{")
        for c in range(C_in):
            vals = ", ".join(f"{dw_t[c, k]:.8f}f" for k in range(3))
            out.append(f"    {{{vals}}},")
        out.append("};")
        out.append("")

        out.append(f"static const float g_b{i}_pw_weights[{C_out}][{C_in}] = {{")
        for oc in range(C_out):
            vals = ", ".join(f"{pw_folded[oc, ic]:.8f}f" for ic in range(C_in))
            out.append(f"    {{{vals}}},")
        out.append("};")
        out.append("")

        vals = ", ".join(f"{bias[oc]:.8f}f" for oc in range(C_out))
        out.append(f"static const float g_b{i}_pw_bias[{C_out}] = {{{vals}}};")
        out.append("")

    # 3. Head
    dense_w = f['layers/dense/vars/0'][:] # (64, 1)
    dense_b = f['layers/dense/vars/1'][:] # (1,)
    out.append("// Head Dense weights [64]")
    vals = ", ".join(f"{dense_w[c, 0]:.8f}f" for c in range(64))
    out.append(f"static const float g_head_weights[64] = {{{vals}}};")
    out.append(f"static const float g_head_bias = {dense_b[0]:.8f}f;")
    out.append("")
    out.append("#endif // VIKA_MODEL_WEIGHTS_H\n")

    weights_header = "\n".join(out)
    with open('components/vika_kws/src/vika_model_weights.h', 'w') as f_out:
        f_out.write(weights_header)
    print("Generated components/vika_kws/src/vika_model_weights.h successfully!")

if __name__ == '__main__':
    export_tflite_byte_array()
    export_model_weights()

