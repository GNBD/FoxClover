/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * UI shell.
 *   - 5x2 page-turned category grid (Settings top level)
 *   - category pages: rounded card rows with icon, label, subtitle and
 *     the live value / toggle / chevron
 *   - rounded level sliders for volume / brightness (top pill)
 *   - small non-blocking animation engine (ease-out slide)
 *
 * Everything shown here is a live value taken from the radio/board state;
 * there are no decorative badges.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "display.h"
#include "ui.h"
#include "ui_asset.h"
#include "ui_int.h"
#include "ui_shell.h"
#include "ui_quick.h"
#include "app.h"
#include "hmi.h"
#include "menu_data.h"
#include "band.h"
#include "eibi.h"
#include "audio.h"
#include "lang.h"
#include "ui_files.h"
#include "ui_addons.h"
#include "ui_lang.h"
#include "addons.h"
#include "ui_icons.h"
#include "ui_motion.h"

/* ------------------------------------------------------------------ 정의 */

bool s_anim_on = true;

/* 2.2.10: top pill overlay state (see pill_overlay_show) */
static uint16_t *s_pill_snap;
static bool      s_pill_on;
static uint32_t  s_pill_ms;
static int       s_pill_hmi = -1;
/* 2.2.11: last drawn pill parameters so the pill can be re-asserted on top
   after a partial strip redraw (no tear / flash under the pill). */
static int       s_pill_icon;
static char      s_pill_label[8];
static char      s_pill_value[8];
static int       s_pill_lvl;
static int       s_pill_max;
static bool      s_pill_dim;


enum {
    SH_OPT = 0,   /* 옵션 목록 열기 (page, arg) */
    SH_VOL,       /* 볼륨 슬라이더 */
    SH_BRT,       /* 밝기 슬라이더 */
    SH_ANIM,      /* 애니메이션 토글 */
    SH_TGL,       /* 즉시 토글 (arg = TG_*) */
    SH_ACT,       /* 라디오 동작 (arg = RM_*) */
    SH_PAGE,      /* 하위 화면 (arg = PG_*) */
    SH_STORE,     /* 현재 주파수를 프리셋에 저장 */
    SH_BACK,      /* 목록 맨 위: 한 단계 위로 */
    SH_RADIO,     /* 목록 맨 아래: 라디오 화면으로 */
    SH_THEME,     /* Theme: 2x2 시각 테마 선택기 (HMI_THEME) */
    SH_ADDON,     /* /flash/addons 의 .lua 자동 목록 항목: arg = addons_menu 인덱스 (2.2.0) */
};

/* 3x2 그리드에서 Add-ons 타일의 위치 (s_cats[] 순서) */
#define CAT_ADDONS 11

enum { REQ_ANY = 0, REQ_FM, REQ_AM, REQ_SSB, REQ_AMSSB };

enum {
    TG_RDS = 0, TG_STEREO, TG_DEEMPH, TG_LINEFLT,
    TG_BLE, TG_PSAVE, TG_AUTOBRT, TG_UNKNOWN, TG_ROOT,
};

enum {
    PG_WIFI = 0, PG_TIME, PG_FAV, PG_ATS, PG_EIBI, PG_SPLASH,
    PG_ABOUT, PG_CLOCK, PG_WEATHER, PG_BLERST,
    PG_FILES, PG_FILES_NEW, PG_FILES_REN, PG_FILES_DEL,
    PG_ADDON_SET, PG_LANG, PG_WHERE, PG_QUICKCFG, PG_BANDS, PG_ADDON_GET,
};

typedef struct {
    const char *label;
    const char *sub;
    uint8_t     kind;
    uint8_t     arg;
    uint8_t     page;      /* SH_OPT: 옵션 페이지 (HMI_MENU / HMI_SET) */
    uint8_t     req;       /* REQ_* */
} sh_entry_t;

typedef struct {
    const char *label;
    const char *tile;      /* 타일용 짧은 이름 (NULL 이면 label) */
    uint8_t     icon;
    uint8_t     launch;    /* 0 = 카테고리 열기, 그 외 = 바로 실행할 PG_* */
    uint8_t     count;
    const sh_entry_t *items;
} sh_cat_t;

#define ITEM(l, s, k, a)        { l, s, k, (uint8_t)(a), HMI_MENU, REQ_ANY }
#define ITEMR(l, s, k, a, r)    { l, s, k, (uint8_t)(a), HMI_MENU, (uint8_t)(r) }
#define ITEMS(l, s, k, a)       { l, s, k, (uint8_t)(a), HMI_SET, REQ_ANY }
#define ITEMSR(l, s, k, a, r)   { l, s, k, (uint8_t)(a), HMI_SET, (uint8_t)(r) }

/* ------------------------------------------------------------------ 메뉴 */

static const sh_entry_t R_RADIO[] = {
    ITEM("Band",      "Receive band",   SH_OPT, RM_BAND),
    ITEM("Mode",      "AM / FM / LSB / USB", SH_OPT, RM_MODE),
    ITEM("Step",      "Tuning step",    SH_OPT, RM_STEP),
    ITEM("Bandwidth", "IF filter",      SH_OPT, RM_BW),
    ITEMR("BFO",      "SSB offset",     SH_OPT, RM_BFO, REQ_SSB),
    ITEMR("RDS",      "Radio text data", SH_TGL, TG_RDS, REQ_FM),
    /* 2.2.2: restored FM Stereo row (TG_STEREO / RM_STEREO already existed) */
    ITEMR("FM Stereo", "Force mono / stereo", SH_TGL, TG_STEREO, REQ_FM),
    ITEMR("De-emphasis", "FM 50us / 75us", SH_TGL, TG_DEEMPH, REQ_FM),
    ITEM("AGC",       "Automatic gain", SH_OPT, RM_AGC),
};

static const sh_entry_t R_TUNE[] = {
    ITEM("Seek",      "Search next station", SH_ACT, RM_SEEK),
    ITEM("Scan",      "Spectrum scan of the band", SH_ACT, RM_SCAN),
    ITEMR("ATS",      "Auto store FM stations", SH_ACT, RM_ATS, REQ_FM),
    ITEM("ATS list",  "Found stations", SH_PAGE, PG_ATS),
};

static const sh_entry_t R_AUDIO[] = {
    ITEM("Volume",    "Speaker level",  SH_VOL, 0),
    ITEM("AGC",       "Automatic gain", SH_OPT, RM_AGC),
    ITEMR("AVC",      "AM/SSB max gain", SH_OPT, RM_AVC, REQ_AMSSB),
    ITEM("Soft mute", "Mute depth", SH_OPT, RM_SOFTMUTE),
    ITEMR("Line filter", "AM audio filter", SH_TGL, TG_LINEFLT, REQ_AM),
    ITEMR("Hi-Cut",   "FM high cut",   SH_OPT, RM_HICUT, REQ_FM),
    ITEM("Squelch",   "RSSI / SNR mute", SH_OPT, RM_SQUELCH),
};

static const sh_entry_t R_DISPLAY[] = {
    ITEM("Brightness", "Backlight level", SH_BRT, 0),
    ITEMSR("Auto brightness", "Follow local time", SH_TGL, TG_AUTOBRT, REQ_ANY),
    ITEMSR("Theme", "Clover / Lavender / Blue / Amber", SH_THEME, 0, REQ_ANY),
    ITEMSR("Quick items", "Choose items shown in Quick", SH_PAGE, PG_QUICKCFG, REQ_ANY),
    ITEMR("Animations", "Menu motion", SH_ANIM, 0, REQ_ANY),
    ITEMSR("Screen off", "Idle display timeout", SH_OPT, ST_SCREEN, REQ_ANY),
    /* 2.2.1: Sleep timer — 고정 카운트다운 / 일회용 (0~100 min, 0 = OFF) */
    ITEMSR("Sleep timer", "Auto power off", SH_OPT, ST_SLEEP, REQ_ANY),
    /* Bottom bar — 숨김(라디오 메인 화면 렌더는 그대로 둔다).
       설정 값을 되살리려면 아래 줄의 주석을 풀면 된다. */
    /* ITEMSR("Bottom bar", "Signal panel mode", SH_OPT, ST_SIGVIEW, REQ_ANY), */
    ITEMSR("Signal rate", "RSQ refresh", SH_OPT, ST_SIGDBG, REQ_ANY),
};

