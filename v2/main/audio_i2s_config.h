/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.12 — optional external I2S DAC pin rules (pure C header,
 * no ESP-IDF includes, host-testable).
 *
 * The stock ATS-Mini plays SI4732 analog audio; an external I2S DAC
 * (e.g. MAX98357A) is an OFF-by-default option. Pins are stored in NVS as
 * i2s_bclk / i2s_lrc / i2s_dout; -1 on all three means disabled.
 *
 * Hardware playback on a stock ATS-Mini is NOT verified — this header only
 * keeps the configuration itself safe (no collision with LCD, SI4732, the
 * EC11 encoder, power/audio control, battery ADC, USB or octal PSRAM).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* Stored value meaning "not configured / disabled". */
#define AUDIO_I2S_PIN_OFF (-1)

/* ESP32-S3 GPIO numbers that exist: 0..21 and 26..48 (22..25 do not). */
static inline bool audio_i2s_gpio_exists(int pin)
{
    return pin >= 0 && pin <= 48 && !(pin >= 22 && pin <= 25);
}

/* Pins already claimed by the stock ATS-Mini board (main/board.h) or the
   SoC subsystem this firmware uses. Returns true when the GPIO must NOT be
   taken by an optional I2S DAC. */
static inline bool audio_i2s_pin_reserved(int pin)
{
    switch (pin) {
    /* boot strapping (must stay usable for flashing) */
    case 0:
    /* EC11 encoder A / B / push */
    case 1: case 2: case 21:
    /* audio mute + amp enable + SI4732 LDO enable */
    case 3: case 10: case 15:
    /* battery voltage ADC (IO4 / ADC1_CH3) */
    case 4:
    /* ST7789 LCD: RST, CS, DC, WR, RD */
    case 5: case 6: case 7: case 8: case 9:
    /* SI4732: RESET + I2C SCL/SDA */
    case 16: case 17: case 18:
    /* USB Serial/JTAG console */
    case 19: case 20:
    /* internal SPI flash (SPI0/1): SPICS1, SPIHD, SPIWP, SPICS0, SPICLK,
       SPIQ, SPID — GPIO 26..32 must never be reused */
    case 26: case 27: case 28: case 29: case 30: case 31: case 32:
    /* octal PSRAM (N16R8): SPIIO4..7 + DQS */
    case 33: case 34: case 35: case 36: case 37:
    /* LCD backlight (38) + parallel D0..D7 (39..42, 45..48) */
    case 38: case 39: case 40: case 41: case 42:
    case 45: case 46: case 47: case 48:
    /* UART0 default TX/RX */
    case 43: case 44:
        return true;
    default:
        return false;
    }
}

/* True when all three pins are real output-capable GPIO numbers (i.e. the
   optional DAC is configured, not the all -1 default). */
static inline bool audio_i2s_pins_ready(int bclk, int lrc, int dout)
{
    return audio_i2s_gpio_exists(bclk) && audio_i2s_gpio_exists(lrc) &&
           audio_i2s_gpio_exists(dout);
}

/* Validate a configuration entered in the Web UI / Settings or loaded from
   NVS.  All three -1 = disabled (valid).  Otherwise all three pins must be
   real, distinct, non-reserved output GPIOs.  On failure writes a short
   reason (no quotes) into err and returns false. */
static inline bool audio_i2s_config_check(int bclk, int lrc, int dout,
                                          char *err, size_t n)
{
    bool off_b = (bclk == AUDIO_I2S_PIN_OFF);
    bool off_l = (lrc == AUDIO_I2S_PIN_OFF);
    bool off_d = (dout == AUDIO_I2S_PIN_OFF);
    if (off_b && off_l && off_d) {
        return true;                     /* disabled: the default */
    }
    if (off_b || off_l || off_d) {
        if (err && n) {
            snprintf(err, n, "set all three pins or -1 to disable");
        }
        return false;
    }
    int pins[3] = { bclk, lrc, dout };
    for (int i = 0; i < 3; ++i) {
        if (!audio_i2s_gpio_exists(pins[i])) {
            if (err && n) {
                snprintf(err, n, "GPIO %d does not exist on ESP32-S3", pins[i]);
            }
            return false;
        }
        if (audio_i2s_pin_reserved(pins[i])) {
            if (err && n) {
                snprintf(err, n, "GPIO %d is reserved by the system", pins[i]);
            }
            return false;
        }
    }
    if (bclk == lrc || bclk == dout || lrc == dout) {
        if (err && n) {
            snprintf(err, n, "pins must be different");
        }
        return false;
    }
    return true;
}
