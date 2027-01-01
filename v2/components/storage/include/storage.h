/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 *
 * NVS 기반 설정/프리셋 영구 저장.
 *
 * v1(0x4D523031) → v2(0x4D523032) 자동 마이그레이션.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STORAGE_MAGIC_V1  0x4D523031  /* 'MR01' */
#define STORAGE_MAGIC_V2  0x4D523032  /* 'MR02' */
#define STORAGE_MAGIC     0x4D523033  /* 'MR03' */
/* FoxClover 2.2.0: own NVS namespace (9 chars <= 15). The old "miniradio"
   namespace is left untouched and only copied when the user answers YES to
   the Setup import prompt (so a miniradio-last dual-boot stays safe). */
#define STORAGE_NS        "foxclover"
#define STORAGE_NS_LEGACY "miniradio"

#define STORAGE_PRESET_SLOTS 99
#define STORAGE_ATS_SLOTS    99
#define STORAGE_BAND_MEM     16

typedef struct {
    uint32_t magic;
    uint32_t freq_hz;      /* 마지막 주파수 */
    uint8_t  band_index;   /* band_table 인덱스 */
    uint8_t  mode;         /* radio_mode_t */
    uint8_t  volume;       /* 0–63 */
    uint8_t  brightness;   /* 백라이트 0–100 */
    uint8_t  flags;        /* bit0 RDS, bit1 스테레오 강제, bit2 스켈치 */
    uint8_t  deemphasis;   /* 0=50us, 1=75us */
    uint8_t  sleep_min;    /* 0=off, 그 외 분 */
    uint8_t  bw[3];        /* FM/AM/SSB 대역폭 코드 */
    int8_t   step_idx[3];  /* FM/AM/SSB 스텝 인덱스, -1=대역 기본 */
    int16_t  bfo_hz;       /* SSB BFO 오프셋 */
    uint32_t band_freq[STORAGE_BAND_MEM]; /* 밴드별 마지막 주파수 */
    uint16_t band_valid;   /* 밴드별 유효 비트마스크 */
    uint8_t  reserved[2];
} storage_settings_t;

/* v2 구조체 (마이그레이션 전용) */
typedef struct {
    uint32_t magic;
    uint32_t freq_hz;
    uint8_t  band_index;
    uint8_t  mode;
    uint8_t  volume;
    uint8_t  brightness;
    uint8_t  flags;
    uint8_t  deemphasis;
    uint8_t  sleep_min;
    uint8_t  bw[3];
    int8_t   step_idx[3];
    int16_t  bfo_hz;
    uint8_t  reserved[6];
} storage_settings_v2_t;

typedef struct {
    uint32_t freq_hz;
    uint8_t  band;
    uint8_t  mode;
    uint8_t  reserved[2];
} preset_entry_t;

typedef struct {
    uint8_t        count;
    preset_entry_t slot[STORAGE_PRESET_SLOTS];
} preset_bank_t;

typedef struct {
    uint8_t        count;
    preset_entry_t slot[STORAGE_ATS_SLOTS];
} ats_bank_t;

/* 즐겨찾기 표시 이름 (별도 NVS 키 → 프리셋 blob 구조는 그대로 유지) */
#define STORAGE_MAGIC_NAMES 0x4D524E31  /* 'MRN1' */
#define STORAGE_NAME_LEN    16
typedef struct {
    uint32_t magic;
    char     name[STORAGE_PRESET_SLOTS][STORAGE_NAME_LEN];
} storage_names_t;

/* 확장 수신 설정 (별도 NVS 키) */
#define STORAGE_MAGIC_EXT 0x4D525832  /* 'MRX2' */

typedef struct {
    uint32_t magic;
    uint8_t  agc_on;         /* 0/1 */
    uint8_t  soft_mute;      /* AM/SSB 소프트뮤트 감쇠 dB */
    uint8_t  avc_gain;       /* AVC 최대 이득 0–63 */
    uint8_t  squelch_on;     /* 0/1 */
    uint8_t  squelch_type[4];/* FM/AM/LSB/USB: 0=RSSI, 1=SNR */
    uint8_t  squelch_thr[4]; /* FM/AM/LSB/USB 임계값 */
    uint8_t  wifi_mode;      /* 0=OFF, 1=AP, 2=STA */
    uint8_t  reserved[1];
    int16_t  utc_min;        /* UTC 오프셋(분) */
    uint8_t  batt_view;      /* 0=아이콘,1=전압,2=%,3=%+아이콘,4=전압+아이콘 */
    uint8_t  screen_off;     /* 자동 화면 꺼짐(초), 0=off */
    uint8_t  unit_mode;      /* 0=MHz, 1=kHz */
    uint8_t  reserved2[1];
    char     wifi_ssid[33];
    char     wifi_pass[65];
} storage_ext_t;