static const sh_entry_t R_NET[] = {
    ITEM("Wi-Fi",     "Access point / station", SH_PAGE, PG_WIFI),
    ITEMSR("Bluetooth", "Companion link", SH_TGL, TG_BLE, REQ_ANY),
    ITEMSR("Paired reset", "Forget paired devices", SH_PAGE, PG_BLERST, REQ_ANY),
};

/* Pro / RF: expert receiver settings in one screen. */
static const sh_entry_t R_PRO[] = {
    ITEM("AGC",         "Automatic gain (AUTO default)", SH_OPT, RM_AGC),
    ITEMR("AVC",         "AM/SSB max gain", SH_OPT, RM_AVC, REQ_AMSSB),
    ITEMR("De-emphasis", "FM 50us / 75us", SH_TGL, TG_DEEMPH, REQ_FM),
    ITEM("Soft mute",    "FM 0-31 dB / AM depth", SH_OPT, RM_SOFTMUTE),
    ITEM("Squelch",      "RSSI / SNR mute", SH_OPT, RM_SQUELCH),
    ITEMR("BFO",         "SSB offset", SH_OPT, RM_BFO, REQ_SSB),
    ITEMR("Hi-Cut",      "FM high cut", SH_OPT, RM_HICUT, REQ_FM),
};

static const sh_entry_t R_PRESET[] = {
    ITEM("Store station", "Save current frequency", SH_STORE, 0),
    ITEM("Favorites",  "Saved presets", SH_PAGE, PG_FAV),
    ITEM("ATS list",   "Auto stored stations", SH_PAGE, PG_ATS),
};

static const sh_entry_t R_FILES[] = {
    ITEM("Browse /flash", "Folders and files", SH_PAGE, PG_FILES),
    ITEM("New folder", "In the current folder", SH_PAGE, PG_FILES_NEW),
    ITEM("Rename", "Pick a file or folder", SH_PAGE, PG_FILES_REN),
    ITEM("Delete", "Remove with confirm", SH_PAGE, PG_FILES_DEL),
};

static const sh_entry_t R_ADDONS[] = {
    /* 2.2.3: top row — whitelisted catalog downloader (native C only). */
    ITEM("Get Add-ons", "Download from the FoxClover catalog", SH_PAGE,
         PG_ADDON_GET),
    ITEM("Add-on Settings", "Unknown sources and Root", SH_PAGE, PG_ADDON_SET),
};

static const sh_entry_t R_TOOLS[] = {
    ITEM("EiBi",      "Shortwave schedule", SH_PAGE, PG_EIBI),
    ITEM("About",     "Version and build", SH_PAGE, PG_ABOUT),
};

static const sh_entry_t R_SYSTEM[] = {
    ITEMSR("Battery",   "Status battery view", SH_OPT, ST_BATT, REQ_ANY),
    ITEMSR("CPU",       "Core clock", SH_OPT, ST_CPU, REQ_ANY),
    ITEM("Time",      "Set clock", SH_PAGE, PG_TIME),
    ITEMSR("UTC offset", "Local time zone", SH_OPT, ST_UTC, REQ_ANY),
    ITEMSR("Unit",      "MHz / kHz", SH_OPT, ST_UNIT, REQ_ANY),
    ITEMSR("Language",  "Interface language", SH_PAGE, PG_LANG, REQ_ANY),
    ITEM("Power save", "Lower clock and light", SH_TGL, TG_PSAVE),
};

/* Extras: Clock / Weather / Where? / Bands — 시계와 분리된 추가 기능 묶음 */
static const sh_entry_t R_EXTRAS[] = {
    ITEM("Clock",     "Large clock display", SH_PAGE, PG_CLOCK),
    ITEM("Weather",   "Forecast for your place", SH_PAGE, PG_WEATHER),
    ITEM("Where?",    "Receiver, station and grey line", SH_PAGE, PG_WHERE),
    ITEM("Bands",     "Propagation and band conditions", SH_PAGE, PG_BANDS),
};

#define CAT(l, ic, arr) { l, NULL, ic, 0, (uint8_t)(sizeof(arr) / sizeof(arr[0])), arr }
#define CATS(l, t, ic, arr) { l, t, ic, 0, (uint8_t)(sizeof(arr) / sizeof(arr[0])), arr }
#define CATL(l, t, ic, pg)   { l, t, ic, (uint8_t)(pg), 0, NULL }

/* 3x2 그리드: 6개 x 2페이지 (12 타일). */
static const sh_cat_t s_cats[] = {
    CAT("Radio",   0, R_RADIO),
    CAT("Tune",    1, R_TUNE),
    CAT("Audio",   2, R_AUDIO),
    CAT("Display", 3, R_DISPLAY),
    CATS("Pro / RF", "Pro/RF", 13, R_PRO),
    CAT("System",  8, R_SYSTEM),
    CAT("Network", 4, R_NET),
    CAT("Presets", 6, R_PRESET),
    CAT("Tools",   7, R_TOOLS),
    CAT("Extras", 10, R_EXTRAS),
    CATL("Files", NULL, 14, PG_FILES),
    CAT("Add-ons", 15, R_ADDONS),
};
#define CAT_COUNT ((int)(sizeof(s_cats) / sizeof(s_cats[0])))
#define GRID_COLS 3
#define GRID_ROWS 2
#define GRID_PER  (GRID_COLS * GRID_ROWS)

/* 3x2 타일 공통 지오메트리 (넉넉한 여백, 큰 둥근 칸) */
#define GRID_TW    98
#define GRID_TH    62
#define GRID_GAPX  6
#define GRID_GAPY  6
#define GRID_GX    ((UI_W - (GRID_COLS * GRID_TW + (GRID_COLS - 1) * GRID_GAPX)) / 2)
#define GRID_GY    24

/* ---------------------------------------------------------------- 상태 */

static int s_level;       /* 0 = 그리드, 1 = 카테고리 */
static int s_grid_cur;
static int s_cat;
static int s_cur;

#define CAT_ROWS 4

/* ------------------------------------------------------------- 애니메이션 */

static uint8_t  s_anim_kind;
static uint8_t  s_anim_step;
static int64_t  s_anim_t0_us;    /* 시작 시각 (esp_timer, us) */
static int64_t  s_anim_last_us;  /* 마지막으로 그린 프레임 시각 (us) */

/* 11 슬롯 x 17 ms = 187 ms. 슬롯마다 esp_timer_get_time() 의 절대 경과 시간으로
   위치를 계산하므로 flush 가 느려 슬롯을 건너뛰어도 애니메이션이 늘어나지
   않는다. 엔코더/버튼 입력이 오면 다음 틱에 바로 중단된다. */
#define ANIM_FRAMES    11
#define ANIM_SLOT_US   17000
#define ANIM_DUR_US    ((int64_t)ANIM_FRAMES * ANIM_SLOT_US)

static int s_shift_y;   /* 세로 슬라이드 오프셋 (애니메이션) */
static int s_anim_prev_y; /* 직전 프레임의 분할선 (dirty 스트립 시작 행) */

/* ---- 전환 스냅샷 (PSRAM) -------------------------------------------------
 * 끊김의 원인: ANIM_TO_RADIO 는 프레임마다 메인 화면 전체 + 메뉴 화면 전체를
 * 다시 그리고 108 KB 를 SPI 로 보냈다 (160 MHz 에서 두 번의 풀 재드로우).
 * 이제 전환을 시작할 때 출발/도착 프레임을 각각 한 번만 그려 PSRAM 에 복사해
 * 두고, 프레임마다 바뀌는 가로 조각만 memcpy 로 합성해 flush 한 번만 한다. */
#define ANIM_SNAP_BYTES ((size_t)UI_W * UI_H * sizeof(uint16_t))

static uint16_t *s_snap_src;    /* 출발 프레임 (메뉴/이전 화면) */
static uint16_t *s_snap_dst;    /* 도착 프레임 (메인/새 화면) */
static bool     s_anim_armed;   /* 이번 애니메이션의 스냅샷을 이미 찍었는가 */

