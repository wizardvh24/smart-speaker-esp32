import numpy as np

def c_fft_512(real_in):
    # Bit-reversal
    out_re = np.zeros(512, dtype=np.float32)
    out_im = np.zeros(512, dtype=np.float32)
    
    for i in range(512):
        rev = 0
        n = i
        for _ in range(9):
            rev = (rev << 1) | (n & 1)
            n >>= 1
        out_re[rev] = real_in[i]
        out_im[rev] = 0.0

    step = 2
    while step <= 512:
        half = step >> 1
        theta = -2.0 * np.pi / step
        w_re = np.cos(theta)
        w_im = np.sin(theta)

        for k in range(0, 512, step):
            cur_re = 1.0
            cur_im = 0.0
            for j in range(half):
                idx1 = k + j
                idx2 = idx1 + half

                u_re = out_re[idx1]
                u_im = out_im[idx1]
                v_re = cur_re * out_re[idx2] - cur_im * out_im[idx2]
                v_im = cur_re * out_im[idx2] + cur_im * out_re[idx2]

                out_re[idx1] = u_re + v_re
                out_im[idx1] = u_im + v_im
                out_re[idx2] = u_re - v_re
                out_im[idx2] = u_im - v_im

                next_re = cur_re * w_re - cur_im * w_im
                next_im = cur_re * w_im + cur_im * w_re
                cur_re = next_re
                cur_im = next_im
        step <<= 1

    return out_re[:257], out_im[:257]

# Test với tín hiệu ngẫu nhiên
np.random.seed(42)
x = np.random.randn(512).astype(np.float32)

c_re, c_im = c_fft_512(x)
py_fft = np.fft.rfft(x, n=512)

max_diff_re = np.max(np.abs(c_re - py_fft.real))
max_diff_im = np.max(np.abs(c_im - py_fft.imag))
print(f"Max Diff Real: {max_diff_re:.6e}")
print(f"Max Diff Imag: {max_diff_im:.6e}")

