/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Main radio screen: hybrid calm layout (320x170, read-only).
 *
 *   y  0..16   fixed top bar (clock / notice / battery / Wi-Fi / BLE)
 *   y 20..38   compact status pills: MODE (green tint) / STEREO (lavender
 *              tint) / BW / STEP / VOL  — read only, never focusable
 *   y 42..118  hero: giant HERO frequency + unit, calm AFC pill,
 *              RDS / EiBi station line
 *   y118..170  slim RSSI / SNR bars, thin frequency ruler with green
 *              needle, one-line cue "Press: Menu   ·   Hold: Quick"
 *
 * Every value is read from the live state; nothing here is decorative.
 * Partial refreshes redraw only the hero block or the signal block.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include "esp_log.h"
#include "display.h"
#include "ui.h"
#include "ui_custom.h"
#include "ui_runtime.h"
#include "eibi.h"
#include "ui_int.h"
#include "ui_asset.h"
#include "app.h"
#include "lang.h"
#include "ui_motion.h"
#include "ui_shell.h"

#define ADV_HIST 64
static uint8_t s_hist_rssi[ADV_HIST];
static uint8_t s_hist_snr[ADV_HIST];
static int s_hist_n;
static int s_hist_pos;
static uint32_t s_eibi_freq;
static int64_t  s_eibi_utc_min = -1;
static char     s_eibi_name[160];

/* 같은 주파수에 여러 EiBi 방송국이 있을 때 5초마다 한 줄씩 돌려 보여 준다. */
#define DX_STN_MAX   8
#define DX_STN_ROT_MS 5000u
static uint16_t s_stn_freq_khz;
static int64_t  s_stn_utc_min = -1;
static eibi_entry_t s_stn_e[DX_STN_MAX];
static int      s_stn_n;
static int      s_stn_idx;
static uint32_t s_stn_rot_ms;

/* AFC 알약 마지막 표시 상태 (주기적 RSQ 갱신에서 변화 시에만 부분 재그림) */
static int s_afc_shown = -1;

/* ---- 신호 미터 저역 통과 (Q8 고정소수점, 2.2.9) -------------------------
 * RSQ 샘플(기본 250 ms) 사이에도 RSSI/SNR 막대가 부드럽게 미끄러지도록
 * Q8 저역 통과 상태를 둔다. 밴드·주파수·모드가 바뀌거나 첫 샘플,
 * Animations 꺼짐이면 즉시 목표값으로 스냅한다(동조가 굼뜨지 않게).
 * 상태: Q8 x2 + 목표 x2 + 키/플래그 + 시각 = 약 20 B (내부 DRAM). */
#define MTR_STEP_MS   10u   /* 미터 보간 슬롯 = 라디오 화면 루프 지연(10 ms) */
#define MTR_RSSI_Y    120
#define MTR_SNR_Y     131

static int16_t  s_mtr_rssi_q8;
static int16_t  s_mtr_snr_q8;
static uint8_t  s_mtr_tgt_rssi;
static uint8_t  s_mtr_tgt_snr;
static uint32_t s_mtr_freq;
static int16_t  s_mtr_band;
static uint8_t  s_mtr_mode;
static bool     s_mtr_valid;
static uint32_t s_mtr_ms;

/* 현재 상태를 미터 목표값으로 읽어 들인다. 밴드·주파수·모드 변경/첫 샘플/
 * Animations 꺼짐이면 스냅하고, 아니면 새 목표를 보관한다(보간은 tick 이 함). */
static void meter_sync(const ui_state_t *s)
{
    int r = s->have_rsq ? s->rsq.rssi : 0;
    int n = s->have_rsq ? s->rsq.snr : 0;
    if (r > 63) { r = 63; }
    if (n > 63) { n = 63; }
    bool jump = !s_mtr_valid || !s->have_rsq || !s_anim_on ||
                s->freq_hz != s_mtr_freq || s->band_idx != s_mtr_band ||
                (uint8_t)s->mode != s_mtr_mode;
    if (jump) {
        s_mtr_rssi_q8 = ui_meter_snap(r);
        s_mtr_snr_q8 = ui_meter_snap(n);
    }
    s_mtr_tgt_rssi = (uint8_t)r;
    s_mtr_tgt_snr = (uint8_t)n;
    s_mtr_freq = s->freq_hz;
    s_mtr_band = (int16_t)s->band_idx;
    s_mtr_mode = (uint8_t)s->mode;
    s_mtr_valid = s->have_rsq;
    s_mtr_ms = now_ms();
}