static uint16_t *anim_snap_buf(uint16_t **p)
{
    if (!*p) {
        *p = (uint16_t *)heap_caps_malloc(ANIM_SNAP_BYTES,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return *p;
}

/* 스프라이트는 swap565(바이트 교환) 단어를 저장한다: 배경도 같은 형식으로
 * 채워야 한다. (uint32 두 단어씩 채워 memcpy 수준 속도를 유지) */
static inline void anim_fill_bg_rows(uint16_t *dst, int y, int rows)
{
    if (rows <= 0) {
        return;
    }
    uint16_t raw = (uint16_t)__builtin_bswap16(UI_BG);
    uint32_t pat = (uint32_t)raw | ((uint32_t)raw << 16);
    uint32_t *p = (uint32_t *)(dst + (size_t)y * UI_W);
    size_t n = (size_t)rows * UI_W / 2;
    for (size_t i = 0; i < n; ++i) {
        p[i] = pat;
    }
}

void anim_begin(int kind)
{
    if (!s_anim_on) {
        s_anim_kind = ANIM_NONE;
        return;
    }
    s_anim_kind = (uint8_t)kind;
    s_anim_step = 0;
    s_anim_armed = false;
    /* 첫 프레임은 다음 틱에 바로 그린다 */
    s_anim_t0_us = esp_timer_get_time();
    s_anim_last_us = s_anim_t0_us;
    /* 첫 프레임에서 바뀌기 시작하는 행: TO_RADIO 는 맨 위(0)부터,
       FORWARD 는 아직 0 px(맨 아래)에서 시작한다. */
    s_anim_prev_y = (kind == ANIM_FORWARD) ? UI_H : 0;
}

bool anim_busy(void)
{
    return s_anim_kind != ANIM_NONE;
}

void anim_cancel(void)
{
    s_anim_kind = ANIM_NONE;
    s_anim_step = 0;
    s_anim_armed = false;
    s_anim_prev_y = 0;
    /* 중간 프레임에서 멈췄을 수 있으므로 슬라이드 오프셋과 클립을 반드시
       되돌린다 (안 그러면 이후 모든 그리기가 아래로 밀린다) */
    s_shift_y = 0;
    display_clear_clip();
}

static void shell_draw_body(bool clear_bg, int dx);

/* 3x2 메뉴 → 메인: 메뉴가 아래로 미끄러져 내려가며 그 아래 메인 화면이 드러난다.
   (열 때의 아래→위 슬라이드의 거울. Animations 꺼짐이면 단일 flush 전환) */
static void shell_draw_radio_body(void)
{
    ui_asset_draw(&s_ui, UI_ASSET_ALL);
}

/* 스냅샷을 못 쓸 때(스프라이트/PSRAM 없음)만 쓰는 예전 경로:
   프레임마다 화면을 다시 그린다. */
static void anim_draw_legacy(int p, bool last)
{
    if (s_anim_kind == ANIM_TO_RADIO) {
        int dy = (UI_H * p) / 1000;
        display_clear_clip();
        if (dy >= UI_H) {
            s_shift_y = 0;
            display_fill_screen(UI_BG);
            shell_draw_radio_body();
            display_flush();
            s_anim_kind = ANIM_NONE;
            s_anim_armed = false;
            radio_enter_state();
            return;
        }
        display_fill_screen(UI_BG);
        shell_draw_radio_body();
        display_set_clip(0, (int16_t)dy, UI_W, (uint16_t)(UI_H - dy));
        display_fill_rect(0, (int16_t)dy, UI_W, (uint16_t)(UI_H - dy), UI_BG);
        s_shift_y = dy;
        shell_draw_body(false, 0);
        s_shift_y = 0;
        display_clear_clip();
        display_flush();
        return;
    }

    int dy = UI_H - (UI_H * p) / 1000;
    if (s_anim_kind == ANIM_BACK) {
        dy = -dy;
    }
    int y0 = (dy > 0) ? dy : 0;
    int h = UI_H - y0;
    if (h < 1) {
        h = 1;
    }
    s_shift_y = dy;
    display_set_clip(0, (int16_t)y0, UI_W, (uint16_t)h);
    display_fill_rect(0, (int16_t)y0, UI_W, (uint16_t)h, UI_BG);
    shell_draw_body(false, 0);
    display_clear_clip();
    s_shift_y = 0;
    display_flush();
    if (last) {
        s_anim_kind = ANIM_NONE;
        s_anim_armed = false;
    }
}

/* 전환 시작: 출발/도착 프레임을 한 장씩만 완성해 스냅샷으로 복사한다. */
static void anim_snap_arm(uint16_t *sprite)
{
    /* 1) 지금 스프라이트 = 출발 프레임 (메뉴/이전 화면) */
    memcpy(s_snap_src, sprite, ANIM_SNAP_BYTES);
    /* 2) 도착 프레임을 한 번만 완전히 그려 복사 */
    if (s_anim_kind == ANIM_TO_RADIO) {
        display_fill_screen(UI_BG);
        shell_draw_radio_body();
    } else {
        shell_draw_body(true, 0);
    }
    memcpy(s_snap_dst, sprite, ANIM_SNAP_BYTES);
    s_anim_armed = true;
}

void anim_tick(uint32_t now)
{
    (void)now;
    if (s_anim_kind == ANIM_NONE) {
        return;
    }
    /* 메뉴 슬라이드는 설정 화면(HMI_MENU) 전용이다. 그 사이에 다른 화면이
       열렸다면 프레임을 그리지 말고 즉시 끝낸다(아니면 새 화면 위에 메뉴가
       다시 그려진다). */
    if (s_hmi != HMI_MENU) {
        anim_cancel();
        return;
    }
    int64_t t_us = esp_timer_get_time();
    int64_t el = t_us - s_anim_t0_us;
    /* 첫 프레임은 즉시, 그 뒤로는 ~17 ms 슬롯마다 한 장 */
    if (s_anim_step > 0 && (t_us - s_anim_last_us) < ANIM_SLOT_US) {
        return;
    }
    s_anim_last_us = t_us;
    s_anim_step++;

    /* 절대 경과 시간 기반 보간: 슬롯을 건너뛰어도(느린 flush) 위치가
       따라오며, 끝은 항상 정확히 p == 1000 이다. */
    bool last = (el >= ANIM_DUR_US);
    int t = anim_time_t(el, ANIM_DUR_US);
    int p = anim_ease(t);

    uint16_t *sprite = display_sprite_words();
    if (!sprite || !anim_snap_buf(&s_snap_src) || !anim_snap_buf(&s_snap_dst)) {
        anim_draw_legacy(p, last);
        return;
    }
    if (!s_anim_armed) {
        anim_snap_arm(sprite);
    }
    /* anim_snap_arm() 이 도착 화면을 그리며 남긴 dirty 는 버리고, 이번
       프레임이 실제로 바꾼 영역만 정확히 표시한다 (dirty 는 flush 가 비운다). */
    display_clear_dirty();

    if (s_anim_kind == ANIM_TO_RADIO) {
        /* 메뉴가 아래로 dy 만큼 내려가고 위쪽에 메인이 드러난다.
           sprite [0,dy)   = 메인 스냅샷 [0,dy)        (위: 메인)
           sprite [dy,UI_H)= 메뉴 스냅샷 [0,UI_H-dy)  (아래: 내려간 메뉴) */
        int dy = (UI_H * p) / 1000;
        if (dy < 0) { dy = 0; }
        if (dy > UI_H) { dy = UI_H; }
        if (dy > 0) {
            memcpy(sprite, s_snap_dst, (size_t)dy * UI_W * sizeof(uint16_t));
        }
        if (dy < UI_H) {
            memcpy(sprite + (size_t)dy * UI_W, s_snap_src,
                   (size_t)(UI_H - dy) * UI_W * sizeof(uint16_t));
        }
        /* 바뀐 행은 직전 분할선(y0)부터 맨 아래까지 (dy 는 단조 증가) */
        int y0 = s_anim_prev_y;
        if (dy < y0) { y0 = dy; }
        if (y0 < UI_H) {
            display_mark_dirty(0, (int16_t)y0, UI_W, (uint16_t)(UI_H - y0));
        }
        display_flush();
        s_anim_prev_y = dy;
        if (dy >= UI_H) {
            /* 마지막 프레임 = 완성된 메인 화면 */
            s_anim_kind = ANIM_NONE;
            s_anim_armed = false;
            s_anim_prev_y = 0;
            radio_enter_state();
        }
        return;
    }

    if (s_anim_kind == ANIM_FORWARD) {
        /* 카테고리 페이지가 아래→위로 올라와 이전 화면을 덮는다.
           sprite [0,dy)   = 이전 화면 스냅샷 [0,dy)   (위: 남아 있는 옛 화면)
           sprite [dy,UI_H)= 새 화면 스냅샷 [0,UI_H-dy) (아래: 올라오는 새 화면) */
        int dy = UI_H - (UI_H * p) / 1000;
        if (dy < 0) { dy = 0; }
        if (dy > UI_H) { dy = UI_H; }
        if (dy > 0) {
            memcpy(sprite, s_snap_src, (size_t)dy * UI_W * sizeof(uint16_t));
        }
        if (dy < UI_H) {
            memcpy(sprite + (size_t)dy * UI_W, s_snap_dst,
                   (size_t)(UI_H - dy) * UI_W * sizeof(uint16_t));
        }
        /* 바뀐 행은 새 분할선부터 맨 아래까지 (dy 는 단조 감소) */
        int y0 = s_anim_prev_y;
        if (dy < y0) { y0 = dy; }
        if (y0 < UI_H) {
            display_mark_dirty(0, (int16_t)y0, UI_W, (uint16_t)(UI_H - y0));
        }
        display_flush();
        s_anim_prev_y = dy;
        if (last) {
            s_anim_kind = ANIM_NONE;
            s_anim_armed = false;
            s_anim_prev_y = 0;
        }
        return;
    }

    /* ANIM_BACK: 도착 화면이 위로 빠지며 아래가 배경으로 드러난다.
       sprite [0,UI_H-sh) = 도착 스냅샷 [sh,UI_H)
       sprite [UI_H-sh,UI_H) = 배경. 모든 행이 매 프레임 이동하므로 전체 전송. */
    int sh = UI_H - (UI_H * p) / 1000;
    if (sh < 0) { sh = 0; }
    if (sh > UI_H) { sh = UI_H; }
    if (sh < UI_H) {
        memcpy(sprite, s_snap_dst + (size_t)sh * UI_W,
               (size_t)(UI_H - sh) * UI_W * sizeof(uint16_t));
    }
    anim_fill_bg_rows(sprite, UI_H - sh, sh);
    display_invalidate_all();
    display_flush();
    if (last) {
        s_anim_kind = ANIM_NONE;
        s_anim_armed = false;
        s_anim_prev_y = 0;
    }
}

/* ------------------------------------------------------------------ 값 */

static bool entry_visible(const sh_entry_t *e)
{
    switch (e->req) {
    case REQ_FM:  return s_ui.mode == RADIO_MODE_FM;
    case REQ_AM:  return s_ui.mode == RADIO_MODE_AM;
    case REQ_SSB: return band_is_ssb(s_ui.mode);
    case REQ_AMSSB: return s_ui.mode == RADIO_MODE_AM || band_is_ssb(s_ui.mode);
    default:      return true;
    }
}

/* Wi-Fi / Network 목록에는 Back 줄도 Go to Radio 줄도 두지 않는다
   (홀드 Back 으로는 그대로 나간다). 예외는 이 한 곳에서만 관리한다. */
static bool cat_has_back(int cat)
{
    return cat != 6;        /* Network (Wi-Fi / Bluetooth) */
}

/* "Go to Radio" 는 Radio / Tune / Audio 세 카테고리에만 둔다 */
static bool cat_has_radio(int cat)
{
    return cat >= 0 && cat < 3 && cat_has_back(cat);
}

static int cat_visible_count(int cat)
{
    const sh_cat_t *c = &s_cats[cat];
    int n = (cat_has_back(cat) ? 1 : 0) + (cat_has_radio(cat) ? 1 : 0);
    for (int i = 0; i < c->count; ++i) {
        if (entry_visible(&c->items[i])) {
            ++n;
        }
    }
    if (cat == CAT_ADDONS) {
        n += addons_menu_count();     /* Back · Add-on Settings · .lua 목록 */
    }
    return n;
}

static const sh_entry_t s_back_row = {"Back", NULL, SH_BACK, 0, HMI_MENU,
                                      REQ_ANY};
static const sh_entry_t s_radio_row = {"Go to Radio", NULL, SH_RADIO, 0,
                                       HMI_MENU, REQ_ANY};

static const sh_entry_t *cat_item(int cat, int idx)
{
    const sh_cat_t *c = &s_cats[cat];
    int n = cat_visible_count(cat);
    int off = 0;
    if (cat_has_back(cat)) {
        if (idx <= 0) {
            return &s_back_row;
        }
        off = 1;
    }
    if (cat_has_radio(cat) && idx >= n - 1) {
        return &s_radio_row;
    }
    int want = idx - off;          /* 목록 항목 기준 0부터 */
    int k = 0;
    for (int i = 0; i < c->count; ++i) {
        if (!entry_visible(&c->items[i])) {
            continue;
        }
        if (k++ == want) {
            return &c->items[i];
        }
    }
    if (cat == CAT_ADDONS) {
        /* Back(0), Add-on Settings(1) 다음에 /flash/addons 의 .lua 가 알파벳순 */
        int d = want - k;
        if (d >= 0 && d < addons_menu_count()) {
            static sh_entry_t row;
            row.label = addons_menu_name(d);
            row.sub = NULL;
            row.kind = SH_ADDON;
            row.arg = (uint8_t)d;
            row.page = HMI_MENU;
            row.req = REQ_ANY;
            return &row;
        }
    }
    return NULL;
}

/* 토글 스위치 상태 */
static bool entry_toggle_on(const sh_entry_t *e)
{
    switch (e->kind) {
    case SH_ANIM: return s_anim_on;
    case SH_TGL:
        switch (e->arg) {
        case TG_RDS:     return s_rds_on;
        case TG_STEREO:  return !s_stereo_force;
        case TG_DEEMPH:  return s_deemph_75;
        case TG_LINEFLT: return radio_am_line_filter();
        case TG_BLE:     return s_ble_on;
        case TG_PSAVE:   return s_power_save;
        case TG_AUTOBRT: return s_auto_bright;
        case TG_UNKNOWN: return addons_unknown_sources();
        case TG_ROOT:    return addons_root();
        }
        break;
    default:
        break;
    }
    return false;
}

static bool entry_is_toggle(const sh_entry_t *e)
{
    if (e->kind == SH_ANIM) {
        return true;
    }
    return e->kind == SH_TGL;
}

/* 실제 값 문자열 */
static const char *entry_value(const sh_entry_t *e, char *buf, size_t n)
{
    buf[0] = '\0';
    switch (e->kind) {
    case SH_OPT:
        if (e->page == HMI_SET) {
            snprintf(buf, n, "%s", s_sbuf[e->arg]);
        } else {
            snprintf(buf, n, "%s", s_rbuf[e->arg]);
        }
        break;
    case SH_VOL:
        snprintf(buf, n, "%u", (unsigned)audio_get_volume());
        break;
    case SH_THEME:
        snprintf(buf, n, "%s", ui_theme_def_name(s_theme));
        break;    case SH_BRT:
        if (s_auto_bright) {
            snprintf(buf, n, "AUTO");
        } else {
            snprintf(buf, n, "%u%%", (unsigned)s_brightness);
        }
        break;
    case SH_ANIM:
        snprintf(buf, n, "%s", s_anim_on ? "ON" : "OFF");
        break;
    case SH_TGL:
        if (e->arg == TG_LINEFLT) {
            snprintf(buf, n, "%s", radio_am_line_filter() ? "ON" : "OFF");
        } else if (e->arg == TG_DEEMPH) {
            snprintf(buf, n, "%s", s_deemph_75 ? "75us" : "50us");
        } else if (e->arg == TG_AUTOBRT) {
            snprintf(buf, n, "%s", s_auto_bright ? "ON" : "OFF");
        } else {
            snprintf(buf, n, "%s", entry_toggle_on(e) ? "ON" : "OFF");
        }
        break;
    case SH_ADDON: {
        uint32_t sz = addons_menu_size(e->arg);
        if (sz >= 1024) {
            snprintf(buf, n, "%u.%uK", (unsigned)(sz / 1024),
                     (unsigned)((sz % 1024) * 10 / 1024));
        } else {
            snprintf(buf, n, "%u B", (unsigned)sz);
        }
        break;
    }
    case SH_PAGE:
        if (e->arg == PG_WIFI) {
            snprintf(buf, n, "%s",
                     (s_wifi_mode == 1) ? "AP" :
                     (s_wifi_mode == 2) ? "STA" : "OFF");
        } else if (e->arg == PG_BLERST) {
            snprintf(buf, n, "%s",
                     (s_ble_state == 2) ? "LINKED" : "IDLE");
        } else if (e->arg == PG_FAV) {
            int filled = 0;
            for (int i = 0; i < STORAGE_PRESET_SLOTS; ++i) {
                if (s_presets.slot[i].freq_hz != 0) {
                    ++filled;
                }
            }
            snprintf(buf, n, "%d", filled);
        } else if (e->arg == PG_ATS) {
            snprintf(buf, n, "%u", (unsigned)s_ats_list.count);
        }
        break;
    default:
        break;
    }
    return buf;
}

/* -------------------------------------------------------------- 아이콘 */

/* 24x24 도트 아이콘 (Lucide 실루엣, ui_icons.h): 마스크를 픽셀 그대로 찍는다.
   canvas()->fillRect 를 쓰므로 스프라이트 색 변환(swap565)은 LovyanGFX 가
   처리한다 — AA 텍스트 패스와 달리 여기서는 원시 버퍼를 만지지 않는다. */
static void sh_icon1(int id, int cx, int cy, uint16_t col)
{
    if (id < 0 || id > 16) {
        id = 0;
    }
    for (int row = 0; row < 24; ++row) {
        const char *line = UI_ICON[id][row];
        for (int c = 0; c < 24; ++c) {
            if (line[c] != '#') {
                continue;
            }
            display_fill_rect((int16_t)(cx - 12 + c), (int16_t)(cy - 12 + row),
                              1, 1, col);
        }
    }
}

static void sh_icon(int id, int cx, int cy, uint16_t col)
{
    sh_icon1(id, cx, cy, col);
}

/* 아이콘별 포인트 컬러 (Slate 토큰) */
static uint16_t icon_color(int id)
{
    switch (id) {
    case 0:  return UI_BLUE;    /* Radio */
    case 1:  return UI_GOLD;    /* Tune */
    case 2:  return UI_OK;      /* Audio */
    case 3:  return UI_WARN;    /* Display */
    case 4:  return UI_BLUE;    /* Network */
    case 5:  return UI_ACC;     /* Bluetooth */
    case 6:  return UI_GOLD;    /* Presets */
    case 7:  return UI_MUTED;   /* Tools */
    case 8:  return UI_FG;      /* System */
    case 9:  return UI_OK;      /* Decode */
    case 10: return UI_MUTED;   /* Clock */
    case 11: return UI_GOLD;    /* Weather */
    case 13: return UI_ACCENT_ALT;  /* Pro / RF (secondary accent) */
    case 14: return UI_ACC;     /* Files */
    case 15: return UI_RED;     /* Add-ons */
    default: return UI_MUTED;
    }
}

/* ------------------------------------------------------------ 헤더/공통 */

static void shell_header(const char *title, int page, int pages)
{
    char buf[24];
    buf[0] = '\0';
    if (pages > 1) {
        snprintf(buf, sizeof(buf), "%d/%d", page + 1, pages);
    }
    ui_topbar_draw(title, buf);
}

static void page_dots(int count, int cur, int y)
{
    y += s_shift_y;
    if (count < 2) {
        return;
    }
    int dw = 6;
    int gap = 5;
    int total = count * dw + (count - 1) * gap;
    int x = (UI_W - total) / 2;
    for (int i = 0; i < count; ++i) {
        display_fill_round_rect((int16_t)(x + i * (dw + gap)), (int16_t)y,
                                (uint16_t)dw, 3, 1,
                                (i == cur) ? UI_ACC : UI_LINE);
    }
}

static void draw_chevron(int x, int y, uint16_t col)
{
    display_draw_line((int16_t)x, (int16_t)y, (int16_t)(x + 4),
                      (int16_t)(y + 4), col);
    display_draw_line((int16_t)(x + 4), (int16_t)(y + 4), (int16_t)x,
                      (int16_t)(y + 8), col);
}

static void draw_switch(int x, int y, bool on, uint16_t bg)
{
    uint16_t track = on ? UI_OK : UI_TRACK;
    display_fill_round_rect((int16_t)x, (int16_t)y, 32, 16, 8, track);
    int kx = on ? (x + 16) : (x + 2);
    display_fill_round_rect((int16_t)kx, (int16_t)(y + 2), 12, 12, 6,
                            on ? UI_FG : UI_MUTED);
    (void)bg;
}

/* ---------------------------------------------------------------- 그리드 */

/* 메뉴 타일 하나 (부분 갱신에도 쓴다) */
static void grid_tile_draw(int idx, int dx)
{
    if (idx < 0 || idx >= CAT_COUNT) {
        return;
    }
    const int tw = GRID_TW;
    const int th = GRID_TH;
    const int gapx = GRID_GAPX;
    const int gapy = GRID_GAPY;
    const int gx = GRID_GX;
    const int gy = GRID_GY;
    /* 2페이지(idx >= GRID_PER)도 화면 안 좌표로 그려야 보인다 */
    int pos = idx % GRID_PER;
    int col = pos % GRID_COLS;
    int row = pos / GRID_COLS;
    int x = gx + col * (tw + gapx) + dx;
    int y = gy + row * (th + gapy) + s_shift_y;
    bool cur = (idx == s_grid_cur);
    uint16_t fill = cur ? UI_HSEL : UI_PANEL;
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)tw,
                            (uint16_t)th, 16, fill);
    display_draw_round_rect((int16_t)x, (int16_t)y, (uint16_t)tw,
                            (uint16_t)th, 16, cur ? UI_ACC : UI_LINE);
    sh_icon(s_cats[idx].icon, x + tw / 2, y + 24,
            cur ? UI_ACC_HI : icon_color(s_cats[idx].icon));
    char lbl[16];
    fit_text(lbl, sizeof(lbl),
             tr(s_cats[idx].tile ? s_cats[idx].tile : s_cats[idx].label),
             DISPLAY_FONT_SMALL, tw - 10);
    display_draw_text((int16_t)(x + tw / 2), (int16_t)(y + th - 19), lbl,
                      DISPLAY_FONT_SMALL, UI_FG, fill, DISPLAY_DATUM_TC);
}

