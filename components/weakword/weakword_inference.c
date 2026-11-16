#include "weakword.h"
#include "weakword_model.h"
#include "vika_kws.h"

static float s_last_score = 0.0f;
static bool s_last_detected = false;

bool weakword_init(void) {
    esp_err_t err = vika_kws_init();
    return (err == ESP_OK);
}

bool weakword_process_audio(const int16_t *samples, size_t sample_count) {
    vika_kws_result_t res;
    vika_kws_status_t status = vika_kws_process_audio(samples, sample_count, &res);
    s_last_score = res.score;
    s_last_detected = (status == VIKA_KWS_DETECTED);
    return s_last_detected;
}

float weakword_get_score(void) {
    return s_last_score;
}

bool weakword_is_detected(void) {
    return s_last_detected;
}

void weakword_reset(void) {
    vika_kws_reset();
    s_last_score = 0.0f;
    s_last_detected = false;
}

