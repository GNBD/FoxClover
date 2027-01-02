/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — [EXPERIMENTAL · UNVERIFIED ON HARDWARE] external I2S
 * microphone input (RX only, e.g. INMP441).
 *
 * The stock ATS-Mini has no I2S microphone. This is a standalone RX channel
 * (not full-duplex with the optional MAX98357A TX DAC) on GPIO 11..14 only,
 * Root-only and off by default. Pin validation and the 0..1000 level scale
 * live here with no ESP-IDF includes so they stay host-testable.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "audio_i2s_config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MIC_GPIO_FIRST    11
#define MIC_GPIO_LAST     14
#define MIC_RATE_MIN      8000
#define MIC_RATE_MAX      48000
#define MIC_RATE_DEFAULT  16000
#define MIC_LEVEL_MAX     1000

static inline bool mic_gpio_allowed(int pin)
{
    return pin >= MIC_GPIO_FIRST && pin <= MIC_GPIO_LAST;
}

static inline bool mic_rate_ok(int rate)
{
    return rate >= MIC_RATE_MIN && rate <= MIC_RATE_MAX;
}

/* All three pins must be real, distinct GPIO 11..14 and not reserved. */
static inline bool mic_pins_ok(int bclk, int lrck, int din)
{
    if (!mic_gpio_allowed(bclk) || !mic_gpio_allowed(lrck) ||
        !mic_gpio_allowed(din)) {
        return false;
    }
    if (bclk == lrck || bclk == din || lrck == din) {
        return false;
    }
    return !audio_i2s_pin_reserved(bclk) && !audio_i2s_pin_reserved(lrck) &&
           !audio_i2s_pin_reserved(din);
}

/* Scale a signed 16-bit sample magnitude / RMS to 0..1000. */
static inline int mic_level_scale(int32_t x)
{
    if (x <= 0) {
        return 0;
    }
    if (x >= 32768) {
        return MIC_LEVEL_MAX;
    }
    return (int)((x * MIC_LEVEL_MAX) / 32768);
}

/* C API (mic_input.c). */
bool mic_input_setup(int bclk, int lrck, int din, int rate,
                     char *err, size_t n);
bool mic_input_level(int *rms, int *peak);   /* out: 0..1000 each */
void mic_input_stop(void);
bool mic_input_pin_busy(int pin);
bool mic_input_active(void);
int  mic_input_pins(int *bclk, int *lrck, int *din);   /* 1 when active */

#ifdef __cplusplus
}
#endif
