#include "vika_kws_v2.h"
#include "vika_frontend.h"
#include "vika_model_data.h"

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"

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

static int s_consecutive_hits = 0;
static int s_cooldown_left = 0;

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

void vika_v2_reset(void) {
    vika_frontend_reset(&s_frontend);

    // Reset tất cả các state tensors về zero-point (tương đương 0.0f)
    for (int i = 0; i < s_num_state_pairs; i++) {
        memset(s_state_pairs[i].input_tensor->data.raw,
               s_state_pairs[i].zero_point,
               s_state_pairs[i].byte_size);
    }
    s_consecutive_hits = 0;
    s_cooldown_left = 0;
}

void vika_v2_deinit(void) {
    s_is_initialized = false;
    s_interpreter = nullptr;
    s_model = nullptr;
}

vika_v2_status_t vika_v2_process_frame(const int16_t hop320[VIKA_V2_HOP_SAMPLES], vika_v2_result_t *result) {
    if (!s_is_initialized) {
        ESP_LOGE(TAG, "vika_v2_process_frame called before init!");
        if (result != nullptr) memset(result, 0, sizeof(vika_v2_result_t));
        return VIKA_V2_ERROR;
    }

    int64_t t_start = esp_timer_get_time();

    // 1. Kiểm tra năng lượng RMS (VAD Gate)
    float rms = vika_frontend_calculate_rms(hop320);
    bool vad_active = (s_config.vad_threshold <= 0.0f || rms >= s_config.vad_threshold);

    // 2. Trích xuất đặc trưng Mel Spectrogram cho hop 20ms này
    // QUAN TRỌNG: LUÔN CHẠY trích xuất đặc trưng và suy luận mô hình trên MỌI frame 20ms!
    // Mô hình Streaming Dilated ConvNet phụ thuộc vào chuỗi 65 frame liên tục trong receptive field
    // và 6 state tensors. Nếu ngắt quãng khi im lặng, receptive field sẽ bị đứt đoạn khiến score sụt giảm.
    int64_t t_dsp_start = esp_timer_get_time();
    int8_t mel_q40[VIKA_MEL_BINS];
    vika_frontend_process_hop(&s_frontend, hop320, mel_q40);
    int64_t dsp_time_us = esp_timer_get_time() - t_dsp_start;

    // Nạp frame int8 vào TFLite Frame Input
    memcpy(s_tensor_frame->data.int8, mel_q40, sizeof(mel_q40));

    // 3. Chạy suy luận TFLite Micro một bước stream
    int64_t t_nn_start = esp_timer_get_time();
    TfLiteStatus status = s_interpreter->Invoke();
    int64_t nn_time_us = esp_timer_get_time() - t_nn_start;

    if (status != kTfLiteOk) {
        ESP_LOGE(TAG, "TFLite Invoke() failed with status %d", status);
        if (result != nullptr) {
            memset(result, 0, sizeof(vika_v2_result_t));
            result->status = VIKA_V2_ERROR;
        }
        return VIKA_V2_ERROR;
    }

    // 4. Đọc xác suất đầu ra
    int8_t q_prob = s_tensor_prob->data.int8[0];
    float prob = (float(q_prob) - float(s_prob_zp)) * s_prob_scale;

    // 5. Cập nhật các trạng thái (next_states -> input_states)
    for (int i = 0; i < s_num_state_pairs; i++) {
        memcpy(s_state_pairs[i].input_tensor->data.raw,
               s_state_pairs[i].output_tensor->data.raw,
               s_state_pairs[i].byte_size);
    }

    // 6. Xử lý Cooldown và Patience
    vika_v2_status_t final_status = VIKA_V2_NO_DETECTION;

    if (s_cooldown_left > 0) {
        s_cooldown_left--;
        s_consecutive_hits = 0;
        final_status = VIKA_V2_NO_DETECTION;
    } else {
        // Chỉ tính hit khi điểm số prob >= threshold VÀ có năng lượng âm thanh (vad_active)
        if (prob >= s_config.threshold && vad_active) {
            s_consecutive_hits++;
            if (s_consecutive_hits >= s_config.patience) {
                final_status = VIKA_V2_DETECTED;
                s_cooldown_left = s_config.cooldown_frames;
                s_consecutive_hits = 0;
            }
        } else {
            s_consecutive_hits = 0;
        }
    }

    if (result != nullptr) {
        result->status = final_status;
        result->score = prob;
        result->consecutive_hits = s_consecutive_hits;
        result->cooldown_left = s_cooldown_left;
        result->audio_rms = rms;
        result->vad_active = vad_active;
        result->dsp_time_us = dsp_time_us;
        result->nn_time_us = nn_time_us;
        result->total_time_us = esp_timer_get_time() - t_start;
    }

    return final_status;
}

