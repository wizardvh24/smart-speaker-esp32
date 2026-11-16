"""
Verify equivalence of C-style RFFT 512 with np.fft.rfft
"""
import numpy as np

def bit_reverse(n, bits):
    rev = 0
    for _ in range(bits):
        rev = (rev << 1) | (n & 1)
        n >>= 1
    return rev

def c_fft_512(real_in):
    N = 512
    re = np.zeros(N, dtype=np.float32)
    im = np.zeros(N, dtype=np.float32)
    
    # Bit reversal
    for i in range(N):
        rev = bit_reverse(i, 9)
        re[rev] = real_in[i]
        im[rev] = 0.0
        
    # Cooley-Tukey
    step = 2
    while step <= N:
        half = step // 2
        theta = -2.0 * np.pi / step
        w_re = np.cos(theta)
        w_im = np.sin(theta)
        
        for k in range(0, N, step):
            cur_re = 1.0
            cur_im = 0.0
            for j in range(half):
                u_re = re[k + j]
                u_im = im[k + j]
                v_re = cur_re * re[k + j + half] - cur_im * im[k + j + half]
                v_im = cur_re * im[k + j + half] + cur_im * re[k + j + half]
                
                re[k + j] = u_re + v_re
                im[k + j] = u_im + v_im
                re[k + j + half] = u_re - v_re
                im[k + j + half] = u_im - v_im
                
                next_re = cur_re * w_re - cur_im * w_im
                next_im = cur_re * w_im + cur_im * w_re
                cur_re = next_re
                cur_im = next_im
        step *= 2
        
    return re[:257], im[:257]

# Test on random audio frame
np.random.seed(42)
frame = np.random.randn(480).astype(np.float32)
padded = np.zeros(512, dtype=np.float32)
padded[:480] = frame * np.hanning(480)

np_rfft = np.fft.rfft(padded, n=512)
c_re, c_im = c_fft_512(padded)
c_complex = c_re + 1j * c_im

max_err = np.max(np.abs(np_rfft - c_complex))
print(f"Max RFFT 512 error vs NumPy: {max_err:.2e}")
assert max_err < 1e-4, "FFT mismatch!"
print("Verification SUCCESS: C-style RFFT perfectly matches NumPy!")
