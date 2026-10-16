#pragma once

#include <stdint.h>
#include <stddef.h>

#define AUDIO_SAMPLE_RATE_16K       16000
#define AUDIO_FRAME_DURATION_MS     20
#define AUDIO_SAMPLES_PER_FRAME     ((AUDIO_SAMPLE_RATE_16K * AUDIO_FRAME_DURATION_MS) / 1000) // 320 samples
#define AUDIO_BYTES_PER_SAMPLE      2                                                          // 16-bit = 2 bytes
#define AUDIO_FRAME_BYTES           (AUDIO_SAMPLES_PER_FRAME * AUDIO_BYTES_PER_SAMPLE)          // 640 bytes
