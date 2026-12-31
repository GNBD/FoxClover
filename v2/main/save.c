/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Settings snapshot / save / restore.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_check.h"
#include "esp_task_wdt.h"
#include "esp_sleep.h"
#include "esp_pm.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif_sntp.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_littlefs.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"

#include "board.h"
#include "si4732.h"
#include "si4732_patch.h"
#include "band.h"
#include "display.h"
#include "ui.h"
#include "splash.h"
#include "encoder.h"
#include "audio.h"
#include "storage.h"
#include "battery.h"
#include "rds.h"
#include "app.h"
#include "menu_data.h"
#include "mod_runtime.h"
#include "ui_runtime.h"
#include "weather.h"
#include "hmi.h"
#include "ui_shell.h"
#include "ui_tokens.h"
#include "addons.h"

/* ------------------------------------------------------- 설정 스냅샷 */

/* 허용된 CPU 클럭(80/160/240) 밖의 값은 기본 160 으로 정리한다. */
static int cpu_sanitize(int mhz)
{
    if (mhz == 80 || mhz == 160 || mhz == 240) {
        return mhz;
    }
    return 160;
}

void snapshot_fill(void)
{
    if (s_radio_ok) {
        s_cfg.freq_hz    = s_ui.freq_hz;
        s_cfg.band_index = (uint8_t)s_ui.band_idx;
        s_cfg.mode       = (uint8_t)s_ui.mode;
        s_cfg.volume     = audio_get_volume();
    }
    s_cfg.brightness = s_brightness;
    s_cfg.bfo_hz     = (int16_t)s_bfo;
    s_cfg.flags      = (s_rds_on ? 0x01 : 0) |
                       (s_stereo_force ? 0x02 : 0) |
                       (s_power_save ? 0x04 : 0) |
                       (s_auto_bright ? 0x08 : 0) |
                       ((s_theme & 0x07) << 4);
    s_cfg.deemphasis = s_deemph_75 ? 1 : 0;
    /* 2.2.1: Sleep timer 는 일회용(one-shot) — 절대 NVS 에 저장하지 않는다.
       깨우고 나서 예전 슬립 타이머가 다시 무장되는 일이 없다. */
    s_cfg.sleep_min  = 0;
    s_cfg.reserved[0] = s_weather_mode;
    s_cfg.reserved[1] = 1;
    for (int i = 0; i < 3; ++i) {
        s_cfg.bw[i] = s_bw[i];
        s_cfg.step_idx[i] = (int8_t)s_step_idx[i];
    }
    s_cfg.band_valid = 0;
    for (int i = 0; i < 16; ++i) {
        s_cfg.band_freq[i] = s_band_freq[i];
        if (s_band_mem_valid[i]) {
            s_cfg.band_valid |= (uint16_t)(1u << i);
        }
    }
    /* AGC index: AUTO=9, fixed index 0..37 = 10..47.
       Values outside that range (legacy agc_on) map to AUTO. */
    s_ext.agc_on = (uint8_t)((s_agc_idx < 0) ? 9 : (s_agc_idx + 10));
    s_ext.soft_mute = s_softmute;
    s_ext.avc_gain = s_avc;
    s_ext.squelch_on = s_squelch_on ? 1 : 0;
    for (int i = 0; i < 4; ++i) {
        s_ext.squelch_type[i] = s_squelch_type[i];
        s_ext.squelch_thr[i] = s_squelch_thr[i];
    }
    {
        int cpu_store = cpu_sanitize(s_power_save ? s_cpu_saved : s_cpu_mhz);
        /* 0 = 미저장(기본 160), 1 = 160, 2 = 240, 3 = 80 */
        s_ext.reserved[0] = (uint8_t)((cpu_store == 240) ? 2
                                      : (cpu_store == 160 ? 1 : 3));
    }
    s_ext.utc_min = s_utc_min;
    s_ext.reserved2[0] = (uint8_t)((s_follow_browser ? 1u : 0u) |
                                   ((uint32_t)(s_sig_view & 0x07u) << 1) |
                                   (radio_am_line_filter() ? 0u : 0x10u) |
                                   (s_anim_on ? 0u : 0x20u));
    s_ext.batt_view = s_batt_view;
    s_ext.unit_mode = s_unit_mode;
    s_ext.screen_off = (uint8_t)(s_screen_sec > 120 ? 120 : s_screen_sec);
    s_ext.wifi_mode = s_wifi_mode;
    snprintf(s_ext.wifi_ssid, sizeof(s_ext.wifi_ssid), "%s", s_wifi_ssid);
    snprintf(s_ext.wifi_pass, sizeof(s_ext.wifi_pass), "%s", s_wifi_pass);
    /* 모드별 신호 설정도 지금 값을 현재 모드 슬롯에 반영 */
    mode_mem_capture_current();
}

