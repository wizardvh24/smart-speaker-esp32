#include "vika_kws_v2.h"
#include "vika_frontend.h"
#include "vika_model_data.h"

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <string.h>

static const char *TAG = "vika_kws_v2";

// State IO pointers for cascaded update
typedef struct {
    TfLiteTensor *input_tensor;
    TfLiteTensor *output_tensor;
    size_t byte_size;
    int8_t zero_point;
} vika_state_pair_t;

static vika_frontend_t s_frontend;
static vika_v2_config_t s_config;
static bool s_is_initialized = false;

static const tflite::Model *s_model = nullptr;
static tflite::MicroInterpreter *s_interpreter = nullptr;

static TfLiteTensor *s_tensor_frame = nullptr;
static TfLiteTensor *s_tensor_prob = nullptr;
static float s_prob_scale = 0.00390625f;
static int s_prob_zp = -128;

// 6 State pairs: state_stem, state_0, state_1, state_2, state_3, state_4
static vika_state_pair_t s_state_pairs[6];
static int s_num_state_pairs = 0;

static int s_consecutive_hits[VIKA_V2_MAX_MICS];
static int s_cooldown_left[VIKA_V2_MAX_MICS];

/*
 * Hai mic, mot interpreter: giua hai khung, input tensor giu trang thai mic 1 va
 * s_spare_state giu trang thai mic 2. Sau moi Invoke() thi hoan doi:
 *     input <- spare (mic kia),  spare <- output (mic vua chay)
 * nen chi can MOT ban trang thai phu. nullptr = chi mot mic.
 */
static uint32_t *s_spare_state = nullptr;
static bool s_mic2_fresh = true;   // trang thai mic 2 dang trang, chua chay khung nao

const char *vika_v2_model_name(void) {
    return VIKA_V2_MODEL_NAME;
}

void vika_v2_get_default_config(vika_v2_config_t *cfg) {
    if (cfg == nullptr) return;

    // Kconfig khong co kieu float, nen tham so duoc luu o thang milli/micro.
    cfg->threshold       = (float)CONFIG_VIKA_V2_THRESHOLD_MILLI / 1000.0f;
    cfg->patience        = CONFIG_VIKA_V2_PATIENCE;
    cfg->cooldown_frames = CONFIG_VIKA_V2_COOLDOWN_FRAMES;
    cfg->vad_threshold   = (float)CONFIG_VIKA_V2_VAD_THRESHOLD_MICRO / 1000000.0f;

    // Arena do caller cap phat (PSRAM/SRAM) roi gan vao hai truong duoi.
    cfg->tensor_arena      = nullptr;
    cfg->tensor_arena_size = 0;
}

