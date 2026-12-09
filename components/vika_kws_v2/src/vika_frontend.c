#include "vika_frontend.h"
#include "vika_frontend_tables.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

static uint16_t reverse_bits(uint16_t n, int bits) {
    uint16_t rev = 0;
    for (int i = 0; i < bits; i++) {
        rev = (rev << 1) | (n & 1);
        n >>= 1;
    }
    return rev;
}

void vika_frontend_init(vika_frontend_t *fe) {
    if (fe == NULL) return;
    for (int i = 0; i < VIKA_FFT_SIZE; i++) {
        fe->bit_rev[i] = reverse_bits((uint16_t)i, 9); // 2^9 = 512
    }
    memset(fe->history, 0, sizeof(fe->history));
    fe->initialized = true;
}

void vika_frontend_reset(vika_frontend_t *fe) {
    if (fe == NULL) return;
    memset(fe->history, 0, sizeof(fe->history));
}

/*
 * He so dua mau int16 ve [-1,1]. Mac dinh 1/32768. Khi mic bi ha gain (loa dang
 * phat) thi nhan bu lai trong mien float: KWS thay dung muc nhu binh thuong ma
 * khong bi cat dinh (float khong co tran 32767).
 */
static float s_in_scale = 1.0f / 32768.0f;

void vika_frontend_set_input_gain(float gain)
{
    if (gain < 0.1f) gain = 0.1f;
    if (gain > 16.0f) gain = 16.0f;
    s_in_scale = gain / 32768.0f;
}

float vika_frontend_calculate_rms(const int16_t hop320[VIKA_HOP_SAMPLES]) {
    if (hop320 == NULL) return 0.0f;
    double sum_sq = 0.0;
    for (int i = 0; i < VIKA_HOP_SAMPLES; i++) {
        double v = (double)hop320[i] * (double)s_in_scale;
        sum_sq += v * v;
    }
    return (float)sqrt(sum_sq / (double)VIKA_HOP_SAMPLES);
}

static void fft_512(const vika_frontend_t *fe, const float real_in[VIKA_FFT_SIZE], float out_re[VIKA_FFT_SIZE], float out_im[VIKA_FFT_SIZE]) {
    // 1. Bit-reversal copy
    for (int i = 0; i < VIKA_FFT_SIZE; i++) {
        uint16_t rev = fe->bit_rev[i];
        out_re[rev] = real_in[i];
        out_im[rev] = 0.0f;
    }

    // 2. Cooley-Tukey Radix-2
    for (int step = 2; step <= VIKA_FFT_SIZE; step <<= 1) {
        int half = step >> 1;
        float theta = -2.0f * (float)M_PI / (float)step;
        float w_re = cosf(theta);
        float w_im = sinf(theta);

        for (int k = 0; k < VIKA_FFT_SIZE; k += step) {
            float cur_re = 1.0f;
            float cur_im = 0.0f;
            for (int j = 0; j < half; j++) {
                int idx1 = k + j;
                int idx2 = idx1 + half;

                float u_re = out_re[idx1];
                float u_im = out_im[idx1];
                float v_re = cur_re * out_re[idx2] - cur_im * out_im[idx2];
                float v_im = cur_re * out_im[idx2] + cur_im * out_re[idx2];

                out_re[idx1] = u_re + v_re;
                out_im[idx1] = u_im + v_im;
                out_re[idx2] = u_re - v_re;
                out_im[idx2] = u_im - v_im;

                float next_re = cur_re * w_re - cur_im * w_im;
                float next_im = cur_re * w_im + cur_im * w_re;
                cur_re = next_re;
                cur_im = next_im;
            }
        }
    }
}

void vika_frontend_process_hop(vika_frontend_t *fe, const int16_t hop320[VIKA_HOP_SAMPLES], int8_t out_q40[VIKA_MEL_BINS]) {
    if (fe == NULL || hop320 == NULL || out_q40 == NULL) return;
    if (!fe->initialized) {
        vika_frontend_init(fe);
    }

    // 1. Kết hợp 160 mẫu history + 320 mẫu hop mới = 480 mẫu frame
    for (int i = 0; i < VIKA_HISTORY_SAMPLES; i++) {
        fe->windowed[i] = fe->history[i] * g_vika_hann_window[i];
    }
    for (int i = 0; i < VIKA_HOP_SAMPLES; i++) {
        float s = (float)hop320[i] * s_in_scale;
        fe->windowed[VIKA_HISTORY_SAMPLES + i] = s * g_vika_hann_window[VIKA_HISTORY_SAMPLES + i];
    }
    // Zero-pad từ 480 đến 512
    for (int i = VIKA_FRAME_SAMPLES; i < VIKA_FFT_SIZE; i++) {
        fe->windowed[i] = 0.0f;
    }

    // Cập nhật history với 160 mẫu cuối của hop320 mới
    for (int i = 0; i < VIKA_HISTORY_SAMPLES; i++) {
        fe->history[i] = (float)hop320[VIKA_HOP_SAMPLES - VIKA_HISTORY_SAMPLES + i] * s_in_scale;
    }

    // 2. Tính 512-point FFT
    fft_512(fe, fe->windowed, fe->re, fe->im);

    // 3. Tính Power spectrum cho 257 bins: power = real^2 + imag^2
    for (int k = 0; k < VIKA_FRONTEND_SPEC_BINS; k++) {
        fe->power[k] = fe->re[k] * fe->re[k] + fe->im[k] * fe->im[k];
    }

    // 4. Nhân Mel filterbanks, log, và lượng tử hóa sang int8 (scale 0.125, zp 0)
    for (int m = 0; m < VIKA_FRONTEND_MEL_BINS; m++) {
        const vika_mel_filter_t *fb = &g_vika_mel_filters[m];
        float mel_energy = 0.0f;
        for (int k = 0; k < fb->count; k++) {
            mel_energy += fe->power[fb->start_bin + k] * fb->weights[k];
        }
        float log_mel = logf(mel_energy + VIKA_FRONTEND_LOG_EPSILON);
        
        // Quantize: q = clip(round(log_mel / 0.125), -128, 127)
        int q = (int)roundf(log_mel * 8.0f);
        if (q < -128) q = -128;
        if (q > 127)  q = 127;
        out_q40[m] = (int8_t)q;
    }
}

