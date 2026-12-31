/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Weather app interfaces (FoxClover 2.2.5: 4 pages + saved locations).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Saved location entry (also mirrored by storage_wx_loc_t in storage.h).
   name = display label, loc = city name or "lat,lon" (weather_location form). */
typedef struct {
    char name[24];
    char loc[48];
} wx_loc_t;

void weather_open(void);
void weather_poll(void);
void weather_page_move(int d);
void weather_refresh(void);
void weather_redraw(void);
void weather_location_changed(void);
void weather_set_mode(int mode);

/* 2.2.5: HMI_WEATHER input helpers (page-aware) */
void weather_press(void);
void weather_long_press(void);

/* Setting coordinates (the place the weather app uses). */
float weather_lat(void);
float weather_lon(void);

/* Resolved place labels, e.g. weather_place() = "Korea, Busan". */
const char *weather_place(void);
const char *weather_country(void);
const char *weather_city(void);

/* True when the current location setting is AUTO (IP geolocation). */
bool weather_is_auto(void);
bool weather_geo_busy(void);
/* Ask for an immediate IP re-detect (Current Location (IP) button). */
void weather_geo_redetect(void);

/* Saved locations page (up to 10 entries in NVS "wxlist"). */
int  weather_loc_count(void);
const wx_loc_t *weather_loc_at(int i);
int  weather_loc_cursor(void);
int  weather_loc_top(void);
/* Add a place to the saved list (dedup, up to 10). True if stored/exists. */
bool weather_list_add(const char *loc, const char *label);

/* Compact current line for other screens ("5C  CLEAR").  True only while
   the last successful fetch is fresh (10 min); never starts a fetch. */
bool weather_now_line(char *out, size_t n);

#ifdef __cplusplus
}
#endif
