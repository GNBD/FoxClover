/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Internet audio engine: HTTP(S) MP3 stream decoded by minimp3 into an I2S DAC.
 *
 * FoxClover 2.2.12 — optional external I2S DAC, DEFAULT OFF:
 *   - i2s_bclk / i2s_lrc / i2s_dout start as -1 (disabled) and are stored in
 *     NVS (storage_load_i2s_pins / storage_save_i2s_pins).
 *   - While disabled nothing is allocated or initialised: no I2S channel,
 *     no FreeRTOS stream task, no DMA descriptors.  The stock ATS-Mini
 *     (SI4732 analog audio) behaves exactly as before.
 *   - When configured AND an add-on calls audio_play(), the I2S channel is
 *     opened lazily with those pins; audio_stream_release() (add-on exit)
 *     closes it again and the state returns to "off".
 *   - Hardware playback (MAX98357A etc.) is NOT physically verified on a
 *     stock ATS-Mini; treat the pins as experimental.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"

#include "minimp3.h"
#include "storage.h"
#include "audio_stream.h"
#include "audio_stream_math.h"
#include "audio_i2s_config.h"

static const char *TAG = "astream";

#define IN_CAP   8192
#define OUT_RATE 44100
#define STREAM_STACK (8 * 1024)

/* 2.2.12: optional external I2S DAC pins (NVS-backed). All -1 = disabled. */
static int  s_cfg_bclk = AUDIO_I2S_PIN_OFF;
static int  s_cfg_lrc  = AUDIO_I2S_PIN_OFF;
static int  s_cfg_dout = AUDIO_I2S_PIN_OFF;
static bool s_cfg_loaded;

static i2s_chan_handle_t s_tx;
static int s_open_bclk = AUDIO_I2S_PIN_OFF;
static int s_open_lrc  = AUDIO_I2S_PIN_OFF;
static int s_open_dout = AUDIO_I2S_PIN_OFF;
static TaskHandle_t      s_task;
static volatile bool     s_run;
static char              s_url[256];
static int               s_vol = 100;
static int               s_rate = OUT_RATE;
static volatile audio_stream_state_t s_state = AUDIO_STREAM_OFF;
static char              s_err[80];

static void set_state(audio_stream_state_t st, const char *err)
{
    s_state = st;
    if (err && err[0]) {
        snprintf(s_err, sizeof(s_err), "%s", err);
    } else if (st != AUDIO_STREAM_ERROR) {
        s_err[0] = '\0';
    }
}

const char *audio_stream_state_name(void)
{
    switch (s_state) {
    case AUDIO_STREAM_IDLE:       return "idle";
    case AUDIO_STREAM_CONNECTING: return "connecting";
    case AUDIO_STREAM_PLAYING:    return "playing";
    case AUDIO_STREAM_ERROR:      return "error";
    case AUDIO_STREAM_OFF:
    default:                      return "off";
    }
}

const char *audio_stream_last_error(void)
{
    return s_err;
}

/* NVS pin configuration is read once, lazily. Invalid stored values are
   ignored (treated as disabled) so a bad NVS value can never grab LCD or
   SI4732 pins. */
static void config_load(void)
{
    if (s_cfg_loaded) {
        return;
    }
    s_cfg_loaded = true;
    int b = AUDIO_I2S_PIN_OFF, l = AUDIO_I2S_PIN_OFF, d = AUDIO_I2S_PIN_OFF;
    if (storage_load_i2s_pins(&b, &l, &d) != ESP_OK) {
        b = l = d = AUDIO_I2S_PIN_OFF;
    }
    char why[64];
    if (!audio_i2s_config_check(b, l, d, why, sizeof(why))) {
        ESP_LOGW(TAG, "stored I2S pins ignored: %s", why);
        b = l = d = AUDIO_I2S_PIN_OFF;
    }
    s_cfg_bclk = b;
    s_cfg_lrc = l;
    s_cfg_dout = d;
}

void audio_stream_config_get(int *bclk, int *lrc, int *dout)
{
    config_load();
    if (bclk) {
        *bclk = s_cfg_bclk;
    }
    if (lrc) {
        *lrc = s_cfg_lrc;
    }
    if (dout) {
        *dout = s_cfg_dout;
    }
}

bool audio_stream_configure(int bclk, int lrc, int dout, char *err, size_t n)
{
    if (!audio_i2s_config_check(bclk, lrc, dout, err, n)) {
        return false;
    }
    s_cfg_bclk = bclk;
    s_cfg_lrc = lrc;
    s_cfg_dout = dout;
    s_cfg_loaded = true;
    if (storage_save_i2s_pins(bclk, lrc, dout) != ESP_OK) {
        ESP_LOGW(TAG, "I2S pins save failed (kept in RAM)");
    }
    if (s_tx) {
        /* pins changed while the channel was open: drop it; the next
           audio_stream_play() re-opens I2S with the new pins. */
        audio_stream_release();
    }
    return true;
}

