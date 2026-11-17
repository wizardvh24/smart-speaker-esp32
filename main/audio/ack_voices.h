#pragma once

/*
 * Cau dap phat ngay sau wake word ("Da", "Vang em day", "Co em", "Em nghe").
 *
 * Du lieu PCM nam trong ack_voices_data.c, file nay do
 * deployment/ack_voices/gen_ack_voices.py sinh ra. Muon doi giong: dat WAV moi
 * vao deployment/ack_voices/wav/ roi chay lai script, khong can sua code.
 */

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const int16_t *pcm;      /* PCM s16 16 kHz mono, nam trong flash */
    size_t         samples;
    const char    *text;     /* de in log */
} ack_voice_t;

extern const ack_voice_t g_ack_voices[];
extern const size_t      g_ack_voices_count;

/**
 * @brief Chon ngau nhien mot cau dap, khong lap lai dung cau vua phat lan truoc.
 * @return NULL neu khong co clip nao.
 */
const ack_voice_t *ack_voice_pick(void);

#ifdef __cplusplus
}
#endif
