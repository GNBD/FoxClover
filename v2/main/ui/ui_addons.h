/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Add-on Settings: Unknown sources, Root, Auto-run, Back. */
void addons_settings_open(void);
void addons_settings_draw(void);
void addons_settings_move(int d);
void addons_settings_press(void);

/* FoxClover 2.2.3: Get Add-ons catalog browser (HMI_ADDON_GET). */
void addons_get_open(void);
void addons_get_draw(void);
void addons_get_move(int d);
void addons_get_press(void);
void addons_get_back(void);

/* FoxClover 2.2.0: /flash/addons 의 .lua 자동 목록 (Add-ons 메뉴).
   Add-ons 카테고리에 들어갈 때 addons_menu_scan() 으로 다시 읽는다.
   .trust/숨김 파일과 .lua 가 아닌 항목은 제외하고, 핀(.pins)된 항목을
   먼저 두되 각 그룹 안은 알파벳순으로 정렬한다.
   FoxClover 2.2.13: 32 -> 64 entries. */
#define ADDONS_MENU_MAX 64
#define ADDONS_MENU_NAME_MAX 48

int         addons_menu_scan(void);
int         addons_menu_count(void);
const char *addons_menu_name(int idx);
uint32_t    addons_menu_size(int idx);
bool        addons_menu_is_pinned(int idx);
/* "addons/<name>" 를 실행형 애드온으로 실행. 실패 사유는 addons_last_error(). */
bool        addons_menu_run(int idx);

/* FoxClover 2.2.13: Add-ons 항목 동작 시트 (HMI_ADDON_ACT) — 6줄:
   Run / Auto-run ON·OFF / Pin·Unpin / Rename / Delete / Back. */
void addons_act_open(int idx);
void addons_act_draw(void);
void addons_act_redraw(void);
void addons_act_move(int d);
void addons_act_press(void);
void addons_act_back(void);

/* Rename/Delete 확인 화면 (HMI_ADDON_CONFIRM). */
void addons_confirm_draw(void);
void addons_confirm_move(int d);
void addons_confirm_press(void);
void addons_confirm_back(void);

/* On-screen keypad OK from KP_MODE_ADDON_NAME -> validation + confirm. */
void addons_rename_begin(const char *input);

#ifdef __cplusplus
}
#endif