/* 스플래시 개인화 설정 (별도 NVS 키) */
#define STORAGE_MAGIC_SPLASH 0x53504C48  /* 'SPLH' */
typedef struct {
    uint32_t magic;
    uint8_t  on;      /* 0/1 */
    uint8_t  mode;    /* 0=callsign, 1=welcome */
    char     callsign[24];
    char     welcome[48];
} storage_splash_t;

/* 퀵 메뉴 구성 (별도 NVS 키) */
#define STORAGE_MAGIC_QUICK 0x51554943  /* 'QUIC' */
typedef struct {
    uint32_t magic;
    uint16_t mask;    /* QA_* 비트마스크 */
} storage_quick_t;

/* FoxClover 2.2.5: 저장된 날씨 위치 목록 (새 NVS 키 "wxlist").
   기존 "wxloc"(weather_location) 키는 그대로 둔다. */
#define STORAGE_MAGIC_WXLIST 0x57584C31 /* 'WXL1' */
#define STORAGE_WX_LOC_MAX   10
typedef struct {
    char name[24];    /* 표시 이름 (도시/라벨) */
    char loc[48];     /* 도시 이름 또는 "lat,lon" (weather_location 형식) */
} storage_wx_loc_t;
typedef struct {
    uint32_t magic;
    uint8_t  count;
    uint8_t  pad[3];
    storage_wx_loc_t item[STORAGE_WX_LOC_MAX];
} storage_wxlist_t;

/* 밴드별 스텝 인덱스 (별도 NVS 키, -1 = 대역 기본) — 구버전 */
#define STORAGE_MAGIC_BSTEP 0x4D425331  /* 'MBS1' */
typedef struct {
    uint32_t magic;
    int8_t   step_idx[STORAGE_BAND_MEM];
} storage_bandstep_t;

/* 밴드별 상태 기억 (별도 NVS 키, v2): 주파수·모드·스텝.
   주파수는 settings.band_freq 에도 있지만 여기서 한 번에 저장한다. */
#define STORAGE_MAGIC_BMEM  0x4D424D32  /* 'MBM2' */
typedef struct {
    uint32_t magic;
    int8_t   step_idx[STORAGE_BAND_MEM];  /* -1 = 대역 기본 */
    uint8_t  mode[STORAGE_BAND_MEM];      /* radio_mode_t (valid 비트일 때) */
    uint16_t mode_valid;                  /* 밴드별 모드 유효 비트마스크 */
} storage_bandmem_t;

/* 모드별 신호 설정 기억 (별도 NVS 키, v1): FM=0, AM=1, LSB=2, USB=3
   BW · AGC · RF Gain · SoftMute · AVC · Squelch · BFO · Hi-Cut */
#define STORAGE_MAGIC_MODEMEM 0x4D4D4D31  /* 'MMM1' */
typedef struct {
    uint8_t  valid;
    uint8_t  bw;            /* 대역폭 코드 */
    int8_t   agc;           /* -1 = AUTO, 0..N = 고정 인덱스 */
    uint8_t  rfgain;        /* 0 = AUTO */
    uint8_t  softmute;      /* FM 0..31 dB / AM·SSB 0..63 */
    uint8_t  avc;           /* 0..90 */
    uint8_t  squelch_on;
    uint8_t  squelch_type;  /* 0=RSSI, 1=SNR */
    uint8_t  squelch_thr;   /* 0..100 */
    int16_t  bfo;           /* Hz */
    uint8_t  hicut;         /* FM Hi-Cut 0..6 */
    uint8_t  reserved[2];
} storage_mode_mem_t;
typedef struct {
    uint32_t magic;
    storage_mode_mem_t slot[4];
} storage_modemem_t;

/* v1 구조체 (마이그레이션 전용) */
typedef struct {
    uint32_t magic;
    uint32_t freq_hz;
    uint8_t  band_index;
    uint8_t  mode;
    uint8_t  volume;
    uint8_t  bandwidth;
    uint8_t  brightness;
    uint8_t  agc_enable;
    int16_t  bfo_hz;
    uint8_t  reserved[6];
} storage_settings_v1_t;

/** @brief NVS 초기화 (필요 시 파티션 삭제 후 재초기화 포함) */
esp_err_t storage_init(void);

/** @brief 설정 로드 (없거나 손상 시 기본값, v1 자동 변환) */
esp_err_t storage_load_settings(storage_settings_t *out);

/** @brief 설정 저장 */
esp_err_t storage_save_settings(const storage_settings_t *settings);

/** @brief 기본값으로 초기화 */
void storage_settings_defaults(storage_settings_t *out);

/** @brief 프리셋 뱅크 로드 (없으면 count=0) */
esp_err_t storage_load_presets(preset_bank_t *out);

/** @brief 프리셋 뱅크 저장 */
esp_err_t storage_save_presets(const preset_bank_t *bank);

/** @brief ATS 결과 뱅크 로드 */
esp_err_t storage_load_ats(ats_bank_t *out);