/* ------------------------------------------------------------------ 주파수 숫자 */

static void draw_freq_text(int x, int y, const char *num, display_font_t font,
                           uint16_t bg)
{
    display_draw_text((int16_t)x, (int16_t)y, num, font, UI_FG, bg,
                      DISPLAY_DATUM_TL);
    if (!s_digit_mode) {
        return;
    }
    int dc = 0;
    for (int i = 0; num[i]; ++i) {
        if (isdigit((unsigned char)num[i])) {
            dc++;
        }
    }
    int target = dc - 1 - s_digit_place;
    if (target < 0 || target >= dc) {
        return;
    }
    int k = 0;
    int ci = -1;
    for (int i = 0; num[i]; ++i) {
        if (isdigit((unsigned char)num[i])) {
            if (k == target) {
                ci = i;
                break;
            }
            k++;
        }
    }
    if (ci < 0) {
        return;
    }
    char pre[24];
    int pl = ci;
    if (pl > (int)sizeof(pre) - 1) {
        pl = (int)sizeof(pre) - 1;
    }
    memcpy(pre, num, (size_t)pl);
    pre[pl] = '\0';
    int dx = x + display_text_width(pre, font);
    char one[2] = { num[ci], '\0' };
    display_draw_text((int16_t)dx, (int16_t)y, one, font, UI_ACC, bg,
                      DISPLAY_DATUM_TL);
}

static void adv_hist_add(const ui_state_t *s)
{
    if (!s->have_rsq) {
        return;
    }
    int r = s->rsq.rssi;
    int n = s->rsq.snr;
    if (r > 63) { r = 63; }
    if (n > 63) { n = 63; }
    s_hist_rssi[s_hist_pos] = (uint8_t)r;
    s_hist_snr[s_hist_pos] = (uint8_t)n;
    s_hist_pos = (s_hist_pos + 1) % ADV_HIST;
    if (s_hist_n < ADV_HIST) {
        s_hist_n++;
    }
}

/* ======================================================================
 * 상태 알약 줄 (읽기 전용)
 *   MODE  : green tint (UI_HSEL + UI_ACC_HI)
 *   STEREO: soft lavender tint (UI_ACCENT_ALT_BG + UI_ACCENT_ALT), FM only
 *   BW / STEP / VOL : neutral slate pills
 * ====================================================================== */

static int status_pill(int x, const char *txt, uint16_t fg, uint16_t fill)
{
    char buf[20];
    uint16_t tw = display_text_width(txt, DISPLAY_FONT_TINY);
    int w = (int)tw + 18;
    if (x + w > UI_W - 8) {
        w = UI_W - 8 - x;
    }
    if (w < 14) {
        return x;
    }
    display_fill_round_rect((int16_t)x, STATUS_Y, (uint16_t)w, STATUS_H, 9,
                            fill);
    fit_text(buf, sizeof(buf), txt, DISPLAY_FONT_TINY, w - 8);
    display_draw_text((int16_t)(x + w / 2), STATUS_Y + 4, buf,
                      DISPLAY_FONT_TINY, fg, fill, DISPLAY_DATUM_TC);
    return x + w + 6;
}

void ui_draw_band_meta(const ui_state_t *s)
{
    if (ui_custom_active() || ui_addon_busy()) {
        return;
    }
    /* 상태 알약 줄만 갱신한다 (상단바 y16 아래, 히어로 위) */
    display_fill_rect(0, 18, UI_W, STATUS_H + 4, UI_BG);

    char buf[20];
    int x = 12;

    x = status_pill(x, ui_mode_str(s->mode), UI_ACC_HI, UI_HSEL);

    if (s->mode == RADIO_MODE_FM) {
        x = status_pill(x, s->stereo ? "STEREO" : "MONO",
                        UI_ACCENT_ALT, UI_ACCENT_ALT_BG);
    }

    x = status_pill(x, ui_bw_label(s), UI_MUTED, UI_PANEL);

    ui_fmt_step(s, buf, sizeof(buf));
    x = status_pill(x, buf, UI_MUTED, UI_PANEL);

    snprintf(buf, sizeof(buf), "VOL %u", (unsigned)s->volume);
    x = status_pill(x, buf, UI_FG, UI_PANEL);
    (void)x;
    /* 2.2.11: if the remote volume / brightness pill is up, put it back on
       top of the freshly drawn chips (no flash between chips and pill). */
    ui_pill_refresh();
}