void do_save(void)
{
    snapshot_fill();
    esp_err_t e_ext = storage_save_ext(&s_ext);
    esp_err_t e_cfg = storage_save_settings(&s_cfg);
    esp_err_t e_pre = storage_save_presets(&s_presets);
    esp_err_t e_ats = storage_save_ats(&s_ats_list);
    esp_err_t e_rfg = storage_save_rf_gain(s_rfgain);
    esp_err_t e_fsm = storage_save_fm_sm(s_fm_softmute);
    {
        storage_bandstep_t bs = { 0 };
        bs.magic = STORAGE_MAGIC_BSTEP;
        for (int i = 0; i < STORAGE_BAND_MEM; ++i) {
            bs.step_idx[i] = s_band_step[i];
        }
        esp_err_t e_bs = storage_save_bandstep(&bs);
        if (e_bs != ESP_OK) {
            ESP_LOGW(TAG, "bandstep save failed (%s)", esp_err_to_name(e_bs));
        }
    }
    {
        /* 밴드별 모드·스템 + 모드별 신호 설정 (새 NVS 키: 기존 프리셋/Wi-Fi 무손상) */
        storage_bandmem_t bm = { 0 };
        bm.magic = STORAGE_MAGIC_BMEM;
        for (int i = 0; i < STORAGE_BAND_MEM; ++i) {
            bm.step_idx[i] = s_band_step[i];
            bm.mode[i] = s_band_mode[i];
        }
        bm.mode_valid = s_band_mode_valid;
        storage_save_bandmem(&bm);

        storage_modemem_t mm = { 0 };
        mm.magic = STORAGE_MAGIC_MODEMEM;
        for (int i = 0; i < 4; ++i) {
            mm.slot[i].valid = s_mode_mem[i].valid;
            mm.slot[i].bw = s_mode_mem[i].bw;
            mm.slot[i].agc = s_mode_mem[i].agc;
            mm.slot[i].rfgain = s_mode_mem[i].rfgain;
            mm.slot[i].softmute = s_mode_mem[i].softmute;
            mm.slot[i].avc = s_mode_mem[i].avc;
            mm.slot[i].squelch_on = s_mode_mem[i].squelch_on;
            mm.slot[i].squelch_type = s_mode_mem[i].squelch_type;
            mm.slot[i].squelch_thr = s_mode_mem[i].squelch_thr;
            mm.slot[i].bfo = s_mode_mem[i].bfo;
            mm.slot[i].hicut = s_mode_mem[i].hicut;
        }
        storage_save_modemem(&mm);

        storage_quick_t q = { STORAGE_MAGIC_QUICK, s_quick_mask };
        storage_save_quick(&q);
    }
    if (e_ext != ESP_OK || e_cfg != ESP_OK || e_pre != ESP_OK ||
        e_ats != ESP_OK || e_rfg != ESP_OK || e_fsm != ESP_OK) {
        ESP_LOGW(TAG, "save failed ext=%s cfg=%s pre=%s ats=%s rfg=%s fmsm=%s",
                 esp_err_to_name(e_ext), esp_err_to_name(e_cfg),
                 esp_err_to_name(e_pre), esp_err_to_name(e_ats),
                 esp_err_to_name(e_rfg), esp_err_to_name(e_fsm));
    }
    s_save_ms = now_ms();
    s_dirty = false;
    s_explicit_save = false;
    s_tune_save_pending = false;
}

void wifi_app_draw(void);
void scan_list_draw(void);
void ui_refresh_top(void);

