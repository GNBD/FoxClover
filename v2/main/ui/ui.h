/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * 페이지형 UI (320x170).
 *
 *   RADIO  : 큰 주파수 + S/N 미터 + RDS + 하단 상태
 *   MENU   : 라디오 옵션 리스트 (BAND/MODE/BW/STEP/SEEK/PRESET/STORE/ATS/RDS/...)
 *   SET    : 하드웨어/잡설정 리스트 (BRIGHT/SLEEP/BATT)
 *
 * 값을 바꿀 때는 세로 옵션 목록 오버레이로 전체 선택지를 한눈에 보여준다.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "band.h"
#include "si4732.h"
#include "battery.h"
#include "rds.h"
#include "weather.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_W 320
#define UI_H 170

/* 다크 팔레트 (테마 0) */
#define UI_RGB(r, g, b) \
    ((uint16_t)(((((r) & 31) << 11) | (((g) & 63) << 5) | ((b) & 31))))

enum {
    UI_P_BG = 0, UI_P_PANEL, UI_P_HL, UI_P_HSEL, UI_P_CELL,
    UI_P_LINE, UI_P_TRACK, UI_P_FG, UI_P_MUTED, UI_P_ACC,
    UI_P_ACC_HI, UI_P_GOLD, UI_P_OK, UI_P_WARN, UI_P_RED,
    UI_P_BLUE, UI_P_COUNT
};

extern uint16_t ui_pal[UI_P_COUNT];

#define UI_BG       (ui_pal[UI_P_BG])
#define UI_PANEL    (ui_pal[UI_P_PANEL])
#define UI_HL       (ui_pal[UI_P_HL])
#define UI_HSEL     (ui_pal[UI_P_HSEL])
#define UI_CELL     (ui_pal[UI_P_CELL])
#define UI_LINE     (ui_pal[UI_P_LINE])
#define UI_TRACK    (ui_pal[UI_P_TRACK])
#define UI_FG       (ui_pal[UI_P_FG])
#define UI_MUTED    (ui_pal[UI_P_MUTED])
#define UI_ACC      (ui_pal[UI_P_ACC])
#define UI_ACC_HI   (ui_pal[UI_P_ACC_HI])
#define UI_GOLD     (ui_pal[UI_P_GOLD])
#define UI_OK       (ui_pal[UI_P_OK])
#define UI_WARN     (ui_pal[UI_P_WARN])
#define UI_RED      (ui_pal[UI_P_RED])
#define UI_BLUE     (ui_pal[UI_P_BLUE])
#define UI_BLACK   0x0000

#define UI_SIDE_ROWS 5
#define UI_OPT_ROWS  5
#define UI_OPT_MAX   128

typedef enum {
    UI_TAB_RADIO = 0,
    UI_TAB_MENU,
    UI_TAB_SET,
    UI_TAB_COUNT
} ui_tab_t;

typedef struct {
    const char *id;
    const char *name;
    const char *glyph;
    uint8_t     glyph_font;
    bool        needs_radio;
    void      (*launch)(void);
} ui_app_t;

typedef struct {
    int band_idx;
    uint32_t      freq_hz;
    radio_mode_t  mode;
    uint8_t       volume;        /* 0–63 */
    uint8_t       bw_code;
    int           step_hz;
    int16_t       bfo_hz;
    int           preset_slot;   /* -1 = 없음 */
    int           ats_slot;      /* ATS 매칭 슬롯 -1=없음 */
    bool          radio_ok;
    bool          patch_missing;
    bool          seeking;
    bool          seek_mode;
    int           sw_steps;
    int           sw_max;
    bool          stereo;
    bool          rds_on;
    bool          have_rsq;
    si4732_rsq_t  rsq;
    const rds_info_t *rds;
    bool          list_mode;     /* FAV/ATS 목록 표시 중 → hold=delete */
    battery_state_t battery;
    bool          have_battery;
    uint8_t       batt_view;     /* 0=icon,1=volt,2=%,3=%+icon,4=volt+icon */
    uint8_t       unit_mode;     /* 0=MHz, 1=kHz */
    char          clock[6];      /* "HH:MM" */
    char          date[12];      /* "YYYY-MM-DD" */
    uint8_t       wifi_state;    /* 0=off, 1=AP, 2=STA, 3=scan */
    int8_t        wifi_rssi;     /* STA 연결 신호 (dBm), 0=미연결 */
    const char   *station;       /* EiBi 스케줄 방송국 이름 (없으면 NULL) */
} ui_state_t;

/* 메뉴 표시 스타일 */
/* 세로 리스트 (MENU / SET 페이지) */
typedef struct {
    const char *const *labels;
    const char *const *values;
    int count;
    int cursor;
    int top;
} ui_list_t;