/* ------------------------------------------------------------------ RDS / EiBi */

static const char *eibi_current(const ui_state_t *s)
{
    int64_t utc = eibi_utc_now();
    int64_t utc_min = utc / 60;
    if (s->freq_hz != s_eibi_freq || utc_min != s_eibi_utc_min) {
        s_eibi_freq = s->freq_hz;
        s_eibi_utc_min = utc_min;
        s_eibi_name[0] = '\0';
        eibi_lookup((uint16_t)(s->freq_hz / 1000), utc,
                    s_eibi_name, sizeof(s_eibi_name));
    }
    return s_eibi_name;
}

/* --------------------------------------------------------------- 방송국 줄
 * 비-FM: EiBi 일정에서 같은 주파수·UTC·요일에 맞는 방송국 목록을 읽어 둔다.
 *   목록이 2개 이상이면 5초마다 다음 방송국으로 돌아가며 "이름 1/N" 로 쓴다.
 *   (예전에는 "/" 로 이어 붙여 ".." 로 잘렸다)
 * FM: RDS PS · RT 그대로. */
static void stn_reload(const ui_state_t *s)
{
    int64_t utc = eibi_utc_now();
    s_stn_freq_khz = (uint16_t)(s->freq_hz / 1000);
    s_stn_utc_min = utc / 60;
    s_stn_idx = 0;
    s_stn_rot_ms = now_ms();
    s_stn_n = 0;
    if (utc > 0) {
        s_stn_n = eibi_lookup_entries(s_stn_freq_khz, utc, s_stn_e, DX_STN_MAX);
    }
}

/* 방송국 줄 한 항목을 (x, y) 에 그린다. N>1 이면 "  i/N" 꼬리를 붙인다. */
static void stn_draw_entry(int x, int y, int maxw, const eibi_entry_t *e,
                           int idx, int n, uint16_t col)
{
    char line[64];
    int room = maxw;
    if (n > 1) {
        char tail[10];
        snprintf(tail, sizeof(tail), "  %d/%d", idx + 1, n);
        int tw = (int)display_text_width(tail, DISPLAY_FONT_SMALL);
        room = maxw - tw;
        if (room < 24) {
            room = 24;
        }
        char nb[48];
        fit_text(nb, sizeof(nb), e->station, DISPLAY_FONT_SMALL, room);
        snprintf(line, sizeof(line), "%s%s", nb, tail);
    } else {
        fit_text(line, sizeof(line), e->station, DISPLAY_FONT_SMALL, maxw);
    }
    display_draw_text((int16_t)x, (int16_t)y, line, DISPLAY_FONT_SMALL, col,
                      UI_BG, DISPLAY_DATUM_TL);
}

