#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_manager.h"
#include "voice_backend.h"
#include "audio_output.h"
#include "audio_input.h"
#include "audio_dispatcher.h"
#include "user_button.h"
#include "touch_sensor.h"
#include "volume_buttons.h"
#include "voice_session.h"
#include "vika_kws_v2.h"
#include "esp_heap_caps.h"
#if CONFIG_DEVICE_CONTROL_ENABLE
#include "control_channel.h"
#endif

static const char *TAG = "MAIN";

// Tensor Arena cấp phát động từ PSRAM để tránh chiếm internal SRAM.
// Kích thước cấu hình qua Component config -> ViKa KWS v2 -> Tensor arena size.
// Xem log "Arena used: N bytes" lúc khởi động để biết biên an toàn còn lại;
// model vika_stream_int8 dùng ít hơn run_001 (state 20.9 KB vs 64.2 KB).
#define KWS_TENSOR_ARENA_SIZE  (CONFIG_VIKA_V2_ARENA_KB * 1024)
static uint8_t *s_kws_tensor_arena = NULL;
static QueueHandle_t s_kws_queue = NULL;

static uint32_t s_kws_debug_frame_count = 0;

/* Sau moi lan xu ly wake: khong nhan wake moi trong 1,5 s (chong tu kich lan hai). */
#define WAKE_QUIET_US (1500LL * 1000)
static int64_t s_wake_quiet_until_us = 0;

/* Mot khung cua tung mic, dung dinh dang phan tu cua KWS queue. */
#define KWS_QUEUE_DEPTH 6   /* 120 ms */
static int16_t s_kws_frame[AUDIO_INPUT_CHANNELS][AUDIO_DISPATCHER_FRAME_SAMPLES];

/* Diem cao nhat gan day cua tung mic (giam dan ~0,5 s) - de chon mic nghe ro hon. */
static float s_recent_score[VIKA_V2_MAX_MICS];

/*
 * Mic gui len server sau wake: mic 1 tru khi mic 2 cham diem cao hon han. Hai mic
 * thuong cung dat ~1.0 nen chenh lech nho khong co nghia.
 */
#define UPLINK_MIC_SCORE_MARGIN 0.10f
static int pick_uplink_mic(void)
{
    return s_recent_score[1] > s_recent_score[0] + UPLINK_MIC_SCORE_MARGIN ? 1 : 0;
}

/*
 * Khung cua mic 2 cho KWS, hoac NULL khi khong nen chay: mic im lang, hoac KWS
 * khong theo kip (queue don lai) - khi do nhuong CPU cho mic 1 trong 5 s de wake
 * word khong bao gio kem hon ban mot mic.
 */
#define KWS_BACKLOG_LIMIT   4
#define KWS_MIC2_PAUSE_US   (5000LL * 1000)
static const int16_t *kws_mic2_frame(void)
{
#if AUDIO_INPUT_CHANNELS > 1
    static int64_t s_paused_until_us;
    if (vika_v2_num_mics() < 2 || !audio_input_mic_alive(1)) {
        return NULL;
    }
    const int64_t now = esp_timer_get_time();
    if (now < s_paused_until_us) {
        return NULL;
    }
    if (uxQueueMessagesWaiting(s_kws_queue) >= KWS_BACKLOG_LIMIT) {
        s_paused_until_us = now + KWS_MIC2_PAUSE_US;
        ESP_LOGW(TAG, "[KWS] CPU khong kip 2 mic -> tam chi nghe mic 1 trong 5 s");
        return NULL;
    }
    return s_kws_frame[1];
#else
    return NULL;
#endif
}

#if CONFIG_VOICE_BARGEIN_ENABLE
/*
 * Cong chong tu kich khi loa dang phat (khong co AEC): mic thu ca tieng loa, cau
 * tra loi co chu "Vika" co the lam loa tu ngat chinh no.
 *
 * Tu uoc luong "he so vong" c = muc_mic / muc_loa khi loa dang phat (trung binh
 * cham, bo diem bat thuong), roi chi nhan wake neu trong ~1 s vua qua:
 *   muc_mic_tb >= RATIO * c * muc_loa_tb   (nguoi noi to hon tieng vong)
 * Khong can chinh don vi bang tay; RATIO lay tu Kconfig.
 */