/** @brief ATS 결과 뱅크 저장 */
esp_err_t storage_save_ats(const ats_bank_t *bank);

/** @brief 즐겨찾기 이름 로드 (없으면 전부 빈 문자열) */
esp_err_t storage_load_names(storage_names_t *out);

/** @brief 즐겨찾기 이름 저장 */
esp_err_t storage_save_names(const storage_names_t *names);

/** @brief 확장 설정 기본값 */
void storage_ext_defaults(storage_ext_t *out);

/** @brief 확장 설정 로드 (없으면 기본값) */
esp_err_t storage_load_ext(storage_ext_t *out);

/** @brief 확장 설정 저장 */
esp_err_t storage_save_ext(const storage_ext_t *ext);

/** @brief 스플래시 설정 로드 (없으면 기본값) */
esp_err_t storage_load_splash(storage_splash_t *out);
/** @brief 스플래시 설정 저장 */
esp_err_t storage_save_splash(const storage_splash_t *in);
esp_err_t storage_load_quick(storage_quick_t *out);
esp_err_t storage_save_quick(const storage_quick_t *in);
esp_err_t storage_load_wxlist(storage_wxlist_t *out);
esp_err_t storage_save_wxlist(const storage_wxlist_t *in);

/** @brief 밴드별 스텝 인덱스 로드 (없으면 전부 -1) */
esp_err_t storage_load_bandstep(storage_bandstep_t *out);

/** @brief 밴드별 스텝 인덱스 저장 */
esp_err_t storage_save_bandstep(const storage_bandstep_t *in);

/** @brief 밴드별 상태(주파수 외 모드·스텝) 로드 — 없으면 magic 만 맞춘 빈 구조 */
esp_err_t storage_load_bandmem(storage_bandmem_t *out);
esp_err_t storage_save_bandmem(const storage_bandmem_t *in);

/** @brief 모드별 신호 설정 로드/저장 */
esp_err_t storage_load_modemem(storage_modemem_t *out);
esp_err_t storage_save_modemem(const storage_modemem_t *in);
esp_err_t storage_load_web_auth(char *user, size_t un, char *pass, size_t pn);
esp_err_t storage_save_web_auth(const char *user, const char *pass);
esp_err_t storage_load_web_auth_on(bool *on);
esp_err_t storage_save_web_auth_on(bool on);
esp_err_t storage_load_clock(int64_t *epoch);
esp_err_t storage_save_clock(int64_t epoch);
esp_err_t storage_load_batt_cal(int16_t *offset_mv);
esp_err_t storage_save_batt_cal(int16_t offset_mv);
esp_err_t storage_load_setup_done(bool *done);
esp_err_t storage_save_setup_done(bool done);

/** @brief FM RF LNA 이득 로드/저장 (0=AUTO, 1..27 = LNA 인덱스+1) */
esp_err_t storage_load_rf_gain(uint8_t *out);
esp_err_t storage_save_rf_gain(uint8_t value);

/** @brief FM 소프트 뮤트 최대 감쇠 로드/저장 (0..31 dB, 없으면 ESP_ERR_NOT_FOUND) */
esp_err_t storage_load_fm_sm(uint8_t *out);
esp_err_t storage_save_fm_sm(uint8_t value);

/** @brief FM Hi-Cut 단계 로드/저장 (0=Off, 1..6 = 2k..11k) */
esp_err_t storage_load_hicut(uint8_t *out);
esp_err_t storage_save_hicut(uint8_t value);

/** @brief 디코더 옵션 (bit0 Auto Wi-Fi Off, bit1 Auto-save) */
esp_err_t storage_load_decode_opts(uint8_t *out);
esp_err_t storage_save_decode_opts(uint8_t value);

/** @brief 날씨 지역 문자열 로드 */
esp_err_t storage_load_weather_location(char *out, size_t n);
/** @brief 날씨 지역 문자열 저장 */
esp_err_t storage_save_weather_location(const char *location);

/** @brief FoxClover 2.2.12 — optional external I2S DAC pins (NVS "i2sbclk" /
 *  "i2slrc" / "i2sdout"). Defaults to -1 (-1 = disabled). */
esp_err_t storage_load_i2s_pins(int *bclk, int *lrc, int *dout);
esp_err_t storage_save_i2s_pins(int bclk, int lrc, int dout);

/** @brief NVS 전체 삭제 (공장 초기화) */
esp_err_t storage_factory_reset(void);

/** @brief 현재(foxclover) 네임스페이스에 유효한 저장 데이터(설정/셋업)가 있는가 */
bool storage_has_saved_data(void);
/** @brief 옛 "miniradio" 네임스페이스에 유효한 저장 데이터가 남아 있는가 */
bool storage_legacy_has_data(void);
/** @brief 옛 "miniradio" 키/블롭을 모두 "foxclover" 로 복사 (원본은 지우지 않음) */
esp_err_t storage_import_legacy(void);

#ifdef __cplusplus
}
#endif
