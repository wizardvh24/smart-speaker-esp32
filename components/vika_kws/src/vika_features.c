#include "vika_features.h"
#include "vika_features_tables.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

static bool s_features_initialized = false;
static uint16_t s_bit_rev[VIKA_FFT_SIZE];

static uint16_t reverse_bits(uint16_t n, int bits) {
    uint16_t rev = 0;
    for (int i = 0; i < bits; i++) {
        rev = (rev << 1) | (n & 1);
        n >>= 1;
    }
    return rev;
}

void vika_features_init(void) {
    if (s_features_initialized) {
        return;
    }
    for (int i = 0; i < VIKA_FFT_SIZE; i++) {
        s_bit_rev[i] = reverse_bits((uint16_t)i, 9);
    }
    s_features_initialized = true;
}

float vika_audio_calculate_rms(const int16_t *pcm16, size_t sample_count) {
    if (pcm16 == NULL || sample_count == 0) {
        return 0.0f;
    }
    double sum_sq = 0.0;
    for (size_t i = 0; i < sample_count; i++) {
        double val = (double)pcm16[i] / 32768.0;
        sum_sq += val * val;
    }
    return (float)sqrt(sum_sq / (double)sample_count);
}

static void fft_512(const float *real_in, float *out_re, float *out_im) {
    // 1. Bit-reversal copy
    for (int i = 0; i < VIKA_FFT_SIZE; i++) {
        uint16_t rev = s_bit_rev[i];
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

static float s_frame_buf[VIKA_FFT_SIZE];
static float s_fft_re[VIKA_FFT_SIZE];
static float s_fft_im[VIKA_FFT_SIZE];
static float s_power_spectrum[VIKA_FFT_SIZE / 2 + 1]; // 257 bins

void vika_features_extract_single_frame(const int16_t frame_pcm480[VIKA_WIN_LENGTH], float out_mel40[VIKA_FEATURE_BINS]) {
    if (!s_features_initialized) {
        vika_features_init();
    }

    // 1. Hann windowing on 480 samples, zero-pad to 512
    for (int t = 0; t < VIKA_WIN_LENGTH; t++) {
        float sample = (float)frame_pcm480[t] / 32768.0f;
        s_frame_buf[t] = sample * g_kws_hann_window[t];
    }
    for (int t = VIKA_WIN_LENGTH; t < VIKA_FFT_SIZE; t++) {
        s_frame_buf[t] = 0.0f;
    }

    // 2. 512 RFFT
    fft_512(s_frame_buf, s_fft_re, s_fft_im);

    // 3. Power spectrum (257 bins)
    for (int k = 0; k <= VIKA_FFT_SIZE / 2; k++) {
        s_power_spectrum[k] = s_fft_re[k] * s_fft_re[k] + s_fft_im[k] * s_fft_im[k];
    }

    // 4. Mel filterbank dot product + Log + scale 0.125f
    for (int m = 0; m < VIKA_FEATURE_BINS; m++) {
        const kws_mel_filter_t *fb = &g_kws_mel_filters[m];
        float mel_energy = 0.0f;
        for (int k = 0; k < fb->count; k++) {
            mel_energy += s_power_spectrum[fb->start_bin + k] * fb->weights[k];
        }
        float log_mel = logf(mel_energy + KWS_LOG_EPSILON);
        out_mel40[m] = log_mel * KWS_FEATURE_SCALE;
    }
}

void vika_features_extract(const int16_t *pcm16, size_t sample_count, float out_logmel[VIKA_FEATURE_BINS][VIKA_FEATURE_FRAMES]) {
    if (!s_features_initialized) {
        vika_features_init();
    }

    const int total_samples = (int)sample_count;
    if (total_samples < VIKA_AUDIO_WINDOW_SAMPLES) {
        return;
    }

    int16_t frame[VIKA_WIN_LENGTH];
    float mel40[VIKA_FEATURE_BINS];

    for (int f = 0; f < VIKA_FEATURE_FRAMES; f++) {
        int start_idx = f * VIKA_HOP_LENGTH;
        if (start_idx + VIKA_WIN_LENGTH <= total_samples) {
            memcpy(frame, &pcm16[start_idx], VIKA_WIN_LENGTH * sizeof(int16_t));
        } else {
            int copy_len = total_samples - start_idx;
            if (copy_len > 0) {
                memcpy(frame, &pcm16[start_idx], copy_len * sizeof(int16_t));
                memset(&frame[copy_len], 0, (VIKA_WIN_LENGTH - copy_len) * sizeof(int16_t));
            } else {
                memset(frame, 0, sizeof(frame));
            }
        }

        vika_features_extract_single_frame(frame, mel40);
        for (int m = 0; m < VIKA_FEATURE_BINS; m++) {
            out_logmel[m][f] = mel40[m];
        }
    }
}