static void grid_draw(bool clear_bg, int dx)
{
    if (clear_bg) {
        display_fill_screen(UI_BG);
    }
    int pages = (CAT_COUNT + GRID_PER - 1) / GRID_PER;
    int page = s_grid_cur / GRID_PER;
    shell_header(tr("Settings"), page, pages);

    for (int i = 0; i < GRID_PER; ++i) {
        int idx = page * GRID_PER + i;
        if (idx >= CAT_COUNT) {
            break;
        }
        grid_tile_draw(idx, dx);
    }
    page_dots(pages, page, UI_H - 8);
}

/* -------------------------------------------------------------- 카테고리 */

static void cat_draw(bool clear_bg, int dx)
{
    if (clear_bg) {
        display_fill_screen(UI_BG);
    }
    int n = cat_visible_count(s_cat);
    int pages = (n + CAT_ROWS - 1) / CAT_ROWS;
    int page = (n > 0) ? (s_cur / CAT_ROWS) : 0;
    shell_header(tr(s_cats[s_cat].label), page, pages);

    const int rh = 30;
    const int gap = 3;
    const int x0 = 6;
    const int w = UI_W - 12;
    int top = (s_cur / CAT_ROWS) * CAT_ROWS;

    for (int i = 0; i < CAT_ROWS; ++i) {
        int idx = top + i;
        if (idx >= n) {
            break;
        }
        const sh_entry_t *e = cat_item(s_cat, idx);
        if (!e) {
            break;
        }
        int y = 24 + i * (rh + gap) + s_shift_y;
        bool cur = (idx == s_cur);
        uint16_t fill = cur ? UI_HSEL : UI_PANEL;
        display_fill_round_rect((int16_t)(x0 + dx), (int16_t)y, (uint16_t)w,
                                (uint16_t)rh, 12, fill);
        if (cur) {
            display_draw_round_rect((int16_t)(x0 + dx), (int16_t)y,
                                    (uint16_t)w, (uint16_t)rh, 12, UI_ACC);
        }

        int ix = x0 + dx + 21;
        sh_icon(s_cats[s_cat].icon, ix, y + 15,
                cur ? UI_ACC_HI : icon_color(s_cats[s_cat].icon));

        char lbl[24];
        if (e->kind == SH_ADDON && addons_menu_is_pinned((int)e->arg)) {
            /* 핀된 항목은 이름 앞에 '*' 표식 */
            char raw[40];
            snprintf(raw, sizeof(raw), "* %s", e->label);
            fit_text(lbl, sizeof(lbl), raw, DISPLAY_FONT_SMALL, w - 120);
        } else {
            fit_text(lbl, sizeof(lbl), tr(e->label), DISPLAY_FONT_SMALL,
                     w - 120);
        }
        display_draw_text((int16_t)(x0 + dx + 40), (int16_t)(y + 3), lbl,
                          DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG, fill,
                          DISPLAY_DATUM_TL);
        if (e->sub) {
            char sub[40];
            fit_text(sub, sizeof(sub), tr(e->sub), DISPLAY_FONT_TINY,
                     w - 120);
            display_draw_text((int16_t)(x0 + dx + 40), (int16_t)(y + 19), sub,
                              DISPLAY_FONT_TINY, UI_MUTED, fill,
                              DISPLAY_DATUM_TL);
        }

        int right = x0 + dx + w - 12;
        if (entry_is_toggle(e)) {
            draw_switch(right - 32, y + 7, entry_toggle_on(e), fill);
        } else if (e->kind == SH_OPT || e->kind == SH_VOL ||
                   e->kind == SH_BRT) {
            char v[24];
            entry_value(e, v, sizeof(v));
            display_draw_text((int16_t)right, (int16_t)(y + 7), v,
                              DISPLAY_FONT_SMALL, cur ? UI_FG : UI_MUTED,
                              fill, DISPLAY_DATUM_TR);
        } else if (e->kind == SH_ADDON) {
            /* 자동 목록의 .lua: 오른쪽에 파일 크기만 작게 (실행은 누를 때) */
            char v[24];
            entry_value(e, v, sizeof(v));
            display_draw_text((int16_t)right, (int16_t)(y + 7), v,
                              DISPLAY_FONT_SMALL, cur ? UI_FG : UI_MUTED,
                              fill, DISPLAY_DATUM_TR);
        } else if (e->kind == SH_ACT) {
            /* 동작 실행: 화살표 없이 값만 */
        } else if (e->kind == SH_PAGE || e->kind == SH_STORE ||
                   e->kind == SH_THEME) {
            char v[24];
            entry_value(e, v, sizeof(v));
            if (v[0]) {
                display_draw_text((int16_t)(right - 10), (int16_t)(y + 7), v,
                                  DISPLAY_FONT_SMALL,
                                  cur ? UI_FG : UI_MUTED, fill,
                                  DISPLAY_DATUM_TR);
            }
            draw_chevron(right, y + 11, cur ? UI_ACC_HI : UI_MUTED);
        } else if (e->kind == SH_TGL) {
            char v[24];
            entry_value(e, v, sizeof(v));
            display_draw_text((int16_t)right, (int16_t)(y + 7), v,
                              DISPLAY_FONT_SMALL, cur ? UI_FG : UI_MUTED,
                              fill, DISPLAY_DATUM_TR);
        }
    }
    page_dots(pages, page, UI_H - 8);
    if (s_cat == CAT_ADDONS && addons_menu_count() == 0) {
        /* 빈 /flash/addons 폴더 안내 (Back / Get Add-ons / Add-on Settings 아래) */
        display_draw_text(UI_W / 2, 142, tr("No add-ons in /addons"),
                          DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    }
}

/* ---------------------------------------------------------------- 본문 */

static void shell_draw_body(bool clear_bg, int dx)
{
    /* 값 버퍼 갱신 (표시 값은 모두 실제 상태에서 계산) */
    rmenu_build();
    settings_build();
    if (s_level == 0) {
        grid_draw(clear_bg, dx);
    } else {
        cat_draw(clear_bg, dx);
    }
}

void shell_redraw(void)
{
    anim_cancel();
    s_pill_on = false;
    s_pill_hmi = -1;
    shell_draw_body(true, 0);
}

void shell_draw(void)
{
    anim_cancel();
    shell_draw_body(true, 0);
}

/* ------------------------------------------------------------- 이동/선택 */

static int grid_count(void)
{
    return CAT_COUNT;
}

void shell_move(int d)
{
    bool was_anim = anim_busy();
    anim_cancel();
    if (s_level == 0) {
        int n = grid_count();
        int prev = s_grid_cur;
        s_grid_cur = (s_grid_cur + d + n) % n;
        if (s_anim_on && !was_anim) {
            if (prev / GRID_PER != s_grid_cur / GRID_PER) {
                /* 페이지가 넘어가면 두 타일만으로는 부족하다: 전체를 다시 그린다 */
                shell_draw_body(true, 0);
                display_flush();
            } else {
                /* 같은 페이지: 바뀐 두 타일만 다시 그린다 */
                grid_tile_draw(prev, 0);
                grid_tile_draw(s_grid_cur, 0);
                display_flush();
            }
        } else {
            shell_draw_body(true, 0);
        }
    } else {
        int n = cat_visible_count(s_cat);
        if (n <= 0) {
            return;
        }
        int nc = s_cur + d;
        if (nc < 0) {
            nc = n - 1;
        } else if (nc >= n) {
            nc = 0;
        }
        s_cur = nc;
        cat_draw(true, 0);
    }
}

int shell_cat(void)
{
    return s_cat;
}

int shell_level(void)
{
    return s_level;
}

/* --- 하위 화면 실행 --- */

static void store_current(void)
{
    int slot = -1;
    for (int i = 0; i < STORAGE_PRESET_SLOTS; ++i) {
        if (s_presets.slot[i].freq_hz == 0) {
            slot = i;
            break;
        }
    }
    if (preset_index_for_freq(s_ui.freq_hz, s_ui.band_idx) >= 0) {
        toast("ALREADY SAVED");
    } else if (slot < 0) {
        toast("MEMORY FULL");
    } else {
        s_presets.slot[slot].freq_hz = s_ui.freq_hz;
        s_presets.slot[slot].band = (uint8_t)s_ui.band_idx;
        s_presets.slot[slot].mode = (uint8_t)s_ui.mode;
        if (s_presets.count < slot + 1) {
            s_presets.count = (uint8_t)(slot + 1);
        }
        storage_save_presets(&s_presets);
        mark_change();
        char t[24];
        snprintf(t, sizeof(t), "SAVED P%d", slot + 1);
        toast(t);
    }
    toast_redraw();
    anim_cancel();
    cat_draw(true, 0);
}

static void shell_page_open(int page)
{
    /* 하위 화면으로 넘어가기 전에 진행 중인 슬라이드를 끝낸다 */
    anim_cancel();
    switch (page) {
    case PG_WIFI:    open_wifi_app(); break;
    case PG_TIME:    open_time_set(); break;
    case PG_FAV:     open_favorites(); break;
    case PG_ATS:     open_ats_list(); break;
    case PG_EIBI:    open_eibi_app(); break;
    case PG_SPLASH:  open_splash_app(); break;
    case PG_ABOUT:   open_about(); break;
    case PG_CLOCK:   app_open_clock(); break;
    case PG_WEATHER: app_open_weather(); break;
    case PG_BLERST:  open_ble_rst_confirm(); break;
    case PG_FILES:   files_open(0); break;
    case PG_FILES_NEW: files_open_keypad(0); break;
    case PG_FILES_REN: files_open(1); break;
    case PG_FILES_DEL: files_open(2); break;
    case PG_ADDON_SET: addons_settings_open(); break;
    case PG_ADDON_GET: addons_get_open(); break;
    case PG_LANG:    lang_open(); break;
    case PG_WHERE:   where_open(); break;
    case PG_BANDS:   bands_open(); break;
    case PG_QUICKCFG: quick_cfg_open(); break;
    default: break;
    }
}

static void entry_activate(const sh_entry_t *e)
{
    switch (e->kind) {
    case SH_BACK:
        shell_press(true);
        break;
    case SH_RADIO:
        shell_close_to_radio();
        break;
    case SH_OPT:
        anim_cancel();
        options_open(e->page, e->arg);
        break;
    case SH_VOL:
        anim_cancel();
        open_volume(true);
        break;
    case SH_BRT:
        anim_cancel();
        open_brightness();
        break;
    case SH_ANIM:
        s_anim_on = !s_anim_on;
        mark_change();
        anim_cancel();
        cat_draw(true, 0);
        break;
    case SH_TGL:
        switch (e->arg) {
        case TG_RDS:
            opt_apply(HMI_MENU, RM_RDS, s_rds_on ? 1 : 0);
            break;
        case TG_STEREO:
            opt_apply(HMI_MENU, RM_STEREO, s_stereo_force ? 0 : 1);
            break;
        case TG_DEEMPH:
            opt_apply(HMI_MENU, RM_DEEMPH, s_deemph_75 ? 0 : 1);
            break;
        case TG_LINEFLT:
            opt_apply(HMI_MENU, RM_LINEFLT, radio_am_line_filter() ? 1 : 0);
            break;
        case TG_BLE:
            opt_apply(HMI_SET, ST_BLUETOOTH, s_ble_on ? 1 : 0);
            break;
        case TG_PSAVE:
            opt_apply(HMI_SET, ST_POWERSAVE, s_power_save ? 1 : 0);
            break;
        case TG_AUTOBRT:
            s_auto_bright = !s_auto_bright;
            brightness_apply();
            mark_change();
            break;
        case TG_UNKNOWN:
            addons_set_unknown_sources(!addons_unknown_sources());
            break;
        case TG_ROOT:
            addons_set_root(!addons_root());
            break;
        }
        anim_cancel();
        cat_draw(true, 0);
        break;
    case SH_ACT:
        menu_action_id(e->arg);
        break;
    case SH_STORE:
        store_current();
        break;
    case SH_PAGE:
        shell_page_open(e->arg);
        break;
    case SH_THEME:
        anim_cancel();
        theme_pick_open();
        break;
    case SH_ADDON:
        /* 2.2.13: 바로 실행하지 않고 6줄 동작 시트를 연다 (첫 항목 Run 이
           기본 선택이라 두 번 누르면 그대로 실행된다). Unknown sources /
           trust / -- @wifi 검사는 실행 시 addons_run_path 가 그대로 한다. */
        anim_cancel();
        addons_act_open((int)e->arg);
        break;
    default:
        break;
    }
}

void shell_press(bool long_press)
{
    if (long_press) {
        anim_cancel();
        if (s_level == 0) {
            shell_close_to_radio();
            return;
        }
        s_level = 0;
        if (s_anim_on) {
            anim_begin(ANIM_BACK);
        } else {
            shell_draw_body(true, 0);
        }
        return;
    }
    if (s_level == 0) {
        s_cat = s_grid_cur;
        /* 바로 실행하는 타일(Files 등): 카테고리 페이지 없이 곧장 연다 */
        if (s_cats[s_cat].launch) {
            shell_page_open(s_cats[s_cat].launch);
            return;
        }
        if (s_cat == CAT_ADDONS) {
            addons_menu_scan();       /* /flash/addons 의 .lua 다시 읽기 */
        }
        int n = cat_visible_count(s_cat);
        s_cur = 0;
        s_level = 1;
        s_nav_ms = now_ms();
        if (n <= 0) {
            s_level = 0;
            return;
        }
        if (s_anim_on) {
            anim_begin(ANIM_FORWARD);
        } else {
            shell_draw_body(true, 0);
        }
        return;
    }
    const sh_entry_t *e = cat_item(s_cat, s_cur);
    if (e) {
        entry_activate(e);
    }
}

/* --------------------------------------------------------------- 열기 */

void shell_close_to_radio(void)
{
    anim_cancel();
    if (!s_anim_on) {
        page_radio();              /* 단일 flush 로 즉시 전환 */
        return;
    }
    s_hmi = HMI_MENU;
    anim_begin(ANIM_TO_RADIO);
}

void shell_open(void)
{
    s_level = 0;
    s_grid_cur = 0;
    s_nav_ms = now_ms();
    s_hmi = HMI_MENU;
    s_toast[0] = '\0';
    ui_invalidate_noflush();
    if (s_anim_on) {
        anim_begin(ANIM_FORWARD);
    } else {
        shell_draw_body(true, 0);
    }
}

void shell_open_cat(int cat)
{
    if (cat < 0 || cat >= CAT_COUNT) {
        shell_open();
        return;
    }
    s_cat = cat;
    s_cur = 0;
    s_level = 1;
    s_nav_ms = now_ms();
    s_hmi = HMI_MENU;
    s_toast[0] = '\0';
    if (s_cat == CAT_ADDONS) {
        addons_menu_scan();
    }
    shell_draw_body(true, 0);
}

/* --------------------------------------------------- 레벨 슬라이더 */

/* 상단 가로 알약형 슬라이더 (볼륨 / 밝기 공용).
   화면 맨 위 한 줄만 덮어 주파수 히어로 카드는 그대로 보인다. */
static void top_pill_slider(int icon, const char *label, const char *value,
                            int level, int max_level, bool dim)
{
    /* 상단 칩 줄(CHIP_Y..)을 그대로 덮는 가로 알약.
       헤더와 주파수 히어로 카드는 가리지 않는다. */
    const int x = 6;
    const int y = CHIP_Y;
    const int w = UI_W - 12;
    const int h = CHIP_H;
    const uint16_t fill = UI_PANEL;

    display_fill_rect(0, 17, UI_W, CHIP_H + 2, UI_BG);
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            13, fill);
    display_draw_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            13, UI_LINE);

    sh_icon(icon, x + 22, y + h / 2, UI_ACC_HI);
    display_draw_text((int16_t)(x + 40), (int16_t)(y + 9), label,
                      DISPLAY_FONT_TINY, UI_MUTED, fill, DISPLAY_DATUM_TL);

    const int tx = x + 70;
    const int tw = w - 70 - 58;
    const int th = 6;
    const int ty = y + (h - th) / 2;
    display_fill_round_rect((int16_t)tx, (int16_t)ty, (uint16_t)tw,
                            (uint16_t)th, 3, UI_TRACK);
    int lv = level < 0 ? 0 : (level > max_level ? max_level : level);
    int fw = (tw - 4) * lv / (max_level > 0 ? max_level : 1);
    if (fw > 0) {
        display_fill_round_rect((int16_t)(tx + 2), (int16_t)(ty + 2),
                                (uint16_t)fw, (uint16_t)(th - 4), 1,
                                UI_ACC);
    }
    /* 2.2.10: the round 16x16 knob was removed — clean bar + number only. */

    display_draw_text((int16_t)(x + w - 14), (int16_t)(y + 5), value,
                      DISPLAY_FONT_SMALL, dim ? UI_MUTED : UI_FG, fill,
                      DISPLAY_DATUM_TR);
}

