#include "vika_frontend.h"
#include "vika_frontend_tables.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

void vika_frontend_init(vika_frontend_t *fe) {
    vika_frontend_reset(fe);
}

void vika_frontend_reset(vika_frontend_t *fe) {
    if (fe == NULL) return;
    memset(fe->history, 0, sizeof(fe->history));
}

void vika_frontend_reset_ch(vika_frontend_t *fe, int ch) {
    if (fe == NULL || ch < 0 || ch >= VIKA_FRONTEND_MAX_CH) return;
    memset(fe->history[ch], 0, sizeof(fe->history[ch]));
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
    /* Cong so nguyen: ket qua chinh xac, khong can double (S3 phai gia lap). */
    int64_t sum_sq = 0;
    for (int i = 0; i < VIKA_HOP_SAMPLES; i++) {
        const int32_t v = hop320[i];
        sum_sq += v * v;
    }
    return sqrtf((float)sum_sq / (float)VIKA_HOP_SAMPLES) * s_in_scale;
}

/* Vi tri dao bit ke tiep (bo dem nguoc 9 bit) - thay cho bang tra 1 KB. */
static inline unsigned next_bit_rev(unsigned rev) {
    unsigned bit = VIKA_FFT_SIZE >> 1;
    while (rev & bit) {
        rev ^= bit;
        bit >>= 1;
    }
    return rev | bit;
}

/* Cooley-Tukey radix-2 tai cho; dau vao da xep theo thu tu dao bit. */
static void fft_512(float *restrict out_re, float *restrict out_im) {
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

/* Cua so Hann + zero-pad, ghi thang vao dst theo thu tu dao bit; cap nhat history. */
static void load_frame(float *restrict dst, float *restrict history, const int16_t *hop320) {
    unsigned rev = 0;
    for (int i = 0; i < VIKA_FFT_SIZE; i++) {
        float v = 0.0f;
        if (i < VIKA_HISTORY_SAMPLES) {
            v = history[i] * g_vika_hann_window[i];
        } else if (i < VIKA_FRAME_SAMPLES) {
            v = (float)hop320[i - VIKA_HISTORY_SAMPLES] * s_in_scale * g_vika_hann_window[i];
        }
        dst[rev] = v;
        rev = next_bit_rev(rev);
    }
    for (int i = 0; i < VIKA_HISTORY_SAMPLES; i++) {
        history[i] = (float)hop320[VIKA_HOP_SAMPLES - VIKA_HISTORY_SAMPLES + i] * s_in_scale;
    }
}

/* Mel filterbank, log, luong tu hoa int8 (scale 0.125, zp 0). */
static void power_to_mel(const float *power, int8_t out_q40[VIKA_MEL_BINS]) {
    for (int m = 0; m < VIKA_FRONTEND_MEL_BINS; m++) {
        const vika_mel_filter_t *fb = &g_vika_mel_filters[m];
        float mel_energy = 0.0f;
        for (int k = 0; k < fb->count; k++) {
            mel_energy += power[fb->start_bin + k] * fb->weights[k];
        }
        int q = (int)roundf(logf(mel_energy + VIKA_FRONTEND_LOG_EPSILON) * 8.0f);
        if (q < -128) q = -128;
        if (q > 127)  q = 127;
        out_q40[m] = (int8_t)q;
    }
}

void vika_frontend_process_hop(vika_frontend_t *fe,
                               const int16_t *hop_a, const int16_t *hop_b,
                               int8_t out_a[VIKA_MEL_BINS], int8_t out_b[VIKA_MEL_BINS]) {
    if (fe == NULL || hop_a == NULL || out_a == NULL) return;
    const bool two = (hop_b != NULL && out_b != NULL);

    load_frame(fe->re, fe->history[0], hop_a);
    if (two) {
        load_frame(fe->im, fe->history[1], hop_b);
    } else {
        memset(fe->im, 0, sizeof(fe->im));
    }
    fft_512(fe->re, fe->im);

    if (!two) {
        for (int k = 0; k < VIKA_FRONTEND_SPEC_BINS; k++) {
            fe->power[k] = fe->re[k] * fe->re[k] + fe->im[k] * fe->im[k];
        }
        power_to_mel(fe->power, out_a);
        return;
    }

    /* X = A + iB, A va B la pho cua tin hieu thuc:
     *   A[k] = (X[k] + conj X[N-k]) / 2,   B[k] = (X[k] - conj X[N-k]) / 2i */
    for (int k = 0; k < VIKA_FRONTEND_SPEC_BINS; k++) {
        const int n = (VIKA_FFT_SIZE - k) & (VIKA_FFT_SIZE - 1);
        const float r = fe->re[k] + fe->re[n];
        const float i = fe->im[k] - fe->im[n];
        fe->power[k] = 0.25f * (r * r + i * i);
    }
    power_to_mel(fe->power, out_a);
    for (int k = 0; k < VIKA_FRONTEND_SPEC_BINS; k++) {
        const int n = (VIKA_FFT_SIZE - k) & (VIKA_FFT_SIZE - 1);
        const float r = fe->re[k] - fe->re[n];
        const float i = fe->im[k] + fe->im[n];
        fe->power[k] = 0.25f * (r * r + i * i);
    }
    power_to_mel(fe->power, out_b);
}