void save_flush(uint32_t now)
{
    if (s_seeking || s_ats == ATS_SEEK) {
        /* Seek/ATS 진행 중에는 NVS 저장을 미룸 */
        return;
    }
    /* FoxClover 2.2.2: pause automatic saving while an add-on owns the screen
       so scanning/tuning add-ons cannot wear flash. Explicit mr.save_settings()
       / mr.preset_save() set s_explicit_save and are allowed through. */
    if (addons_capture_input() && !s_explicit_save) {
        return;
    }
    if (!s_dirty) {
        return;   /* 바뀐 게 없으면 절대 쓰지 않는다 */
    }
    bool quiet = (now - s_change_ms) >= SAVE_DELAY;      /* 입력이 멈춘 뒤 0.8 s */
    bool periodic = (now - s_save_ms) >= SAVE_PERIOD;    /* 이어지는 변경은 15 s 마다 */
    if (!quiet && !periodic) {
        return;
    }
    do_save();
    /* 상단바 알림 슬롯(FIFO): 실제로 저장이 일어난 순간에만 "SAVE" 칩을 1.2 s.
       표시·만료·다음 알림 이어받기는 ui_core.c 알림 큐가 관리한다 (슬롯만 부분 갱신). */
    ui_notif_push("SAVE", UI_ACC_HI, UI_HSEL, 1200, UI_NOTIF_PRIO_NORMAL);
}

/* ------------------------------------------------------ 설정 복원 */