void slider_volume_draw(const ui_state_t *s)
{
    ui_draw_all(s);

    int vol = s->volume;
    if (vol < 0) { vol = 0; }
    if (vol > 63) { vol = 63; }
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", vol);
    top_pill_slider(2, "VOL", buf, vol, 63, false);
}

void slider_bright_draw(void)
{
    ui_draw_all(&s_ui);

    int lv = s_brightness;
    if (lv < 1) { lv = 1; }
    if (lv > 100) { lv = 100; }
    char buf[8];
    if (s_auto_bright) {
        snprintf(buf, sizeof(buf), "AUTO");
        top_pill_slider(3, "BRT", buf, lv, 100, true);
    } else {
        snprintf(buf, sizeof(buf), "%d%%", lv);
        top_pill_slider(3, "BRT", buf, lv, 100, false);
    }
}

/* ------------------------------------------------- 2.2.10 상단 바 오버레이
 * Web/app/BLE volume or brightness changes show the same top pill on top of
 * whatever screen is currently up (except boot splash, fatal error, Lua
 * add-on or the dedicated slider screens). Before drawing, the 25-row strip
 * (y 17..41) is snapshotted from the PSRAM sprite; when the 1.8 s timer runs
 * out the strip is put back byte-for-byte. Only stored when needed. */
