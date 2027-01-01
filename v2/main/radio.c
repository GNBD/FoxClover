/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Radio tuning, DSP, seek, ATS and periodic signal polling.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "driver/i2c_master.h"
#include "si4732.h"
#include "si4732_patch.h"
#include "band.h"
#include "display.h"
#include "audio.h"
#include "battery.h"
#include "rds.h"
#include "app.h"
#include "addons.h"

static const char *TAG = "radio";

/* RSQ EMA 상태: rsq_poll 과 부팅 사전 샘플(rsq_prefill_boot)이 함께 쓴다. */
static float s_ema_rssi = -1.0f;
static float s_ema_snr = -1.0f;

/* AMPLFLT: AM power-line noise rejection filter (AM_CHANNEL_FILTER bit8).
   ATS-mini enables it for AM; kept runtime-switchable for A/B tests. */
static bool s_am_line_filter = true;

/* ------------------------------------------------------------ FM Hi-Cut */
static uint8_t s_fm_hicut;   /* 0=Off, 1..6 = 2/4/6/7/9/11 kHz */

static const uint16_t HICUT_HZ[7] = {0, 2000, 4000, 6000, 7000, 9000, 11000};

void radio_hicut_load(void)
{
    uint8_t v = 0;
    if (storage_load_hicut(&v) == ESP_OK && v <= 6) {
        s_fm_hicut = v;
    }
}

int radio_hicut(void)
{
    return (int)s_fm_hicut;
}

void radio_hicut_apply(void)
{
    if (!s_powered || s_radio.func != SI4732_FUNC_FM) {
        return;
    }
    uint16_t hz = HICUT_HZ[s_fm_hicut <= 6 ? s_fm_hicut : 0];
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_CUTOFF_FREQ, hz);
    if (hz == 0) {
        return;
    }
    /* 컷오프 주변을 부드럽게: 블렌드 시작/끝과 임계값 (AN332 권장값) */
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_BLEND_START, 0x0000);
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_BLEND_END, hz);
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_HIGH_CUT_THRESHOLD,
                        0x0000);
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_MID_CUT_THRESHOLD,
                        0x0000);
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_LOW_CUT_THRESHOLD,
                        0x0000);
    si4732_set_property(&s_radio, SI4732_PROP_FM_HICUT_MUTE_THRESHOLD,
                        0x0000);
}

void radio_set_hicut(int stage)
{
    if (stage < 0) {
        stage = 0;
    }
    if (stage > 6) {
        stage = 6;
    }
    s_fm_hicut = (uint8_t)stage;
    storage_save_hicut(s_fm_hicut);
    radio_hicut_apply();
}

bool radio_am_line_filter(void)
{
    return s_am_line_filter;
}

esp_err_t radio_set_am_line_filter(bool on)
{
    s_am_line_filter = on;
    if (!s_radio_ok || s_ui.mode != RADIO_MODE_AM) {
        return ESP_OK;
    }
    return si4732_set_am_bandwidth(&s_radio,
                                   (si4732_am_bandwidth_t)s_bw[1],
                                   s_am_line_filter);
}

/* NB (noise blanker) — Si474x 전용 추정, probe로 수용 여부 확인.
   UI 메뉴 없이 web 토글로만 조작 (연구용). */
static bool s_am_nb = false;
static int  s_nb_probe = -1;   /* -1 = 미실행, 0 = 미지원, 1 = 지원 */

bool radio_am_nb(void)
{
    return s_am_nb;
}

int radio_nb_probe_result(void)
{
    return s_nb_probe;
}

esp_err_t radio_set_am_nb(bool on)
{
    s_am_nb = on;
    if (!s_radio_ok || s_ui.mode == RADIO_MODE_FM) {
        return ESP_OK;
    }
    if (on) {
        /* PU2CLR 기본값: rate 64, interval 55 µs, iir 300 Hz */
        return si4732_set_am_noise_blank(&s_radio, 64, 55, 300);
    }
    /* OFF: 블랭킹 레이트 0 = 공백 없음 (기본 복원에 준함) */
    return si4732_set_am_noise_blank(&s_radio, 0, 55, 300);
}

/* 쓰기-읽기 probe. AM 컴포넌트 활성 상태에서만 의미가 있다. */
esp_err_t radio_nb_probe(void)
{
    if (!s_radio_ok || s_ui.mode == RADIO_MODE_FM) {
        return ESP_ERR_INVALID_STATE;
    }
    bool ok = false;
    esp_err_t err = si4732_am_nb_probe(&s_radio, &ok);
    if (err != ESP_OK) {
        s_nb_probe = -1;
        return err;
    }
    s_nb_probe = ok ? 1 : 0;
    return ESP_OK;
}

static si4732_sideband_t radio_sideband(void)
{
    switch (s_ui.mode) {
    case RADIO_MODE_LSB:
        return SI4732_SSB_LSB;
    case RADIO_MODE_USB:
        return SI4732_SSB_USB;
    default:
        return SI4732_SSB_OFF;
    }
}

int16_t radio_bfo_value(void)
{
    int16_t bfo = (int16_t)s_bfo;
    if (!band_is_ssb(s_ui.mode)) {
        return bfo;
    }
    uint32_t base = ((s_ui.freq_hz + 500u) / 1000u) * 1000u;
    int16_t fine = (int16_t)((int32_t)s_ui.freq_hz - (int32_t)base);
    /* BFO = tuned - requested frequency. Use the same sign for LSB and USB
       (matches the ats-mini reference implementation). */
    bfo -= fine;
    return bfo;
}

static uint32_t s_seek_started;
static uint32_t s_ats_timeout_ms;
static uint32_t s_ats_draw_ms;

#define SEEK_RSSI_MIN 4
#define SEEK_SNR_MIN  1
#define SEEK_FM_RSSI_MIN 5
#define SEEK_FM_SNR_MIN  2
#define SEEK_AM_RSSI_MIN 10
#define SEEK_AM_SNR_MIN  3
#define SEEK_HW_TIMEOUT_MS     15000   /* abort a stuck hardware seek */
#define SEEK_STALL_MS          10000   /* no frequency movement -> stuck */
#define SEEK_STATUS_RETRY       3
static bool s_ssb_prepare_failed;

static void scan_draw_radio(void)
{
    if (s_hmi != HMI_TUNE && s_hmi != HMI_SEEK) {
        return;
    }
    ui_draw_all(&s_ui);
}

static void scan_rsq_show(const si4732_rsq_t *r, bool redraw)
{
    s_ui.rsq = *r;
    s_ui.have_rsq = true;
    s_ui.stereo = r->stereo;
    if (redraw) {
        scan_draw_radio();
    }
}

/* --------------------------------------------------------- RX 프로파일
 *
 * AN332 Rev 1.0 의 기본값은 "방송국 사이를 조용하게" 쪽으로 맞춰져 있다.
 * 이 기기는 DX(약신호) 수신이 우선이므로, 약신호가 소프트 뮤트로 사라지지
 * 않도록 소프트 뮤트 곡선만 낮춘다.
 *
 *   FM_SOFT_MUTE_MAX_ATTENUATION  0x1302  사용자 설정(s_fm_softmute, 기본 16 dB)
 *   FM_SOFT_MUTE_SNR_THRESHOLD    0x1303   4 ->  3 dB
 *   AM_SOFT_MUTE_SNR_THRESHOLD    0x3303   8 ->  4 dB  (AM/SSB 공용)
 *
 * 칩 기본값(SNR 0 dB 에서 최대 감쇠, slope 2 dB/dB)에서
 * FM 은 8 dB -> 6 dB, AM 은 (사용자 감쇠 4 dB 기준) 8..4 dB -> 4 dB 가 되어
 * 약신호가 더 크게 들린다. 변경 전/후 값을 로그로 남긴다.
 */
typedef struct {
    uint16_t    prop;
    uint16_t    value;
    const char *name;
} rx_prop_t;

static rx_prop_t s_rx_fm[] = {
    /* 최대 감쇠는 Audio ▸ Soft mute 설정(s_fm_softmute)으로 적용 직전에
       채운다. SNR 임계값만 DX 프로파일 고정값이다. */
    { SI4732_PROP_FM_SOFT_MUTE_MAX_ATTENUATION, 0, "FM_SM_ATTN" },
    { SI4732_PROP_FM_SOFT_MUTE_SNR_THRESHOLD,    3, "FM_SM_SNR"  },
};

