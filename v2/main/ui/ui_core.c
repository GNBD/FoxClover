/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * UI core: theme, init, header and shared draw helpers.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include "display.h"
#include "ui.h"
#include "app.h"
#include "ui_custom.h"
#include "ui_runtime.h"
#include "eibi.h"
#include "ui_int.h"
#include "ui_tokens.h"
#include "ui_shell.h"
#include "hmi.h"
#include "addons.h"
#include "splash_brand.h"

/* 실행형 애드온이 화면·입력을 소유 중인가 (라디오 UI 가 덮지 않게) */
bool ui_addon_busy(void)
{
    return addons_capture_input();
}


int ui_mode_slot(radio_mode_t m)
{
    switch (m) {
    case RADIO_MODE_FM:  return 0;
    case RADIO_MODE_AM:  return 1;
    case RADIO_MODE_LSB: return 2;
    default:             return 3;
    }
}


const char *ui_mode_str(radio_mode_t m)
{
    switch (m) {
    case RADIO_MODE_FM:  return "FM";
    case RADIO_MODE_AM:  return "AM";
    case RADIO_MODE_LSB: return "LSB";
    case RADIO_MODE_USB: return "USB";
    }
    return "?";
}

const char *ui_bw_label(const ui_state_t *s)
{
    static const char *fm[]  = {"AUTO", "110K", "84K", "60K", "40K"};
    static const char *am[]  = {"6K", "4K", "3K", "2K", "1K", "1.8K", "2.5K"};
    static const char *ssb[] = {"1.2K", "2.2K", "3K", "4K", "500", "1K"};
    int slot = (s->mode == RADIO_MODE_FM) ? 0
             : (s->mode == RADIO_MODE_AM ? 1 : 2);
    switch (slot) {
    case 0:  return fm[s->bw_code % 5];
    case 1:  return am[s->bw_code % 7];
    default: return ssb[s->bw_code % 6];
    }
}

/* ------------------------------------------------------------- 공통 */

/* 마지막 UTF-8 문자 하나를 뺀 새 길이를 돌려준다.
   (항상 n 보다 작다: 호출부 fit_text 의 자르기 루프가 반드시 진행한다.) */
size_t utf8_len_before(const char *s, size_t n)
{
    if (!s || n == 0) {
        return 0;
    }
    size_t j = n;
    while (j > 0 && (((unsigned char)s[j - 1]) & 0xC0) == 0x80) {
        --j;                                /* 연속 바이트의 리드 앞까지 */
    }
    if (j == 0) {
        return 0;                           /* 고아 연속 바이트만 있음 */
    }
    return (j > 1) ? j - 1 : 0;             /* 리드 바이트 앞에서 자른다 */
}

uint16_t fit_text(char *out, size_t outsz, const char *text,
                         display_font_t font, int maxw)
{
    if (!out || outsz == 0) {
        return 0;
    }
    snprintf(out, outsz, "%s", text ? text : "");
    if (maxw <= 0) {
        out[0] = '\0';
        return 0;
    }
    size_t n = strlen(out);
    size_t orig = n;
    /* 안전장치: 문자 경계 계산이 실패해도 루프가 반드시 끝난다. */
    while (n > 0 && display_text_width(out, font) > (uint16_t)maxw) {
        size_t prev = n;
        n = utf8_len_before(out, n);
        if (n >= prev) {
            n = prev - 1;               /* 진행 보장 */
        }
        out[n] = '\0';
    }
    /* 잘린 경우에만 ASCII ".." 꼬리를 붙인다 (UTF-8 경계 유지,
       글꼴에 없는 문자는 쓰지 않는다). */
    if (n < orig && outsz > 3) {
        const uint16_t ew = display_text_width("..", font);
        size_t m = n;
        while (m > 0 &&
               display_text_width(out, font) + ew > (uint16_t)maxw) {
            size_t prev = m;
            m = utf8_len_before(out, m);
            if (m >= prev) {
                m = prev - 1;
            }
            out[m] = '\0';
        }
        if (m + 2 < outsz &&
            display_text_width(out, font) + ew <= (uint16_t)maxw) {
            out[m] = '.';
            out[m + 1] = '.';
            out[m + 2] = '\0';
        }
    }
    return display_text_width(out, font);
}

void panel(int x, int y, int w, int h, int r, uint16_t fill,
                  uint16_t border)
{
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            (uint16_t)r, fill);
    display_draw_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            (uint16_t)r, border);
}

void pill(int x, int y, const char *text, int maxw,
                 uint16_t fg, uint16_t bg)
{
    char buf[24];
    uint16_t tw = fit_text(buf, sizeof(buf), text, DISPLAY_FONT_TINY, maxw - 14);
    uint16_t w = (uint16_t)(tw + 14);
    display_fill_round_rect((int16_t)x, (int16_t)y, w, 14, 7, bg);
    display_draw_text((int16_t)(x + w / 2), (int16_t)(y + 3), buf,
                      DISPLAY_FONT_TINY, fg, bg, DISPLAY_DATUM_TC);
}

static void battery_pill(int x, int y, const battery_state_t *b)
{
    uint16_t col = UI_OK;
    if (b->percent <= 15) {
        col = UI_WARN;
    } else if (b->percent <= 35) {
        col = UI_GOLD;
    }
    panel(x, y, 26, 11, 3, UI_PANEL, UI_MUTED);
    display_fill_rect((int16_t)(x + 26), (int16_t)(y + 3), 2, 5, UI_MUTED);
    int fill = (b->percent * 20) / 100;
    if (fill > 0) {
        display_fill_round_rect((int16_t)(x + 2), (int16_t)(y + 2),
                                (uint16_t)fill, 7, 2, col);
    }
}

