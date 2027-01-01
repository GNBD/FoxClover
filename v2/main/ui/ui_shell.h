/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * UI shell: 5x2 category grid, card style category pages, rounded level
 * sliders and the small non-blocking animation engine.
 *
 * This source file is licensed under the MIT License.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 설정 애니메이션 (Display > Animations). 기본 켜짐. */
extern bool s_anim_on;

/* --- 부팅 전환: 스플래시 -> 메인 화면 --- */
void ui_boot_reveal(void);

/* --- 메뉴 셸 --- */
void shell_open(void);                 /* 5x2 카테고리 그리드 */
void shell_open_cat(int cat);          /* 카테고리 페이지로 바로 */
void shell_move(int d);                /* 엔코더 회전 */
void shell_press(bool long_press);     /* 버튼: 짧게=선택, 길게=뒤로 */
void shell_draw(void);                 /* 전체 그리기 (즉시) */
void shell_redraw(void);               /* 전체 그리기 (즉시) */
void shell_return(void);               /* 하위 화면에서 카테고리로 복귀 */
void shell_close_to_radio(void);       /* 3x2 메뉴 → 메인: 아래로 슬라이드 (애니메이션 꺼짐이면 단일 전환) */
int  shell_cat(void);                  /* 열려 있는 카테고리 */
int  shell_level(void);                /* 0=그리드, 1=카테고리 */

/* --- 레벨 슬라이더 (상단 가로 알약) --- */
void slider_volume_draw(const ui_state_t *s);
void slider_bright_draw(void);
/* 2.2.10: non-modal top pill overlay for remote volume / brightness changes:
   draws on top of any normal screen (excluded: boot splash, HMI_ERROR,
   HMI_LUA, HMI_VOL/HMI_BRT) and restores the covered strip after 1.8 s. */
void ui_pill_show_volume(int level);
void ui_pill_show_bright(int level, bool auto_mode);
void ui_pill_tick(uint32_t now);
bool ui_pill_active(void);
/* 2.2.11: keep the active pill on top after a partial redraw of its strip
   (ui_draw_band_meta), and drop it without a restore when a full-screen
   redraw wipes the row underneath. */
void ui_pill_refresh(void);
void ui_pill_cancel(void);

/* --- 애니메이션 엔진: 메인 루프에서 매 틱 호출 --- */
void anim_begin(int kind);
void anim_tick(uint32_t now);
bool anim_busy(void);
void anim_cancel(void);

enum { ANIM_NONE = 0, ANIM_FORWARD, ANIM_BACK, ANIM_TO_RADIO };

#ifdef __cplusplus
}
#endif
