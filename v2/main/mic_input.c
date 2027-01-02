/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — [EXPERIMENTAL · UNVERIFIED ON HARDWARE] external I2S
 * microphone RX channel (e.g. INMP441).
 *
 * Standalone RX only: no TX DAC channel is opened here, and setup is
 * refused while the optional I2S TX (MAX98357A) path is configured or
 * open. Pins are limited to GPIO 11..14 and released (channel disable +
 * delete, GPIO back to input) on mic_stop() / add-on exit.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_heap_caps.h"

#include "audio_stream.h"
#include "rf_tone.h"
#include "mic_input.h"

static const char *TAG = "micrx";

#define MIC_READ_SAMPLES 512
#define MIC_READ_TIMEOUT_MS 60

static i2s_chan_handle_t s_rx;
static int s_bclk = -1, s_lrck = -1, s_din = -1;
static int s_rate;

static void mic_release_pins(void)
{
    int pins[3] = { s_bclk, s_lrck, s_din };
    for (int i = 0; i < 3; ++i) {
        if (pins[i] >= 0) {
            gpio_config_t io = {
                .pin_bit_mask = 1ULL << pins[i],
                .mode = GPIO_MODE_INPUT,
                .pull_up_en = GPIO_PULLUP_DISABLE,
                .pull_down_en = GPIO_PULLDOWN_DISABLE,
                .intr_type = GPIO_INTR_DISABLE,
            };
            gpio_config(&io);
        }
    }
}

bool mic_input_setup(int bclk, int lrck, int din, int rate,
                     char *err, size_t n)
{
    if (s_rx) {
        snprintf(err, n, "mic already open");
        return false;
    }
    if (!mic_pins_ok(bclk, lrck, din)) {
        snprintf(err, n, "pins must be distinct GPIO 11..14");
        return false;
    }
    if (rate <= 0) {
        rate = MIC_RATE_DEFAULT;
    }
    if (!mic_rate_ok(rate)) {
        snprintf(err, n, "rate %d out of range", rate);
        return false;
    }
    /* Standalone RX only: refuse while the TX DAC is configured or open. */
    if (audio_stream_pin_busy(bclk) || audio_stream_pin_busy(lrck) ||
        audio_stream_pin_busy(din)) {
        snprintf(err, n, "pin used by I2S TX");
        return false;
    }
    if (rf_tone_pin_busy(bclk) || rf_tone_pin_busy(lrck) ||
        rf_tone_pin_busy(din)) {
        snprintf(err, n, "pin used by RF tone");
        return false;
    }
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO,
                                                      I2S_ROLE_MASTER);
    cc.dma_desc_num = 4;
    cc.dma_frame_num = 240;
    esp_err_t e = i2s_new_channel(&cc, NULL, &s_rx);
    if (e != ESP_OK) {
        s_rx = NULL;
        snprintf(err, n, "i2s channel failed (%d)", (int)e);
        return false;
    }
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                        I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = (gpio_num_t)bclk,
            .ws   = (gpio_num_t)lrck,
            .dout = I2S_GPIO_UNUSED,
            .din  = (gpio_num_t)din,
            .invert_flags = { false, false, false },
        },
    };
    /* INMP441 puts its 24-bit sample in the left slot. */
    sc.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    e = i2s_channel_init_std_mode(s_rx, &sc);
    if (e == ESP_OK) {
        e = i2s_channel_enable(s_rx);
    }
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "I2S RX init %d", (int)e);
        i2s_del_channel(s_rx);
        s_rx = NULL;
        snprintf(err, n, "i2s init failed (%d)", (int)e);
        return false;
    }
    s_bclk = bclk;
    s_lrck = lrck;
    s_din = din;
    s_rate = rate;
    ESP_LOGI(TAG, "I2S mic ready bclk=%d lrck=%d din=%d %d Hz (UNVERIFIED)",
             bclk, lrck, din, rate);
    return true;
}

bool mic_input_level(int *rms_out, int *peak_out)
{
    if (rms_out) {
        *rms_out = 0;
    }
    if (peak_out) {
        *peak_out = 0;
    }
    if (!s_rx) {
        return false;
    }
    int32_t *buf = (int32_t *)heap_caps_malloc(
        MIC_READ_SAMPLES * sizeof(int32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        return false;
    }
    size_t got = 0;
    esp_err_t e = i2s_channel_read(s_rx, buf, MIC_READ_SAMPLES * sizeof(int32_t),
                                   &got, pdMS_TO_TICKS(MIC_READ_TIMEOUT_MS));
    int n = (e == ESP_OK) ? (int)(got / sizeof(int32_t)) : 0;
    if (n <= 0) {
        heap_caps_free(buf);
        return false;
    }
    int32_t peak = 0;
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        /* 32-bit slot with a 24-bit sample MSB aligned -> keep the top 16. */
        int32_t v = buf[i] >> 16;
        if (v > 32767) {
            v = 32767;
        } else if (v < -32768) {
            v = -32768;
        }
        int32_t a = v < 0 ? -v : v;
        if (a > peak) {
            peak = a;
        }
        sum += (double)v * (double)v;
    }
    heap_caps_free(buf);
    int32_t rms = (int32_t)sqrt(sum / (double)n);
    if (rms_out) {
        *rms_out = mic_level_scale(rms);
    }
    if (peak_out) {
        *peak_out = mic_level_scale(peak);
    }
    return true;
}

void mic_input_stop(void)
{
    if (s_rx) {
        i2s_channel_disable(s_rx);
        i2s_del_channel(s_rx);
        s_rx = NULL;
    }
    mic_release_pins();
    s_bclk = s_lrck = s_din = -1;
    s_rate = 0;
}

bool mic_input_pin_busy(int pin)
{
    if (!s_rx || pin < 0) {
        return false;
    }
    return pin == s_bclk || pin == s_lrck || pin == s_din;
}

bool mic_input_active(void)
{
    return s_rx != NULL;
}

int mic_input_pins(int *bclk, int *lrck, int *din)
{
    if (!s_rx) {
        return 0;
    }
    if (bclk) {
        *bclk = s_bclk;
    }
    if (lrck) {
        *lrck = s_lrck;
    }
    if (din) {
        *din = s_din;
    }
    return 1;
}
