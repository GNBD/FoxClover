/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Vertical Quick List popup — opened by a long press on the main screen.
 * Short press on the main screen opens the 3x2 Settings menu.
 *
 *   Volume      live adjust on turn
 *   Brightness  live adjust on turn
 *   Band / Mode / Bandwidth / Step / AGC / Squelch  open the existing option
 *               sheet and return here when it closes
 *   RDS / De-emphasis  toggle in place
 *
 * Calm Slate styling: rounded panel, active row filled #66C973 with dark
 * UI_ON_ACC text. The fixed top bar is drawn above the popup.
 */
#include <stdio.h>
#include <string.h>

#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "ui_quick.h"
#include "ui_shell.h"
#include "ui_asset.h"
#include "lang.h"
#include "app.h"
#include "hmi.h"
#include "audio.h"
#include "band.h"

enum {
    QK_VOL = 0, QK_BRT, QK_BAND, QK_MODE, QK_BW, QK_STEP,
    QK_AGC, QK_SQUELCH, QK_RDS, QK_DEEMPH,
    QK_COUNT
};

typedef struct {
    const char *label;
    uint8_t kind;      /* 0=live value, 1=option sheet, 2=toggle */
    uint8_t arg;       /* RM_* for option/toggle */
} qitem_t;

static const qitem_t s_items[QK_COUNT] = {
    { "Volume",       0, 0 },
    { "Brightness",   0, 0 },
    { "Band",         1, RM_BAND },
    { "Mode",         1, RM_MODE },
    { "Bandwidth",    1, RM_BW },
    { "Step",         1, RM_STEP },
    { "AGC",          1, RM_AGC },
    { "Squelch",      1, RM_SQUELCH },
    { "RDS",          2, RM_RDS },
    { "De-emphasis",  2, RM_DEEMPH },
};

#define Q_X    24
#define Q_Y    22
#define Q_W    272
#define Q_H    142
#define Q_ROWS 5
#define Q_RH   21
#define Q_GAP  2

static int s_q_cur;     /* index into s_items */
static int s_q_top;
static bool s_q_edit;   /* Volume / Brightness: turn adjusts, press done */

static bool item_visible(int idx)
{
    if (idx == QK_RDS || idx == QK_DEEMPH) {
        return s_ui.mode == RADIO_MODE_FM;
    }
    return true;
}

static int visible_count(void)
{
    int n = 0;
    for (int i = 0; i < QK_COUNT; ++i) {
        if (item_visible(i)) {
            ++n;
        }
    }
    return n;
}

static int visible_at(int pos)
{
    int k = 0;
    for (int i = 0; i < QK_COUNT; ++i) {
        if (!item_visible(i)) {
            continue;
        }
        if (k == pos) {
            return i;
        }
        ++k;
    }
    return -1;
}

static int pos_of(int idx)
{
    int k = 0;
    for (int i = 0; i < QK_COUNT; ++i) {
        if (!item_visible(i)) {
            continue;
        }
        if (i == idx) {
            return k;
        }
        ++k;
    }
    return 0;
}

static void item_value(int idx, char *buf, size_t n)
{
    buf[0] = '\0';
    switch (idx) {
    case QK_VOL:
        snprintf(buf, n, "%u", (unsigned)audio_get_volume());
        break;
    case QK_BRT:
        if (s_auto_bright) {
            snprintf(buf, n, "AUTO");
        } else {
            snprintf(buf, n, "%u%%", (unsigned)s_brightness);
        }
        break;
    case QK_BAND:
        snprintf(buf, n, "%s", band_table[s_ui.band_idx].name);
        break;
    case QK_MODE:
        snprintf(buf, n, "%s", ui_mode_str(s_ui.mode));
        break;
    case QK_BW:
        snprintf(buf, n, "%s", ui_bw_label(&s_ui));
        break;
    case QK_STEP: {
        char tmp[12];
        ui_fmt_step(&s_ui, tmp, sizeof(tmp));
        snprintf(buf, n, "%s", tmp);
        break;
    }
    case QK_AGC:
        snprintf(buf, n, "%s", agc_label());
        break;
    case QK_SQUELCH: {
        int slot = mode_slot(s_ui.mode);
        if (s_squelch_on) {
            snprintf(buf, n, "%s %u",
                     s_squelch_type[slot] ? "SNR" : "RSSI",
                     (unsigned)s_squelch_thr[slot]);
        } else {
            snprintf(buf, n, "OFF");
        }
        break;
    }
    case QK_RDS:
        snprintf(buf, n, "%s", s_rds_on ? "ON" : "OFF");
        break;
    case QK_DEEMPH:
        snprintf(buf, n, "%s", s_deemph_75 ? "75us" : "50us");
        break;
    default:
        break;
    }
}