static const rx_prop_t s_rx_am[] = {
    { SI4732_PROP_AM_SOFT_MUTE_SNR_THRESHOLD,    4, "AM_SM_SNR"  },
};

/* FM 스테레오/모노 블렌드 임계값은 청감 판단이 필요해 건드리지 않고,
 * 지금 칩에 들어 있는 값을 로그로 남긴다 (실기에서 튜닝할 때의 기준). */
static void rx_log_fm_blend(void)
{
    static const struct {
        uint16_t prop;
        const char *name;
    } blend[] = {
        { 0x1800, "BLEND_RSSI_ST" },
        { 0x1801, "BLEND_RSSI_MO" },
        { 0x1804, "BLEND_SNR_ST"  },
        { 0x1805, "BLEND_SNR_MO"  },
    };
    for (size_t i = 0; i < sizeof(blend) / sizeof(blend[0]); ++i) {
        uint16_t v = 0;
        if (si4732_get_property(&s_radio, blend[i].prop, &v) == ESP_OK) {
            ESP_LOGI(TAG, "rx fm %s 0x%04X = %d", blend[i].name,
                     (unsigned)blend[i].prop, (int)v);
        }
    }
}

static void rx_profile_apply(const char *tag, const rx_prop_t *tab, int n)
{
    for (int i = 0; i < n; ++i) {
        uint16_t before = 0;
        uint16_t after = 0;
        bool have = si4732_get_property(&s_radio, tab[i].prop, &before) == ESP_OK;
        esp_err_t err = si4732_set_property(&s_radio, tab[i].prop, tab[i].value);
        bool ok = si4732_get_property(&s_radio, tab[i].prop, &after) == ESP_OK;
        ESP_LOGI(TAG, "rx %s %s 0x%04X %d->%d (now %d, %s)",
                 tag, tab[i].name, (unsigned)tab[i].prop,
                 (int)before, (int)tab[i].value,
                 have && ok ? (int)after : -1, esp_err_to_name(err));
        if (ok && after != tab[i].value) {
            ESP_LOGW(TAG, "rx %s %s not accepted", tag, tab[i].name);
        }
    }
}

/* 모드가 확정된 뒤(파워업/패치 로딩 후) 적용한다. */
static void radio_rx_profile_apply(void)
{
    if (!s_radio_ok) {
        return;
    }
    if (s_radio.func == SI4732_FUNC_FM) {
        s_rx_fm[0].value = s_fm_softmute;
        rx_profile_apply("fm", s_rx_fm,
                         (int)(sizeof(s_rx_fm) / sizeof(s_rx_fm[0])));
        rx_log_fm_blend();
    } else {
        rx_profile_apply("am", s_rx_am,
                         (int)(sizeof(s_rx_am) / sizeof(s_rx_am[0])));
    }
}

