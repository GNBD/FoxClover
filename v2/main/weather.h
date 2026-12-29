/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Weather app interfaces.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void weather_open(void);
void weather_poll(void);
void weather_page_move(int d);
void weather_refresh(void);
void weather_redraw(void);
void weather_location_changed(void);
void weather_set_mode(int mode);

/* Setting coordinates (the place the weather app uses). */
float weather_lat(void);
float weather_lon(void);

/* Compact current line for other screens ("5C  CLEAR").  True only while
   the last successful fetch is fresh (10 min); never starts a fetch. */
bool weather_now_line(char *out, size_t n);

#ifdef __cplusplus
}
#endif