static esp_err_t i2s_apply_rate(int rate)
{
    if (!s_tx) {
        return ESP_ERR_INVALID_STATE;
    }
    i2s_channel_disable(s_tx);
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate);
    esp_err_t e = i2s_channel_reconfig_std_clock(s_tx, &clk);
    i2s_channel_enable(s_tx);
    s_rate = rate;
    return e;
}

esp_err_t audio_stream_setup(int bclk, int lrck, int din, int mclk, int rate)
{
    if (s_tx) {
        return ESP_OK;
    }
    if (bclk < 0 || lrck < 0 || din < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    char why[64];
    if (!audio_i2s_config_check(bclk, lrck, din, why, sizeof(why))) {
        ESP_LOGW(TAG, "I2S pins rejected: %s", why);
        set_state(AUDIO_STREAM_ERROR, why);
        return ESP_ERR_INVALID_ARG;
    }
    if (rate <= 0) {
        rate = OUT_RATE;
    }
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO,
                                                      I2S_ROLE_MASTER);
    cc.dma_desc_num = 6;
    cc.dma_frame_num = 240;
    esp_err_t e = i2s_new_channel(&cc, &s_tx, NULL);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel %d", (int)e);
        s_tx = NULL;
        set_state(AUDIO_STREAM_ERROR, "i2s channel failed");
        return e;
    }
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                        I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = (mclk >= 0) ? (gpio_num_t)mclk : I2S_GPIO_UNUSED,
            .bclk = (gpio_num_t)bclk,
            .ws   = (gpio_num_t)lrck,
            .dout = (gpio_num_t)din,
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = { false, false, false },
        },
    };
    e = i2s_channel_init_std_mode(s_tx, &sc);
    if (e == ESP_OK) {
        e = i2s_channel_enable(s_tx);
    }
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "i2s init %d", (int)e);
        i2s_del_channel(s_tx);
        s_tx = NULL;
        set_state(AUDIO_STREAM_ERROR, "i2s init failed");
        return e;
    }
    s_rate = rate;
    s_open_bclk = bclk;
    s_open_lrc = lrck;
    s_open_dout = din;
    set_state(AUDIO_STREAM_IDLE, NULL);
    ESP_LOGI(TAG, "I2S ready bclk=%d lrck=%d din=%d mclk=%d %d Hz",
             bclk, lrck, din, mclk, rate);
    return ESP_OK;
}

