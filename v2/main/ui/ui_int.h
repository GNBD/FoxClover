/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * UI internal interface.
 * ui.c 를 기능별 파일로 나누면서 공유되는 전역변수/함수 선언만 모았다.
 * (ui.h 는 모듈 간 인터페이스, 이 헤더는 UI 내부 공유 선언)
 *
 * This source file is licensed under the MIT License.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "display.h"
#include "ui.h"
#include "ui_tokens.h"

#ifdef __cplusplus
extern "C" {
#endif

/* DX 화면용 상태 (app.h의 bw_label/mode_str와 이름 충돌 회피) */
extern uint8_t  s_avc;
extern uint8_t  s_softmute;
extern bool     s_squelch_on;
extern uint8_t  s_squelch_type[4];
extern uint8_t  s_squelch_thr[4];
extern bool     s_squelch_muted;
extern bool     s_stereo_force;
extern bool     s_deemph_75;
extern int32_t  s_bfo;
extern bool     s_digit_mode;
extern int      s_digit_place;
extern uint8_t  s_brightness;
extern bool     s_power_save;
extern bool     s_ble_on;
extern int      s_ble_state;
extern uint8_t  s_theme;
extern volatile bool s_sta_connected;
extern char     s_ap_pass[9];
extern uint8_t  s_sig_view;
extern uint16_t s_scan_n;
extern bool     s_scan_running;
extern const char *s_scan_ptr[16];
extern bool     s_scan_secure[16];
extern int      s_scan_rssi[16];
extern int      s_scan_cursor;
extern int      s_scan_top;
extern volatile uint32_t s_radio_draw_seq;
extern int16_t  s_utc_min;
extern int      s_cpu_mhz;
extern int      s_quick_cursor;   /* 0 = 튜닝, 1..5 = 상단 칩 선택 */
extern uint32_t now_ms(void);
extern uint16_t s_quick_mask;
extern uint16_t s_sleep_min;
extern uint32_t s_sleep_deadline;
extern bool     s_sleep_armed;
extern const char *const QA_LABELS[];

/* ---- 공유 매크로 ---- */
#define UI_QUICK_MAX 6
#define UI_QA_COUNT  13

#define HDR_H        17
#define HDR_LINE_Y   16
#define META_CLEAR_W 104

/* 상단바 고정 슬롯 (320x170, y 0..16) — 겹침도 흔들림도 없이 자리가 박혀 있다.
 *   x   4..11   절전 표시 (펄스/슬래시)
 *   x  12..41   시계 HH:MM (왼쪽 고정 기준)
 *   x  44..102  알림 슬롯 (FIFO 칩 우선, 없으면 페이지·메시지 라벨) — 58 px
 *   x 102..198  가운데 제목 (중심 150, 최대 96 px)
 *   x 208..217  BLE 룬 (켜졌을 때만)
 *   x 222..254  Wi-Fi (아이콘 222..232 + 라벨 'sta', 또는 'ap' 우측 정렬)
 *   x 257..284  배터리 문자 (우측 정렬 284, '100%'/'4.20V'/'LOW')
 *   x 290..318  배터리 아이콘 (고정)
 * 오른쪽 상태 묶음은 왼쪽→오른쪽 [BLE] → [Wi-Fi] → [배터리 %] → [배터리 아이콘]
 * 순서로 항상 같은 자리에 선다. */
#define TB_CLOCK_X      13
#define TB_SLOT_X       44
#define TB_SLOT_W       58
#define TB_TITLE_CX     150
#define TB_TITLE_MAXW   96
#define TB_BLE_X        208
#define TB_WIFI_X       222
#define TB_WIFI_R       254
#define TB_BATT_TX_R    284
#define TB_BATT_X       290

/* 메인 화면 세로 배분 (320x170) — 하이브리드(읽기 전용)
 *   0..16   상단 바 (시계 / 배터리 / 링크)
 *   20..38  상태 알약 (MODE / STEREO / BW / STEP / VOL)
 *   42..118 히어로: 큰 주파수 + 단위, AFC 알약, RDS/EiBi 방송국 줄
 *  118..170 RSSI/SNR 얇은 막대 + 주파수 눈금 자 + 하단 안내 한 줄 */
#define STATUS_Y     20
#define STATUS_H     18

#define CHIP_Y       18   /* 레벨 슬라이더(볼륨/밝기)가 덮는 줄 */
#define CHIP_H       22

#define HERO_X       12
#define HERO_Y       42
#define HERO_W       (UI_W - 24)
#define HERO_H       76

#define RDS_Y        102
#define RDS_H        16

#define SIG_X        12
#define SIG_Y        118
#define SIG_W        (UI_W - 24)
#define SIG_H        (UI_H - SIG_Y)

#define RULER_Y      142   /* 라벨 윗줄: 글자 잉크 143..149, 눈금 꼭대기 150 과 안 닿는다 */
#define RULER_H      12
#define CUE_Y        159

#define CP_W         224

/* ---- UI 내부 공유 함수 (분할 파일 간 호출) ---- */
const char *preset_name_at(int idx);
bool ui_addon_busy(void);
void fmt_freq_short(uint32_t hz, int mode, char *buf, size_t n);
int band_marks(int band, uint32_t *out, int max);
int ui_mode_slot(radio_mode_t m);
const char *ui_mode_str(radio_mode_t m);
const char *ui_bw_label(const ui_state_t *s);
uint16_t fit_text(char *out, size_t outsz, const char *text,
                  display_font_t font, int maxw);
size_t utf8_len_before(const char *s, size_t n);
void panel(int x, int y, int w, int h, int r, uint16_t fill, uint16_t border);
void pill(int x, int y, const char *text, int maxw, uint16_t fg, uint16_t bg);
void bar(int x, int y, int w, int h, int value, int max_value, uint16_t color);
void wifi_icon(int x, int y, uint16_t color, int bars);
/* 상단바(시계·알림 슬롯·제목·BLE·Wi-Fi·배터리) — 모든 화면/팝업 공통 */
void ui_topbar_draw(const char *title, const char *right);
/* 상단바 알림 슬롯만 다시 그린다 (알림 큐 상태가 바뀌었을 때) */
void ui_topbar_slot_redraw(void);
void bt_rune(int x, int y, uint16_t col);
void draw_header_tabs(ui_tab_t tab, const ui_state_t *s);
void draw_header_msg(const ui_state_t *s);
void ui_fmt_freq(const ui_state_t *s, char *num, size_t n, const char **unit);
void ui_fmt_step(const ui_state_t *s, char *buf, size_t n);
void ui_page_header(const char *title, const char *right);

#ifdef __cplusplus
}
#endif
