/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.10 — Hidden Menu easter egg (About screen, 7 encoder clicks).
 * Safe diagnostic / preview actions only: no eFuse, no factory reset, no
 * erase. Normal UI never enters this state.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void hidden_open(void);
void hidden_redraw(void);
void hidden_move(int d);
void hidden_press(bool long_press);
void hidden_tick(uint32_t now);
bool hidden_is_diag(void);

#ifdef __cplusplus
}
#endif