esp_err_t radio_ensure_mode(void)
{    if (!s_radio_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    radio_mode_t mode = s_ui.mode;
    bool want_ssb = band_is_ssb(mode);
    bool patch_ok = (si4732_ssb_patch_size > 0);
    s_ui.patch_missing = want_ssb && !patch_ok;

    if (want_ssb && patch_ok) {
        if (s_powered && s_radio.func != SI4732_FUNC_AM) {
            si4732_power_down(&s_radio);
            s_powered = false;
            s_ssb_prepared = false;
        }
        if (!s_powered) {
            ESP_RETURN_ON_ERROR(si4732_power_up(&s_radio, SI4732_FUNC_AM), TAG, "pw");
            s_powered = true;
            s_ssb_prepared = false;
            s_ssb_prepare_failed = false;
            radio_set_volume();
        }
        if (!s_ssb_prepared && !s_ssb_prepare_failed) {
            ui_draw_loading("SSB LOADING");
            esp_err_t err = si4732_ssb_prepare(&s_radio,
                                               (si4732_ssb_bandwidth_t)s_bw[2]);
            if (err == ESP_OK) {
                s_ssb_prepared = true;
                s_powered = true;
                radio_set_volume();
            } else {
                ESP_LOGW(TAG, "SSB prep failed (%s) - fallback AM", esp_err_to_name(err));
                s_ssb_prepare_failed = true;
                s_ui.patch_missing = true;
                si4732_power_down(&s_radio);
                ESP_RETURN_ON_ERROR(si4732_power_up(&s_radio, SI4732_FUNC_AM),
                                    TAG, "pw");
                s_powered = true;
                radio_set_volume();
            }
            ui_draw_radio_freq(&s_ui);
        }
        /* SSB bandwidth is controlled by SSB_MODE.AUDIOBW; AM_CHANNEL_FILTER
           is an AM-only control (AN332). */
        si4732_set_ssb_mode(&s_radio, (si4732_ssb_bandwidth_t)s_bw[2],
                            true, false, true);
        si4732_set_bfo(&s_radio, radio_bfo_value());
        si4732_set_gpo1(&s_radio, true);
        radio_rx_profile_apply();
        dsp_apply();
        return ESP_OK;
    }

    si4732_func_t func = (mode == RADIO_MODE_FM) ? SI4732_FUNC_FM : SI4732_FUNC_AM;
    if (s_ssb_prepared && !want_ssb) {
        /* SSB 준비 상태에서 일반 AM/FM으로 전환할 때 프로세스 정리 */
        si4732_power_down(&s_radio);
        s_powered = false;
        s_ssb_prepared = false;
    }
    if (s_powered && s_radio.func != func) {
        si4732_power_down(&s_radio);
        s_powered = false;
    }
    if (!s_powered) {
        ESP_RETURN_ON_ERROR(si4732_power_up(&s_radio, func), TAG, "pw");
        s_powered = true;
        s_ssb_prepared = false;
        radio_set_volume();
        if (func == SI4732_FUNC_FM) {
            si4732_disable_fm_debug(&s_radio);
            si4732_set_deemphasis(&s_radio, s_deemph_75);
            si4732_set_stereo(&s_radio, s_stereo_force);
            si4732_rds_enable(&s_radio, s_rds_on);
        }
    }
    if (func == SI4732_FUNC_FM) {
        si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
        radio_hicut_apply();
    } else {
        si4732_set_am_bandwidth(&s_radio, (si4732_am_bandwidth_t)s_bw[1],
                                s_am_line_filter);
    }
    si4732_set_gpo1(&s_radio, func == SI4732_FUNC_AM);
    radio_rx_profile_apply();
    dsp_apply();
    return ESP_OK;
}

/* Match the displayed frequency to the chip's tune resolution
   (FM 10 kHz, AM 1 kHz). SSB keeps the fine frequency; BFO handles it. */
static uint32_t radio_round_tuned_freq(uint32_t freq_hz)
{
    if (s_ui.mode == RADIO_MODE_FM) {
        return ((freq_hz + 5000u) / 10000u) * 10000u;
    }
    if (!band_is_ssb(s_ui.mode)) {
        return ((freq_hz + 500u) / 1000u) * 1000u;
    }
    return freq_hz;
}

/* FM tune wrapper: a new station invalidates RDS data, and the fixed RF
   gain (FM_AGC_OVERRIDE) must be re-applied after every tune. */
static esp_err_t radio_fm_tune(uint32_t freq_hz)
{
    freq_hz = radio_round_tuned_freq(freq_hz);
    esp_err_t err = si4732_fm_tune(&s_radio, freq_hz);
    if (err == ESP_OK) {
        s_ui.freq_hz = freq_hz;
        rds_parser_reset(&s_rds);
        /* AUTO is the chip default; only a fixed AGC needs re-applying. */
        if (s_agc_idx >= 0) {
            agc_apply();
        }
    }
    return err;
}

/* Fast tune for ATS/spectrum scans: no settle delay, caller waits. */
static esp_err_t radio_tune_fast(uint32_t freq_hz)
{
    if (s_ui.mode == RADIO_MODE_FM) {
        return si4732_fm_tune_fast(&s_radio, freq_hz);
    }
    return si4732_am_tune_fast(&s_radio, freq_hz, SI4732_SSB_OFF);
}

esp_err_t radio_tune(void)
{
    if (!s_radio_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err;
    if (s_ui.mode == RADIO_MODE_FM) {
        err = radio_fm_tune(s_ui.freq_hz);
    } else {
        si4732_sideband_t sb = SI4732_SSB_OFF;
        if (band_is_ssb(s_ui.mode) && !s_ui.patch_missing) {
            sb = radio_sideband();
        }
        s_ui.freq_hz = radio_round_tuned_freq(s_ui.freq_hz);
        err = si4732_am_tune(&s_radio, s_ui.freq_hz, sb);
        if (err == ESP_OK && band_is_ssb(s_ui.mode) && !s_ui.patch_missing) {
            si4732_set_bfo(&s_radio, radio_bfo_value());
            /* The SSB patch may drop AGC/AVC state after a tune command,
               so re-apply the user settings here (not only on mode entry). */
            agc_apply();
            si4732_set_am_avc_max_gain(&s_radio, s_avc);
        }
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "tune failed (%s), I2C recovery", esp_err_to_name(err));
        if (si4732_bus_reset(&s_radio) == ESP_OK) {
            s_powered = false;
            s_ssb_prepared = false;
            if (radio_ensure_mode() == ESP_OK) {
                err = (s_ui.mode == RADIO_MODE_FM)
                      ? radio_fm_tune(s_ui.freq_hz)
                      : si4732_am_tune(&s_radio, s_ui.freq_hz,
                                       (band_is_ssb(s_ui.mode) && !s_ui.patch_missing)
                                       ? radio_sideband()
                                       : SI4732_SSB_OFF);
            }
        }
    }
    return err;
}

esp_err_t radio_apply(void)
{
    /* VHF(FM)로 전환할 때 SSB 로딩과 같은 모달 표시 */
    if (s_ui.mode == RADIO_MODE_FM && s_powered &&
        (s_radio.func != SI4732_FUNC_FM || s_ssb_prepared)) {
        ui_draw_loading("VHF LOADING");
        vTaskDelay(pdMS_TO_TICKS(350));
    }
    /* 밴드/모드 전환 시 앰프와 음소거를 먼저 정리 */
    if (s_radio_ok) {
        radio_set_mute(true);
    }
    board_amp(false);

    esp_err_t err = radio_ensure_mode();
    if (err != ESP_OK) {
        board_amp(true);
        return err;
    }
    if (s_radio_ok) {
        radio_set_mute(true);
    }
    err = radio_tune();
    vTaskDelay(pdMS_TO_TICKS(90));
    if (s_radio_ok) {
        /* 스퀠치로 뮤트 중이었다면 밴드/모드 전환 뒤에도 뮤트를 유지한다.
           (특히 애드온 실행 중에는 rsq_poll 이 멈춰 있어 다시 뮤트해 줄 곳이 없다) */
        radio_set_mute(s_squelch_muted);
    }
    board_amp(true);
    return err;
}

void apply_step_snap(void)
{
    uint32_t step = eff_step_hz();
    if (step == 0) {
        return;
    }
    uint32_t snapped = band_snap_freq(s_ui.band_idx, s_ui.freq_hz, step);
    if (snapped != s_ui.freq_hz) {
        s_ui.freq_hz = snapped;
    }
}


/* ------------------------------------------- 모드별 / 밴드별 상태 기억 */

/* 지금 살아 있는 신호 설정을 현재 모드 슬롯에 복사한다. */
void mode_mem_capture_current(void)
{
    int sl = state_mode_slot_of((int)s_ui.mode);
    state_mode_mem_t *m = &s_mode_mem[sl];
    memset(m, 0, sizeof(*m));
    m->valid = 1;
    m->bw = s_bw[mode_slot(s_ui.mode)];
    m->agc = s_agc_idx;
    m->rfgain = s_rfgain;
    m->softmute = (s_ui.mode == RADIO_MODE_FM) ? s_fm_softmute : s_softmute;
    m->avc = s_avc;
    int sq = mode_dsp_slot(s_ui.mode);
    m->squelch_on = s_squelch_on ? 1 : 0;
    m->squelch_type = s_squelch_type[sq];
    m->squelch_thr = s_squelch_thr[sq];
    m->bfo = (int16_t)s_bfo;
    m->hicut = (uint8_t)radio_hicut();
}

/* 저장된 모드 슬롯을 살아 있는 설정으로 불러온다 (읽은 적이 없으면 그대로). */
void mode_mem_apply_slot(int mode)
{
    int sl = state_mode_slot_of(mode);
    state_mode_mem_t m = s_mode_mem[sl];
    if (!state_mode_mem_sanitize(&m, sl)) {
        return;
    }
    radio_mode_t rm = (radio_mode_t)sl;
    s_bw[mode_slot(rm)] = m.bw;
    s_agc_idx = m.agc;
    s_rfgain = m.rfgain;
    if (sl == 0) {
        s_fm_softmute = m.softmute;
    } else {
        s_softmute = m.softmute;
    }
    s_avc = m.avc;
    int sq = mode_dsp_slot(rm);
    s_squelch_on = m.squelch_on != 0;
    s_squelch_type[sq] = m.squelch_type;
    s_squelch_thr[sq] = m.squelch_thr;
    s_bfo = m.bfo;
    radio_set_hicut(m.hicut);
}

/* 모드 전환: 현재 모드 설정을 저장하고 새 모드의 기억값을 불러온다.
   하드웨어 반영은 이어지는 radio_apply()/dsp_apply() 가 한다. */
void radio_switch_mode(radio_mode_t m)
{
    if (m == s_ui.mode) {
        return;
    }
    mode_mem_capture_current();
    s_ui.mode = m;
    mode_mem_apply_slot((int)m);
}

void set_band(int idx)
{
    if (idx < 0 || (size_t)idx >= band_count) {
        return;
    }

    if ((size_t)s_ui.band_idx < 16) {
        s_band_freq[s_ui.band_idx] = s_ui.freq_hz;
        s_band_mem_valid[s_ui.band_idx] = true;
        s_band_mode[s_ui.band_idx] = (uint8_t)s_ui.mode;
        s_band_mode_valid |= (uint16_t)(1u << s_ui.band_idx);
    }

    const band_desc_t *b = &band_table[idx];
    bool band_fm = (b->default_mode == RADIO_MODE_FM);
    bool mem_valid = ((size_t)idx < 16) &&
                     ((s_band_mode_valid & (1u << idx)) != 0);
    int new_mode = state_pick_mode(band_fm, b->ham, mem_valid,
                                   mem_valid ? (int)s_band_mode[idx] : 0,
                                   (int)s_ui.mode, (int)b->default_mode);
    s_ui.band_idx = idx;
    if ((radio_mode_t)new_mode != s_ui.mode) {
        mode_mem_capture_current();
        s_ui.mode = (radio_mode_t)new_mode;
        mode_mem_apply_slot(new_mode);
    }
    uint32_t f = ((size_t)idx < 16 && s_band_mem_valid[idx])
                 ? s_band_freq[idx] : band_table[idx].min_hz;
    s_ui.freq_hz = band_clamp_freq(idx, f);
    sync_step();
    apply_step_snap();
    s_band_freq[idx] = s_ui.freq_hz;
    s_band_mem_valid[idx] = true;
    radio_apply();
    mark_change();
}

/* ------------------------------------------------------------- ?? */

static bool s_seek_hw_active;
static uint32_t s_seek_log_ms;
static uint32_t s_seek_progress_ms;
static uint8_t s_seek_err_count;

static void seek_draw(void)
{
    ui_draw_all(&s_ui);
}

/* FM seek thresholds also define the VALID-channel criterion. Keep the
   AN332 defaults (20 dBuV / 3 dB) during normal listening and use the
   sensitive scan values only while a seek/ATS scan is running. */
static void fm_seek_thresholds(bool scanning)
{
    if (!s_radio_ok || s_radio.func != SI4732_FUNC_FM) {
        return;
    }
    si4732_set_property(&s_radio, SI4732_PROP_FM_SEEK_TUNE_RSSI_THRESHOLD,
                        scanning ? SEEK_FM_RSSI_MIN : 20);
    si4732_set_property(&s_radio, SI4732_PROP_FM_SEEK_TUNE_SNR_THRESHOLD,
                        scanning ? SEEK_FM_SNR_MIN : 3);
}

/* AM seek thresholds also define VALID for AM tuning; restore the
   AN332/ATS-mini defaults (10 dBuV / 3 dB) after a seek. */
static void am_seek_thresholds(bool scanning)
{
    if (!s_radio_ok || s_radio.func != SI4732_FUNC_AM) {
        return;
    }
    si4732_set_property(&s_radio, SI4732_PROP_AM_SEEK_SNR_THRESHOLD,
                        scanning ? SEEK_AM_SNR_MIN : 3);
    si4732_set_property(&s_radio, SI4732_PROP_AM_SEEK_RSSI_THRESHOLD,
                        scanning ? SEEK_AM_RSSI_MIN : 10);
}

static esp_err_t seek_hw_start(bool up)
{
    const band_desc_t *b = &band_table[s_ui.band_idx];
    bool fm = (s_ui.mode == RADIO_MODE_FM);
    uint8_t rssi = fm ? SEEK_FM_RSSI_MIN : SEEK_AM_RSSI_MIN;
    uint8_t snr = fm ? SEEK_FM_SNR_MIN : SEEK_AM_SNR_MIN;
    if (fm) {
        /* Force AUTO bandwidth during the scan: with the narrow 40 kHz
           filter the chip reports SNR 0 and no channel is ever valid. */
        si4732_set_fm_bandwidth(&s_radio, 0);
    }
    esp_err_t cerr = si4732_tune_status(&s_radio, true, false,
                                        NULL, NULL, NULL, NULL);
    if (cerr != ESP_OK) {
        ESP_LOGW(TAG, "seek pre-cancel failed (%s)", esp_err_to_name(cerr));
    }
    vTaskDelay(pdMS_TO_TICKS(5));
    if (fm) {
        fm_seek_thresholds(true);
    } else {
        am_seek_thresholds(true);
    }
    ESP_LOGI(TAG, "seek start fm=%d up=%d f=%lu step=%lu thr=%u/%u",
             (int)fm, (int)up, (unsigned long)s_ui.freq_hz,
             (unsigned long)s_sw_step, rssi, snr);
    /* Use the real band bottom. Snapping it to the step raster made MW
       stop at 531 kHz instead of scanning down to 520 kHz. */
    uint32_t bottom = b->min_hz;
    esp_err_t err = si4732_seek_start(&s_radio, up, bottom, b->max_hz,
                                      s_sw_step, rssi, snr);
    s_seek_hw_active = (err == ESP_OK);
    ESP_LOGI(TAG, "seek cmd err=%s (%d) fm=%d func=%d bottom=%lu top=%lu",
             esp_err_to_name(err), (int)err, (int)fm, (int)s_radio.func,
             (unsigned long)bottom, (unsigned long)b->max_hz);
    return err;
}

static esp_err_t seek_hw_cancel(uint32_t *freq_hz)
{
    s_seek_hw_active = false;
    if (!s_radio_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    return si4732_tune_status(&s_radio, true, true, freq_hz, NULL, NULL, NULL);
}

static void seek_progress(uint32_t freq)
{
    if (s_sw_step == 0 || s_sw_max <= 0) {
        return;
    }
    /* Progress = current position within the band (not the distance from
       the seek start), so the % moves from the very first step. */
    const band_desc_t *b = &band_table[s_ui.band_idx];
    uint32_t base = b->min_hz;
    int steps = (freq > base) ? (int)((freq - base) / s_sw_step) : 0;
    if (steps > s_sw_max) {
        steps = s_sw_max;
    }
    s_sw_steps = steps;
    s_ui.sw_steps = steps;
    s_seek_progress_ms = now_ms();
}

bool seek_start(bool up)
{
    if (!s_radio_ok || s_seeking) {
        return false;
    }
    if (band_is_ssb(s_ui.mode)) {
        return false;
    }

    const band_desc_t *b = &band_table[s_ui.band_idx];
    /* Follow the step configured for the current frequency/band. */
    uint32_t step = eff_step_hz();
    if (step == 0) {
        step = (s_ui.mode == RADIO_MODE_FM) ? 100000u
             : ((s_ui.band_idx == 1 || s_ui.band_idx == 2) ? 9000u : 5000u);
    }

    s_sw_step = step;
    s_sw_dir = up ? 1 : -1;
    s_sw_orig = s_ui.freq_hz;
    s_sw_steps = 0;
    s_sw_max = (int)((b->max_hz - b->min_hz) / step) + 1;
    s_ui.sw_steps = 0;
    s_ui.sw_max = s_sw_max;

    s_seeking = true;
    s_ui.seeking = true;
    s_seek_started = now_ms();
    s_seek_progress_ms = s_seek_started;
    s_seek_log_ms = 0;
    s_seek_err_count = 0;
    /* Do not hard-mute during seek: the mute state stops the SNR reading
       used by the seek criterion, so every channel looks invalid. */
    if (seek_hw_start(up) != ESP_OK) {
        s_seeking = false;
        s_ui.seeking = false;
        if (s_radio_ok) {
            radio_set_mute(false);
        }
        toast("SEEK ERR");
        seek_draw();
        return false;
    }
    seek_draw();
    return true;
}

esp_err_t seek_tune(uint32_t freq)
{
    if (s_ui.mode == RADIO_MODE_FM) {
        return radio_fm_tune(freq);
    }
    freq = radio_round_tuned_freq(freq);
    s_ui.freq_hz = freq;
    return si4732_am_tune(&s_radio, freq, SI4732_SSB_OFF);
}

void seek_finish(bool found)
{
    if (s_seek_hw_active) {
        seek_hw_cancel(NULL);
    }
    if (!found) {
        if (s_radio_ok) {
            s_ui.freq_hz = s_sw_orig;
            seek_tune(s_ui.freq_hz);
        }
    }
    s_seek_err_count = 0;
    s_seek_hw_active = false;
    s_seeking = false;
    s_ui.seeking = false;
    fm_seek_thresholds(false);
    am_seek_thresholds(false);
    if (s_ui.mode == RADIO_MODE_FM) {
        si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
    }
    if (s_radio_ok) {
        radio_set_mute(false);
    }
    if (found) {
        if (s_ui.mode == RADIO_MODE_FM) {
            rds_parser_reset(&s_rds);
        } else {
            uint32_t snapped = band_snap_freq(s_ui.band_idx, s_ui.freq_hz,
                                              eff_step_hz());
            if (snapped != s_ui.freq_hz) {
                s_ui.freq_hz = snapped;
                (void)seek_tune(snapped);
            }
        }
        mark_change();
        s_freq_dirty = true;
    }
    ui_draw_all(&s_ui);
    if (s_ats != ATS_SEEK) {
        toast(found ? "FOUND" : "NO STN");
    } else {
        toast_redraw();
    }
}

void seek_cancel(void)
{
    uint32_t freq = 0;
    if (s_seek_hw_active) {
        seek_hw_cancel(&freq);
    }
    if (s_radio_ok) {
        s_ui.freq_hz = s_sw_orig;
        seek_tune(s_ui.freq_hz);
        radio_set_mute(false);
    }
    s_seeking = false;
    s_ui.seeking = false;
    fm_seek_thresholds(false);
    am_seek_thresholds(false);
    if (s_ui.mode == RADIO_MODE_FM) {
        si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
    }
    toast("SEEK STOP");
}

void seek_stop(void)
{
    if (!s_seeking) {
        return;
    }
    uint32_t freq = 0;
    if (s_seek_hw_active) {
        esp_err_t err = seek_hw_cancel(&freq);
        if (err == ESP_OK && freq) {
            s_ui.freq_hz = band_clamp_freq(s_ui.band_idx, freq);
        }
    }
    s_seeking = false;
    s_ui.seeking = false;
    if (s_radio_ok) {
        radio_set_mute(false);
    }
    mark_change();
    s_freq_dirty = true;
    fm_seek_thresholds(false);
    am_seek_thresholds(false);
    if (s_ui.mode == RADIO_MODE_FM) {
        si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
    }
    ui_draw_all(&s_ui);
    toast("SEEK STOP");
}

void seek_reverse(bool up)
{
    (void)up;
    seek_stop();
}

void seek_poll(uint32_t now)
{
    if (!s_seeking) {
        return;
    }
    /* Absolute ceiling only; SW needs far longer than the old 15 s. */
    if ((uint32_t)(now - s_seek_started) > SEEK_TIMEOUT) {
        ESP_LOGW(TAG, "seek timeout (absolute) -> cancel");
        seek_finish(false);
        return;
    }
    /* Abort only if the scan has stopped moving (stuck chip). */
    if ((uint32_t)(now - s_seek_progress_ms) > SEEK_STALL_MS) {
        ESP_LOGW(TAG, "seek stalled (no freq progress) -> cancel");
        seek_finish(false);
        return;
    }

    uint32_t freq = 0;
    bool stc = false;
    bool valid = false;
    bool bltf = false;
    /* Read TUNE_STATUS without INTACK while scanning so STCINT is not
       cleared before completion. */
    esp_err_t err = si4732_tune_status(&s_radio, false, false,
                                       &freq, &stc, &valid, &bltf);
    if (err != ESP_OK) {
        if (++s_seek_err_count >= SEEK_STATUS_RETRY) {
            ESP_LOGW(TAG, "seek status failed %u times -> cancel",
                     (unsigned)s_seek_err_count);
            seek_finish(false);
        } else if ((int32_t)(now - s_seek_log_ms) >= 0) {
            ESP_LOGW(TAG, "seek status err=%s", esp_err_to_name(err));
            s_seek_log_ms = now + 250;
        }
        return;
    }
    s_seek_err_count = 0;

    if (stc || (int32_t)(now - s_seek_log_ms) >= 0) {
        ESP_LOGI(TAG, "seek poll stc=%d valid=%d bltf=%d f=%lu",
                 (int)stc, (int)valid, (int)bltf, (unsigned long)freq);
        s_seek_log_ms = now + 250;
    }

    /* Update the display during the scan, independent of VALID. */
    if (freq) {
        freq = band_clamp_freq(s_ui.band_idx, freq);
        if (freq != s_ui.freq_hz) {
            s_ui.freq_hz = freq;
            seek_progress(freq);
            scan_draw_radio();
        }
    }

    /* Completion is STC only. VALID/BLTF can be stale from the previous
       tune; using them as a fallback ended the app-side seek while the
       chip was still scanning. */
    if (!stc) {
        return;
    }

    /* Clear STC and read the final frequency/validity. */
    uint32_t f2 = 0;
    bool valid2 = false;
    if (si4732_tune_status(&s_radio, true, false,
                           &f2, NULL, &valid2, NULL) == ESP_OK) {
        if (f2) {
            freq = f2;
        }
        valid = valid2;
    }
    if (freq) {
        freq = band_clamp_freq(s_ui.band_idx, freq);
        if (freq != s_ui.freq_hz) {
            s_ui.freq_hz = freq;
            seek_progress(freq);
        }
    }

    if (valid && freq) {
        s_ui.freq_hz = freq;
        seek_finish(true);
    } else {
        seek_finish(false);
    }
}

void ats_cancel(void)
{
    if (s_ats != ATS_SEEK) {
        return;
    }
    s_ats = ATS_DONE;
    fm_seek_thresholds(false);
    if (s_ui.mode == RADIO_MODE_FM) {
        si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
    }
    if (s_radio_ok) {
        radio_set_mute(false);
    }
    s_seeking = false;
    s_ui.seeking = false;
    s_ats_list.count = s_ats_found;
    storage_save_ats(&s_ats_list);
    page_radio();
    s_toast[0] = '\0';
    open_ats_list();
    s_ats_autolist = true;
    s_ats_show_until = now_ms() + 1500;
}

/* -------------------------------------------------------------- ATS */

void page_radio(void);
void fmt_freq_short(uint32_t hz, int mode, char *buf, size_t n);

void ats_finish(const char *msg)
{
    (void)msg;
    s_ats = ATS_DONE;
    s_ats_hold = false;
    fm_seek_thresholds(false);
    if (s_ui.mode == RADIO_MODE_FM) {
        si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
    }
    s_ui.seeking = false;
    s_ats_list.count = s_ats_found;
    storage_save_ats(&s_ats_list);
    if (s_radio_ok) {
        radio_set_mute(false);
    }

    if (s_ats_found > 0) {
        const preset_entry_t *p = &s_ats_list.slot[0];
        s_ui.band_idx = (p->band < band_count) ? p->band : 0;
        s_ui.mode = (p->mode <= RADIO_MODE_USB) ? (radio_mode_t)p->mode
                                                : band_table[s_ui.band_idx].default_mode;
        s_ui.freq_hz = band_clamp_freq(s_ui.band_idx, p->freq_hz);
        sync_step();
        apply_step_snap();
        if (s_radio_ok) {
            seek_tune(s_ui.freq_hz);
        }
    }
    mark_change();
    s_freq_dirty = false;
    s_toast[0] = '\0';
    open_ats_list();
    s_ats_autolist = true;
    s_ats_show_until = now_ms() + 1500;
}

void ats_start(void)
{
    if (!s_radio_ok || s_ui.mode != RADIO_MODE_FM) {
        toast("ATS: FM ONLY");
        return;
    }
    const band_desc_t *b = &band_table[s_ui.band_idx];
    s_ats_band = s_ui.band_idx;
    s_ats_found = 0;
    s_ats_last_freq = 0;
    s_ats_hold = false;
    s_ats_draw_ms = 0;
    memset(&s_ats_list, 0, sizeof(s_ats_list));
    s_ats = ATS_SEEK;
    s_ats_ms = now_ms();
    s_ats_freq = b->min_hz;
    s_ats_step = eff_step_hz();
    if (s_ui.mode == RADIO_MODE_FM) {
        s_ats_step = 100000;
    }
    fm_seek_thresholds(true);
    if (s_radio_ok) {
        radio_set_mute(true);
    }
    s_ui.freq_hz = s_ats_freq;
    radio_tune_fast(s_ui.freq_hz);
    s_ui.seeking = true;
    s_ui.sw_steps = 0;
    s_ui.sw_max = (int)((b->max_hz - b->min_hz) / s_ats_step) + 1;
    s_ats_timeout_ms = (uint32_t)s_ui.sw_max * 60 + 20000;
    s_ats_wait = now_ms() + 50;
    ui_draw_all(&s_ui);
    toast("ATS START");
}

void ats_poll(uint32_t now)
{
    if (s_ats != ATS_SEEK) {
        return;
    }
    if ((int32_t)(now - s_ats_ms) > (int32_t)s_ats_timeout_ms) {
        ats_finish("ATS TIMEOUT");
        return;
    }

    const band_desc_t *b = &band_table[s_ats_band];

    if (s_ats_wait) {
        if ((int32_t)(now - s_ats_wait) < 0) {
            return;
        }
        s_ats_wait = 0;

        if (s_ats_hold) {
            s_ats_hold = false;
            ui_draw_all(&s_ui);
        } else {
            si4732_rsq_t r;
            bool good;
            esp_err_t e = (s_ui.mode == RADIO_MODE_FM)
                          ? si4732_fm_rsq(&s_radio, &r)
                          : si4732_am_rsq(&s_radio, &r);
            if (s_ui.mode == RADIO_MODE_FM) {
                good = (e == ESP_OK && r.valid &&
                        r.rssi >= SEEK_RSSI_MIN && r.snr >= SEEK_SNR_MIN);
            } else {
                good = (e == ESP_OK && r.valid &&
                        r.rssi >= SEEK_AM_RSSI_MIN);
            }
            if (e == ESP_OK) {
                scan_rsq_show(&r, !good);
            }
            uint32_t gap = (s_ui.mode == RADIO_MODE_FM) ? 100000
                         : ((s_ats_band == 1 || s_ats_band == 2) ? 9000 : 5000);
            bool far_enough = (s_ats_last_freq == 0 ||
                               s_ui.freq_hz - s_ats_last_freq >= gap);
            if (good && far_enough && s_ats_found < STORAGE_ATS_SLOTS) {
                preset_entry_t *p = &s_ats_list.slot[s_ats_found++];
                p->freq_hz = s_ui.freq_hz;
                p->band = (uint8_t)s_ats_band;
                p->mode = (uint8_t)s_ui.mode;
                s_ats_last_freq = s_ui.freq_hz;
                ui_draw_all(&s_ui);
                s_ats_hold = true;
                s_ats_wait = now + 300;
                return;
            }
        }
    }

    if (s_ats_found >= STORAGE_ATS_SLOTS) {
        ats_finish("ATS FULL");
        return;
    }

    if (s_ats_freq >= b->max_hz - s_ats_step / 2) {
        ats_finish("ATS DONE");
        return;
    }

    s_ats_freq += s_ats_step;
    if (s_ats_freq > b->max_hz) {
        s_ats_freq = b->max_hz;
    }
    s_ui.freq_hz = s_ats_freq;
    s_ui.sw_steps++;
    if (radio_tune_fast(s_ui.freq_hz) != ESP_OK) {
        ats_finish("ATS STOP");
        return;
    }
    s_ats_wait = now + 50;
    /* 스캔 중에도 주파수 숫자가 따라가도록 주기적으로 갱신 */
    if ((int32_t)(now - s_ats_draw_ms) >= 0) {
        s_ats_draw_ms = now + 100;
        ui_draw_radio_freq(&s_ui);
    }
}

/* ------------------------------------------------------------- 메뉴 */

const char *const RM_LABELS[RM_COUNT] = {
    "< BACK",
    "BAND", "MODE", "STEP", "BW", "BFO",
    "SEEK", "SCAN", "ATS",
    "FAVORITES", "RDS", "STEREO", "DEEMPH",
    "VOLUME", "AGC", "RF GAIN", "AVC", "SOFTMUTE", "SQUELCH",
    "HI-CUT",
    "MOD A", "MOD B", "MOD C", "MOD D",
    "MOD E", "MOD F", "MOD G", "MOD H",
    "SETTINGS", "MORE"
};

/* ------------------------------------------------------------- 메뉴 */

const char *const ST_LABELS[ST_COUNT] = {
    "< BACK",
    "BRIGHT", "SCREEN", "SLEEP", "POWER SAVE",
    "UNIT", "THEME",
    "TIME", "UTC",
    "BATT", "BATT CAL", "CPU", "WI-FI", "BLUETOOTH", "BLE RST",
    "EIBI", "QUICK SET",
    "SIG spd", "BOTTOM",
    "MOD A", "MOD B", "MOD C", "MOD D",
    "MOD E", "MOD F", "MOD G", "MOD H",
    "ABOUT"
};



const char *bw_label(void)
{
    static const char *fm[]  = {"AUTO", "110K", "84K", "60K", "40K"};
    static const char *am[]  = {"6K", "4K", "3K", "2K", "1K", "1.8K", "2.5K"};
    static const char *ssb[] = {"1.2K", "2.2K", "3K", "4K", "500", "1K"};
    int slot = mode_slot(s_ui.mode);
    switch (slot) {
    case 0:  return fm[s_bw[0] % 5];
    case 1:  return am[s_bw[1] % 7];
    default: return ssb[s_bw[2] % 6];
    }
}

int bw_max(void)
{
    int slot = mode_slot(s_ui.mode);
    return (slot == 0) ? 4 : (slot == 1 ? 6 : 5);
}

esp_err_t bw_apply(void)
{
    if (!s_radio_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    switch (s_ui.mode) {
    case RADIO_MODE_FM:
        return si4732_set_fm_bandwidth(&s_radio, s_bw[0]);
    case RADIO_MODE_AM:
        return si4732_set_am_bandwidth(&s_radio, (si4732_am_bandwidth_t)s_bw[1],
                                       s_am_line_filter);
    default:
        /* SSB: AUDIOBW only (AM_CHANNEL_FILTER does not apply). */
        return si4732_set_ssb_mode(&s_radio, (si4732_ssb_bandwidth_t)s_bw[2],
                                   true, false, true);
    }
}

int preset_index_for_freq(uint32_t freq, int band)
{
    for (int i = 0; i < s_presets.count; ++i) {
        if (s_presets.slot[i].freq_hz == freq &&
            s_presets.slot[i].band == (uint8_t)band) {
            return i;
        }
    }
    return -1;
}

/* 저장된 즐겨찾기 이름 (없으면 빈 문자열) */
const char *preset_name_at(int idx)
{
    if (idx < 0 || idx >= STORAGE_PRESET_SLOTS) {
        return "";
    }
    return s_pnames.name[idx];
}

int band_marks(int band, uint32_t *out, int max)
{
    if (!out || max <= 0) {
        return 0;
    }
    int n = 0;
    for (int i = 0; i < s_presets.count && n < max; ++i) {
        if (s_presets.slot[i].freq_hz &&
            s_presets.slot[i].band == (uint8_t)band) {
            out[n++] = s_presets.slot[i].freq_hz;
        }
    }
    for (int i = 0; i < s_ats_list.count && n < max; ++i) {
        if (s_ats_list.slot[i].freq_hz &&
            s_ats_list.slot[i].band == (uint8_t)band) {
            out[n++] = s_ats_list.slot[i].freq_hz;
        }
    }
    return n;
}

int ats_index_for_freq(uint32_t freq, int band)
{
    for (int i = 0; i < s_ats_list.count; ++i) {
        if (s_ats_list.slot[i].freq_hz == freq &&
            s_ats_list.slot[i].band == (uint8_t)band) {
            return i;
        }
    }
    return -1;
}

void fmt_freq_short(uint32_t hz, int mode, char *buf, size_t n)
{
    if (mode == RADIO_MODE_FM) {
        snprintf(buf, n, "%lu.%02lu", (unsigned long)(hz / 1000000),
                 (unsigned long)((hz / 10000) % 100));
    } else if (s_unit_mode == 1) {
        snprintf(buf, n, "%lu", (unsigned long)(hz / 1000));
    } else {
        snprintf(buf, n, "%lu.%03lu", (unsigned long)(hz / 1000000),
                 (unsigned long)((hz / 1000) % 1000));
    }
}


void rsq_poll(uint32_t now)
{
    if (s_hold_ring) {
        return;
    }
    static uint32_t last;
    bool fast = (s_hmi == HMI_TUNE || s_hmi == HMI_SEEK);
    /* SIG spd: LOW=250ms(부드러움), HIGH=30ms(빠름) */
    uint32_t period = fast ? (s_dbg_sig == 0 ? 250u : 30u)
                           : (uint32_t)RSQ_PERIOD;
    if (!s_radio_ok || s_ats == ATS_SEEK || (now - last) < period) {
        return;
    }
    last = now;

    si4732_rsq_t r;
    esp_err_t err = (s_radio.func == SI4732_FUNC_FM)
                    ? si4732_fm_rsq(&s_radio, &r)
                    : si4732_am_rsq(&s_radio, &r);
    if (err != ESP_OK) {
        return;
    }

    /* EMA (시크 중에는 원시값을 그대로 표시) */
    if (s_seeking) {
        s_ema_rssi = (float)r.rssi;
        s_ema_snr = (float)r.snr;
        s_ui.rsq = r;
        s_ui.have_rsq = true;
        s_ui.stereo = r.stereo;
        ui_draw_adv_signal4b(&s_ui);
        return;
    }
    if (s_ema_rssi < 0.0f) {
        s_ema_rssi = (float)r.rssi;
        s_ema_snr = (float)r.snr;
    }
    {
        float a = 0.25f;
        float dr = ((float)r.rssi - s_ema_rssi) * a;
        if (dr > 2.0f) { dr = 2.0f; }
        if (dr < -2.0f) { dr = -2.0f; }
        s_ema_rssi += dr;
        float dn = ((float)r.snr - s_ema_snr) * a;
        if (dn > 2.0f) { dn = 2.0f; }
        if (dn < -2.0f) { dn = -2.0f; }
        s_ema_snr += dn;
    }

    si4732_rsq_t d = r;
    d.rssi = (uint8_t)(s_ema_rssi + 0.5f);
    d.snr = (uint8_t)(s_ema_snr + 0.5f);
    s_ui.rsq = d;
    s_ui.have_rsq = true;
    bool stereo_changed = (s_ui.stereo != r.stereo);
    s_ui.stereo = r.stereo;

    int sq = mode_dsp_slot(s_ui.mode);
    bool mute = false;
    if (s_squelch_on) {
        int level = (s_squelch_type[sq] == 0) ? r.rssi : r.snr;
        mute = (level < s_squelch_thr[sq]);
    }
    bool mute_changed = (mute != s_squelch_muted);
    if (mute_changed) {
        s_squelch_muted = mute;
        radio_set_mute(mute);
    }
    if (stereo_changed && !mute_changed &&
        (s_hmi == HMI_TUNE || s_hmi == HMI_SEEK)) {
        ui_draw_band_meta(&s_ui);
    }

    if (s_hmi == HMI_TUNE || s_hmi == HMI_SEEK) {
        if (mute_changed) {
            ui_draw_all(&s_ui);   /* SQ 상태 갱신 */
        } else {
            ui_draw_adv_signal4b(&s_ui);
        }
    }
    /* Main 화면: RSQ 주기 갱신에서 AFC 락/레일 상태가 바뀐 때만 알약(64x20)을
       다시 그린다. (이전에는 호출부가 없어 알약이 첫 프레임에 굳어 있었다) */
    if (s_hmi == HMI_TUNE && !addons_capture_input()) {
        ui_dx_afc_poll(&s_ui);
    }
}

/* 부팅 마지막(스플래시가 떠 있는 동안) 메인 화면의 첫 RSQ/S-meter 값을
   미리 채워 둔다. 그리기는 하지 않는다. 라디오가 없거나 응답하지 않으면
   max_ms 안에 조용히 끝난다 (무한 대기 없음). */
void rsq_prefill_boot(uint32_t max_ms)
{
    if (!s_radio_ok) {
        return;
    }
    uint32_t t0 = now_ms();
    do {
        si4732_rsq_t r;
        esp_err_t err = (s_radio.func == SI4732_FUNC_FM)
                        ? si4732_fm_rsq(&s_radio, &r)
                        : si4732_am_rsq(&s_radio, &r);
        if (err == ESP_OK) {
            s_ema_rssi = (float)r.rssi;
            s_ema_snr = (float)r.snr;
            si4732_rsq_t d = r;
            d.rssi = (uint8_t)(s_ema_rssi + 0.5f);
            d.snr = (uint8_t)(s_ema_snr + 0.5f);
            s_ui.rsq = d;
            s_ui.have_rsq = true;
            s_ui.stereo = r.stereo;
            int sq = mode_dsp_slot(s_ui.mode);
            if (s_squelch_on) {
                int level = (s_squelch_type[sq] == 0) ? r.rssi : r.snr;
                s_squelch_muted = (level < s_squelch_thr[sq]);
            }
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    } while ((uint32_t)(now_ms() - t0) < max_ms);
}

/* ------------------------------------------- 애드온 실시간 RSQ (2.2.1)
 * Lua 애드온은 메인 루프의 rsq_poll() 이 멈춘 상태(addons_capture_input())
 * 에서 돌기 때문에 s_ui.rsq 가 실행 전 값에 얼어붙어 있었다. 애드온이
 * mr.get_rssi()/mr.get_snr()/mr.read_rsq() 를 부를 때만 여기서 칩을 읽는다.
 *
 *  - 20 ms 캐시: esp_timer_get_time() 과 (freq_hz, 수신 함수) 를 키로 쓴다.
 *    mr.set_freq() 는 addon_rsq_invalidate() 를 불러 캐시를 즉시 버리므로
 *    같은 20 ms 안에 주파수를 바꿔도 새 주파수의 값을 읽는다 (밴드 스캔용).
 *  - I2C 잠금: 전용 뮤텍스는 없다. 이 함수는 애드온 태스크에서만 불리고
 *    그동안 메인 루프는 rsq_poll() 을 건너뛴다. 개별 I2C 전송은 ESP-IDF
 *    i2c_master 드라이버가 버스 뮤텍스로 직렬화한다. */
static bool     s_addon_rsq_valid;
static int64_t  s_addon_rsq_us;
static uint32_t s_addon_rsq_freq;
static uint8_t  s_addon_rsq_func;
static si4732_rsq_t s_addon_rsq_val;

void addon_rsq_invalidate(void)
{
    s_addon_rsq_valid = false;
}

bool addon_rsq_refresh(si4732_rsq_t *out)
{
    if (out) {
        memset(out, 0, sizeof(*out));
    }
    if (!s_radio_ok) {
        return false;
    }
    int64_t now_us = esp_timer_get_time();
    uint8_t fn = (uint8_t)s_radio.func;
    if (s_addon_rsq_valid && s_addon_rsq_freq == s_ui.freq_hz &&
        s_addon_rsq_func == fn &&
        (uint64_t)(now_us - s_addon_rsq_us) < 20000ull) {
        if (out) {
            *out = s_addon_rsq_val;
        }
        return true;
    }
    si4732_rsq_t r;
    memset(&r, 0, sizeof(r));
    esp_err_t err = (s_radio.func == SI4732_FUNC_FM)
                    ? si4732_fm_rsq(&s_radio, &r)
                    : si4732_am_rsq(&s_radio, &r);
    if (err != ESP_OK) {
        return false;
    }
    s_addon_rsq_val = r;
    s_addon_rsq_us = now_us;
    s_addon_rsq_freq = s_ui.freq_hz;
    s_addon_rsq_func = fn;
    s_addon_rsq_valid = true;
    /* 메인 화면 상태도 함께 갱신 (애드온 종료 후 첫 프레임이 최신 값) */
    s_ui.rsq = r;
    s_ui.have_rsq = true;
    s_ui.stereo = r.stereo;
    if (out) {
        *out = r;
    }
    return true;
}

/* 하드 뮤트(RX_HARD_MUTE) 적용 이력 (2.2.12 hotfix).
 * radio_mute_is_muted() 가 I²C 로 칩 값을 읽지 못했을 때 "음소거 아님"으로
 * 간주하면, 애드온 종료 복원이 뮤트를 풀어 갑자기 큰 소리가 난다. 마지막으로
 * 칩이 받아들인(또는 읽어서 확인한) 뮤트 상태를 기억해 두고 그것을 돌려준다. */
static bool s_hw_muted;
static bool s_hw_mute_known;

esp_err_t radio_set_mute(bool muted)
{
    if (!s_radio_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = si4732_set_mute(&s_radio, muted);
    if (err == ESP_OK) {
        s_hw_muted = muted;
        s_hw_mute_known = true;
    }
    return err;
}

/* 하드 뮤트(RX_HARD_MUTE) 실제 상태: true = 음소거 중. */
bool radio_mute_is_muted(void)
{
    if (s_radio_ok) {
        uint16_t v = 0;
        if (si4732_get_property(&s_radio, SI4732_PROP_RX_HARD_MUTE, &v) == ESP_OK) {
            s_hw_muted = (v != 0);
            s_hw_mute_known = true;
            return s_hw_muted;
        }
    }
    /* 칩이 응답하지 않으면 마지막으로 확인된 하드 뮤트 상태를 쓴다.
       한 번도 확인한 적이 없을 때만 스퀠치 상태로 내려간다. */
    if (s_hw_mute_known) {
        return s_hw_muted;
    }
    return s_squelch_muted;
}

/* 애드온 종료: 뮤트 상태만 되돌린다 (주파수/볼륨은 애드온이 바꾼 값을 유지). */
void radio_restore_mute(bool muted)
{
    s_squelch_muted = muted;
    radio_set_mute(muted);
}

void rds_poll(uint32_t now)
{
    static uint32_t last;
    if (!s_radio_ok || !s_rds_on || s_ui.mode != RADIO_MODE_FM ||
        s_seeking || (now - last) < RDS_PERIOD) {
        return;
    }
    last = now;

    /* Si4732 RDS FIFO는 4그룹. 500ms에 1그룹만 읽으면 초당 11.4그룹
       유입을 따라가지 못해 FIFO가 넘치고 PS/RT 확보가 매우 느려진다.
       폴링 주기를 100ms로 줄이고 FIFO가 빌 때까지 읽어낸다. */
    bool fed = false;
    for (int i = 0; i < 4; ++i) {
        si4732_rds_t grp;
        if (si4732_rds_status(&s_radio, &grp) != ESP_OK) {
            break;
        }
        if (!grp.synced || grp.fifo_used == 0) {
            break;
        }
        rds_parser_feed(&s_rds, grp.block_a, grp.block_b, grp.block_c,
                        grp.block_d, grp.errors);
        fed = true;
        if (grp.fifo_used <= 1) {
            break;
        }
    }
    if (!fed) {
        return;
    }
    uint32_t h = 2166136261u;
    for (const char *p = s_rds.ps; *p; ++p) {
        h = (h ^ (uint8_t)*p) * 16777619u;
    }
    for (const char *p = s_rds.rt; *p; ++p) {
        h = (h ^ (uint8_t)*p) * 16777619u;
    }
    h = (h ^ s_rds.pty) * 16777619u;
    h = (h ^ (uint8_t)((s_rds.rt_valid ? 2 : 0) |
                      (s_rds.ps_valid ? 1 : 0))) * 16777619u;
    static uint32_t last_rds_hash;
    if (h != last_rds_hash) {
        last_rds_hash = h;
        if (s_hmi == HMI_TUNE) {
            ui_draw_all(&s_ui);
        }
    }
}

void battery_poll(uint32_t now)
{
    static uint32_t last;
    if ((now - last) < BATT_PERIOD) {
        return;
    }
    last = now;
    if (s_wifi_mode == 2 && s_sta_connected && s_wifi_started) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            s_wifi_rssi = ap.rssi;
            s_ui.wifi_rssi = (int8_t)ap.rssi;
        }
    } else {
        s_wifi_rssi = 0;
        s_ui.wifi_rssi = 0;
    }
    if (battery_update(&s_batt) == ESP_OK) {
        static int last_pct = -1;
        static int last_mv = -1;
        static int last_low = -1;
        int mv = s_batt.millivolt / 10;
        bool changed = (s_batt.percent != last_pct || mv != last_mv ||
                        (int)s_batt.low != last_low);
        last_pct = s_batt.percent;
        last_mv = mv;
        last_low = s_batt.low;
        s_ui.battery = s_batt;
        s_ui.have_battery = true;
        if (changed) {
            wifi_update_tx_power();
        }
        if (changed && s_hmi == HMI_TUNE) {
            ui_draw_header(&s_ui);
            ui_draw_status(&s_ui);
        }
    }
}

void spectrum_scan_start(void)
{
    if (!s_radio_ok || band_is_ssb(s_ui.mode)) {
        toast("SCAN: FM/AM ONLY");
        return;
    }
    const band_desc_t *b = &band_table[s_ui.band_idx];
    s_spec_band = s_ui.band_idx;
    s_spec_min = b->min_hz;

    uint32_t base_step;
    if (s_ui.mode == RADIO_MODE_FM) {
        base_step = 100000;
    } else if (s_ui.band_idx == 1 || s_ui.band_idx == 2) {
        base_step = 1000;
    } else {
        base_step = 5000;
    }

    uint32_t span = b->max_hz - b->min_hz;
    uint32_t min_step = (span + SPEC_SCAN_MAX - 2) / (SPEC_SCAN_MAX - 1);
    if (min_step < base_step) {
        min_step = base_step;
    }
    min_step = ((min_step + base_step - 1) / base_step) * base_step;
    s_spec_step = min_step;

    int count = (int)((span + s_spec_step - 1) / s_spec_step) + 1;
    if (count > SPEC_SCAN_MAX) {
        count = SPEC_SCAN_MAX;
    }
    s_spec_max = s_spec_min + (uint32_t)(count - 1) * s_spec_step;
    if (s_spec_max > b->max_hz) {
        s_spec_max = b->max_hz;
    }
    s_spec_count = count;
    s_spec_idx = 0;
    s_spec_cursor = 0;
    s_spec_freq = s_spec_min;
    s_spec_orig = s_ui.freq_hz;
    s_spec_active = true;
    s_spec_done = false;
    memset(s_spec_rssi, 0, sizeof(s_spec_rssi));
    memset(s_spec_snr, 0, sizeof(s_spec_snr));

    s_hmi = HMI_SCAN;
    s_nav_ms = now_ms();
    s_ui.seeking = false;
    s_ui.seek_mode = false;
    radio_set_mute(true);
    s_ui.freq_hz = s_spec_freq;
    radio_tune_fast(s_spec_freq);
    s_spec_wait = now_ms() + (s_ui.mode == RADIO_MODE_FM ? 40 : 30);
    ui_draw_spectrum(&s_ui, band_table[s_spec_band].name, s_spec_min,
                     s_spec_max, s_spec_rssi, s_spec_snr, s_spec_count, 0, 0,
                     false);
}

void spectrum_scan_poll(uint32_t now)
{
    if (!s_spec_active) {
        return;
    }
    if ((int32_t)(now - s_spec_wait) < 0) {
        return;
    }

    si4732_rsq_t r;
    esp_err_t e = (s_radio.func == SI4732_FUNC_FM)
                  ? si4732_fm_rsq(&s_radio, &r)
                  : si4732_am_rsq(&s_radio, &r);
    if (e == ESP_OK) {
        /* 무조건 신호세기 기록 (valid 여부와 무관) */
        s_spec_rssi[s_spec_idx] = r.rssi;
        s_spec_snr[s_spec_idx] = r.snr;
        s_spec_cursor = s_spec_idx;
    }
    ++s_spec_idx;

    if (s_spec_idx >= s_spec_count) {
        s_spec_active = false;
        s_spec_done = true;
        int best = 0;
        int bestv = -1;
        for (int i = 0; i < s_spec_count; ++i) {
            int v = s_spec_rssi[i] + s_spec_snr[i] * 2;
            if (v > bestv) {
                bestv = v;
                best = i;
            }
        }
        s_spec_cursor = best;
        radio_set_mute(false);
        s_spec_freq = s_spec_min + (uint32_t)best * s_spec_step;
        if (s_spec_freq > s_spec_max) {
            s_spec_freq = s_spec_max;
        }
        s_ui.freq_hz = s_spec_freq;
        seek_tune(s_spec_freq);
        s_ui.preset_slot = preset_index_for_freq(s_ui.freq_hz, s_ui.band_idx);
        ui_draw_spectrum(&s_ui, band_table[s_spec_band].name, s_spec_min,
                         s_spec_max, s_spec_rssi, s_spec_snr, s_spec_count,
                         s_spec_count, s_spec_cursor, true);
        return;
    }

    s_spec_freq = s_spec_min + (uint32_t)s_spec_idx * s_spec_step;
    if (s_spec_freq > s_spec_max) {
        s_spec_freq = s_spec_max;
    }
    s_spec_cursor = s_spec_idx;
    s_ui.freq_hz = s_spec_freq;
    radio_tune_fast(s_spec_freq);
    s_spec_wait = now + (s_ui.mode == RADIO_MODE_FM ? 40 : 30);
    ui_draw_spectrum(&s_ui, band_table[s_spec_band].name, s_spec_min,
                     s_spec_max, s_spec_rssi, s_spec_snr, s_spec_count,
                     s_spec_idx, s_spec_cursor, false);
}

void spectrum_scan_cancel(void)
{
    if (!s_spec_active && !s_spec_done) {
        return;
    }
    s_spec_active = false;
    s_spec_done = false;
    radio_set_mute(false);
    s_ui.freq_hz = s_spec_orig;
    seek_tune(s_spec_orig);
    page_radio();
}

void spectrum_scan_apply(void)
{
    if (!s_spec_done) {
        return;
    }
    uint32_t f = s_spec_min + (uint32_t)s_spec_cursor * s_spec_step;
    s_spec_done = false;
    radio_set_mute(false);
    s_ui.freq_hz = band_clamp_freq(s_spec_band, f);
    seek_tune(s_ui.freq_hz);
    page_radio();
}

