/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Internet audio (web radio) engine: HTTP(S) MP3 stream -> minimp3 -> I2S DAC.
 *
 * FoxClover 2.2.12: the external I2S DAC is OPTIONAL and OFF by default.
 * Pins live in NVS (i2sbclk / i2slrc / i2sdout, all -1 = disabled); no I2S
 * peripheral, no task and no DMA RAM exist until valid pins are configured
 * and an add-on calls audio_stream_play().  Hardware playback is NOT
 * physically verified on a stock ATS-Mini (SI4732 analog audio).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AUDIO_STREAM_OFF = 0,      /* no I2S open / optional DAC disabled */
    AUDIO_STREAM_IDLE,         /* I2S ready, nothing playing */
    AUDIO_STREAM_CONNECTING,   /* play requested, stream task connecting */
    AUDIO_STREAM_PLAYING,      /* HTTP stream decoding to the I2S DAC */
    AUDIO_STREAM_ERROR,        /* last attempt failed (see last error) */
} audio_stream_state_t;

/* Optional I2S DAC configuration (NVS-backed, default -1 / disabled). */
void audio_stream_config_get(int *bclk, int *lrc, int *dout);
/* Validates + stores the three pins (-1,-1,-1 disables). Returns false with
   a short reason in err when the pins are invalid or collide. */
bool audio_stream_configure(int bclk, int lrc, int dout, char *err, size_t n);

/* I2S TX 초기화. mclk < 0 이면 MCLK 없음. rate 는 초기 샘플레이트(예 44100). */
esp_err_t audio_stream_setup(int bclk, int lrck, int din, int mclk, int rate);

/* URL(HTTP/HTTPS, ICECAST 포함) 재생 시작. 재생 태스크를 띄운다.
   I2S 가 아직 열리지 않았으면 저장된 핀 설정으로 연다(설정이 없으면
   ESP_ERR_INVALID_STATE, audio_stream_last_error() 참고). */
esp_err_t audio_stream_play(const char *url);

void audio_stream_stop(void);
void audio_stream_release(void);         /* 정지 + I2S 해제 (애드온 종료 시) */
void audio_stream_set_volume(int pct);   /* 0..100 */
bool audio_stream_active(void);
/* 2.2.13: I2S TX pin/channel state for RF-tone / mic conflict checks. */
bool audio_stream_i2s_open(void);
bool audio_stream_pin_busy(int pin);

const char *audio_stream_state_name(void);   /* off|idle|connecting|playing|error */
const char *audio_stream_last_error(void);   /* "" or short reason */

#ifdef __cplusplus
}
#endif