/* 세로 옵션 목록 / 값 슬라이더 오버레이 */
typedef struct {
    const char *title;
    const char *const *labels;
    int count;
    int cursor;
    int top;
    int sel;               /* 현재 적용된 값 (체크 표시), -1 없음 */
    bool slider;           /* true = 연속 값 슬라이더 */
    int min;
    int max;
    int step;
    int value;
    const char *unit;      /* 값 접미사 (예: "%", " dB", "m") */
    const char *zero_label;/* value==0 일 때 대신 표시 (예: "OFF") */
    const char *one_label; /* value==1 일 때 대신 표시 (예: "OFF") */
    int value_offset;      /* 표시값 보정 (표시 = value + offset, 기본 0) */
    bool live;             /* true = 회전 시 즉시 적용 */
} ui_options_t;

/* 온스크린 키패드 */
#define UI_KEY_COUNT 45
#define UI_KEY_DEL   40
#define UI_KEY_SHIFT 41
#define UI_KEY_SYM   42
#define UI_KEY_SPACE 43
#define UI_KEY_OK    44
#define UI_KEY_TEXT_MAX 65

typedef struct {
    const char *title;
    const char *subtitle;
    char text[UI_KEY_TEXT_MAX];
    int  len;
    int  cursor;
    bool shift;   /* 대소문자 전환 */
    bool sym;     /* 기호 레이어 */
} ui_keypad_t;

char ui_keypad_char(int idx, bool upper, bool sym);

void ui_init(void);
/* 모든 화면 전환/언어 변경: 그리기 캐시를 버리고 전체를 지워 잔상을 없앤다 */
void ui_invalidate(void);
/* 같은 초기화를 하되 패널 전송(flush)은 하지 않는다 — 바로 이어 그릴 완성 화면과
   한 번에 flush 해서 빈 화면이 잠깐 뜨는 깜박임을 없앤다. */
void ui_invalidate_noflush(void);
/* 두 가지 색 브랜드(Fox + Clover) 가운데 정렬 */
void ui_draw_brand(int cx, int y, int font, uint16_t bg);
/* 테마 반응형 스플래시 워드마크:
 *   Clover -> "Clover" (#66C973) · Lavender -> "Fox" (#BAACF0)
 *   Blue / Amber -> 두 가지 색 "FoxClover" (Clover 부분은 테마 accent)
 *   커스텀 .layout -> 고정 두 가지 색 "FoxClover" */
const char *ui_splash_word(int theme);
void ui_draw_splash_brand(int cx, int y, int font, uint16_t bg);
/* FoxClover 2.1.0 — 스플래시 워드마크 왼→오른쪽 색 채우기 (로딩 바 대체):
 * 회색 워드마크 위에 pct(0..100) 만큼의 가로 클립 안에 테마 색을 덧그린다. */
void ui_splash_brand_rect(int cx, int y, int font, int *x, int *w, int *h);
void ui_draw_splash_wipe(int cx, int y, int font, uint16_t bg, int pct);
/* 배터리 저전압 문자 슬롯 2초 교대(문자 슬롯만 부분 갱신) */
void ui_battery_text_tick(uint32_t now);
void ui_batt_low_text(bool alt, uint16_t millivolt, char *out, size_t n);
const char *ui_theme_def_name(int idx);

/* 상단바 알림 슬롯 (FIFO, 고정 위치 x 44..102): SAVE 같은 짧은 이벤트 칩을
 * 하나씩 순서대로 보여주고, 큐가 비면 원래 라벨로 돌아간다.
 * ui_notif_push 는 대기열에 넣고 (표시 중이 아니면 즉시 시작),
 * ui_notif_tick 은 메인 루프가 매 바퀴 불러 만료를 처리한다 (바뀐 때만 true). */
#define UI_NOTIF_PRIO_NORMAL 0
void ui_notif_push(const char *text, uint16_t fg, uint16_t bg, uint16_t ms,
                   uint8_t prio);
bool ui_notif_tick(uint32_t now);
bool ui_notif_active(void);
void ui_theme_set(int theme);
/* 테마 미리보기용 팔레트 조회: idx 테마의 UI_TS_* 색 (RGB565). */
enum {
    UI_TS_ACC = 0, UI_TS_ACC_HI, UI_TS_FG, UI_TS_MUTED,
    UI_TS_PANEL, UI_TS_HSEL, UI_TS_LINE, UI_TS_BG, UI_TS_ALT
};
uint16_t ui_theme_pal(int theme, int slot);

/* Settings > Display > Theme — 2x2 시각 카드 선택기 (HMI_THEME) */
void theme_pick_open(void);
void theme_pick_draw(void);
void theme_pick_move(int d);
void theme_pick_press(void);
void theme_pick_back(void);
/* Theme > Custom Layout: /flash/ui 의 .layout 자동 목록 선택기 (2.2.0) */
void theme_custom_open(void);
void theme_custom_draw(void);
void theme_custom_move(int d);
void theme_custom_press(void);
void theme_custom_back(void);
void ui_draw_all(const ui_state_t *s);
void ui_draw_sleep_badge(void);        /* RADIO 페이지 전체 */
void ui_draw_radio_freq(const ui_state_t *s); /* 모드별 주파수 갱신 */
void ui_draw_adv_signal4(const ui_state_t *s);
void ui_draw_adv_signal4b(const ui_state_t *s);
void ui_draw_header(const ui_state_t *s);     /* RADIO 탭 헤더만 */
void ui_draw_band_meta(const ui_state_t *s);
void ui_draw_status(const ui_state_t *s);
void ui_draw_volume(const ui_state_t *s, bool show);
void ui_draw_loading(const char *msg);
void ui_draw_clock(const ui_state_t *s);
void ui_draw_setup_welcome(const char *name, const char *version,
                           int step, int total, int selected);
