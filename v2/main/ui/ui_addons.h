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

/* Add-on Settings: Unknown sources and Root. */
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
   .trust/숨김 파일과 .lua 가 아닌 항목은 제외하고 알파벳순으로 정렬한다. */
#define ADDONS_MENU_MAX 32
#define ADDONS_MENU_NAME_MAX 48

int         addons_menu_scan(void);
int         addons_menu_count(void);
const char *addons_menu_name(int idx);
uint32_t    addons_menu_size(int idx);
/* "addons/<name>" 를 실행형 애드온으로 실행. 실패 사유는 addons_last_error(). */
bool        addons_menu_run(int idx);

#ifdef __cplusplus
}
#endif
