import numpy as np
import h5py
import tensorflow as tf

def run_verification():
    # Load TFLite clip model
    interp = tf.lite.Interpreter(model_path='deployment/converted/weakword_clip_float32.tflite')
    interp.allocate_tensors()
    input_details = interp.get_input_details()[0]
    output_details = interp.get_output_details()[0]

    f = h5py.File('deployment/source/run_001/best.weights.h5', 'r')

    # Stem weights
    stem_w = f['layers/conv2d/vars/0'][:] # (3, 3, 1, 24)
    stem_gamma = f['layers/batch_normalization/vars/0'][:]
    stem_beta = f['layers/batch_normalization/vars/1'][:]
    stem_mean = f['layers/batch_normalization/vars/2'][:]
    stem_var = f['layers/batch_normalization/vars/3'][:]
    eps = 0.001

    stem_alpha = stem_gamma / np.sqrt(stem_var + eps)
    stem_bias = stem_beta - stem_alpha * stem_mean
    stem_w_folded = stem_w * stem_alpha.reshape(1, 1, 1, 24)

    max_diff = 0.0
    for trial in range(5):
        np.random.seed(100 + trial)
        x_in = np.random.randn(1, 75, 40, 1).astype(np.float32)

        # TFLite inference
        interp.set_tensor(input_details['index'], x_in)
        interp.invoke()
        tflite_pred = interp.get_tensor(output_details['index'])[0, 0]

        # Native C math simulation
        # 1. Stem Left Pad: 2 frames at top -> shape becomes (1, 77, 40, 1)
        x_padded = np.pad(x_in, ((0,0), (2,0), (0,0), (0,0)), mode='constant')
        # Stem conv: strides (1, 2), kernel (3, 3), valid padding
        out_t = 77 - 3 + 1 # 75
        out_f = (40 - 3) // 2 + 1 # 19
        stem_out = np.zeros((1, out_t, out_f, 24), dtype=np.float32)

        for t in range(out_t):
            for fi in range(out_f):
                patch = x_padded[0, t:t+3, fi*2:fi*2+3, :]
                val = np.sum(patch * stem_w_folded, axis=(0, 1, 2)) + stem_bias
                stem_out[0, t, fi, :] = np.maximum(val, 0.0)

        # 2. Blocks
        cur = stem_out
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
            pw_folded = pw_w * alpha.reshape(1, 1, 1, -1)
            
            C_in = dw_w.shape[2]
            C_out = pw_w.shape[3]
            
            # Left Pad: 2 * d frames
            cur_padded = np.pad(cur, ((0,0), (2*d, 0), (0,0), (0,0)), mode='constant')
            
            # Depthwise: valid padding, kernel (3, 1), dilation (d, 1)
            new_t = cur.shape[1]
            dw_out = np.zeros((1, new_t, 19, C_in), dtype=np.float32)
            for t in range(new_t):
                p0 = cur_padded[0, t, :, :]
                p1 = cur_padded[0, t + d, :, :]
                p2 = cur_padded[0, t + 2*d, :, :]
                dw_out[0, t, :, :] = p0 * dw_w[0, 0, :, 0] + p1 * dw_w[1, 0, :, 0] + p2 * dw_w[2, 0, :, 0]
                
            # Pointwise + folded bias + ReLU
            pw_out = np.matmul(dw_out, pw_folded.squeeze()) + bias
            cur = np.maximum(pw_out, 0.0)

        # Head: crop last frame (t = -1), GAP over freq (19 bins), Dense + Sigmoid
        last_frame = cur[0, -1, :, :] # (19, 64)
        gap = np.mean(last_frame, axis=0) # (64,)
        dense_w = f['layers/dense/vars/0'][:] # (64, 1)
        dense_b = f['layers/dense/vars/1'][:] # (1,)
        logit = np.dot(gap, dense_w[:, 0]) + dense_b[0]
        prob = 1.0 / (1.0 + np.exp(-logit))

        diff = abs(tflite_pred - prob)
        if diff > max_diff:
            max_diff = diff
        print(f"Trial {trial}: TFLite={tflite_pred:.7f}, Native_C={prob:.7f}, Diff={diff:.2e}")

    print(f"\nSUCCESS: Maximum absolute difference across all trials: {max_diff:.2e}")
    assert max_diff < 1e-5, f"Discrepancy {max_diff} exceeds tolerance!"

if __name__ == '__main__':
    run_verification()