#define ECHO_WIN 50   /* 1 s */
/* Moi mic cach loa mot khoang khac nhau nen co he so vong rieng. */
typedef struct {
    float    win[ECHO_WIN];
    float    coupling;
    uint32_t coupling_frames;
} mic_echo_t;
static mic_echo_t s_echo[VIKA_V2_MAX_MICS];
static float      s_play_win[ECHO_WIN];
static int        s_win_idx;

static void echo_track(const vika_v2_result_t *res, float play_rms)
{
    /* Dang ha loa (ducking): muc loa trung binh dong con tre, khong hoc he so vong. */
    const bool learn = play_rms > 0.002f && !audio_output_is_ducked();
    for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
        mic_echo_t *e = &s_echo[m];
        e->win[s_win_idx] = res[m].audio_rms;   /* 0 neu mic khong chay */
        if (!learn || !res[m].valid) {
            continue;
        }
        const float r = res[m].audio_rms / play_rms;
        if (e->coupling_frames == 0) {
            e->coupling = r;
        } else if (r < 3.0f * e->coupling) {   /* bo khung co nguoi noi to */
            e->coupling += 0.01f * (r - e->coupling);
        }
        e->coupling_frames++;
    }
    s_play_win[s_win_idx] = play_rms;
    s_win_idx = (s_win_idx + 1) % ECHO_WIN;
}

/* "Nguoi to hon tieng vong": so TRUNG BINH 1 s cua mic voi TRUNG BINH 1 s cua
 * tieng vong uoc luong (ca hai cung cua so - so khung 20 ms voi muc loa da lam
 * muot thi cac dinh cua chinh tieng loa cung "vuot", nhu da thay tren board). */
static bool energy_over_echo(int m, float *mic_out, float *need_out)
{
    const mic_echo_t *e = &s_echo[m];
    float mic = 0.0f, play = 0.0f;
    for (int i = 0; i < ECHO_WIN; i++) {
        mic += e->win[i];
        play += s_play_win[i];
    }
    mic /= ECHO_WIN;
    play /= ECHO_WIN;
    const float need = (CONFIG_VOICE_BARGEIN_ECHO_RATIO_X10 / 10.0f) * e->coupling * play;
    if (mic_out) *mic_out = mic;
    if (need_out) *need_out = need;
    return mic >= need;
}

/* Wake trong luc loa dang phat co duoc nhan khong. Loa im thi luon nhan. */
static bool bargein_gate(int m, float score)
{
    if (!audio_output_is_active()) {
        return true;   /* loa im: khong co tieng vong */
    }
    if (voice_backend_suppress_wake()) {
        ESP_LOGW(TAG, "[BARGE-IN] bo qua: dang phat chu \"Vika\" cua cau bao cho");
        return false;
    }
    if (s_echo[m].coupling_frames < ECHO_WIN) {
        ESP_LOGW(TAG, "[BARGE-IN] bo qua: mic %d chua uoc luong duoc tieng vong (%lu khung)",
                 m + 1, (unsigned long)s_echo[m].coupling_frames);
        return false;
    }
    float mic, need;
    const bool ok = energy_over_echo(m, &mic, &need);
    ESP_LOGI(TAG, "[BARGE-IN] mic %d %s: score=%.3f mic_tb=%.4f can>=%.4f (c=%.2f)", m + 1,
             ok ? "CHAP NHAN" : "bo qua (nghi tieng loa)", score, mic, need, s_echo[m].coupling);
    return ok;
}

/*
 * Ducking: tieng loa lan at giong nguoi (khong AEC). Khi KWS bat dau tang diem
 * (>= 0.20) VA mic to hon tieng vong (trung binh 1 s), ha loa con DUCK_PERCENT
 * trong 4 s de nguoi goi lai duoc nghe ro. Moi lan ha cach nhau >= 6 s nen
 * khong the bi ket (ban truoc tu kich lai lien tuc boi dinh cua chinh tieng loa).
 */