#define PILL_SNAP_Y 17
#define PILL_SNAP_H (CHIP_H + 2)
#define PILL_SHOW_MS 1800u


static void pill_paint(void)
{
    top_pill_slider(s_pill_icon, s_pill_label, s_pill_value,
                    s_pill_lvl, s_pill_max, s_pill_dim);
}

bool ui_pill_active(void)
{
    return s_pill_on;
}

/* 2.2.11: a live redraw touched the pill row while the pill is up (e.g. the
   periodic ui_draw_band_meta of the radio screen, a stereo flip or a clock
   refresh): paint the pill again on top so the strip never flashes between
   the status chips and the pill. No snapshot, no flush here. */
void ui_pill_refresh(void)
{
    if (!s_pill_on || (int)s_hmi != s_pill_hmi) {
        return;
    }
    if (s_boot_splash || s_hmi == HMI_ERROR || s_hmi == HMI_LUA ||
        s_hmi == HMI_VOL || s_hmi == HMI_BRT) {
        return;
    }
    pill_paint();
}

/* 2.2.11: a full-screen redraw is about to replace everything (page change,
   ui_draw_all). Drop the pill without restoring the old snapshot — the new
   frame is already complete. */
void ui_pill_cancel(void)
{
    s_pill_on = false;
    s_pill_hmi = -1;
}

