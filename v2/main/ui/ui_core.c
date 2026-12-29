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

    /* 배터리: 아이콘은 x 290..318 고정, 문자는 x 284 우측 정렬 */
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
        if (s->battery.millivolt > 0 && s->battery.millivolt <= 3700) {
            /* 저전압 경고는 문자 슬롯을 차지한다 (아이콘 전용 보기에서도) */
            snprintf(txt, sizeof(txt), "LOW");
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

    /* BLE: 고정 슬롯 x 208..216. 끊김=빨강, 연결=초록 */
    if (s_ble_on) {
        uint16_t bc = (s_ble_state == 2) ? UI_OK : UI_RED;
        bt_rune(TB_BLE_X, 11, bc);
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

/* 단일 다크 테마(Slate) — 모든 화면이 같은 팔레트를 쓴다.
   인자는 예전 NVS 값 호환을 위해 남겨 두지만 팔레트는 하나뿐이다.
   (커스텀 .layout 의 PAL 은 ui_runtime_apply_theme 가 덮어쓴다.) */
void ui_theme_set(int theme)
{
    (void)theme;
    theme_set_basic(UI_SLATE_BG, UI_SLATE_PANEL, UI_SLATE_HL,
                    UI_SLATE_HSEL, UI_SLATE_CELL, UI_SLATE_LINE,
                    UI_SLATE_TRACK, UI_SLATE_FG, UI_SLATE_MUTED,
                    UI_SLATE_ACC, UI_SLATE_ACC_HI, UI_SLATE_GOLD,
                    UI_SLATE_OK, UI_SLATE_WARN, UI_SLATE_RED,
                    UI_SLATE_BLUE);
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
void ui_invalidate(void)
{
    anim_cancel();
    toast_forget_bg();
    s_digit_mode = false;
    s_digit_swallow = false;
    s_vol_osd = false;
    s_hold_ring = false;
    s_tb.valid = false;          /* 화면을 비웠다: 다음 상단바 그림까지 슬롯 재그림 금지 */
    display_clear_clip();
    display_fill_screen(UI_BG);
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
        display_draw_text(TB_SLOT_X, 5, sb, DISPLAY_FONT_TINY, s_tb.slot_col,
                          UI_BG, DISPLAY_DATUM_TL);
    }
}

/* 상단바 알림 슬롯만 다시 그린다 (캐시된 라벨은 마지막 ui_topbar_draw 값) */
void ui_topbar_slot_redraw(void)
{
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
        display_fill_round_rect(4, 4, 7, 9, 3, UI_OK);
        display_draw_line(4, 12, 10, 5, UI_BG);
    } else {
        display_fill_round_rect(5, 4, 2, 9, 1, UI_ACC);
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

void ui_draw_header(const ui_state_t *s)
{
    if (ui_custom_active()) {
        return;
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