#define DUCK_HOLD_US      (4000LL * 1000)
#define DUCK_MIN_GAP_US   (6000LL * 1000)
#define DUCK_SCORE        0.20f
static int64_t s_duck_until_us;
static int64_t s_duck_next_ok_us;

static void bargein_duck_update(const vika_v2_result_t *res)
{
#if CONFIG_VOICE_BARGEIN_DUCK_PERCENT < 100
    const int64_t now = esp_timer_get_time();
    for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
        if (!audio_output_is_active() || audio_output_is_ducked() || now < s_duck_next_ok_us) {
            break;
        }
        float mic, need;
        if (res[m].valid && res[m].score >= DUCK_SCORE && s_echo[m].coupling_frames >= ECHO_WIN &&
            energy_over_echo(m, &mic, &need)) {
            ESP_LOGI(TAG, "[BARGE-IN] co the dang goi (mic %d score=%.3f, mic_tb=%.4f > %.4f) -> ha loa con %d%%",
                     m + 1, res[m].score, mic, need, CONFIG_VOICE_BARGEIN_DUCK_PERCENT);
            audio_output_duck(CONFIG_VOICE_BARGEIN_DUCK_PERCENT / 100.0f);
            s_duck_until_us = now + DUCK_HOLD_US;
            s_duck_next_ok_us = now + DUCK_MIN_GAP_US;
        }
    }
    if (audio_output_is_ducked() && now > s_duck_until_us) {
        audio_output_duck(1.0f);
        ESP_LOGI(TAG, "[BARGE-IN] tra lai am luong loa");
    }
#else
    (void)res;
#endif
}

/*
 * Log chan doan: moi khi doi pha (ranh / dang_thu / cho_server / dang_phat), in
 * diem KWS va muc mic lon nhat cua pha vua qua - biet KWS co nghe thay gi o tung
 * pha khong, thay vi doan.
 */
static const char *s_phase = "ranh";
static float       s_ph_max_score;
static float       s_ph_max_rms;

static void phase_track(float score, float mic_rms)
{
    const char *ph = voice_session_is_streaming() ? "dang_thu"
                   : audio_output_is_active()     ? "dang_phat"
                   : voice_backend_is_busy()      ? "cho_server"
                   : "ranh";
    if (ph != s_phase) {
        ESP_LOGI(TAG, "[KWS] het pha %s: max_score=%.3f max_rms=%.4f", s_phase,
                 s_ph_max_score, s_ph_max_rms);
        s_phase = ph;
        s_ph_max_score = 0.0f;
        s_ph_max_rms = 0.0f;
    }
    if (score > s_ph_max_score) s_ph_max_score = score;
    if (mic_rms > s_ph_max_rms) s_ph_max_rms = mic_rms;
}
#endif

/*
 * Mic nao (0/1) dang nghe thay wake word o khung nay, -1 neu khong mic nao.
 * Mot mic du la nhan; ca hai cung nhan thi lay mic diem cao hon.
 */
static int wake_mic(const vika_v2_result_t *res)
{
    int best = -1;
#if CONFIG_VOICE_BARGEIN_ENABLE
    if (audio_output_is_active()) {
        /* Loa dang phat: giong nguoi bi tieng loa che nen diem KWS hiem khi giu cao
         * du 2 khung (patience). Tu quyet: 1 khung >= nguong ngat loi la du, roi
         * qua cong nang luong / cau bao cho cua chinh mic do. */
        static int64_t s_bargein_quiet_until_us;
        const int64_t now = esp_timer_get_time();
        const bool quiet = now < s_bargein_quiet_until_us;
        for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
            const bool candidate = res[m].valid &&
                (res[m].status == VIKA_V2_DETECTED ||
                 (!quiet && res[m].score >= CONFIG_VOICE_BARGEIN_SCORE_MILLI / 1000.0f));
            if (!candidate || (best >= 0 && res[m].score <= res[best].score)) {
                continue;
            }
            if (bargein_gate(m, res[m].score)) {
                best = m;
            } else {
                s_bargein_quiet_until_us = now + 300 * 1000;   /* khong log lien tuc */
            }
        }
        return best;
    }