void bar(int x, int y, int w, int h, int value, int max_value,
                uint16_t color)
{
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            (uint16_t)(h / 2), UI_TRACK);
    if (max_value <= 0) {
        max_value = 1;
    }
    if (value < 0) {
        value = 0;
    }
    if (value > max_value) {
        value = max_value;
    }
    int fill = (w - 2) * value / max_value;
    if (fill > 0) {
        display_fill_round_rect((int16_t)(x + 1), (int16_t)(y + 1),
                                (uint16_t)fill, (uint16_t)(h - 2),
                                (uint16_t)((h - 2) / 2), color);
    }
}


/* ------------------------------------------------------------- 헤더 */

/* 상단바 왼쪽 절전/표시 마크: 화면 가장자리(x=0)에서 2px 띄워 잘리지 않게 한다.
   시계는 x=13 에서 시작하고 알림 슬롯은 x=44 그대로다. */
#define TB_MARK_X   5
#define TB_MARK_W   6

/* 저전압 배터리 문자 2초 교대 상태 (topbar_status_draw 가 읽는다) */
static bool s_batt_low_alt;
static bool s_batt_low(const ui_state_t *s);

void wifi_icon(int x, int y, uint16_t color, int bars)
{
    /* 배터리 아이콘 호출 막대: 호출 시마다 개수 변경 */
    static const uint8_t heights[4] = {3, 5, 7, 9};
    if (bars < 0) { bars = 0; }
    if (bars > 4) { bars = 4; }
    for (int i = 0; i < bars; ++i) {
        int h = heights[i];
        display_fill_rect((int16_t)(x + i * 3), (int16_t)(y + 9 - h), 2,
                          (uint16_t)h, color);
    }
}

/* 오른쪽 상태 묶음: 고정 슬롯, 고정 순서 [BLE] → [Wi-Fi] → [배터리 문자] → [배터리 아이콘].
   슬롯이 비어 있어도 다른 항목이 밀리지 않는다 (자리가 박혀 있어 흔들림 없음). */
