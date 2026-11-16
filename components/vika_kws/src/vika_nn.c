#include "vika_nn.h"
#include "vika_model_weights.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <string.h>
#include <math.h>

static const char *TAG = "vika_nn";

// Scale cho int8 quantization của state_4 và state_5 (các tầng sâu)
#define Q8_SCALE            0.05f
#define Q8_INV_SCALE        20.0f // 1.0 / 0.05

// Bộ đệm trạng thái tĩnh (Zero dynamic allocation, 100% trong internal SRAM)
// state_0: 2 frames x 40 floats (320 B)
static float s_state_0[2][VIKA_FREQ_BINS];
static int s_ptr_0 = 0;

// state_1: 2 frames x 19 bins x 24 channels (3,648 B)
static float s_state_1[2][VIKA_STEM_FREQ_OUT][24];
static int s_ptr_1 = 0;

// state_2: 4 frames x 19 bins x 32 channels (9,728 B)
static float s_state_2[4][VIKA_STEM_FREQ_OUT][32];
static int s_ptr_2 = 0;

// state_3: 8 frames x 19 bins x 48 channels (29,184 B)
static float s_state_3[8][VIKA_STEM_FREQ_OUT][48];
static int s_ptr_3 = 0;

// state_4: 16 frames x 19 bins x 48 channels (int8: 14,592 B)
static int8_t s_state_4[16][VIKA_STEM_FREQ_OUT][48];
static int s_ptr_4 = 0;

// state_5: 32 frames x 19 bins x 64 channels (int8: 38,912 B)
static int8_t s_state_5[32][VIKA_STEM_FREQ_OUT][64];
static int s_ptr_5 = 0;

// STATIC PING-PONG SCRATCH BUFFERS (Tuyệt đối KHÔNG cấp phát trên Task Stack)
// Kích thước tối đa: 19 bins x 64 channels = 1,216 floats (4,864 bytes mỗi buffer)
static float s_buf_a[VIKA_STEM_FREQ_OUT][VIKA_MAX_CHANNELS];
static float s_buf_b[VIKA_STEM_FREQ_OUT][VIKA_MAX_CHANNELS];
static float s_dw_tmp[VIKA_STEM_FREQ_OUT][VIKA_MAX_CHANNELS];

static bool s_nn_initialized = false;

static inline int8_t quantize_q8(float val) {
    if (val <= 0.0f) return 0;
    int q = (int)(val * Q8_INV_SCALE + 0.5f);
    if (q > 127) q = 127;
    return (int8_t)q;
}

static inline float dequantize_q8(int8_t q) {
    return (float)q * Q8_SCALE;
}

esp_err_t vika_nn_init(void) {
    if (s_nn_initialized) {
        return ESP_OK;
    }
    vika_nn_reset_state();
    s_nn_initialized = true;
    ESP_LOGI(TAG, "ViKa DS-CNN initialized (Zero-PSRAM, Static SRAM Scratch, 0 Stack Floats)");
    return ESP_OK;
}

void vika_nn_reset_state(void) {
    memset(s_state_0, 0, sizeof(s_state_0));
    memset(s_state_1, 0, sizeof(s_state_1));
    memset(s_state_2, 0, sizeof(s_state_2));
    memset(s_state_3, 0, sizeof(s_state_3));
    memset(s_state_4, 0, sizeof(s_state_4));
    memset(s_state_5, 0, sizeof(s_state_5));
    s_ptr_0 = 0;
    s_ptr_1 = 0;
    s_ptr_2 = 0;
    s_ptr_3 = 0;
    s_ptr_4 = 0;
    s_ptr_5 = 0;
}

void vika_nn_deinit(void) {
    vika_nn_reset_state();
    s_nn_initialized = false;
}