static void pill_overlay_show(int icon, const char *label, const char *value,
                              int level, int max_level, bool dim)
{
    if (s_boot_splash || s_hmi == HMI_ERROR || s_hmi == HMI_LUA ||
        s_hmi == HMI_VOL || s_hmi == HMI_BRT) {
        return;
    }
    uint16_t *sb = display_sprite_words();
    if (!sb) {
        return;
    }
    if (!s_pill_snap) {
        s_pill_snap = (uint16_t *)heap_caps_malloc(
            (size_t)UI_W * PILL_SNAP_H * 2u, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_pill_snap) {
            return;
        }
    }
    if (s_pill_on && (int)s_hmi != s_pill_hmi) {
        s_pill_on = false;              /* screen changed: old snapshot invalid */
    }
    if (!s_pill_on) {
        for (int i = 0; i < PILL_SNAP_H; ++i) {
            memcpy(s_pill_snap + (size_t)i * UI_W,
                   sb + (size_t)(PILL_SNAP_Y + i) * UI_W,
                   (size_t)UI_W * 2u);
        }
        s_pill_on = true;
    }
    s_pill_hmi = (int)s_hmi;
    s_pill_icon = icon;
    snprintf(s_pill_label, sizeof(s_pill_label), "%s", label ? label : "");
    snprintf(s_pill_value, sizeof(s_pill_value), "%s", value ? value : "");
    s_pill_lvl = level;
    s_pill_max = max_level;
    s_pill_dim = dim;
    pill_paint();
    display_flush();
    s_pill_ms = now_ms();
}

