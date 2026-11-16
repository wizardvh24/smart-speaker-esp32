#ifndef WEAKWORD_H
#define WEAKWORD_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float threshold;
    int patience;
} weakword_config_t;

bool weakword_init(void);
bool weakword_process_audio(const int16_t *samples, size_t sample_count);
float weakword_get_score(void);
bool weakword_is_detected(void);
void weakword_reset(void);

#ifdef __cplusplus
}
#endif

#endif // WEAKWORD_H