void restore_settings(const storage_settings_t *cfg)
{
    s_cfg = *cfg;
    s_bw[0] = (cfg->bw[0] <= 4) ? cfg->bw[0] : 0;
    s_bw[1] = (cfg->bw[1] <= 6) ? cfg->bw[1] : 1;
    s_bw[2] = (cfg->bw[2] <= 5) ? cfg->bw[2] : 1;
    for (int i = 0; i < 3; ++i) {
        int n = step_count(i);
        int v = cfg->step_idx[i];
        s_step_idx[i] = (v >= 0 && v < n) ? v : -1;
    }
    s_bfo = cfg->bfo_hz;
    if (s_bfo >  BFO_MAX_HZ) { s_bfo =  BFO_MAX_HZ; }
    if (s_bfo < -BFO_MAX_HZ) { s_bfo = -BFO_MAX_HZ; }
    s_brightness = (cfg->brightness <= 100) ? cfg->brightness : 100;
    s_auto_bright = (cfg->flags & 0x08) != 0;
    s_theme = (uint8_t)((cfg->flags >> 4) & 0x07);
    /* 다크 테마 4종(0..3): 범위 밖은 기본 Clover(0), 커스텀 레이아웃(6)은 유지 */
    if (s_theme != UI_THEME_CUSTOM && s_theme >= UI_THEME_COUNT) {
        s_theme = 0;
    }
    s_rds_on = (cfg->flags & 0x01) != 0;
    s_stereo_force = (cfg->flags & 0x02) != 0;
    s_power_save = (cfg->flags & 0x04) != 0;
    s_deemph_75 = cfg->deemphasis != 0;
    /* 2.2.1: Sleep timer 는 일회용. 부팅/복원 직후에는 항상 꺼진 상태다.
       (예전 펌웨어가 NVS 에 저장해 둔 sleep_min 값도 무시한다) */
    s_sleep_min = 0;
    s_sleep_armed = false;
    s_sleep_deadline = 0;
    s_ui.volume = cfg->volume;
    s_weather_mode = (cfg->reserved[0] <= 1) ? cfg->reserved[0] : 0;

    for (int i = 0; i < 16; ++i) {
        s_band_freq[i] = cfg->band_freq[i];
        s_band_mem_valid[i] = (cfg->band_valid & (1u << i)) != 0;
    }

    storage_load_splash(&s_splash);
    {
        storage_bandstep_t bs;
        storage_load_bandstep(&bs);
        for (int i = 0; i < STORAGE_BAND_MEM; ++i) {
            int v = bs.step_idx[i];
            int maxn = step_count(mode_slot(band_table[i].default_mode));
            /* -1 = 대역 기본, 그 외는 해당 밴드 모드의 스텝 목록 범위 */
            s_band_step[i] = (v >= 0 && v < maxn) ? (int8_t)v : -1;
        }
        /* 새 밴드별 상태(스템+모드): 있으면 덮어쓴다 (없으면 구 stystem 유지) */
        storage_bandmem_t bm;
        if (storage_load_bandmem(&bm) == ESP_OK) {
            for (int i = 0; i < STORAGE_BAND_MEM; ++i) {
                int v = bm.step_idx[i];
                int maxn = step_count(mode_slot(band_table[i].default_mode));
                s_band_step[i] = (v >= 0 && v < maxn) ? (int8_t)v : -1;
                s_band_mode[i] = (bm.mode[i] <= RADIO_MODE_USB) ? bm.mode[i] : 0;
            }
            s_band_mode_valid = bm.mode_valid & 0xFFFFu;
        }
    }
    {
        storage_quick_t qcfg;
        storage_load_quick(&qcfg);
        /* v1 4개 퀵 기본값(0x000F)·11개 전부 켬(0x07FF)은 새 12개 목록의 '전부 켬'으로 이전 */
        s_quick_mask = state_quick_mask_migrate(qcfg.mask);
    }
    {
        storage_modemem_t mm;
        if (storage_load_modemem(&mm) == ESP_OK) {
            for (int i = 0; i < 4; ++i) {
                memset(&s_mode_mem[i], 0, sizeof(s_mode_mem[i]));
                s_mode_mem[i].valid = mm.slot[i].valid;
                s_mode_mem[i].bw = mm.slot[i].bw;
                s_mode_mem[i].agc = mm.slot[i].agc;
                s_mode_mem[i].rfgain = mm.slot[i].rfgain;
                s_mode_mem[i].softmute = mm.slot[i].softmute;
                s_mode_mem[i].avc = mm.slot[i].avc;
                s_mode_mem[i].squelch_on = mm.slot[i].squelch_on;
                s_mode_mem[i].squelch_type = mm.slot[i].squelch_type;
                s_mode_mem[i].squelch_thr = mm.slot[i].squelch_thr;
                s_mode_mem[i].bfo = mm.slot[i].bfo;
                s_mode_mem[i].hicut = mm.slot[i].hicut;
                state_mode_mem_sanitize(&s_mode_mem[i], i);
            }
        }
    }
    storage_load_ext(&s_ext);
    if (s_ext.agc_on >= 9 && s_ext.agc_on <= 47) {
        s_agc_idx = (int8_t)(s_ext.agc_on - 10);
    } else {
        s_agc_idx = -1;   /* legacy / invalid -> AUTO */
    }
    storage_load_rf_gain(&s_rfgain);
    {
        uint8_t fm_sm = 0;
        if (storage_load_fm_sm(&fm_sm) == ESP_OK && fm_sm <= 31u) {
            s_fm_softmute = fm_sm;
        }
    }
    s_softmute = s_ext.soft_mute;
    if (s_softmute == 0) {
        s_softmute = 4;
    }
    s_avc = s_ext.avc_gain;
    s_squelch_on = s_ext.squelch_on != 0;
    for (int i = 0; i < 4; ++i) {
        s_squelch_type[i] = s_ext.squelch_type[i];
        s_squelch_thr[i] = s_ext.squelch_thr[i];
    }
    {
        int16_t batt_cal = 0;
        if (storage_load_batt_cal(&batt_cal) == ESP_OK) {
            s_batt_cal_mv = batt_cal;
        }
        battery_set_calibration(s_batt_cal_mv);
    }
    /* 0(미저장·구버전 80 표기 포함)/1 = 160 MHz 기본, 2 = 240, 3 = 80.
       알 수 없는 값도 160 으로 안전하게 접는다 (80/160/240 선택은 유지). */
    {
        uint8_t raw = s_ext.reserved[0];
        int saved = (raw == 2) ? 240 : (raw == 3) ? 80 : 160;
        s_cpu_saved = cpu_sanitize(saved);
    }
    s_cpu_mhz = s_power_save ? 80 : s_cpu_saved;
    s_wifi_mode = (s_ext.wifi_mode <= 2) ? s_ext.wifi_mode : 0;
    snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", s_ext.wifi_ssid);
    snprintf(s_wifi_pass, sizeof(s_wifi_pass), "%s", s_ext.wifi_pass);
    s_utc_min = s_ext.utc_min;
    s_follow_browser = (s_ext.reserved2[0] & 0x01) != 0;
    s_sig_view = (uint8_t)((s_ext.reserved2[0] >> 1) & 0x07);
    if (s_sig_view > 1) {
        s_sig_view = 0;
    }
    /* bit4 = LINE FILTER off (0 = ON; ATS-mini 기본과 동일). 이 비트는
       저장 플래그이며 칩 프로퍼티(AM_CHANNEL_FILTER bit8)와는 별개. */
    radio_set_am_line_filter((s_ext.reserved2[0] & 0x10) == 0);
    s_anim_on = (s_ext.reserved2[0] & 0x20) == 0;


    s_batt_view = (s_ext.batt_view <= 4) ? s_ext.batt_view : 3;
    s_screen_sec = (s_ext.screen_off <= 120) ? s_ext.screen_off : 0;
    s_unit_mode = (s_ext.unit_mode <= 1) ? s_ext.unit_mode : 0;
    s_ui.unit_mode = s_unit_mode;
    s_ui.batt_view = s_batt_view;
}