esp_err_t vika_v2_init(const vika_v2_config_t *cfg) {
    /* Nguong 32 KB chi de chan cau hinh vo ly. Kich thuoc that do model quyet
     * dinh: AllocateTensors() ben duoi se bao loi ro rang neu arena thieu.
     * (Truoc day chan cung 100 KB - con so cua model run_001 - khien model
     * vika_stream chi dung 45 KB van phai giu cho 128 KB SRAM noi.) */
    if (cfg == nullptr || cfg->tensor_arena == nullptr || cfg->tensor_arena_size < 32 * 1024) {
        ESP_LOGE(TAG, "Invalid config or arena size < 32 KB");
        return ESP_ERR_INVALID_ARG;
    }
    s_config = *cfg;

    ESP_LOGI(TAG, "Initializing ViKa KWS v2 (TFLite Micro Pure-Streaming)...");
    ESP_LOGI(TAG, "Model: %s (%u bytes)", VIKA_V2_MODEL_NAME, (unsigned int)VIKA_MODEL_DATA_SIZE);
    ESP_LOGI(TAG, "Config: threshold=%.3f, patience=%d, cooldown=%d, vad_threshold=%.4f, arena=%u KB",
             s_config.threshold, s_config.patience, s_config.cooldown_frames,
             s_config.vad_threshold, (unsigned int)(s_config.tensor_arena_size / 1024));

    // 1. Khởi tạo frontend Mel Spectrogram
    vika_frontend_init(&s_frontend);

    // 2. Load TFLite Model
    s_model = tflite::GetModel(g_vika_model_data);
    if (s_model->version() != TFLITE_SCHEMA_VERSION) {
        ESP_LOGE(TAG, "Model schema version mismatch! Expected %d, got %lu",
                 TFLITE_SCHEMA_VERSION, s_model->version());
        return ESP_FAIL;
    }

    // 3. Đăng ký các Ops cần thiết (Exact 7 ops)
    static tflite::MicroMutableOpResolver<8> resolver;
    resolver.AddConv2D();
    resolver.AddDepthwiseConv2D();
    resolver.AddConcatenation();
    resolver.AddStridedSlice();
    resolver.AddMean();
    resolver.AddFullyConnected();
    resolver.AddLogistic();
    resolver.AddReshape();

    // 4. Khởi tạo MicroInterpreter
    static tflite::MicroInterpreter static_interpreter(
        s_model, resolver, s_config.tensor_arena, s_config.tensor_arena_size);
    s_interpreter = &static_interpreter;

    TfLiteStatus alloc_status = s_interpreter->AllocateTensors();
    if (alloc_status != kTfLiteOk) {
        ESP_LOGE(TAG, "AllocateTensors() failed with status %d", alloc_status);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "AllocateTensors() succeeded. Arena used: %u bytes",
             (unsigned int)s_interpreter->arena_used_bytes());

    // 5. Ánh xạ các Input và Output Tensors theo Shape
    s_num_state_pairs = 0;
    s_tensor_frame = nullptr;
    s_tensor_prob = nullptr;

    size_t num_inputs = s_interpreter->inputs_size();
    size_t num_outputs = s_interpreter->outputs_size();
    ESP_LOGI(TAG, "Model Tensors: %u Inputs, %u Outputs", (unsigned int)num_inputs, (unsigned int)num_outputs);

    // Tìm tensor frame [1, 1, 40, 1] và probability [1, 1]
    for (size_t i = 0; i < num_inputs; i++) {
        TfLiteTensor *t = s_interpreter->input(i);
        if (t->dims->size == 4 && t->dims->data[1] == 1 && t->dims->data[2] == 40 && t->dims->data[3] == 1) {
            s_tensor_frame = t;
            ESP_LOGI(TAG, "Found Frame Input: index %u, bytes %u", (unsigned int)i, (unsigned int)t->bytes);
            break;
        }
    }
    for (size_t i = 0; i < num_outputs; i++) {
        TfLiteTensor *t = s_interpreter->output(i);
        if (t->dims->size == 2 && t->dims->data[0] == 1 && t->dims->data[1] == 1) {
            s_tensor_prob = t;
            s_prob_scale = t->params.scale;
            s_prob_zp = t->params.zero_point;
            ESP_LOGI(TAG, "Found Probability Output: index %u, scale=%.6f, zp=%d",
                     (unsigned int)i, s_prob_scale, s_prob_zp);
            break;
        }
    }

    if (s_tensor_frame == nullptr || s_tensor_prob == nullptr) {
        ESP_LOGE(TAG, "Failed to map frame input or probability output!");
        return ESP_FAIL;
    }

    // Ghép cặp 6 State Tensors dựa trên kích thước Shape
    for (size_t out_idx = 0; out_idx < num_outputs; out_idx++) {
        TfLiteTensor *out_t = s_interpreter->output(out_idx);
        if (out_t == s_tensor_prob) continue;

        // Tìm input có cùng shape và byte size
        TfLiteTensor *matched_inp = nullptr;
        for (size_t in_idx = 0; in_idx < num_inputs; in_idx++) {
            TfLiteTensor *in_t = s_interpreter->input(in_idx);
            if (in_t == s_tensor_frame) continue;

            if (in_t->dims->size == out_t->dims->size && in_t->bytes == out_t->bytes) {
                bool match = true;
                for (int d = 0; d < in_t->dims->size; d++) {
                    if (in_t->dims->data[d] != out_t->dims->data[d]) {
                        match = false;
                        break;
                    }
                }
                if (match) {
                    matched_inp = in_t;
                    break;
                }
            }
        }

        if (matched_inp != nullptr && s_num_state_pairs < 6) {
            s_state_pairs[s_num_state_pairs].input_tensor = matched_inp;
            s_state_pairs[s_num_state_pairs].output_tensor = out_t;
            s_state_pairs[s_num_state_pairs].byte_size = out_t->bytes;
            s_state_pairs[s_num_state_pairs].zero_point = (int8_t)matched_inp->params.zero_point;
            ESP_LOGI(TAG, "State Pair [%d]: bytes %u, zp %d",
                     s_num_state_pairs, (unsigned int)out_t->bytes, s_state_pairs[s_num_state_pairs].zero_point);
            s_num_state_pairs++;
        }
    }

    if (s_num_state_pairs != 6) {
        ESP_LOGE(TAG, "Expected 6 state pairs, but found %d!", s_num_state_pairs);
        return ESP_FAIL;
    }

    vika_v2_reset();

    // TEST INVOKE NGAY TRONG INIT ĐỂ XÁC MINH RUNTIME TFLITE MICRO
    ESP_LOGI(TAG, "Debug pointers: interp=%p, frame_data=%p",
             s_interpreter, s_tensor_frame->data.raw);
    for (int i = 0; i < s_num_state_pairs; i++) {
        ESP_LOGI(TAG, "State[%d]: in_ptr=%p, out_ptr=%p, bytes=%u",
                 i, s_state_pairs[i].input_tensor->data.raw,
                 s_state_pairs[i].output_tensor->data.raw,
                 (unsigned int)s_state_pairs[i].byte_size);
    }
    ESP_LOGI(TAG, "Testing initial Invoke() in init()...");
    int64_t t_test0 = esp_timer_get_time();
    TfLiteStatus test_status = s_interpreter->Invoke();
    int64_t test_time_us = esp_timer_get_time() - t_test0;
    if (test_status != kTfLiteOk) {
        ESP_LOGE(TAG, "[-] Initial Invoke() FAILED with status %d!", test_status);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "[+] Initial Invoke() PASSED in %.2f ms! Prob: %d",
             test_time_us / 1000.0f, (int)s_tensor_prob->data.int8[0]);

    s_is_initialized = true;
    ESP_LOGI(TAG, "ViKa KWS v2 initialized successfully!");
    return ESP_OK;
}