/* 방송국 줄 (RDS PS · RT 또는 EiBi 이름). 넘치면 '..' 로 자른다 (정지 화면). */
static void station_line(const ui_state_t *s)
{
    const int x = 18;
    const int maxw = UI_W - 36;
    char line[96];
    line[0] = '\0';
    const char *ps = NULL;
    const char *rest = NULL;

    if (s->mode == RADIO_MODE_FM) {
        if (!s->rds_on || !s->rds) {
            return;
        }
        const rds_info_t *r = s->rds;
        if (r->ps_valid && r->ps[0]) {
            ps = r->ps;
        }
        if (r->rt_valid && r->rt[0]) {
            rest = r->rt;
        }
    } else {
        if (s->freq_hz / 1000 != s_stn_freq_khz ||
            eibi_utc_now() / 60 != s_stn_utc_min) {
            stn_reload(s);
        }
        if (s_stn_n > 0) {
            if (s_stn_idx >= s_stn_n) {
                s_stn_idx = 0;
            }
            stn_draw_entry(x, RDS_Y, maxw, &s_stn_e[s_stn_idx], s_stn_idx,
                           s_stn_n, UI_MUTED);
            return;
        }
        /* 구버전 EiBi DB(레코드 형식이 다름)는 읽지 않는다: 방송국 줄이
           그냥 비어 있으면 고장으로 보이므로 재다운로드 안내를 띄운다. */
        if (eibi_db_old()) {
            fit_text(line, sizeof(line), tr("OLD DB - DOWNLOAD AGAIN"),
                     DISPLAY_FONT_TINY, maxw);
            display_draw_text(x, RDS_Y, line, DISPLAY_FONT_TINY, UI_WARN,
                              UI_BG, DISPLAY_DATUM_TL);
            return;
        }
        /* EiBi DB 없음/시각 미설정: 활동 정보(FT8 등)만 */
        const char *en = eibi_current(s);
        if (en && en[0]) {
            rest = en;
        }
    }
    if (!ps && !rest) {
        return;
    }

    int cx = x;
    if (ps) {
        char pbuf[16];
        size_t pl = strlen(ps);
        if (pl > sizeof(pbuf) - 1) {
            pl = sizeof(pbuf) - 1;
        }
        memcpy(pbuf, ps, pl);
        pbuf[pl] = '\0';
        uint16_t pw = fit_text(pbuf, sizeof(pbuf), pbuf, DISPLAY_FONT_SMALL, 110);
        display_draw_text((int16_t)cx, RDS_Y, pbuf, DISPLAY_FONT_SMALL,
                          UI_ACC_HI, UI_BG, DISPLAY_DATUM_TL);
        cx += (int)pw;
        if (rest) {
            display_draw_text((int16_t)(cx + 4), RDS_Y, "\xC2\xB7",
                              DISPLAY_FONT_SMALL, UI_MUTED, UI_BG,
                              DISPLAY_DATUM_TL);
            cx += 4 + display_text_width("\xC2\xB7", DISPLAY_FONT_SMALL) + 4;
        }
    }
    if (rest) {
        int room = maxw - (cx - x);
        if (room > 12) {
            fit_text(line, sizeof(line), rest, DISPLAY_FONT_SMALL, room);
            display_draw_text((int16_t)cx, RDS_Y, line, DISPLAY_FONT_SMALL,
                              UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
        }
    }
}

/* 메인 루프가 매 바퀴 부른다: 같은 주파수 후보가 2개 이상이고 5초가 지났으면
 * 다음 방송국 줄로 넘어가고 방송국 줄 영역(320x16)만 다시 그린다. */
void ui_dx_station_tick(uint32_t now)
{
    if (s_hmi != HMI_TUNE || s_ui.mode == RADIO_MODE_FM ||
        ui_addon_busy() || ui_custom_active()) {
        return;
    }
    if (s_stn_n <= 1 || (uint32_t)(now - s_stn_rot_ms) < DX_STN_ROT_MS) {
        return;
    }
    s_stn_rot_ms = now;
    s_stn_idx = (s_stn_idx + 1) % s_stn_n;
    display_fill_rect(0, RDS_Y, UI_W, RDS_H, UI_BG);
    station_line(&s_ui);
}

/* ------------------------------------------------------------------ AFC 알약 */

static int hero_afc_state(const ui_state_t *s)
{
    /* 0 = 이 모드 미지원, 1 = 동조(락, 초록), 2 = 레일/동조 중(앰버)
       rsq.afc_rail == true 는 AFC 가 레일에 걸려 더 못 당기는 상태
       (ui_custom.c 의 "RA" 와 같다). 락(OK)은 rail 이 꺼진 상태다.
       예전 코드는 rail ? 1 : 2 로 색이 반대였다. */
    if (s->mode != RADIO_MODE_FM || !s->have_rsq) {
        return 0;
    }
    return s->rsq.afc_rail ? 2 : 1;
}

/* AFC 알약은 상태와 무관하게 항상 같은 폭(점 12 + "AFC" + 여백 18 = 64 px).
 * 상태는 점 색으로만 구분한다: 초록=락, 앰버=동조 중, 회색=미지원/AFC 없음.
 * 폭이 고정이라 상태가 바뀌어도 주파수 숫자 영역(limit)이 흔들리지 않는다. */
static int hero_afc_pill_w(const ui_state_t *s)
{
    (void)s;
    return 12 + (int)display_text_width("AFC", DISPLAY_FONT_SMALL) + 18;
}

static void hero_afc_pill(const ui_state_t *s)
{
    int state = hero_afc_state(s);
    const char *txt = "AFC";
    uint16_t fg, fill, dot;
    if (state == 1) {
        fill = UI_HSEL;
        fg = UI_ACC_HI;
        dot = UI_ACC;
    } else if (state == 2) {
        /* 동조 중은 빨강이 아니라 차분한 앰버 */
        fill = UI_PANEL;
        fg = UI_WARN;
        dot = UI_WARN;
    } else {
        fill = UI_PANEL;
        fg = UI_MUTED;
        dot = UI_MUTED;
    }

    int w = hero_afc_pill_w(s);
    int x = UI_W - 14 - w;
    const int y = 72;
    const int h = 20;
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            10, fill);
    display_fill_circle((int16_t)(x + 12), (int16_t)(y + h / 2), 3, dot);
    display_draw_text((int16_t)(x + 21), (int16_t)(y + 2), txt,
                      DISPLAY_FONT_SMALL, fg, fill, DISPLAY_DATUM_TL);
}

