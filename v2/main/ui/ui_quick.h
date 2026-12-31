/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Vertical Quick List popup (main screen long press).
 * 1:1 encoder scroll, active row #66C973 with UI_ON_ACC dark text,
 * fixed top bar stays visible above it.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void quick_open(void);      /* long press on the main screen */
void quick_move(int d);     /* encoder: 1:1 row scroll or live value */
void quick_press(void);     /* short press: options sheet / toggle */
void quick_back(void);      /* long press: back to the main screen */
void quick_draw(void);
void quick_redraw(void);

/* QUICK 항목 ON/OFF 편집기 (Settings > Display > Quick items) */
void quick_cfg_open(void);
void quick_cfg_draw(void);
void quick_cfg_move(int d);
void quick_cfg_press(void);
void quick_cfg_back(void);
/* 비트마스크 -> 목록을 만드는 순수 규칙 (충적 0 이면 전부 허용) */
#define QK_ITEM_COUNT 12
uint16_t quick_mask_effective(uint16_t mask);

#ifdef __cplusplus
}
#endif