void ui_pill_show_volume(int level)
{
    int v = level;
    if (v < 0) { v = 0; }
    if (v > 63) { v = 63; }
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", v);
    pill_overlay_show(2, "VOL", buf, v, 63, false);
}

void ui_pill_show_bright(int level, bool auto_mode)
{
    int lv = level;
    if (lv < 1) { lv = 1; }
    if (lv > 100) { lv = 100; }
    char buf[8];
    if (auto_mode) {
        snprintf(buf, sizeof(buf), "AUTO");
        pill_overlay_show(3, "BRT", buf, lv, 100, true);
    } else {
        snprintf(buf, sizeof(buf), "%d%%", lv);
        pill_overlay_show(3, "BRT", buf, lv, 100, false);
    }
}

void ui_pill_tick(uint32_t now)
{
    if (!s_pill_on) {
        return;
    }
    if ((uint32_t)(now - s_pill_ms) < PILL_SHOW_MS) {
        return;
    }
    s_pill_on = false;
    if ((int)s_hmi != s_pill_hmi) {
        s_pill_hmi = -1;
        return;                 /* screen changed under the pill: leave it */
    }
    s_pill_hmi = -1;
    uint16_t *sb = display_sprite_words();
    if (sb && s_pill_snap) {
        for (int i = 0; i < PILL_SNAP_H; ++i) {
            memcpy(sb + (size_t)(PILL_SNAP_Y + i) * UI_W,
                   s_pill_snap + (size_t)i * UI_W,
                   (size_t)UI_W * 2u);
        }
        display_mark_dirty(0, PILL_SNAP_Y, UI_W, PILL_SNAP_H);
    }
    /* Refresh live values that changed while the pill covered the row.
       The radio status chips (VOL / STEREO / MODE) are redrawn here: the
       restored snapshot still carries the values from before the pill. */
    if (s_hmi == HMI_TUNE || s_hmi == HMI_SEEK) {
        ui_draw_band_meta(&s_ui);
        ui_draw_status(&s_ui);
    } else if (s_hmi == HMI_MENU && !anim_busy()) {
        shell_redraw();
    }
    display_flush();
}

/* 하위 화면에서 한 단계 돌아오기 (LONG) */
void shell_return(void)
{
    ui_invalidate_noflush();  /* 스프라이트만 지우고 완성 프레임과 한 번에 flush */
    if (s_cat < 0 || s_cat >= CAT_COUNT) {
        shell_open();
        return;
    }
    if (s_cats[s_cat].launch) {
        s_level = 0;
        s_grid_cur = s_cat;
    } else if (s_level < 1) {
        s_level = 1;
    }
    s_hmi = HMI_MENU;
    s_nav_ms = now_ms();
    s_toast[0] = '\0';
    if (s_level == 1 && s_cat == CAT_ADDONS) {
        addons_menu_scan();       /* 설정 화면에서 돌아올 때 목록 갱신 */
        if (s_cur >= cat_visible_count(s_cat)) {
            s_cur = 0;
        }
    }
    if (s_anim_on) {
        anim_begin(ANIM_BACK);
    } else {
        shell_draw_body(true, 0);
    }
}

/* 부팅 마지막: 스플래시에서 메인 화면으로.
   스플래시는 라디오 초기화·첫 RSQ 샘플·EiBi 방송국 조회까지 100% 끝난 뒤에만
   넘어간다. 백라이트 페이드아웃(~120 ms) → 어두운 상태에서 완성된 page_radio()
   프레임을 한 프레임에 atomic 으로 그려 flush (중간 빈-flush 없음) → 패널 래치
   여유 8 ms → ease-out 백라이트 페이드인(~240 ms). Animations 꺼짐이면 즉시
   단일 flush 전환. */
static void boot_fade(uint8_t from, uint8_t to, int ms, bool ease_out)
{
    if (ms <= 0) {
        display_set_backlight_level(to);
        return;
    }
    const int steps = 16;
    for (int i = 1; i <= steps; ++i) {
        int num = i * 1000 / steps;
        if (ease_out) {
            int u = 1000 - num;
            num = 1000 - (u * u) / 1000;   /* ease-out quad */
        }
        int v = (int)from + ((int)to - (int)from) * num / 1000;
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        display_set_backlight_level((uint8_t)v);
        int d = ms / steps;
        vTaskDelay(pdMS_TO_TICKS(d > 0 ? d : 1));
    }
    display_set_backlight_level(to);
}

void ui_boot_reveal(void)
{
    if (!s_anim_on) {
        s_boot_splash = false;  /* 2.2.1: page_radio 전에 스플래시 가드를 내린다 */
        page_radio();          /* 단일 flush 로 즉시 전환 (main 루프가 flush) */
        display_flush();
        return;
    }
    uint8_t lvl = s_brightness;
    if (lvl < 1) { lvl = 1; }
    if (lvl > 100) { lvl = 100; }
    boot_fade(lvl, 0, 120, false);
    /* 2.2.1: 백라이트가 0 이 된 지금부터 스플래시 화면은 끝이다. 상단바/배지
       가드(ui_draw_header / ui_asset_header / ui_draw_sleep_badge)가 완성
       프레임을 막지 않도록 여기서 s_boot_splash 를 내린다. */
    s_boot_splash = false;
    /* 어두운 동안 완성 프레임 한 장을 그리고 한 번만 전송한다 */
    page_radio();
    display_flush();
    vTaskDelay(pdMS_TO_TICKS(8));   /* 패널이 프레임을 래치할 잠깐 여유 */
    boot_fade(0, lvl, 240, true);   /* ease-out 페이드인 */
}
