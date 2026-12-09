/*
 * Backend legacy - server Python trong server/app.py.
 *
 * Chi la lop bao mong quanh websocket_client.c (khong sua file do), de
 * voice_session.c dung chung mot API voi backend ServerVika.
 *
 * Giao thuc cu: khong auth, khong session id, PCM tho khong dong frame.
 * session_start duoc websocket_client.c tu gui luc ket noi.
 */

#include "voice_backend.h"
#include "websocket_client.h"
#include "audio_output.h"

#include <string.h>
#include "esp_log.h"

static const char *TAG = "legacy_be";

esp_err_t voice_backend_init(void)
{
    return websocket_client_init();
}

esp_err_t voice_backend_start(void)
{
    return websocket_client_start();
}

bool voice_backend_is_connected(void)
{
    return websocket_client_is_connected();
}

esp_err_t voice_backend_begin_turn(float wake_score, uint32_t pre_roll_samples)
{
    /* Giao thuc cu khong co cho de bao wake_score / pre-roll. */
    (void)wake_score;
    (void)pre_roll_samples;

    static const char *audio_start_payload =
        "{\"type\":\"audio_start\",\"sample_rate\":16000,\"channels\":1,\"format\":\"pcm_s16le\"}";

    ESP_LOGI(TAG, "-> audio_start");
    return (websocket_client_send_text(audio_start_payload,
                                       strlen(audio_start_payload)) > 0)
               ? ESP_OK
               : ESP_FAIL;
}

esp_err_t voice_backend_wait_ready(uint32_t timeout_ms)
{
    /* Server cu cho gui PCM ngay, khong co bat tay session_ready. */
    (void)timeout_ms;
    return ESP_OK;
}

int voice_backend_send_audio(const uint8_t *pcm, size_t len)
{
    return websocket_client_send_binary((const char *)pcm, (int)len);
}

esp_err_t voice_backend_end_turn(voice_end_reason_t reason)
{
    (void)reason;

    static const char *audio_end_payload = "{\"type\":\"audio_end\"}";

    ESP_LOGI(TAG, "-> audio_end");
    return (websocket_client_send_text(audio_end_payload,
                                       strlen(audio_end_payload)) > 0)
               ? ESP_OK
               : ESP_FAIL;
}

esp_err_t voice_backend_cancel(const char *reason)
{
    /* Giao thuc cu khong co event cancel; barge-in chi la dung loa tai cho,
     * dung nhu hanh vi truoc day cua voice_session_handle_user_trigger(). */
    (void)reason;
    return audio_output_abort();
}

bool voice_backend_is_busy(void)
{
    return false;   /* giao thuc cu khong co trang thai phien */
}

esp_err_t voice_backend_wait_idle(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return ESP_OK;
}

bool voice_backend_suppress_wake(void)
{
    return false;
}

const char *voice_backend_name(void)
{
    return "Legacy local server";
}