void quick_draw(void)
{
    /* 팝업 영역만 지우고 다시 그린다 (메인 화면 부분 갱신과 같은 결)
       상단바(y0..17)는 건드리지 않는다. */
    display_fill_rect(Q_X - 2, Q_Y - 2, Q_W + 4, Q_H + 4, UI_BG);
    display_fill_round_rect(Q_X, Q_Y, Q_W, Q_H, 16, UI_PANEL);
    display_draw_round_rect(Q_X, Q_Y, Q_W, Q_H, 16, UI_LINE);

    display_draw_text(Q_X + 14, Q_Y + 5, s_q_edit ? "ADJUST" : "QUICK",
                      DISPLAY_FONT_SMALL, s_q_edit ? UI_ACC_HI : UI_FG,
                      UI_PANEL, DISPLAY_DATUM_TL);
    int pos = pos_of(s_q_cur);
    int nvis = visible_count();
    char cnt[12];
    snprintf(cnt, sizeof(cnt), "%d/%d", pos + 1, nvis);
    display_draw_text(Q_X + Q_W - 14, Q_Y + 7, cnt, DISPLAY_FONT_TINY,
                      UI_ACCENT_ALT, UI_PANEL, DISPLAY_DATUM_TR);

    int ry0 = Q_Y + 24;
    for (int i = 0; i < Q_ROWS; ++i) {
        int p = s_q_top + i;
        int idx = visible_at(p);
        if (idx < 0) {
            break;
        }
        int ry = ry0 + i * (Q_RH + Q_GAP);
        bool cur = (idx == s_q_cur);
        uint16_t bg = cur ? UI_ACC : UI_PANEL;
        uint16_t fg = cur ? UI_ON_ACC : UI_FG;
        uint16_t vg = cur ? UI_ON_ACC : UI_MUTED;
        if (cur) {
            display_fill_round_rect(Q_X + 8, (int16_t)ry, Q_W - 16, Q_RH, 9,
                                    bg);
        }
        char lbl[24];
        fit_text(lbl, sizeof(lbl), tr(s_items[idx].label),
                 DISPLAY_FONT_SMALL, 150);
        display_draw_text(Q_X + 18, (int16_t)(ry + 2), lbl, DISPLAY_FONT_SMALL,
                          fg, bg, DISPLAY_DATUM_TL);
        char val[24];
        item_value(idx, val, sizeof(val));
        display_draw_text(Q_X + Q_W - 18, (int16_t)(ry + 2), val,
                          DISPLAY_FONT_SMALL, vg, bg, DISPLAY_DATUM_TR);
    }

    /* 고정 상단바: 팝업 위에서도 항상 그대로 */
    ui_topbar_draw(NULL, NULL);
}

void quick_redraw(void)
{
    /* 옵션 시트에서 돌아오는 전환: 메인 화면을 통째로 다시 그린 뒤 팝업 */
    display_fill_screen(UI_BG);
    ui_asset_draw(&s_ui, UI_ASSET_ALL);
    quick_draw();
}

void quick_open(void)
{
    s_q_cur = QK_VOL;
    s_q_top = 0;
    s_q_edit = false;
    s_hmi = HMI_QUICK;
    s_nav_ms = now_ms();
    s_input_lock = now_ms() + 180;
    /* 메인 화면 위에 팝업으로 올린다 (다시 그리기는 팝업 영역만) */
    display_fill_screen(UI_BG);
    ui_asset_draw(&s_ui, UI_ASSET_ALL);
    quick_draw();
}

static void quick_clamp_view(void)
{
    int pos = pos_of(s_q_cur);
    if (pos < s_q_top) {
        s_q_top = pos;
    } else if (pos >= s_q_top + Q_ROWS) {
        s_q_top = pos - Q_ROWS + 1;
    }
}

void quick_move(int d)
{
    if (d == 0) {
        return;
    }
    s_nav_ms = now_ms();
    int nvis = visible_count();
    if (nvis <= 0) {
        return;
    }
    /* 볼륨/밝기 편집 모드: 회전으로 값을 바로 바꾼다 */
    if (s_q_edit && s_q_cur == QK_VOL) {
        int32_t a = accel_counts(d);
        if (a == 0) {
            a = d;
        }
        audio_change_volume((int8_t)(a > 127 ? 127 : (a < -127 ? -127 : a)));
        s_ui.volume = audio_get_volume();
        mark_change();
        quick_draw();
        return;
    }
    if (s_q_edit && s_q_cur == QK_BRT) {
        int v = accel_counts(d);
        if (v == 0) {
            v = d;
        }
        int lv = (int)s_brightness + v;
        if (lv < 1) { lv = 1; }
        if (lv > 100) { lv = 100; }
        s_brightness = (uint8_t)lv;
        s_auto_bright = false;
        brightness_apply();
        mark_change();
        quick_draw();
        return;
    }
    /* 1:1 엔코더 스크롤 */
    int pos = pos_of(s_q_cur);
    pos = (pos + d + nvis) % nvis;
    s_q_cur = visible_at(pos);
    s_q_edit = false;
    quick_clamp_view();
    quick_draw();
}

void quick_press(void)
{
    s_nav_ms = now_ms();
    if (s_q_edit) {
        s_q_edit = false;
        quick_draw();
        return;
    }
    if (s_q_cur == QK_VOL || s_q_cur == QK_BRT) {
        /* 짧게 누르면 편집 모드: 회전으로 값 조절, 다시 누르면 완료 */
        s_q_edit = true;
        quick_draw();
        return;
    }
    const qitem_t *it = &s_items[s_q_cur];
    if (it->kind == 2) {
        if (it->arg == RM_RDS) {
            opt_apply(HMI_MENU, RM_RDS, s_rds_on ? 1 : 0);
        } else if (it->arg == RM_DEEMPH) {
            opt_apply(HMI_MENU, RM_DEEMPH, s_deemph_75 ? 0 : 1);
        }
        quick_draw();
        return;
    }
    /* 옵션 시트는 메인 화면 위에 뜬다. 시트가 닫히면 quick_redraw 로
       메인 + 퀵 리스트를 다시 그린다 (menu.c options_close). */
    s_q_edit = false;
    display_fill_screen(UI_BG);
    ui_asset_draw(&s_ui, UI_ASSET_ALL);
    options_open(HMI_MENU, it->arg);
}

void quick_back(void)
{
    page_radio();
}