/* ------------------------------------------------------------------ 히어로 */

/* 이 밴드·모드·단위 표기에서 나올 수 있는 가장 넓은 숫자 문자열의 폭.
 * 87.50 / 100.00 처럼 자릿수가 바뀔 때마다 글씨가 커졌다 작아지지 않도록,
 * 폰트 크기는 지금 값이 아니라 밴드 전체의 최악 폭으로 한 번에 정한다. */
static uint16_t freq_worst_width(const ui_state_t *s, display_font_t font,
                                 const char *cur, const char *unit)
{
    uint16_t worst = display_text_width(cur, font);
    const band_desc_t *bd = &band_table[s->band_idx];
    if (bd->max_hz > bd->min_hz) {
        ui_state_t probe = *s;
        const uint32_t pts[2] = { bd->min_hz, bd->max_hz };
        for (int i = 0; i < 2; ++i) {
            char pn[20];
            const char *pu = unit;
            probe.freq_hz = pts[i];
            ui_fmt_freq(&probe, pn, sizeof(pn), &pu);
            uint16_t pw = display_text_width(pn, font);
            if (pw > worst) {
                worst = pw;
            }
        }
    }
    return worst;
}

void ui_asset_freq(const ui_state_t *s)
{
    if (ui_custom_active() || ui_addon_busy()) {
        return;
    }
    /* 히어로 + 방송국 줄 영역(42..118)만 지운다 — 전체 화면 재그림 금지 */
    display_fill_rect(0, HERO_Y, UI_W, HERO_H, UI_BG);

    char num[20];
    const char *unit = "";
    ui_fmt_freq(s, num, sizeof(num), &unit);

    /* 폰트 크기: 이 밴드·모드·단위 표기의 최악 폭이 AFC 알약 왼쪽까지 들어가면
     * HERO, 아니면 LARGE — 밴드 안에서는 언제나 한 크기로 고정된다.
     * (FM 87.50–108.00 = 209 px, SW/MW 5–6자 = 209 px 이하 -> 모두 HERO) */
    const int pill_x = UI_W - 14 - hero_afc_pill_w(s);
    const int fx = 18;
    display_font_t nf = DISPLAY_FONT_HERO;
    uint16_t worst = freq_worst_width(s, DISPLAY_FONT_HERO, num, unit);
    if (fx + (int)worst > pill_x - 8) {
        nf = DISPLAY_FONT_LARGE;
    }
    /* 베이스라인 92: HERO(line56, ascent49) ty=43 / LARGE(line32, ascent24) ty=68 */
    const int ty = 92 - (int)((nf == DISPLAY_FONT_HERO) ? 49 : 24);
    draw_freq_text(fx, ty, num, nf, UI_BG);

    /* 단위는 숫자 길이와 무관한 고정 자리(오른쪽 위, AFC 알약 바로 위)에
     * 우측 정렬로 둔다. 숫자가 5자든 6자든 단위가 점프하지 않는다.
     * SMALL 잉크는 ty-2..ty+13 → y 52 에서 50..65, 알약(72..92)과 7 px 간격. */
    display_draw_text(UI_W - 14, 52, unit, DISPLAY_FONT_SMALL, UI_MUTED,
                      UI_BG, DISPLAY_DATUM_TR);

    hero_afc_pill(s);
    s_afc_shown = hero_afc_state(s);
    station_line(s);
}