static void topbar_status_draw(const ui_state_t *s)
{
    if (!s) {
        return;
    }

    /* 배터리: 아이콘은 x 290..318 고정, 문자는 x 284 우측 정렬.
       아이콘 색 로직(battery_pill)은 실기에서 정상 확인되어 그대로 둔다.
       저전압(<=3.70V)이면 문자 슬롯만 2초마다 LOW <-> 전압 으로 번갈아 쓴다. */
    if (s->have_battery) {
        battery_pill(TB_BATT_X, 4, &s->battery);

        char txt[12];
        uint16_t tc = UI_MUTED;
        bool show_text = false;
        txt[0] = '\0';
        switch (s->batt_view) {
        case 0:
            show_text = false;
            break;
        case 1:
            show_text = true;
            snprintf(txt, sizeof(txt), "%u.%02uV",
                     (unsigned)(s->battery.millivolt / 1000),
                     (unsigned)((s->battery.millivolt % 1000) / 10));
            break;
        case 4:
            show_text = true;
            snprintf(txt, sizeof(txt), "%u.%02uV",
                     (unsigned)(s->battery.millivolt / 1000),
                     (unsigned)((s->battery.millivolt % 1000) / 10));
            break;
        case 2:
        default:
            show_text = true;
            snprintf(txt, sizeof(txt), "%u%%", s->battery.percent);
            break;
        }
        if (s_batt_low(s)) {
            /* 저전압 경고는 문자 슬롯을 차지한다 (아이콘 전용 보기에서도) */
            if (s_batt_low_alt) {
                snprintf(txt, sizeof(txt), "%u.%02uV",
                         (unsigned)(s->battery.millivolt / 1000),
                         (unsigned)((s->battery.millivolt % 1000) / 10));
            } else {
                snprintf(txt, sizeof(txt), "LOW");
            }
            tc = UI_WARN;
            show_text = true;
        }
        if (show_text && txt[0]) {
            display_draw_text(TB_BATT_TX_R, 5, txt, DISPLAY_FONT_TINY, tc,
                              UI_BG, DISPLAY_DATUM_TR);
        }
    }

    /* Wi-Fi: 아이콘 x 222 고정 + 'sta' 라벨, AP 는 'ap' 우측 정렬 (x 254) */
    if (s->wifi_state == 1) {
        display_draw_text(TB_WIFI_R, 5, "ap", DISPLAY_FONT_TINY, UI_WARN,
                          UI_BG, DISPLAY_DATUM_TR);
    } else if (s_sta_connected && s->wifi_state == 2) {
        int bars = 0;
        int r = s->wifi_rssi;
        bars = (r >= -55) ? 4 : (r >= -65) ? 3 : (r >= -75) ? 2 : 1;
        wifi_icon(TB_WIFI_X, 4, UI_OK, bars);
        display_draw_text(TB_WIFI_X + 15, 5, "sta", DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
    }

    /* BLE: 고정 슬롯 x 208..216. 끊김=빨강, 연결=초록.
       9x11 룬을 y 중심 10 에 맞춰 시계/배터리 문자(y 5..14)와 같은 높이다. */
    if (s_ble_on) {
        uint16_t bc = (s_ble_state == 2) ? UI_OK : UI_RED;
        bt_rune(TB_BLE_X, 10, bc);
    }
}

/* 9x11 상태바 룬 — 메뉴 타일과 같은 외곽선을 픽셀 단위로 다시 찍은 것
   (24x24 원본은 tools/gen-bt-icon.py 가 같은 폴리곤에서 뽑는다) */
static const char *const BT_RUNE[11] = {
    "....#....",
    "....##...",
    ".##.###..",
    "..######.",
    "...####..",
    "....##...",
    "...####..",
    "..######.",
    ".##.###..",
    "....##...",
    "....#....",
};

void bt_rune(int x, int y, uint16_t col)
{
    const int top = y - 5;
    for (int r = 0; r < 11; ++r) {
        const char *row = BT_RUNE[r];
        for (int c = 0; c < 9; ++c) {
            if (row[c] == '#') {
                display_fill_rect((int16_t)(x + c), (int16_t)(top + r), 1, 1,
                                  col);
            }
        }
    }
}

/* 상단바 공용 구현 (아래에서 정의) — 헤더 함수들이 먼저 부른다 */
typedef struct {
    bool     valid;
    char     slot[64];      /* 알림이 없을 때 슬롯에 보여 줄 라벨/메시지 */
    uint16_t slot_col;
} topbar_cache_t;
static topbar_cache_t s_tb;     /* 마지막 ui_topbar_draw 상태 (슬롯 부분 갱신용) */

static void topbar_draw(const char *title, const char *slot, uint16_t slot_col);
static void topbar_slot_draw(void);

/* 메인 화면 상단 슬롯에 넣을 상태 메시지 (SEEK%/SEEK/ERR/SSB) */
static const char *header_msg_text(const ui_state_t *s, char *buf, size_t n,
                                   uint16_t *col)
{
    *col = UI_MUTED;
    if (!s) {
        return NULL;
    }
    if (!s->radio_ok) {
        *col = UI_WARN;
        return "ERR";
    }
    if (s->seeking) {
        int pct = 0;
        if (s->sw_max > 0) {
            pct = (s->sw_steps * 100) / s->sw_max;
            if (pct > 100) { pct = 100; }
        }
        snprintf(buf, n, "SEEK%d%%", pct);
        *col = UI_ACC;
        return buf;
    }
    if (s->seek_mode) {
        return "SEEK";
    }
    if (s->patch_missing) {
        *col = UI_WARN;
        return "SSB";
    }
    return NULL;
}

void draw_header_tabs(ui_tab_t tab, const ui_state_t *s)
{
    (void)tab;
    char mb[20];
    uint16_t mc = UI_MUTED;
    const char *msg = header_msg_text(s, mb, sizeof(mb), &mc);
    topbar_draw(NULL, msg ? msg : "", mc);
}

void draw_header_msg(const ui_state_t *s)
{
    char mb[20];
    uint16_t mc = UI_MUTED;
    const char *msg = header_msg_text(s, mb, sizeof(mb), &mc);
    if (!s_tb.valid) {
        return;
    }
    snprintf(s_tb.slot, sizeof(s_tb.slot), "%s", msg ? msg : "");
    s_tb.slot_col = mc;
    topbar_slot_draw();
}

/* ------------------------------------------------------------- RADIO */

uint16_t ui_pal[UI_P_COUNT];
uint16_t ui_alt_color = UI_SLATE_ACCENT_ALT;
uint16_t ui_alt_bg_color = UI_SLATE_ACCENT_ALT_BG;
uint16_t ui_on_acc_color = UI_SLATE_ON_ACC;

/* 8비트 색을 패널의 5-6-5 팔레트로 */
#define C8(r, g, b) UI_RGB(((r) >> 3), ((g) >> 2), ((b) >> 3))

static void theme_set_basic(uint16_t bg, uint16_t panel, uint16_t hl,
                            uint16_t hsel, uint16_t cell, uint16_t line,
                            uint16_t track, uint16_t fg, uint16_t muted,
                            uint16_t acc, uint16_t acc_hi, uint16_t gold,
                            uint16_t ok, uint16_t warn, uint16_t red,
                            uint16_t blue)
{
    ui_pal[UI_P_BG]     = bg;
    ui_pal[UI_P_PANEL]  = panel;
    ui_pal[UI_P_HL]     = hl;
    ui_pal[UI_P_HSEL]   = hsel;
    ui_pal[UI_P_CELL]   = cell;
    ui_pal[UI_P_LINE]   = line;
    ui_pal[UI_P_TRACK]  = track;
    ui_pal[UI_P_FG]     = fg;
    ui_pal[UI_P_MUTED]  = muted;
    ui_pal[UI_P_ACC]    = acc;
    ui_pal[UI_P_ACC_HI] = acc_hi;
    ui_pal[UI_P_GOLD]   = gold;
    ui_pal[UI_P_OK]     = ok;
    ui_pal[UI_P_WARN]   = warn;
    ui_pal[UI_P_RED]    = red;
    ui_pal[UI_P_BLUE]   = blue;
}

/* 4가지 다크 테마 (모두 어두운 바탕, 밝은/흰 테마 없음).
   0 Clover(기본) · 1 Lavender · 2 Blue · 3 Amber.
   커스텀 .layout 의 PAL 은 ui_runtime_apply_theme 가 덮어쓴다. */
typedef struct {
    const char *name;
    uint16_t bg, panel, hl, hsel, cell, line, track, fg, muted;
    uint16_t acc, acc_hi, gold, ok, warn, red, blue;
    uint16_t on_acc, alt, alt_bg;
} ui_theme_def_t;

static const ui_theme_def_t s_themes[UI_THEME_COUNT] = {
    /* 0 Clover — grass green primary + lavender secondary */
    { "Clover",
      0x08A3u, 0x1106u, 0x1988u, 0x19C6u, 0x1947u, 0x29EAu, 0x2188u,
      0xE77Eu, 0x8CD6u, 0x664Eu, 0x8F13u, 0xEE2Du, 0x664Eu, 0xED89u,
      0xE34Du, 0x7D9Cu, 0x08A3u, 0xBD7Eu, 0x2107u },
    /* 1 Lavender — soft lavender primary on deep plum slate */
    { "Lavender",
      0x1063u, 0x18A5u, 0x20E7u, 0x2929u, 0x2106u, 0x398Bu, 0x2928u,
      0xEF5Eu, 0x9C96u, 0xBD7Eu, 0xDE7Fu, 0xEE2Du, 0xBD7Eu, 0xED89u,
      0xE34Du, 0x7D9Cu, 0x1063u, 0x664Eu, 0x1985u },
    /* 2 Blue — Clover layout with a crisp eye-friendly blue */
    { "Blue",
      0x08A4u, 0x1105u, 0x1948u, 0x1189u, 0x1947u, 0x2A0Bu, 0x1989u,
      0xE77Eu, 0x8CD6u, 0x5D5Du, 0x9E5Eu, 0xEE2Du, 0x5D5Du, 0xED89u,
      0xE34Du, 0x7D9Cu, 0x0883u, 0xBD7Eu, 0x2107u },
    /* 3 Amber — warm amber DX theme */
    { "Amber",
      0x1881u, 0x20C1u, 0x2902u, 0x3942u, 0x2902u, 0x49C4u, 0x2922u,
      0xF75Bu, 0xB510u, 0xED89u, 0xF66Fu, 0xEE2Du, 0xED89u, 0xF509u,
      0xE34Du, 0x7D9Cu, 0x1881u, 0xBD7Eu, 0x2907u },
};

const char *ui_theme_def_name(int idx)
{
    if (idx < 0 || idx >= UI_THEME_COUNT) {
        idx = 0;
    }
    return s_themes[idx].name;
}

/* 테마 카드 미리보기용: idx 테마가 가진 실제 색 하나를 돌려준다.
   (전역 ui_pal 을 건드리지 않는다 — 카드마다 자기 테마 색으로 그린다) */
uint16_t ui_theme_pal(int theme, int slot)
{
    if (theme < 0 || theme >= UI_THEME_COUNT) {
        theme = 0;
    }
    const ui_theme_def_t *t = &s_themes[theme];
    switch (slot) {
    case UI_TS_ACC:    return t->acc;
    case UI_TS_ACC_HI: return t->acc_hi;
    case UI_TS_FG:     return t->fg;
    case UI_TS_MUTED:  return t->muted;
    case UI_TS_PANEL:  return t->panel;
    case UI_TS_HSEL:   return t->hsel;
    case UI_TS_LINE:   return t->line;
    case UI_TS_BG:     return t->bg;
    case UI_TS_ALT:    return t->alt;
    default:           return t->bg;
    }
}

void ui_theme_set(int theme)
{
    if (theme < 0 || theme >= UI_THEME_COUNT) {
        theme = 0;
    }
    const ui_theme_def_t *t = &s_themes[theme];
    theme_set_basic(t->bg, t->panel, t->hl, t->hsel, t->cell, t->line,
                    t->track, t->fg, t->muted, t->acc, t->acc_hi, t->gold,
                    t->ok, t->warn, t->red, t->blue);
    ui_on_acc_color = t->on_acc;
    ui_alt_color = t->alt;
    ui_alt_bg_color = t->alt_bg;
}

void ui_init(void)
{
    ui_theme_set(s_theme);
    display_fill_screen(UI_BG);
    display_flush();
}

/* 화면 전환·언어 변경 때 한 번 부른다.
 *  - 진행 중인 슬라이드/토스트 배경 캡처/자릿수 선택/볼륨 OSD/홀드 링을 모두 버리고
 *  - 클립을 풀고 스프라이트 전체를 배경색으로 지운 뒤 곧바로 패널에 전송한다.
 *  이어서 현재 화면을 그리면 이전 화면 픽셀이 남지 않는다.
 *  (일상적인 메인 화면의 부분 갱신은 건드리지 않는다.) */
void ui_invalidate_noflush(void)
{
    anim_cancel();
    toast_forget_bg();
    s_digit_mode = false;
    s_digit_swallow = false;
    s_vol_osd = false;
    s_hold_ring = false;
    s_tb.valid = false;          /* 화면을 비웠다: 다음 상단바 그림까지 슬롯 재그림 금지 */
    display_clear_clip();
    /* 스프라이트(PSRAM)만 배경색으로 지운다. 바로 이어 그릴 완성 화면과 함께
       한 번에 flush 되므로 빈 화면이 잠깐 패널에 뜨는 깜빡임이 없다.
       (display_fill_screen 은 전체 화면을 dirty 로 표시한다 → 다음 flush 는
        전체 화면을 보낸다.) */
    display_fill_screen(UI_BG);
}

void ui_invalidate(void)
{
    ui_invalidate_noflush();
    display_flush();
}

/* ============================================================ 상단바 + 알림 큐
 * 고정 슬롯(ui_int.h TB_*): 절전 표시 | 시계 x12 | 알림 슬롯 x44 w58 |
 * 가운데 제목 중심 150 w96 | BLE x208 | Wi-Fi x222 | 배터리 문자 우측 284 |
 * 배터리 아이콘 x290. 어느 슬롯이 비거나 내용이 바뀌어도 다른 슬롯은 움직이지 않는다.
 *
 * 알림 슬롯에는 짧은 이벤트 칩(SAVE 등)이 FIFO 로 하나씩 표시되고, 대기열이
 * 비면 슬롯은 원래 라벨(페이지 번호 / SEEK·ERR 메시지)로 조용히 돌아간다.
 * 상태가 바뀐 순간에만 슬롯 영역(58x16)을 다시 그리고, 평소 루프에서는 아무것도
 * 그리지 않는다 (정지 화면 잡음 0). */
#define NOTIF_Q     4
#define NOTIF_TEXT  12

typedef struct {
    char     text[NOTIF_TEXT];
    uint16_t fg;
    uint16_t bg;
    uint16_t ms;
    uint8_t  prio;          /* 클수록 먼저 (같으면 들어온 순서 = FIFO) */
} notif_item_t;

static notif_item_t s_nq[NOTIF_Q];
static int          s_nq_head;
static int          s_nq_count;
static bool         s_nq_showing;
static notif_item_t s_nq_cur;
static uint32_t     s_nq_start;

/* 알림 슬롯 그림: 칩이 있으면 칩, 없으면 라벨/메시지 */
static void topbar_slot_draw(void)
{
    /* 구분선(y 16)은 그대로 두고 y 0..15 만 지운다 */
    display_fill_rect(TB_SLOT_X, 0, TB_SLOT_W, HDR_H - 1, UI_BG);

    if (s_nq_showing) {
        char txt[NOTIF_TEXT];
        uint16_t tw = fit_text(txt, sizeof(txt), s_nq_cur.text,
                               DISPLAY_FONT_TINY, TB_SLOT_W - 10);
        int w = (int)tw + 10;
        if (w > TB_SLOT_W) {
            w = TB_SLOT_W;
        }
        display_fill_round_rect((int16_t)TB_SLOT_X, 2, (uint16_t)w, 13, 6,
                                s_nq_cur.bg);
        display_draw_text((int16_t)(TB_SLOT_X + w / 2), 3, txt,
                          DISPLAY_FONT_TINY, s_nq_cur.fg, s_nq_cur.bg,
                          DISPLAY_DATUM_TC);
        return;
    }
    if (s_tb.slot[0]) {
        char sb[64];
        fit_text(sb, sizeof(sb), s_tb.slot, DISPLAY_FONT_TINY, TB_SLOT_W);
        /* 2.2.11: short numeric page indicators ("1/6", "3/12") sit flush
           right inside the slot box, giving the clock clear air while
           keeping the title centred; word labels stay left-aligned. */
        bool numeric = sb[0] != '\0';
        for (const char *q = sb; *q; ++q) {
            if (!((*q >= '0' && *q <= '9') || *q == '/')) {
                numeric = false;
                break;
            }
        }
        if (numeric) {
            display_draw_text((int16_t)(TB_SLOT_X + TB_SLOT_W), 5, sb,
                              DISPLAY_FONT_TINY, s_tb.slot_col, UI_BG,
                              DISPLAY_DATUM_TR);
        } else {
            display_draw_text(TB_SLOT_X, 5, sb, DISPLAY_FONT_TINY,
                              s_tb.slot_col, UI_BG, DISPLAY_DATUM_TL);
        }
    }
}

/* 상단바 알림 슬롯만 다시 그린다 (캐시된 라벨은 마지막 ui_topbar_draw 값) */
void ui_topbar_slot_redraw(void)
{
    /* FoxClover 2.2.0: 부팅 스플래시가 떠 있는 동안에는 상단바 슬롯을
       그리지 않는다. 여기서 그린 픽셀이 다음 splash_progress 의 dirty
       영역과 합쳐져 페이드아웃 전에 상단바가 먼저 새어 나오는 것을 막는다.
       (ui_boot_reveal 의 page_radio 는 topbar_draw 를 직접 부르므로 영향 없음) */
    if (s_boot_splash) {
        return;
    }
    /* FoxClover 2.2.2: never draw the top-bar slot over an add-on screen.
       (SAVE chips pushed during an add-on were overwriting add-on pixels) */
    if (ui_addon_busy()) {
        return;
    }
    if (!s_tb.valid) {
        return;
    }
    topbar_slot_draw();
}

static void topbar_draw(const char *title, const char *slot, uint16_t slot_col)
{
    const ui_state_t *s = &s_ui;

    s_tb.valid = true;
    snprintf(s_tb.slot, sizeof(s_tb.slot), "%s", slot ? slot : "");
    s_tb.slot_col = slot_col;

    display_fill_rect(0, 0, UI_W, HDR_H, UI_BG);

    if (s_power_save) {
        display_fill_round_rect(TB_MARK_X, 4, TB_MARK_W, 9, 3, UI_OK);
        display_draw_line(TB_MARK_X, 12, TB_MARK_X + TB_MARK_W - 1, 5, UI_BG);
    } else {
        display_fill_round_rect(TB_MARK_X + 2, 4, 2, 9, 1, UI_ACC);
    }
    if (s->clock[0]) {
        display_draw_text(TB_CLOCK_X, 5, s->clock, DISPLAY_FONT_TINY, UI_FG,
                          UI_BG, DISPLAY_DATUM_TL);
    }

    topbar_slot_draw();

    if (title && title[0]) {
        char tb[32];
        fit_text(tb, sizeof(tb), title, DISPLAY_FONT_SMALL, TB_TITLE_MAXW);
        display_draw_text(TB_TITLE_CX, 1, tb, DISPLAY_FONT_SMALL, UI_FG, UI_BG,
                          DISPLAY_DATUM_TC);
    }

    topbar_status_draw(s);
    display_fill_rect(0, HDR_LINE_Y, UI_W, 1, UI_LINE);
}

/* 모든 화면/팝업 공통: 시계 + 알림 슬롯(라벨) + 제목 + BLE·Wi-Fi·배터리 */
void ui_topbar_draw(const char *title, const char *right)
{
    topbar_draw(title, right, UI_ACCENT_ALT);
}

/* ---- 알림 큐 API (ui.h) ---- */

/* 대기열에서 가장 우선순위 높은 항목 하나를 꺼내 표시 상태로 만든다. */
static bool notif_take_next(void)
{
    if (s_nq_count <= 0) {
        return false;
    }
    int best = 0;
    for (int i = 1; i < s_nq_count; ++i) {
        int idx = (s_nq_head + i) % NOTIF_Q;
        int bidx = (s_nq_head + best) % NOTIF_Q;
        if (s_nq[idx].prio > s_nq[bidx].prio) {
            best = i;
        }
    }
    int idx = (s_nq_head + best) % NOTIF_Q;
    s_nq_cur = s_nq[idx];
    for (int i = best; i < s_nq_count - 1; ++i) {
        s_nq[(s_nq_head + i) % NOTIF_Q] = s_nq[(s_nq_head + i + 1) % NOTIF_Q];
    }
    --s_nq_count;
    s_nq_showing = true;
    s_nq_start = now_ms();
    return true;
}

void ui_notif_push(const char *text, uint16_t fg, uint16_t bg, uint16_t ms,
                   uint8_t prio)
{
    if (!text || !*text || ms == 0) {
        return;
    }
    /* 2.2.2: add-on owns the whole screen; keep the slot untouched. */
    if (ui_addon_busy()) {
        return;
    }
    if (s_nq_showing && strcmp(s_nq_cur.text, text) == 0) {
        /* 같은 알림이 이미 떠 있다: 겹쳐 쌓지 않고 표시 시간만 연장 */
        s_nq_start = now_ms();
        return;
    }
    if (s_nq_count > 0) {
        int last = (s_nq_head + s_nq_count - 1) % NOTIF_Q;
        if (strcmp(s_nq[last].text, text) == 0) {
            return;             /* 대기열 끝에 같은 알림이 이미 있다 */
        }
    }
    if (s_nq_count >= NOTIF_Q) {
        /* 가득 차면 가장 오래된 대기 항목을 버린다 */
        s_nq_head = (s_nq_head + 1) % NOTIF_Q;
        --s_nq_count;
    }
    notif_item_t *it = &s_nq[(s_nq_head + s_nq_count) % NOTIF_Q];
    snprintf(it->text, sizeof(it->text), "%s", text);
    it->fg = fg;
    it->bg = bg;
    it->ms = ms;
    it->prio = prio;
    ++s_nq_count;
    if (!s_nq_showing) {
        notif_take_next();
        ui_topbar_slot_redraw();
    }
}

/* 메인 루프가 매 바퀴 부른다. 표시 중인 알림이 끝났을 때만 true (슬롯 재그림). */
bool ui_notif_tick(uint32_t now)
{
    if (ui_addon_busy()) {
        return false;           /* 2.2.2: leave notifications for after add-on */
    }
    if (!s_nq_showing) {
        return false;
    }
    if ((uint32_t)(now - s_nq_start) < s_nq_cur.ms) {
        return false;
    }
    s_nq_showing = false;
    notif_take_next();      /* 다음 알림이 대기 중이면 곧바로 이어서 표시 */
    if (!anim_busy()) {
        /* 슬라이드 애니메이션 중이면 마지막 프레임이 상단바를 다시 그린다 */
        ui_topbar_slot_redraw();
    }
    return true;
}

bool ui_notif_active(void)
{
    return s_nq_showing;
}

/* v2 공용 페이지 헤더: 상단바(시계/배터리/Wi-Fi 유지) + 가운데 제목 */
void ui_page_header(const char *title, const char *right)
{
    ui_topbar_draw(title, right);
}

/* ------------------------------------------------------- 배터리 저전압 문자
 * <=3.70V 이면 상단바 배터리 "문자" 슬롯만 2초마다 LOW <-> 전압 으로 번갈아
 * 표시한다. 아이콘 색(battery_pill) 로직은 건드리지 않는다.
 * 문자 슬롯(x 254..285, y 0..15)만 다시 그리고 나머지는 그리지 않는다. */
#define BATT_ALT_MS  2000u
#define BATT_SLOT_X0 254
#define BATT_SLOT_W  32

static uint32_t s_batt_alt_ms;
static bool s_batt_alt_valid;

static bool s_batt_low(const ui_state_t *s)
{
    return s && s->have_battery && s->battery.millivolt > 0 &&
           s->battery.millivolt <= 3700;
}

/* 순수 계산(호스트 테스트용): 저전압 문자 슬롯 문자열. */
void ui_batt_low_text(bool alt, uint16_t millivolt, char *out, size_t n)
{
    if (alt && millivolt > 0) {
        snprintf(out, n, "%u.%02uV", (unsigned)(millivolt / 1000),
                 (unsigned)((millivolt % 1000) / 10));
    } else {
        snprintf(out, n, "LOW");
    }
}

void ui_battery_text_tick(uint32_t now)
{
    const ui_state_t *s = &s_ui;
    if (!s_batt_low(s)) {
        s_batt_alt_valid = false;
        s_batt_low_alt = false;
        return;
    }
    if (!s_batt_alt_valid) {
        s_batt_alt_valid = true;
        s_batt_alt_ms = now;
        s_batt_low_alt = false;
        return;
    }
    if ((uint32_t)(now - s_batt_alt_ms) < BATT_ALT_MS) {
        return;
    }
    s_batt_alt_ms = now;
    s_batt_low_alt = !s_batt_low_alt;
    if (!s_tb.valid) {
        return;                 /* 상단바가 아직 안 그려졌으면 다음 전체 그림이 처리 */
    }
    char txt[12];
    ui_batt_low_text(s_batt_low_alt, s->battery.millivolt, txt, sizeof(txt));
    display_fill_rect(BATT_SLOT_X0, 0, BATT_SLOT_W, HDR_H - 1, UI_BG);
    display_draw_text(TB_BATT_TX_R, 5, txt, DISPLAY_FONT_TINY, UI_WARN, UI_BG,
                      DISPLAY_DATUM_TR);
}

/* ------------------------------------------------------- 두 가지 색 브랜드
 * Fox  -> lavender (#BAACF0)
 * Clover -> grass green (#66C973)
 * 합친 폭 기준으로 가운데 정렬한다. 스플래시·설정 시작·About 공용. */
void ui_draw_brand(int cx, int y, int font, uint16_t bg)
{
    display_font_t f = (display_font_t)font;
    char a[8], b[12];
    snprintf(a, sizeof(a), "%s", UI_BRAND_FOX);
    snprintf(b, sizeof(b), "%s", UI_BRAND_CLOVER);
    int wa = (int)display_text_width(a, f);
    int wb = (int)display_text_width(b, f);
    int x = cx - (wa + wb) / 2;
    display_draw_text((int16_t)x, (int16_t)y, a, f, UI_BRAND_FOX_COL, bg,
                      DISPLAY_DATUM_TL);
    display_draw_text((int16_t)(x + wa), (int16_t)y, b, f,
                      UI_BRAND_CLOVER_COL, bg, DISPLAY_DATUM_TL);
}

/* ------------------------------------------------------- 테마 반응형 스플래시
 * 선택한 테마에 따라 스플래시 가운데 워드마크가 달라진다 (splash_brand.h).
 *   Clover   -> "Clover"  한 가지 색  (#66C973)
 *   Lavender -> "Fox"     한 가지 색  (#BAACF0)
 *   Blue / Amber -> 두 가지 색 "FoxClover": Fox 는 라벤더 고정,
 *                   Clover 는 그 테마의 기본 accent (Blue #5FA8E8 / Amber #E8B04C)
 *   커스텀 .layout -> 고정 두 가지 색 "FoxClover" (ui_draw_brand) */
const char *ui_splash_word(int theme)
{
    return splash_word(theme);
}

void ui_draw_splash_brand(int cx, int y, int font, uint16_t bg)
{
    display_font_t f = (display_font_t)font;
    int theme = (int)s_theme;

    if (theme == SPLASH_THEME_CLOVER) {
        int w = (int)display_text_width(UI_BRAND_CLOVER, f);
        display_draw_text((int16_t)(cx - w / 2), (int16_t)y, UI_BRAND_CLOVER,
                          f, UI_BRAND_CLOVER_COL, bg, DISPLAY_DATUM_TL);
        return;
    }
    if (theme == SPLASH_THEME_LAVENDER) {
        int w = (int)display_text_width(UI_BRAND_FOX, f);
        display_draw_text((int16_t)(cx - w / 2), (int16_t)y, UI_BRAND_FOX,
                          f, UI_BRAND_FOX_COL, bg, DISPLAY_DATUM_TL);
        return;
    }
    if (splash_theme_two_tone(theme)) {
        int wa = (int)display_text_width(UI_BRAND_FOX, f);
        int wb = (int)display_text_width(UI_BRAND_CLOVER, f);
        int x = cx - (wa + wb) / 2;
        display_draw_text((int16_t)x, (int16_t)y, UI_BRAND_FOX, f,
                          UI_BRAND_FOX_COL, bg, DISPLAY_DATUM_TL);
        display_draw_text((int16_t)(x + wa), (int16_t)y, UI_BRAND_CLOVER, f,
                          UI_ACC, bg, DISPLAY_DATUM_TL);
        return;
    }
    ui_draw_brand(cx, y, font, bg);   /* custom palette: fixed two-tone */
}

/* ------------------------------------------------------- 스플래시 색 채우기 (2.1.0)
 * 로딩 바 대신 워드마크 자체를 왼쪽에서 오른쪽으로 칠한다.
 *   1) 전체 폭을 회색(UI_MUTED) 워드마크로 먼저 그린다.
 *   2) pct(0..100) 만큼의 가로 클립 안에만 테마 색 워드마크를 덧그린다.
 *   워드마크 밴드만 건드리고(추가 RAM 0), 진행 값이 커지기만 하므로
 *   이전에 칠한 색 위로 더 넓은 색이 덮여 잔상 없이 매끄럽게 채워진다. */

/* 현재 테마 워드마크의 가로 위치·폭·높이 (글자 박스 기준). */
void ui_splash_brand_rect(int cx, int y, int font, int *x, int *w, int *h)
{
    (void)y;
    display_font_t f = (display_font_t)font;
    int theme = (int)s_theme;
    int wa, wb = 0;
    if (theme == SPLASH_THEME_CLOVER) {
        wa = (int)display_text_width(UI_BRAND_CLOVER, f);
    } else if (theme == SPLASH_THEME_LAVENDER) {
        wa = (int)display_text_width(UI_BRAND_FOX, f);
    } else {
        wa = (int)display_text_width(UI_BRAND_FOX, f);
        wb = (int)display_text_width(UI_BRAND_CLOVER, f);
    }
    int total = wa + wb;
    if (x) {
        *x = cx - total / 2;
    }
    if (w) {
        *w = total;
    }
    if (h) {
        *h = (int)display_font_height(f);
    }
}

/* muted=true: 한 가지 회색(mono), muted=false: 테마 색 워드마크 */
static void splash_brand_paint(int cx, int y, display_font_t f, uint16_t bg,
                               bool muted, uint16_t mono)
{
    int theme = (int)s_theme;
    if (theme == SPLASH_THEME_CLOVER) {
        int w = (int)display_text_width(UI_BRAND_CLOVER, f);
        display_draw_text((int16_t)(cx - w / 2), (int16_t)y, UI_BRAND_CLOVER,
                          f, muted ? mono : UI_BRAND_CLOVER_COL, bg,
                          DISPLAY_DATUM_TL);
        return;
    }
    if (theme == SPLASH_THEME_LAVENDER) {
        int w = (int)display_text_width(UI_BRAND_FOX, f);
        display_draw_text((int16_t)(cx - w / 2), (int16_t)y, UI_BRAND_FOX,
                          f, muted ? mono : UI_BRAND_FOX_COL, bg,
                          DISPLAY_DATUM_TL);
        return;
    }
    int wa = (int)display_text_width(UI_BRAND_FOX, f);
    int wb = (int)display_text_width(UI_BRAND_CLOVER, f);
    int x = cx - (wa + wb) / 2;
    display_draw_text((int16_t)x, (int16_t)y, UI_BRAND_FOX, f,
                      muted ? mono : UI_BRAND_FOX_COL, bg, DISPLAY_DATUM_TL);
    if (muted) {
        display_draw_text((int16_t)(x + wa), (int16_t)y, UI_BRAND_CLOVER, f,
                          mono, bg, DISPLAY_DATUM_TL);
    } else if (splash_theme_two_tone(theme)) {
        display_draw_text((int16_t)(x + wa), (int16_t)y, UI_BRAND_CLOVER, f,
                          UI_ACC, bg, DISPLAY_DATUM_TL);
    } else {
        display_draw_text((int16_t)(x + wa), (int16_t)y, UI_BRAND_CLOVER, f,
                          UI_BRAND_CLOVER_COL, bg, DISPLAY_DATUM_TL);
    }
}

void ui_draw_splash_wipe(int cx, int y, int font, uint16_t bg, int pct)
{
    display_font_t f = (display_font_t)font;
    int x = 0, w = 0, h = 0;
    ui_splash_brand_rect(cx, y, font, &x, &w, &h);

    /* 1) 회색 바탕 워드마크 (전체 폭) */
    splash_brand_paint(cx, y, f, bg, true, UI_MUTED);

    /* 2) pct 만큼만 가로 클립 안에 테마 색 워드마크를 덧그린다 */
    int cw = splash_wipe_clip_w(w, pct);
    if (cw > 0) {
        display_set_clip((int16_t)x, (int16_t)(y - 4), (uint16_t)cw,
                         (uint16_t)(h + 8));
        splash_brand_paint(cx, y, f, bg, false, 0);
        display_clear_clip();
    }
}

void ui_draw_header(const ui_state_t *s)
{
    if (ui_custom_active() || s_boot_splash) {
        return;      /* 2.2.1: 스플래시가 떠 있는 동안 상단바를 그리지 않는다.
                        (배터리 폴링 등 부팅 중 조각 그리기가 스플래시 위에
                        새는 것을 막는다. ui_boot_reveal 이 page_radio 전에
                        s_boot_splash 를 내린다) */
    }
    draw_header_tabs(UI_TAB_RADIO, s);
    draw_header_msg(s);
}

void ui_fmt_freq(const ui_state_t *s, char *num, size_t n,
                     const char **unit)
{
    if (s->mode == RADIO_MODE_FM) {
        /* FM은 MHz 단위로 소수점 두 자리 표시 */
        snprintf(num, n, "%lu.%02lu",
                 (unsigned long)(s->freq_hz / 1000000),
                 (unsigned long)((s->freq_hz / 10000) % 100));
        *unit = "MHz";
    } else if (s->unit_mode == 1) {
        if (band_is_ssb(s->mode)) {
            snprintf(num, n, "%lu.%02lu",
                     (unsigned long)(s->freq_hz / 1000),
                     (unsigned long)((s->freq_hz % 1000) / 10));
        } else {
            snprintf(num, n, "%lu", (unsigned long)(s->freq_hz / 1000));
        }
        *unit = "kHz";
    } else {
        if (band_is_ssb(s->mode)) {
            snprintf(num, n, "%lu.%05lu",
                     (unsigned long)(s->freq_hz / 1000000),
                     (unsigned long)((s->freq_hz / 10) % 100000));
        } else {
            snprintf(num, n, "%lu.%03lu",
                     (unsigned long)(s->freq_hz / 1000000),
                     (unsigned long)((s->freq_hz / 1000) % 1000));
        }
        *unit = "MHz";
    }
}




/* --------------------------------------------------- 좌우 분할 (가운데 70%) */


void ui_fmt_step(const ui_state_t *s, char *buf, size_t n)
{
    if (s->step_hz <= 0) {
        snprintf(buf, n, "BAND");
    } else if (s->step_hz == 10) {
        snprintf(buf, n, "0.01K");
    } else if (s->step_hz == 100) {
        snprintf(buf, n, "0.1K");
    } else if (s->step_hz % 1000 == 0) {
        snprintf(buf, n, "%dK", s->step_hz / 1000);
    } else {
        snprintf(buf, n, "%dH", s->step_hz);
    }
}
