/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * EXPERIMENTAL / UNVERIFIED on hardware (theory test only).
 *
 * Pure argument-validation and clamping helper for the Lua `mr.adc_sample()`
 * experiment (FoxClover 2.2.2). On the ESP32-S3 the board's ADC-capable GPIOs
 * 11..14 are ADC2 channels 0..3; ADC2 shares its hardware with Wi-Fi, so a
 * read is refused while Wi-Fi is active. No ESP-IDF headers here so the host
 * test can compile and exercise this logic directly.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define ADC_SAMPLE_PIN_MIN    11
#define ADC_SAMPLE_PIN_MAX    14
#define ADC_SAMPLE_COUNT_MIN  16
#define ADC_SAMPLE_COUNT_MAX  1024
#define ADC_SAMPLE_RATE_MIN   100
#define ADC_SAMPLE_RATE_MAX   20000

typedef struct {
    bool        ok;
    const char *err;      /* NULL when ok */
    int         pin;
    int         count;
    int         rate_hz;
    size_t      bytes;    /* sample buffer size (uint16_t * count) */
} adc_sample_plan_t;

static inline adc_sample_plan_t adc_sample_plan(int pin, int count,
                                                int rate_hz, bool wifi_active)
{
    adc_sample_plan_t p = { 0 };
    if (wifi_active) {
        p.err = "wifi active (ADC2 conflict)";
        return p;
    }
    if (pin < ADC_SAMPLE_PIN_MIN || pin > ADC_SAMPLE_PIN_MAX) {
        p.err = "pin not ADC2 (11..14)";
        return p;
    }
    if (count < ADC_SAMPLE_COUNT_MIN) {
        count = ADC_SAMPLE_COUNT_MIN;
    }
    if (count > ADC_SAMPLE_COUNT_MAX) {
        count = ADC_SAMPLE_COUNT_MAX;
    }
    if (rate_hz < ADC_SAMPLE_RATE_MIN) {
        rate_hz = ADC_SAMPLE_RATE_MIN;
    }
    if (rate_hz > ADC_SAMPLE_RATE_MAX) {
        rate_hz = ADC_SAMPLE_RATE_MAX;
    }
    /* keep the capture at or below ~1 second of samples */
    if (count > rate_hz) {
        count = rate_hz;
    }
    if (count < 1) {
        count = 1;
    }
    p.ok = true;
    p.pin = pin;
    p.count = count;
    p.rate_hz = rate_hz;
    p.bytes = (size_t)count * sizeof(uint16_t);
    return p;
}