/* 주기적 RSQ 갱신에서 AFC 상태가 바뀌면 알약(64x20, y 72)만 다시 그린다.
   바뀌지 않으면 아무것도 그리지 않는다 (정지 화면 잡음 0). */
void ui_dx_afc_poll(const ui_state_t *s)
{
    if (ui_custom_active() || ui_addon_busy()) {
        return;
    }
    int st = hero_afc_state(s);
    if (st == s_afc_shown) {
        return;
    }
    s_afc_shown = st;
    int w = hero_afc_pill_w(s);
    int x = UI_W - 14 - w;
    display_fill_rect((int16_t)(x - 1), 70, (uint16_t)(w + 2), 24, UI_BG);
    hero_afc_pill(s);
}

void ui_asset_status(const ui_state_t *s)
{
    (void)s;
}

void ui_asset_badges(const ui_state_t *s)
{
    (void)s;
}

/* ------------------------------------------------------------------ 신호 */

static void slim_meter_row(int y, const char *label, int value, bool have,
                           uint16_t color, const char *unit)
{
    display_draw_text(18, (int16_t)y, label, DISPLAY_FONT_TINY, UI_MUTED,
                      UI_BG, DISPLAY_DATUM_TL);
    bar(54, y + 3, 198, 4, have ? value : 0, 63, color);

    char v[16];
    if (have) {
        snprintf(v, sizeof(v), "%d %s", value, unit);
    } else {
        snprintf(v, sizeof(v), "-- %s", unit);
    }
    display_draw_text(302, (int16_t)y, v, DISPLAY_FONT_TINY, UI_FG, UI_BG,
                      DISPLAY_DATUM_TR);
}

/* 얇은 주파수 눈금 자: 밴드 전체 + 초록 바늘 */
static void dial_ruler(const ui_state_t *s)
{
    const band_desc_t *bd = &band_table[s->band_idx];
    uint32_t lo = bd->min_hz;
    uint32_t hi = bd->max_hz;
    if (hi <= lo) {
        hi = lo + 1;
    }
    const int x0 = 12;
    const int x1 = UI_W - 12;
    const int w = x1 - x0;
    const int base = 155;

    char lb[16];
    fmt_freq_short(lo, s->mode, lb, sizeof(lb));
    display_draw_text(x0, RULER_Y, lb, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TL);
    fmt_freq_short(hi, s->mode, lb, sizeof(lb));
    display_draw_text(x1, RULER_Y, lb, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TR);

    display_fill_rect((int16_t)x0, (int16_t)base, (uint16_t)w, 1, UI_LINE);
    const int ticks = 40;
    for (int i = 0; i <= ticks; ++i) {
        int x = x0 + w * i / ticks;
        int th = (i % 5 == 0) ? 5 : 3;
        display_fill_rect((int16_t)x, (int16_t)(base - th), 1,
                          (uint16_t)th, (i % 5 == 0) ? UI_MUTED : UI_LINE);
    }

    uint32_t f = s->freq_hz;
    if (f < lo) { f = lo; }
    if (f > hi) { f = hi; }
    int nx = x0 + (int)((uint64_t)(f - lo) * (uint64_t)w / (uint64_t)(hi - lo));
    if (nx < x0 + 2) { nx = x0 + 2; }
    if (nx > x1 - 2) { nx = x1 - 2; }
    display_fill_round_rect((int16_t)(nx - 2), 146, 4, 10, 2, UI_ACC);
}