#endif
    for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
        if (res[m].valid && res[m].status == VIKA_V2_DETECTED &&
            (best < 0 || res[m].score > res[best].score)) {
            best = m;
        }
    }
    return best;
}

/* Log moi 50 khung (~1 giay) de theo doi muc mic, diem va tai CPU. */
static void kws_debug_log(const vika_v2_result_t *res)
{
    static float s_max_score[VIKA_V2_MAX_MICS];
    static int64_t s_sum_us, s_max_us;

    for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
        if (res[m].score > s_max_score[m]) s_max_score[m] = res[m].score;
        if (res[m].score >= 0.10f) {
            ESP_LOGI(TAG, "[KWS-SPIKE] mic%d frame=%lu score=%.4f hits=%d rms=%.5f", m + 1,
                     (unsigned long)s_kws_debug_frame_count, res[m].score,
                     res[m].consecutive_hits, res[m].audio_rms);
        }
    }
    s_sum_us += res[0].total_time_us;
    if (res[0].total_time_us > s_max_us) s_max_us = res[0].total_time_us;

    if (++s_kws_debug_frame_count % 50 != 0) {
        return;
    }
    for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
        if (!res[m].valid) continue;
        ESP_LOGI(TAG, "[KWS] mic%d frame=%lu vad=%d rms=%.5f score=%.4f max_score=%.4f hits=%d cd=%d nn=%.2fms",
                 m + 1, (unsigned long)s_kws_debug_frame_count,
                 (int)res[m].vad_active, res[m].audio_rms, res[m].score, s_max_score[m],
                 res[m].consecutive_hits, res[m].cooldown_left, res[m].nn_time_us / 1000.0f);
    }
    ESP_LOGI(TAG, "[KWS] tai CPU: tb=%.2fms max=%.2fms / khung 20ms (dsp=%.2fms, %d mic)",
             s_sum_us / 50 / 1000.0f, s_max_us / 1000.0f, res[0].dsp_time_us / 1000.0f,
             res[1].valid ? 2 : 1);
    memset(s_max_score, 0, sizeof(s_max_score));
    s_sum_us = 0;
    s_max_us = 0;
}