typedef struct {
    char day[8];
    int  tmax;
    int  tmin;
    int  code;
    int  rain;         /* 2.2.5: precipitation_probability_max (%) or -1 */
} wx_day_t;

/* FoxClover 2.2.5: 4 pages (NOW / 7-DAY / SPACE-DX / LOCATIONS) */
void ui_draw_weather(const ui_state_t *s, int state, int page,
                     const char *place, const char *temp, const char *cond,
                     const char *feels, const char *humidity, const char *wind,
                     const char *pressure, int code,
                     const wx_day_t *days, int nd,
                     int frame, bool cached, const char *reason);
void ui_weather_icon_redraw(int state, int page, int code, int frame);
void ui_draw_spectrum(const ui_state_t *s, const char *band, uint32_t min_hz,
                      uint32_t max_hz, const uint8_t *rssi,
                      const uint8_t *snr, int count, int index, int cursor,
                      bool done);
void ui_draw_hint(const ui_state_t *s, const char *toast);

void ui_draw_radio_panel(const ui_state_t *s);
void ui_draw_options(const ui_options_t *o);
void ui_draw_card_list(const char *title, const ui_list_t *l,
                       const char *hint);
void ui_draw_keypad(const ui_keypad_t *k);
void ui_draw_time_set(int year, int month, int day, int hour, int minute,
                      int field, int utc_min);
void ui_draw_wifi_app(int cursor, uint8_t mode, const char *ssid,
                      const char *ip, int utc_min, const char *err);
void ui_draw_wifi_app2(int cursor, uint8_t mode, const char *ssid,
                       const char *ip, int utc_min, const char *err,
                       bool sel, int focus);
void ui_draw_wifi_app3(int cursor, uint8_t mode, const char *ssid,
                       const char *ip, int utc_min, const char *err,
                       bool sel, int focus);
void ui_draw_wifi_scanning(int dots);
void ui_draw_wifi_list(const char *title, const char *hint,
                       const char *const *names, const bool *secure,
                       const int *rssi, int count, int cursor, int top);
void ui_draw_eibi_app(int cursor, bool ready, int entries);
void ui_draw_splash_app(int cursor, bool on, int mode, const char *callsign,
                        const char *welcome);
void ui_draw_eibi_view(int cursor, int top, int total);
void ui_draw_eibi_clock(void);
void ui_draw_eibi_dl(int entries, int bytes, int dots);
void ui_draw_confirm(const char *title, const char *msg, bool yes);
/* FoxClover 2.2.5: non-fatal fullscreen error screen (HMI_ERROR).
 * ui_error_show() switches to HMI_ERROR and draws it; the radio keeps playing
 * and a fresh button press (ui_error_dismiss) returns to the radio screen. */
void ui_error_show(const char *source, const char *msg);
void ui_error_draw(void);
void ui_error_dismiss(void);
/* 여러 선택지 시트 (위에서 아래로, count 2..4). */
void ui_draw_choice(const char *title, const char *sub,
                    const char *const *opts, int count, int cur);
void ui_draw_about(const char *version, const char *idf, const char *build,
                   int page);

/* Main: AFC 알약 상태 변화를 감지해 알약만 다시 그린다 (rsq_poll 에서 매번) */
void ui_dx_afc_poll(const ui_state_t *s);
/* Main: 같은 주파수에 여러 EiBi 방송국이면 5초마다 한 줄씩 돌려 보여 준다 */
void ui_dx_station_tick(uint32_t now);
/* Main: RSSI/SNR 미터 저역 통과 보간 한 걸음 (2.2.9, Animations 꺼짐이면 무동작) */
void ui_dx_meter_tick(uint32_t now);
/* Where? 화면 */
void ui_draw_where(int cursor, int count, const char *name, int matched,
                   const char *place, float tx_lat, float tx_lon,
                   int have_tx, int dirty);
void where_open(void);
void where_redraw(void);
void where_move(int d);
void where_press(void);
void where_back(void);

/* Extras > Bands — propagation & band condition board (HMI_BANDS) */
void bands_open(void);
void bands_redraw(void);
void bands_move(int d);
void bands_press(void);
void bands_back(void);
void bands_confirm_redraw(void);
void bands_confirm_move(int d);
void bands_confirm_press(void);
void bands_confirm_back(void);

#ifdef __cplusplus
}
#endif