/* BOTTOM = BAND MAP 설정일 때: 대역 지도 (신호 영역) */
static void bottom_band_map(const ui_state_t *s)
{
    const int bx = HERO_X;
    const int bw = HERO_W;
    const int cy = SIG_Y + 2;
    const int ch = UI_H - SIG_Y - 14;
    display_fill_round_rect((int16_t)bx, (int16_t)cy, (uint16_t)bw,
                            (uint16_t)ch, 12, UI_PANEL);
    display_draw_round_rect((int16_t)bx, (int16_t)cy, (uint16_t)bw,
                            (uint16_t)ch, 12, UI_LINE);

    const band_desc_t *bd = &band_table[s->band_idx];
    uint32_t step = bd->step_hz ? bd->step_hz : 100000u;
    int64_t half = (int64_t)step * 10;
    if (half <= 0) {
        half = 1;
    }
    int64_t center = (int64_t)s->freq_hz;
    int cx = bx + bw / 2;
    int mw = bw - 24;
    int base = cy + 18;

    display_fill_rect((int16_t)(bx + 8), (int16_t)base, (uint16_t)(bw - 16), 1,
                      UI_LINE);

    int64_t f0 = ((center - half) / (int64_t)step) * (int64_t)step;
    for (int64_t f = f0; f <= center + half; f += (int64_t)step) {
        if (f < (int64_t)bd->min_hz || f > (int64_t)bd->max_hz) {
            continue;
        }
        int x = cx + (int)((f - center) * (mw / 2) / half);
        bool major = (((f / (int64_t)step) % 5) == 0);
        int th = major ? 6 : 3;
        display_fill_rect((int16_t)x, (int16_t)(base - th), 1, (uint16_t)th,
                          major ? UI_MUTED : UI_LINE);
        if (major && x > bx + 30 && x < bx + bw - 30) {
            char lb[16];
            fmt_freq_short((uint32_t)f, s->mode, lb, sizeof(lb));
            display_draw_text((int16_t)x, (int16_t)(base + 2), lb,
                              DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL,
                              DISPLAY_DATUM_TC);
        }
    }

    uint32_t marks[64];
    int n = band_marks(s->band_idx, marks, 64);
    for (int i = 0; i < n; ++i) {
        int64_t f = (int64_t)marks[i];
        if (f < center - half || f > center + half) {
            continue;
        }
        int x = cx + (int)((f - center) * (mw / 2) / half);
        display_fill_rect((int16_t)x, (int16_t)(base - 9), 2, 4, UI_ACC);
    }

    display_fill_rect((int16_t)(cx - 1), (int16_t)(cy + 6), 2,
                      (uint16_t)(base - (cy + 6) + 3), UI_FG);
    display_fill_rect((int16_t)(cx - 3), (int16_t)(cy + 5), 7, 3, UI_FG);
}