static void stream_task(void *arg)
{
    (void)arg;
    uint8_t *in = heap_caps_malloc(IN_CAP, MALLOC_CAP_SPIRAM);
    static int16_t pcm[1152 * 2];
    const char *fail = NULL;
    if (!in) {
        fail = "no memory";
        goto out;
    }
    esp_http_client_config_t cfg = {
        .url = s_url,
        .timeout_ms = 10000,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,   /* 2.2.12: long Icecast / URL request lines */
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        ESP_LOGE(TAG, "http init failed");
        fail = "http init failed";
        goto out;
    }
    if (esp_http_client_open(c, 0) != ESP_OK) {
        ESP_LOGE(TAG, "open failed");
        fail = "http open failed";
        esp_http_client_cleanup(c);
        goto out;
    }
    esp_http_client_fetch_headers(c);
    if (s_run) {
        set_state(AUDIO_STREAM_PLAYING, NULL);
    }
    ESP_LOGI(TAG, "streaming %s", s_url);

    mp3dec_t dec;
    mp3dec_init(&dec);
    int have = 0;
    int stall = 0;
    while (s_run) {
        if (have < IN_CAP - 2048) {
            int r = esp_http_client_read(c, (char *)in + have, IN_CAP - have);
            if (r > 0) {
                have += r;
                stall = 0;
            } else {
                if (!s_run) {
                    break;
                }
                if (++stall > 5) {
                    ESP_LOGW(TAG, "stream ended/stalled (r=%d)", r);
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
        }
        int off = 0;
        while (off < have) {
            mp3dec_frame_info_t info;
            int samples = mp3dec_decode_frame(&dec, in + off, have - off, pcm,
                                              &info);
            if (info.frame_bytes == 0) {
                break;   /* 더 많은 데이터 필요 */
            }
            off += info.frame_offset + info.frame_bytes;
            if (samples <= 0) {
                continue;
            }
            if (info.hz > 0 && info.hz != s_rate) {
                i2s_apply_rate(info.hz);
            }
            /* 2.2.5: 볼륨 + (모노면 스테레오 복제)를 pcm[] 안에서 제자리로 한다.
               예전에는 int32 tmp[1152*2] (9,216 B) 를 8 KiB 스트림 스택에
               잡아 스택 오버플로가 났고, 스테레오에서는 int32 단어를 int16
               처럼 읽어 소리가 깨졌다. 이제 스택 버퍼 없이 pcm[] 만 쓴다. */
            if (samples > 1152) {
                samples = 1152;
            }
            int ch = info.channels;
            if (ch != 1 && ch != 2) {
                ch = 2;
            }
            int n = samples * ch;
            as_scale_i16(pcm, n, s_vol);
            size_t wr = 0;
            if (ch == 2) {
                i2s_channel_write(s_tx, pcm, (size_t)n * 2, &wr, 1000);
            } else {
                as_mono_to_stereo(pcm, samples);
                i2s_channel_write(s_tx, pcm, (size_t)samples * 4, &wr, 1000);
            }
        }
        if (off > 0) {
            have -= off;
            if (have > 0) {
                memmove(in, in + off, (size_t)have);
            }
        } else if (have >= IN_CAP) {
            /* 프레임을 못 찾음: 앞 절반 버려 재동기화 */
            have = IN_CAP / 2;
            memmove(in, in + IN_CAP / 2, (size_t)have);
        }
    }
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
out:
    if (in) {
        heap_caps_free(in);
    }
    if (fail) {
        set_state(AUDIO_STREAM_ERROR, fail);
    } else if (s_run) {
        /* the task ended without audio_stream_stop() asking: the stream
           itself ended (played fine -> idle) or never connected (-> error) */
        if (s_state == AUDIO_STREAM_PLAYING) {
            set_state(AUDIO_STREAM_IDLE, NULL);
        } else if (s_state == AUDIO_STREAM_CONNECTING) {
            set_state(AUDIO_STREAM_ERROR, "stream error");
        }
    }
    s_task = NULL;
    s_run = false;
    vTaskDelete(NULL);
}

esp_err_t audio_stream_play(const char *url)
{
    if (!url || !url[0]) {
        set_state(AUDIO_STREAM_ERROR, "empty url");
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_tx) {
        config_load();
        if (!audio_i2s_pins_ready(s_cfg_bclk, s_cfg_lrc, s_cfg_dout)) {
            /* default (-1): no I2S peripheral is touched at all */
            snprintf(s_err, sizeof(s_err),
                     "I2S DAC not configured (pins -1)");
            s_state = AUDIO_STREAM_OFF;
            return ESP_ERR_INVALID_STATE;
        }
        esp_err_t se = audio_stream_setup(s_cfg_bclk, s_cfg_lrc, s_cfg_dout,
                                          -1, OUT_RATE);
        if (se != ESP_OK) {
            return se;
        }
    }
    audio_stream_stop();
    vTaskDelay(pdMS_TO_TICKS(30));
    snprintf(s_url, sizeof(s_url), "%s", url);
    s_run = true;
    set_state(AUDIO_STREAM_CONNECTING, NULL);
    BaseType_t r = xTaskCreatePinnedToCore(stream_task, "astream",
                                           STREAM_STACK, NULL, 5, &s_task, 0);
    if (r != pdPASS) {
        s_run = false;
        s_task = NULL;
        set_state(AUDIO_STREAM_ERROR, "stream task create failed");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void audio_stream_stop(void)
{
    s_run = false;
    for (int i = 0; i < 100 && s_task; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    /* explicit stop clears a previous error and settles to idle/off */
    set_state(s_tx ? AUDIO_STREAM_IDLE : AUDIO_STREAM_OFF, NULL);
}

void audio_stream_release(void)
{
    audio_stream_stop();
    if (s_tx) {
        i2s_channel_disable(s_tx);
        i2s_del_channel(s_tx);
        s_tx = NULL;
    }
    s_open_bclk = s_open_lrc = s_open_dout = AUDIO_I2S_PIN_OFF;
    s_vol = 100;
    set_state(AUDIO_STREAM_OFF, NULL);
}

void audio_stream_set_volume(int pct)
{
    s_vol = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
}

bool audio_stream_active(void)
{
    return s_task != NULL && s_run;
}

bool audio_stream_i2s_open(void)
{
    return s_tx != NULL;
}

/* True when the pin belongs to the optional I2S TX path: either configured
   (NVS pins, reserved for the DAC) or currently opened. Used by the RF
   tone / I2S mic setup to refuse conflicting pins. */
bool audio_stream_pin_busy(int pin)
{
    if (pin < 0) {
        return false;
    }
    config_load();
    if (s_cfg_bclk >= 0 && (pin == s_cfg_bclk || pin == s_cfg_lrc ||
                            pin == s_cfg_dout)) {
        return true;
    }
    if (s_tx && (pin == s_open_bclk || pin == s_open_lrc ||
                 pin == s_open_dout)) {
        return true;
    }
    return false;
}
