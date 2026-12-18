#pragma once

#include "driver/gpio.h"

/* ============================================================
 * 2x INMP441 Microphone (I2S RX)
 * SCK, WS, SD cua hai mic noi chung. Mic 1: L/R -> GND (kenh Trai).
 * Mic 2: L/R -> BOARD_MIC2_LR_GPIO, firmware giu muc 1 (kenh Phai).
 * ============================================================ */
#define BOARD_MIC_I2S_BCLK_GPIO     GPIO_NUM_4
#define BOARD_MIC_I2S_WS_GPIO       GPIO_NUM_5
#define BOARD_MIC_I2S_DATA_GPIO     GPIO_NUM_6
#define BOARD_MIC2_LR_GPIO          GPIO_NUM_15

/* ============================================================
 * MAX98357A Speaker Amplifier (I2S TX)
 * ============================================================ */
#define BOARD_SPK_I2S_BCLK_GPIO     GPIO_NUM_7
#define BOARD_SPK_I2S_WS_GPIO       GPIO_NUM_8
#define BOARD_SPK_I2S_DATA_GPIO     GPIO_NUM_9

/* ============================================================
 * Touch Sensor (3-pin Digital Capacitive Touch Module: VCC, GND, I/O)
 * ============================================================ */
#define BOARD_TOUCH_SENSOR_GPIO     GPIO_NUM_10

/* ============================================================
 * Volume Buttons (Tactile Push Buttons: Pin -> GPIO, Pin -> 3V3)
 * ============================================================ */
#define BOARD_VOL_UP_GPIO           GPIO_NUM_1
#define BOARD_VOL_DOWN_GPIO         GPIO_NUM_2

/* ============================================================
 * User Button (BOOT Button on ESP32-S3 Board - GPIO 0)
 * ============================================================ */
#define BOARD_USER_BUTTON_GPIO      GPIO_NUM_0

/* ============================================================
 * Audio Format Configuration
 * ============================================================ */
#define BOARD_AUDIO_SAMPLE_RATE     16000
#define BOARD_AUDIO_BITS_PER_SAMPLE 16
#define BOARD_AUDIO_CHANNELS        1