void ui_asset_sig(const ui_state_t *s)
{
    if (ui_custom_active() || ui_addon_busy()) {
        return;
    }
    adv_hist_add(s);
    meter_sync(s);

    /* 신호 영역(118..170)만 지운다 */
    display_fill_rect(0, SIG_Y, UI_W, UI_H - SIG_Y, UI_BG);

    if (s_sig_view == 1) {
        bottom_band_map(s);
        display_draw_text(UI_W / 2, CUE_Y, "Press: Menu   \xC2\xB7   Hold: Quick",
                          DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
        return;
    }

    /* 표시값은 저역 통과 상태에서 읽는다 (Animations 꺼짐이면 이미 스냅됨) */
    int rssi = ui_meter_value(s_mtr_rssi_q8);
    int snr = ui_meter_value(s_mtr_snr_q8);
    slim_meter_row(MTR_RSSI_Y, "RSSI", rssi, s->have_rsq, UI_ACC,
                   "dB\xC2\xB5V");
    slim_meter_row(MTR_SNR_Y, "SNR", snr, s->have_rsq,
                   snr < 10 ? UI_WARN : UI_OK, "dB");
    dial_ruler(s);

    /* 하단 한 줄 안내 (영어 기본) */
    display_draw_text(UI_W / 2, CUE_Y, "Press: Menu   \xC2\xB7   Hold: Quick",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* 메인 루프가 매 바퀴 부른다: RSQ 샘플 사이에도 막대가 부드럽게 목표를 향해
 * 움직이도록 한 걸음 보간한다. 값이 바뀔 때만 두 줄(라벨·막대·값)을 다시
 * 그리고 dirty 영역도 그 두 줄로만 한정된다(전체 화면 재그림 없음).
 * Animations 꺼짐/애드온/커스텀 레이아웃/보유 화면이 아니면 아무것도 안 한다. */
void ui_dx_meter_tick(uint32_t now)
{
    if (!s_anim_on || s_hold_ring || ui_addon_busy() || ui_custom_active() ||
        s_boot_splash) {
        return;
    }
    if (s_hmi != HMI_TUNE && s_hmi != HMI_SEEK) {
        return;
    }
    if (s_sig_view == 1 || !s_mtr_valid || !s_ui.have_rsq) {
        return;
    }
    if ((uint32_t)(now - s_mtr_ms) < MTR_STEP_MS) {
        return;
    }
    s_mtr_ms = now;
    int pr = ui_meter_value(s_mtr_rssi_q8);
    int ps = ui_meter_value(s_mtr_snr_q8);
    s_mtr_rssi_q8 = ui_meter_step(s_mtr_rssi_q8, s_mtr_tgt_rssi, true);
    s_mtr_snr_q8 = ui_meter_step(s_mtr_snr_q8, s_mtr_tgt_snr, true);
    int nr = ui_meter_value(s_mtr_rssi_q8);
    int ns = ui_meter_value(s_mtr_snr_q8);
    if (nr == pr && ns == ps) {
        return;
    }
    slim_meter_row(MTR_RSSI_Y, "RSSI", nr, true, UI_ACC, "dB\xC2\xB5V");
    slim_meter_row(MTR_SNR_Y, "SNR", ns, true,
                   ns < 10 ? UI_WARN : UI_OK, "dB");
}

/* 신호 영역 전체(미터 + 눈금 자 또는 밴드맵) */
void ui_draw_adv_signal4b(const ui_state_t *s)
{
    if (s_hold_ring) {
        return;
    }
    if (ui_custom_active()) {
        ui_custom_render(s);
        return;
    }
    s_radio_draw_seq++;
    ui_asset_sig(s);
}

/* Sleep 남은 시간: 상단 바 가운데 (실제 타이머 값) */
void ui_draw_sleep_badge(void)
{
    if (s_boot_splash) {
        return;      /* 2.2.1: 부팅 스플래시 위에 SLEEP 배지를 그리지 않는다 */
    }
    if (!(s_sleep_min > 0 && s_sleep_armed)) {
        return;
    }
    int32_t remain = (int32_t)(s_sleep_deadline - now_ms());
    if (remain < 0) {
        remain = 0;
    }
    int sec = (int)((remain + 999) / 1000);
    if (sec > 99 * 60 + 59) {
        sec = 99 * 60 + 59;
    }
    char b[20];
    snprintf(b, sizeof(b), "SLEEP %d:%02d", sec / 60, sec % 60);
    /* 알림 슬롯(44..102)과 상태 묶음(208..) 사이의 빈 구간(102..206)만 쓴다 */
    display_fill_rect(102, 0, 104, HDR_H - 1, UI_BG);
    display_draw_text(154, 5, b, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TC);
}

/* ---------------- 에셋 (개별 요소, 자기 영역만 갱신) ---------------- */

void ui_asset_header(const ui_state_t *s)
{
    if (ui_addon_busy() || s_boot_splash) {
        return;      /* 2.2.1: 스플래시 중 상단바(탭/슬롯) 금지 */
    }
    draw_header_tabs(UI_TAB_RADIO, s);
    draw_header_msg(s);
}

void ui_asset_band(const ui_state_t *s)
{
    ui_draw_band_meta(s);
}

void ui_asset_sleep(const ui_state_t *s)
{
    (void)s;
    ui_draw_sleep_badge();
}

/* ---------------- 화면 조합 ---------------- */

static void ui_draw_all_adv4(const ui_state_t *s)
{
    s_radio_draw_seq++;
    ui_pill_cancel();        /* 2.2.11: full frame replaces the pill row */
    display_fill_screen(UI_BG);
    ui_asset_draw(s, UI_ASSET_ALL);
}

void ui_draw_all(const ui_state_t *s)
{
    if (s_hold_ring || ui_addon_busy()) {
        return;
    }
    if (ui_custom_active()) {
        ui_custom_render(s);
        return;
    }
    ui_draw_all_adv4(s);
}

/* 주파수/신호 영역만 부분 갱신한다 (전체 화면 재그림 금지 — SPI 소음). */
void ui_draw_radio_freq(const ui_state_t *s)
{
    if (ui_custom_active() || s_boot_splash) {
        return;      /* 부팅 스플래시 중에는 라디오 조각이 스플래시 flush 에 섞이지 않게 */
    }
    s_radio_draw_seq++;
    ui_asset_freq(s);
    ui_asset_sig(s);
}

void ui_draw_radio_panel(const ui_state_t *s)
{
    if (ui_custom_active()) {
        ui_custom_render(s);
        return;
    }
    ui_draw_all_adv4(s);
}
