#include "ack_voices.h"
#include "esp_random.h"

const ack_voice_t *ack_voice_pick(void)
{
    static size_t s_last = SIZE_MAX;

    if (g_ack_voices_count == 0) {
        return NULL;
    }
    if (g_ack_voices_count == 1) {
        return &g_ack_voices[0];
    }

    size_t idx;
    if (s_last == SIZE_MAX) {
        /* Lan dau: chon deu trong tat ca. */
        idx = esp_random() % g_ack_voices_count;
    } else {
        /* Chon trong (count - 1) cau con lai roi nhay qua cau vua phat:
         * khong lap lai, va van deu giua cac cau con lai. */
        idx = esp_random() % (g_ack_voices_count - 1);
        if (idx >= s_last) {
            idx++;
        }
    }
    s_last = idx;
    return &g_ack_voices[idx];
}