static void kws_task(void *pvParameters)
{
    ESP_LOGI(TAG, "KWS Task running (Core 1, Priority 5, TinyML Streaming, %d mic)", vika_v2_num_mics());
    vika_v2_result_t res[VIKA_V2_MAX_MICS];

    while (1) {
        if (xQueueReceive(s_kws_queue, s_kws_frame, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        /* Reset theo yeu cau tu task khac - chi lam o day, giua hai lan suy luan */
        if (voice_session_take_kws_reset()) {
            vika_v2_reset();
        }
        /* Mic dang bi ha gain (loa phat): bu lai muc trong mien float. */
        vika_v2_set_input_gain(audio_input_default_gain() / audio_input_get_gain());
        vika_v2_process_frame(s_kws_frame[0], kws_mic2_frame(), res);
        if (!audio_input_mic_alive(0)) {
            /* Mic 1 mat hoac chap chon: diem cua no la rac, khong duoc danh thuc loa. */
            res[0].valid = false;
            res[0].status = VIKA_V2_NO_DETECTION;
            res[0].score = 0.0f;
        }

        for (int m = 0; m < VIKA_V2_MAX_MICS; m++) {
            s_recent_score[m] *= 0.96f;
            if (res[m].score > s_recent_score[m]) s_recent_score[m] = res[m].score;
        }
#if CONFIG_VOICE_BARGEIN_ENABLE
        echo_track(res, audio_output_recent_rms());
        bargein_duck_update(res);
        phase_track(res[0].score > res[1].score ? res[0].score : res[1].score,
                    res[0].audio_rms > res[1].audio_rms ? res[0].audio_rms : res[1].audio_rms);
#endif
        kws_debug_log(res);

        const int mic = wake_mic(res);
        if (mic < 0) {
            continue;
        }
        if (esp_timer_get_time() < s_wake_quiet_until_us) {
            ESP_LOGW(TAG, "[KWS] bo qua wake %.3f: vua xu ly mot lan goi (< 1.5 s)", res[mic].score);
            continue;
        }
#if CONFIG_VOICE_BARGEIN_ENABLE
        if (audio_output_is_ducked()) {
            ESP_LOGI(TAG, "[BARGE-IN] wake duoc nhan TRONG LUC dang ha loa (ducking co tac dung)");
        }
#endif
        ESP_LOGI(TAG, "**************************************************");
        ESP_LOGI(TAG, "  >>> WAKE WORD DETECTED: 'ViKa' (mic %d, Score: %.4f) <<<", mic + 1, res[mic].score);
        ESP_LOGI(TAG, "  Diem gan day: mic1=%.3f mic2=%.3f", s_recent_score[0], s_recent_score[1]);
        ESP_LOGI(TAG, "  Timing: DSP=%.2fms, NN=%.2fms, Total=%.2fms",
                 res[mic].dsp_time_us / 1000.0f,
                 res[mic].nn_time_us / 1000.0f,
                 res[mic].total_time_us / 1000.0f);
        ESP_LOGI(TAG, "**************************************************");

        // Xả sạch các frame còn sót trong queue để tránh trigger lặp
        xQueueReset(s_kws_queue);

        // Kích hoạt phiên hội thoại (phát âm ting, mở mic, kết nối server)
        audio_dispatcher_set_uplink_mic(pick_uplink_mic());
        voice_session_set_wake_score(res[mic].score);
        voice_session_handle_user_trigger();

        // Trong lúc xử lý trigger (chờ loa tắt, phát câu đáp...) dispatcher
        // vẫn đổ khung - còn đuôi "Vika ơi" vừa nói - vào queue, và trạng
        // thái mạng KWS vẫn nhớ từ đó: bỏ hết, nếu không sẽ tự kích lần
        // hai và hủy luôn lượt vừa mở (đã thấy trên board).
        xQueueReset(s_kws_queue);
        vika_v2_reset();
        memset(s_recent_score, 0, sizeof(s_recent_score));
        s_wake_quiet_until_us = esp_timer_get_time() + WAKE_QUIET_US;
    }
}

#define KWS_TASK_STACK 8192

/* Bat wake word mic 2 neu sau do van du SRAM cho WiFi va luot thoai. */
static void kws_enable_second_mic(void)
{
#if CONFIG_MIC2_WAKE_ENABLE
    const size_t need = vika_v2_second_mic_bytes() + KWS_TASK_STACK;
    const size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (free_now < need + CONFIG_MIC2_WAKE_MIN_FREE_KB * 1024) {
        ESP_LOGW(TAG, "Khong du SRAM cho wake word mic 2 (trong %lu KB, can %lu + %d KB) -> chi nghe mic 1",
                 (unsigned long)(free_now / 1024), (unsigned long)(need / 1024), CONFIG_MIC2_WAKE_MIN_FREE_KB);
        return;
    }
    const esp_err_t err = vika_v2_enable_second_mic();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Khong bat duoc wake word mic 2 (%s) -> chi nghe mic 1", esp_err_to_name(err));
    }
#endif
}

void app_main(void)
{
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, " Smart Speaker ESP32-S3 (Push-to-Talk Mode)");
    ESP_LOGI(TAG, "==================================================");

    /* Kiểm tra dung lượng RAM & PSRAM khả dụng */
    ESP_LOGI(TAG, "Memory Diagnostic:");
    ESP_LOGI(TAG, "  Free Internal SRAM: %lu KB (Largest block: %lu KB)",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    ESP_LOGI(TAG, "  Free PSRAM (SPIRAM): %lu KB",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

    /* 1. Khởi động module Audio Output & MAX98357A I2S TX */
    audio_output_init();

    /* 2. Khởi tạo Voice Session RingBuffer trước khi Wi-Fi bật để đảm bảo bộ nhớ liền mạch */
    voice_session_init();

    /* 2. Khởi động Cảm biến chạm Touch (GPIO 10), Nút BOOT (GPIO 0) và Nút Vol+/Vol- (GPIO 1, 2) */
    ESP_LOGI(TAG, "[1/4] Initializing Controls (Touch GPIO 10, Vol+ GPIO 1, Vol- GPIO 2, BOOT GPIO 0)...");
    touch_sensor_init(voice_session_handle_user_trigger);
    user_button_init(voice_session_handle_user_trigger);
    volume_buttons_init(NULL);

    /* 3. Khởi động Single-Reader Audio Dispatcher (INMP441 mic + Pre-roll 300ms) */
    ESP_LOGI(TAG, "[2/5] Initializing Single-Reader Audio Dispatcher...");
    esp_err_t disp_ret = audio_dispatcher_init();
    if (disp_ret == ESP_OK) {
        ESP_LOGI(TAG, "[+] Audio Dispatcher initialized successfully!");
    } else {
        ESP_LOGE(TAG, "[-] Failed to initialize audio dispatcher: %d", disp_ret);
    }

    /* 3b. Khởi tạo Mô hình Wake Word ViKa KWS v2 (TFLite Micro) */
    ESP_LOGI(TAG, "[3/5] Initializing ViKa KWS v2 TinyML Engine...");
    s_kws_queue = xQueueCreate(KWS_QUEUE_DEPTH, AUDIO_DISPATCHER_KWS_ITEM_BYTES);
    if (s_kws_queue != NULL) {
        audio_dispatcher_register_kws_queue(s_kws_queue);
        // Cho voice_session biết handle queue để có thể re-register sau mỗi phiên
        voice_session_set_kws_queue(s_kws_queue);
    } else {
        ESP_LOGE(TAG, "Failed to allocate KWS Queue!");
    }

    // Cấp phát Tensor Arena — LUÔN ưu tiên SRAM nội, kể cả khi đã bật PSRAM:
    // inference chạy mỗi 20 ms và đọc/ghi activations + state tensor liên tục;
    // trên PSRAM cache miss làm inference chậm hơn và có thể trễ khung (giảm độ
    // nhạy wake). PSRAM chỉ là phương án dự phòng khi SRAM nội không đủ.
    // Kích thước phải sát nhu cầu thật của model (xem log "Arena used").
    bool arena_from_psram = false;
    s_kws_tensor_arena = (uint8_t *)heap_caps_aligned_alloc(16, KWS_TENSOR_ARENA_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#if CONFIG_SPIRAM
    if (s_kws_tensor_arena == NULL) {
        ESP_LOGW(TAG, "Internal SRAM alloc failed, falling back to PSRAM (KWS sẽ chậm hơn)...");
        s_kws_tensor_arena = (uint8_t *)heap_caps_aligned_alloc(16, KWS_TENSOR_ARENA_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        arena_from_psram = (s_kws_tensor_arena != NULL);
    }
#endif
    if (s_kws_tensor_arena == NULL) {
        ESP_LOGE(TAG, "[-] FATAL: Cannot allocate %u KB tensor arena!", (unsigned)(KWS_TENSOR_ARENA_SIZE / 1024));
        goto skip_kws;
    }

    {
        ESP_LOGI(TAG, "[+] Tensor arena: %u KB from %s",
                 (unsigned)(KWS_TENSOR_ARENA_SIZE / 1024),
                 arena_from_psram ? "PSRAM" : "Internal SRAM");

        // Tham số tuning lấy từ Kconfig (có default riêng cho từng model);
        // đổi trong Component config -> ViKa KWS v2.
        vika_v2_config_t kws_cfg;
        vika_v2_get_default_config(&kws_cfg);
        kws_cfg.tensor_arena = s_kws_tensor_arena;
        kws_cfg.tensor_arena_size = KWS_TENSOR_ARENA_SIZE;

        ESP_LOGI(TAG, "[+] KWS model: %s", vika_v2_model_name());

        esp_err_t kws_ret = vika_v2_init(&kws_cfg);
        if (kws_ret == ESP_OK) {
            kws_enable_second_mic();
            BaseType_t kws_task_res = xTaskCreatePinnedToCore(
                kws_task,
                "kws_task",
                KWS_TASK_STACK,
                NULL,
                5,
                NULL,
                1 // Pin to Core 1
            );
            if (kws_task_res == pdPASS) {
                ESP_LOGI(TAG, "[+] ViKa KWS v2 running on Core 1 (Priority 5, Arena: %u KB)",
                         (unsigned int)(KWS_TENSOR_ARENA_SIZE / 1024));
            } else {
                ESP_LOGE(TAG, "[-] Failed to spawn kws_task!");
            }
        } else {
            ESP_LOGE(TAG, "[-] Failed to initialize ViKa KWS v2: %d", kws_ret);
        }
    }
skip_kws:;

    /* 4. Khởi động kết nối Wi-Fi */
    {
        const size_t pre_wifi_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        ESP_LOGI(TAG, "Pre-WiFi Memory: Free SRAM: %lu KB (Largest: %lu KB)",
                 (unsigned long)(pre_wifi_free / 1024),
                 (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        // Đã đo trên board này: 48 KB thì WiFi không cấp phát nổi frame auth
        // ("wifi:m f auth", reason=2); ~84 KB thì kết nối bình thường.
        if (pre_wifi_free < 64 * 1024) {
            ESP_LOGE(TAG, "!!! SRAM trước WiFi quá thấp (%lu KB) — WiFi gần như chắc chắn sẽ fail auth.",
                     (unsigned long)(pre_wifi_free / 1024));
            ESP_LOGE(TAG, "!!! Giảm CONFIG_VIKA_V2_ARENA_KB hoặc các buffer cấp phát lúc boot.");
        }
    }
    ESP_LOGI(TAG, "[4/5] Connecting to Wi-Fi...");
    esp_err_t wifi_ret = wifi_manager_init();
    if (wifi_ret != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi connection failed!");
        return;
    }
    ESP_LOGI(TAG, "Wi-Fi connected successfully.");

    /* 5. Khởi động WebSocket Client */
    ESP_LOGI(TAG, "[5/5] Initializing WebSocket Client... (Free SRAM: %lu, Largest block: %lu)",
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    ESP_LOGI(TAG, "[+] Voice backend: %s", voice_backend_name());
    if (voice_backend_init() == ESP_OK) {
        voice_backend_start();
    } else {
        ESP_LOGE(TAG, "Failed to initialize WebSocket client");
    }
    ESP_LOGI(TAG, "Post-backend Memory: Free SRAM: %lu KB (Largest: %lu KB)",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));

#if CONFIG_DEVICE_CONTROL_ENABLE
    /* Kênh điều khiển thiết bị: độc lập với kênh thoại, lỗi chỉ log. */
    if (control_channel_start() != ESP_OK) {
        ESP_LOGE(TAG, "Kênh điều khiển thiết bị không khởi động được (thoại vẫn chạy bình thường)");
    }
    ESP_LOGI(TAG, "Post-control Memory: Free SRAM: %lu KB (Largest: %lu KB), PSRAM: %lu KB",
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
#endif

    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "Smart Speaker Ready!");
    ESP_LOGI(TAG, "  - Wake Word: Say 'ViKa' to activate!");
    ESP_LOGI(TAG, "  - Touch (GPIO 10) or BOOT button to talk");
    ESP_LOGI(TAG, "  - Vol+ (GPIO 1) / Vol- (GPIO 2) to change volume");
    ESP_LOGI(TAG, "==================================================");
}
