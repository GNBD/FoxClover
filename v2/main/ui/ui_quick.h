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

#ifdef __cplusplus
}
#endif