void vika_v2_set_input_gain(float gain) {
    vika_frontend_set_input_gain(gain);
}

static size_t state_bytes_total(void) {
    size_t n = 0;
    for (int i = 0; i < s_num_state_pairs; i++) n += s_state_pairs[i].byte_size;
    return n;
}

// Trang thai mic 2 ve zero-point (tuong duong 0.0f)
static void reset_mic2(void) {
    uint8_t *p = (uint8_t *)s_spare_state;
    for (int i = 0; p != nullptr && i < s_num_state_pairs; i++) {
        memset(p, s_state_pairs[i].zero_point, s_state_pairs[i].byte_size);
        p += s_state_pairs[i].byte_size;
    }
    vika_frontend_reset_ch(&s_frontend, 1);
    s_consecutive_hits[1] = 0;
    s_cooldown_left[1] = 0;
    s_mic2_fresh = true;
}

size_t vika_v2_second_mic_bytes(void) {
    return state_bytes_total();
}

int vika_v2_num_mics(void) {
    return s_spare_state != nullptr ? 2 : 1;
}

esp_err_t vika_v2_enable_second_mic(void) {
    if (!s_is_initialized) return ESP_ERR_INVALID_STATE;
    if (s_spare_state != nullptr) return ESP_OK;

    /* Hoan doi theo tu 32 bit, tung cap mot. Cap co input trung output (TFLM dung
     * chung vung nho) thi an toan; moi kieu chong lan khac se ghi de len output
     * chua kip luu nen phai tu choi. */
    for (int i = 0; i < s_num_state_pairs; i++) {
        const uint8_t *in = s_state_pairs[i].input_tensor->data.uint8;
        const size_t in_len = s_state_pairs[i].byte_size;
        if (in_len % 4 != 0 || (uintptr_t)in % 4 != 0) return ESP_ERR_NOT_SUPPORTED;
        for (int j = 0; j < s_num_state_pairs; j++) {
            const uint8_t *out = s_state_pairs[j].output_tensor->data.uint8;
            if ((uintptr_t)out % 4 != 0) return ESP_ERR_NOT_SUPPORTED;
            if (i == j && in == out) continue;
            if (in < out + s_state_pairs[j].byte_size && out < in + in_len) {
                ESP_LOGE(TAG, "State %d (input) chong len state %d (output): khong tach duoc 2 mic", i, j);
                return ESP_ERR_NOT_SUPPORTED;
            }
        }
    }

    s_spare_state = (uint32_t *)heap_caps_malloc(state_bytes_total(), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (s_spare_state == nullptr) return ESP_ERR_NO_MEM;
    vika_v2_reset();
    ESP_LOGI(TAG, "Wake word rieng tung mic: them %u byte trang thai cho mic 2",
             (unsigned int)state_bytes_total());
    return ESP_OK;
}

void vika_v2_reset(void) {
    vika_frontend_reset(&s_frontend);

    // Reset tất cả các state tensors về zero-point (tương đương 0.0f)
    for (int i = 0; i < s_num_state_pairs; i++) {
        memset(s_state_pairs[i].input_tensor->data.raw,
               s_state_pairs[i].zero_point,
               s_state_pairs[i].byte_size);
    }
    s_consecutive_hits[0] = 0;
    s_cooldown_left[0] = 0;
    reset_mic2();
}

void vika_v2_deinit(void) {
    s_is_initialized = false;
    s_interpreter = nullptr;
    s_model = nullptr;
    heap_caps_free(s_spare_state);
    s_spare_state = nullptr;
}

// next_states -> input_states (mot mic)
static void advance_state(void) {
    for (int i = 0; i < s_num_state_pairs; i++) {
        void *in = s_state_pairs[i].input_tensor->data.raw;
        const void *out = s_state_pairs[i].output_tensor->data.raw;
        if (in != out) memcpy(in, out, s_state_pairs[i].byte_size);
    }
}

// input <- spare, spare <- output. Dung ca khi input va output la cung vung nho.
static void swap_state(void) {
    uint32_t *spare = s_spare_state;
    for (int i = 0; i < s_num_state_pairs; i++) {
        uint32_t *in = (uint32_t *)s_state_pairs[i].input_tensor->data.raw;
        const uint32_t *out = (const uint32_t *)s_state_pairs[i].output_tensor->data.raw;
        const size_t words = s_state_pairs[i].byte_size / 4;
        for (size_t w = 0; w < words; w++) {
            const uint32_t other = spare[w];
            spare[w] = out[w];
            in[w] = other;
        }
        spare += words;
    }
}

// Cooldown + patience cua mot mic
static vika_v2_status_t update_decision(int m, float prob, bool vad_active) {
    if (s_cooldown_left[m] > 0) {
        s_cooldown_left[m]--;
        s_consecutive_hits[m] = 0;
        return VIKA_V2_NO_DETECTION;
    }
    // Chỉ tính hit khi điểm số prob >= threshold VÀ có năng lượng âm thanh (vad_active)
    if (prob < s_config.threshold || !vad_active) {
        s_consecutive_hits[m] = 0;
        return VIKA_V2_NO_DETECTION;
    }
    if (++s_consecutive_hits[m] < s_config.patience) {
        return VIKA_V2_NO_DETECTION;
    }
    s_cooldown_left[m] = s_config.cooldown_frames;
    s_consecutive_hits[m] = 0;
    return VIKA_V2_DETECTED;
}

vika_v2_status_t vika_v2_process_frame(const int16_t *hop0, const int16_t *hop1,
                                       vika_v2_result_t res[VIKA_V2_MAX_MICS]) {
    memset(res, 0, sizeof(vika_v2_result_t) * VIKA_V2_MAX_MICS);
    if (!s_is_initialized) {
        ESP_LOGE(TAG, "vika_v2_process_frame called before init!");
        return VIKA_V2_ERROR;
    }
    const int64_t t_start = esp_timer_get_time();

    const bool two = (hop1 != nullptr && s_spare_state != nullptr);
    if (!two) {
        hop1 = nullptr;
        // Mic 2 bi bo khung: chuoi trang thai da dut, lan sau bat dau lai tu trang.
        if (s_spare_state != nullptr && !s_mic2_fresh) reset_mic2();
    }

    // QUAN TRỌNG: LUÔN CHẠY trích xuất đặc trưng và suy luận mô hình trên MỌI frame 20ms!
    // Mô hình Streaming Dilated ConvNet phụ thuộc vào chuỗi 65 frame liên tục trong receptive field
    // và 6 state tensors. Nếu ngắt quãng khi im lặng, receptive field sẽ bị đứt đoạn khiến score sụt giảm.
    int8_t mel[VIKA_V2_MAX_MICS][VIKA_MEL_BINS];
    vika_frontend_process_hop(&s_frontend, hop0, hop1, mel[0], mel[1]);
    const int64_t dsp_time_us = esp_timer_get_time() - t_start;

    vika_v2_status_t final_status = VIKA_V2_NO_DETECTION;
    const int mics = two ? 2 : 1;
    for (int m = 0; m < mics; m++) {
        memcpy(s_tensor_frame->data.int8, mel[m], sizeof(mel[m]));

        const int64_t t_nn_start = esp_timer_get_time();
        const TfLiteStatus status = s_interpreter->Invoke();
        res[m].nn_time_us = esp_timer_get_time() - t_nn_start;
        if (status != kTfLiteOk) {
            ESP_LOGE(TAG, "TFLite Invoke() failed with status %d", status);
            // Dang giua chung hoan doi thi input co the la trang thai mic 2: lam lai tu dau.
            vika_v2_reset();
            memset(res, 0, sizeof(vika_v2_result_t) * VIKA_V2_MAX_MICS);
            res[0].status = VIKA_V2_ERROR;
            return VIKA_V2_ERROR;
        }
        const float prob = (float(s_tensor_prob->data.int8[0]) - float(s_prob_zp)) * s_prob_scale;

        if (two) {
            swap_state();
        } else {
            advance_state();
        }

        const float rms = vika_frontend_calculate_rms(m == 0 ? hop0 : hop1);
        const bool vad_active = (s_config.vad_threshold <= 0.0f || rms >= s_config.vad_threshold);
        res[m].valid = true;
        res[m].status = update_decision(m, prob, vad_active);
        res[m].score = prob;
        res[m].consecutive_hits = s_consecutive_hits[m];
        res[m].cooldown_left = s_cooldown_left[m];
        res[m].audio_rms = rms;
        res[m].vad_active = vad_active;
        res[m].dsp_time_us = dsp_time_us;
        if (res[m].status == VIKA_V2_DETECTED) final_status = VIKA_V2_DETECTED;
    }
    if (two) s_mic2_fresh = false;

    const int64_t total_us = esp_timer_get_time() - t_start;
    for (int m = 0; m < mics; m++) res[m].total_time_us = total_us;
    return final_status;
}
