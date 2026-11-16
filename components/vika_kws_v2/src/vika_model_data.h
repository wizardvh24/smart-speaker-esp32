/*
 * Selector header (HAND-WRITTEN — do not auto-generate).
 *
 * Chọn blob model wake word tại thời điểm build thông qua Kconfig
 * (Component config -> ViKa KWS v2 -> Wake word model).
 *
 * Mỗi header được include đều định nghĩa cùng bộ symbol:
 *   - VIKA_MODEL_DATA_SIZE
 *   - g_vika_model_data[]
 * nên vika_kws_v2.cpp không cần biết model nào đang được dùng. Chỉ một header
 * được include, vì vậy chỉ một blob được nhúng vào firmware.
 *
 * Hai model dùng chung frontend log-mel (40 bin, scale 0.125 / zp 0) và chung
 * contract I/O (frame [1,1,40,1], probability [1,1] scale 1/256 / zp -128,
 * 6 cặp state in/out) — wrapper dò tensor theo shape nên tự thích ứng.
 *
 * Các header được sinh bởi deployment/step4_gen_header.py.
 */
#pragma once

#include "sdkconfig.h"

#if defined(CONFIG_VIKA_V2_MODEL_LEGACY)

/* run_001: stem 24, blocks [32,48,48,64,64], state 64224 B */
#  include "vika_model_data_legacy.h"
#  define VIKA_V2_MODEL_NAME "vika_kws_stream_int8 (run_001, 43.6 KB)"

#else /* CONFIG_VIKA_V2_MODEL_STREAM (default) */

/* stem 32, blocks [48,64,64,96,96], freq downsample 19->17->8->3, state 20944 B */
#  include "vika_model_data_stream.h"
#  define VIKA_V2_MODEL_NAME "vika_stream_int8 (62.7 KB)"

#endif