esp_err_t vika_nn_stream_step(const float mel40[VIKA_NN_INPUT_BINS], float *out_prob) {
    if (!s_nn_initialized) {
        esp_err_t err = vika_nn_init();
        if (err != ESP_OK) return err;
    }

    // 1. Stem Conv2D: kernel (3, 3), strides (1, 2)
    // Input: mel40 và 2 past frames trong s_state_0 -> Output ghi vào s_buf_a [19][24]
    const float *p0_in = s_state_0[s_ptr_0];
    const float *p1_in = s_state_0[(s_ptr_0 + 1) % 2];
    const float *p2_in = mel40;

    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        int kw_base = fi * 2;
        for (int oc = 0; oc < 24; oc++) {
            float sum = g_stem_bias[oc];
            sum += g_stem_weights[oc][0][0] * p0_in[kw_base + 0] +
                   g_stem_weights[oc][0][1] * p0_in[kw_base + 1] +
                   g_stem_weights[oc][0][2] * p0_in[kw_base + 2];
            sum += g_stem_weights[oc][1][0] * p1_in[kw_base + 0] +
                   g_stem_weights[oc][1][1] * p1_in[kw_base + 1] +
                   g_stem_weights[oc][1][2] * p1_in[kw_base + 2];
            sum += g_stem_weights[oc][2][0] * p2_in[kw_base + 0] +
                   g_stem_weights[oc][2][1] * p2_in[kw_base + 1] +
                   g_stem_weights[oc][2][2] * p2_in[kw_base + 2];
            s_buf_a[fi][oc] = (sum > 0.0f) ? sum : 0.0f;
        }
    }
    memcpy(s_state_0[s_ptr_0], mel40, sizeof(s_state_0[0]));
    s_ptr_0 = (s_ptr_0 + 1) % 2;

    // 2. Block 0 (dilation=1, C_in=24, C_out=32)
    // In: s_buf_a [19][24] + s_state_1 -> Output ghi vào s_buf_b [19][32]
    const float (*p0_b0)[24] = s_state_1[s_ptr_1];
    const float (*p1_b0)[24] = s_state_1[(s_ptr_1 + 1) % 2];
    const float (*p2_b0)[VIKA_MAX_CHANNELS] = s_buf_a;

    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 24; c++) {
            s_dw_tmp[fi][c] = p0_b0[fi][c] * g_b0_dw_weights[c][0] +
                              p1_b0[fi][c] * g_b0_dw_weights[c][1] +
                              p2_b0[fi][c] * g_b0_dw_weights[c][2];
        }
    }
    for (int oc = 0; oc < 32; oc++) {
        float bias = g_b0_pw_bias[oc];
        const float *w_oc = g_b0_pw_weights[oc];
        for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
            float sum = bias;
            for (int ic = 0; ic < 24; ic++) {
                sum += w_oc[ic] * s_dw_tmp[fi][ic];
            }
            s_buf_b[fi][oc] = (sum > 0.0f) ? sum : 0.0f;
        }
    }
    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        memcpy(s_state_1[s_ptr_1][fi], s_buf_a[fi], 24 * sizeof(float));
    }
    s_ptr_1 = (s_ptr_1 + 1) % 2;

    // 3. Block 1 (dilation=2, C_in=32, C_out=48)
    // In: s_buf_b [19][32] + s_state_2 -> Output ghi vào s_buf_a [19][48]
    const float (*p0_b1)[32] = s_state_2[s_ptr_2];
    const float (*p1_b1)[32] = s_state_2[(s_ptr_2 + 2) % 4];
    const float (*p2_b1)[VIKA_MAX_CHANNELS] = s_buf_b;

    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 32; c++) {
            s_dw_tmp[fi][c] = p0_b1[fi][c] * g_b1_dw_weights[c][0] +
                              p1_b1[fi][c] * g_b1_dw_weights[c][1] +
                              p2_b1[fi][c] * g_b1_dw_weights[c][2];
        }
    }
    for (int oc = 0; oc < 48; oc++) {
        float bias = g_b1_pw_bias[oc];
        const float *w_oc = g_b1_pw_weights[oc];
        for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
            float sum = bias;
            for (int ic = 0; ic < 32; ic++) {
                sum += w_oc[ic] * s_dw_tmp[fi][ic];
            }
            s_buf_a[fi][oc] = (sum > 0.0f) ? sum : 0.0f;
        }
    }
    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        memcpy(s_state_2[s_ptr_2][fi], s_buf_b[fi], 32 * sizeof(float));
    }
    s_ptr_2 = (s_ptr_2 + 1) % 4;

    // 4. Block 2 (dilation=4, C_in=48, C_out=48)
    // In: s_buf_a [19][48] + s_state_3 -> Output ghi vào s_buf_b [19][48]
    const float (*p0_b2)[48] = s_state_3[s_ptr_3];
    const float (*p1_b2)[48] = s_state_3[(s_ptr_3 + 4) % 8];
    const float (*p2_b2)[VIKA_MAX_CHANNELS] = s_buf_a;

    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 48; c++) {
            s_dw_tmp[fi][c] = p0_b2[fi][c] * g_b2_dw_weights[c][0] +
                              p1_b2[fi][c] * g_b2_dw_weights[c][1] +
                              p2_b2[fi][c] * g_b2_dw_weights[c][2];
        }
    }
    for (int oc = 0; oc < 48; oc++) {
        float bias = g_b2_pw_bias[oc];
        const float *w_oc = g_b2_pw_weights[oc];
        for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
            float sum = bias;
            for (int ic = 0; ic < 48; ic++) {
                sum += w_oc[ic] * s_dw_tmp[fi][ic];
            }
            s_buf_b[fi][oc] = (sum > 0.0f) ? sum : 0.0f;
        }
    }
    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        memcpy(s_state_3[s_ptr_3][fi], s_buf_a[fi], 48 * sizeof(float));
    }
    s_ptr_3 = (s_ptr_3 + 1) % 8;

    // 5. Block 3 (dilation=8, C_in=48, C_out=64, quantized state_4)
    // In: s_buf_b [19][48] + s_state_4 -> Output ghi vào s_buf_a [19][64]
    const int8_t (*p0_b3_q)[48] = s_state_4[s_ptr_4];
    const int8_t (*p1_b3_q)[48] = s_state_4[(s_ptr_4 + 8) % 16];
    const float (*p2_b3)[VIKA_MAX_CHANNELS] = s_buf_b;

    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 48; c++) {
            float p0 = dequantize_q8(p0_b3_q[fi][c]);
            float p1 = dequantize_q8(p1_b3_q[fi][c]);
            s_dw_tmp[fi][c] = p0 * g_b3_dw_weights[c][0] +
                              p1 * g_b3_dw_weights[c][1] +
                              p2_b3[fi][c] * g_b3_dw_weights[c][2];
        }
    }
    for (int oc = 0; oc < 64; oc++) {
        float bias = g_b3_pw_bias[oc];
        const float *w_oc = g_b3_pw_weights[oc];
        for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
            float sum = bias;
            for (int ic = 0; ic < 48; ic++) {
                sum += w_oc[ic] * s_dw_tmp[fi][ic];
            }
            s_buf_a[fi][oc] = (sum > 0.0f) ? sum : 0.0f;
        }
    }
    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 48; c++) {
            s_state_4[s_ptr_4][fi][c] = quantize_q8(s_buf_b[fi][c]);
        }
    }
    s_ptr_4 = (s_ptr_4 + 1) % 16;

    // 6. Block 4 (dilation=16, C_in=64, C_out=64, quantized state_5)
    // In: s_buf_a [19][64] + s_state_5 -> Output ghi vào s_buf_b [19][64]
    const int8_t (*p0_b4_q)[64] = s_state_5[s_ptr_5];
    const int8_t (*p1_b4_q)[64] = s_state_5[(s_ptr_5 + 16) % 32];
    const float (*p2_b4)[VIKA_MAX_CHANNELS] = s_buf_a;

    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 64; c++) {
            float p0 = dequantize_q8(p0_b4_q[fi][c]);
            float p1 = dequantize_q8(p1_b4_q[fi][c]);
            s_dw_tmp[fi][c] = p0 * g_b4_dw_weights[c][0] +
                              p1 * g_b4_dw_weights[c][1] +
                              p2_b4[fi][c] * g_b4_dw_weights[c][2];
        }
    }
    for (int oc = 0; oc < 64; oc++) {
        float bias = g_b4_pw_bias[oc];
        const float *w_oc = g_b4_pw_weights[oc];
        for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
            float sum = bias;
            for (int ic = 0; ic < 64; ic++) {
                sum += w_oc[ic] * s_dw_tmp[fi][ic];
            }
            s_buf_b[fi][oc] = (sum > 0.0f) ? sum : 0.0f;
        }
    }
    for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
        for (int c = 0; c < 64; c++) {
            s_state_5[s_ptr_5][fi][c] = quantize_q8(s_buf_a[fi][c]);
        }
    }
    s_ptr_5 = (s_ptr_5 + 1) % 32;

    // 7. Head: Global Average Pooling over frequency (19 bins) on s_buf_b -> Dense(1) -> Sigmoid
    float logit = g_head_bias;
    const float inv_freq = 1.0f / (float)VIKA_STEM_FREQ_OUT;
    for (int c = 0; c < 64; c++) {
        float gap_c = 0.0f;
        for (int fi = 0; fi < VIKA_STEM_FREQ_OUT; fi++) {
            gap_c += s_buf_b[fi][c];
        }
        gap_c *= inv_freq;
        logit += gap_c * g_head_weights[c];
    }

    float prob = 1.0f / (1.0f + expf(-logit));
    if (out_prob != NULL) {
        *out_prob = prob;
    }
    return ESP_OK;
}

esp_err_t vika_nn_forward(const float logmel_40x75[VIKA_NN_INPUT_BINS][VIKA_NN_INPUT_FRAMES], vika_nn_output_t *out) {
    int64_t t_start = esp_timer_get_time();

    // Reset state để cửa sổ độc lập (tương đương zero-padding bên trái như mô hình huấn luyện)
    vika_nn_reset_state();

    float prob = 0.0f;
    static float s_mel_col[VIKA_NN_INPUT_BINS];

    for (int t = 0; t < VIKA_NN_INPUT_FRAMES; t++) {
        for (int m = 0; m < VIKA_NN_INPUT_BINS; m++) {
            s_mel_col[m] = logmel_40x75[m][t];
        }
        esp_err_t err = vika_nn_stream_step(s_mel_col, &prob);
        if (err != ESP_OK) return err;
    }

    int64_t t_end = esp_timer_get_time();

    if (out != NULL) {
        out->prob_vika = prob;
        out->prob_other = 1.0f - prob;
        out->predicted_class = (prob >= 0.5f) ? 1 : 0;
        out->inference_time_us = t_end - t_start;
    }

    return ESP_OK;
}
