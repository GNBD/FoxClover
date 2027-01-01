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

typedef struct {
    char day[8];
    int  tmax;
    int  tmin;
    int  code;
    int  rain;         /* precipitation_probability_max (%) or -1 */
} wx_day_t;

/* FoxClover 2.2.10: 6-page Weather data model shared with the UI. */
#define WX_HOURS_VIEW 8
#define WX_DAYS_VIEW  7

typedef struct {
    char  hm[8];       /* "14" (hour) or "00" */
    float temp_c;
    int   precip_pct;
    bool  valid;
} wx_hour_t;

typedef struct {
    char  temp[16];    /* "-8C" */
    char  feels[16];
    char  cond[32];
    char  hum[16];
    char  wind[16];
    char  press[12];
    char  dew[16];
    char  vis[16];
    char  cloud[16];
    char  precip[16];
    char  uv[16];
    char  gust[16];
    float temp_c, feels_c, hum_pct, wind_ms, gust_ms, press_hpa;
    float dew_c, vis_km, cloud_pct, precip_mm, uv_val;
    bool  has_temp, has_feels, has_hum, has_wind, has_deg, has_gust;
    bool  has_press, has_dew, has_vis, has_cloud, has_precip, has_uv;
    int   wind_deg;       /* degrees */
    int   press_trend;    /* +1 rising, 0 steady, -1 falling */
    int   code;
    int   is_day;         /* 1 day, 0 night, -1 unknown */
    int   nd;
    wx_day_t days[WX_DAYS_VIEW];
    int   nh;
    wx_hour_t hours[WX_HOURS_VIEW];
    int   rise_min;       /* minutes from local midnight, -1 unknown */
    int   set_min;
    bool  has_sun;
    float uv_max;
    bool  has_uv_max;
    int   shoot_frame;     /* 2.2.10: hidden menu instant shooting star */
    bool  shoot_valid;
} wx_view_t;

const wx_view_t *weather_view(void);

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
/* FoxClover 2.2.10: web settings helpers (delete / select a saved entry). */
bool weather_list_delete(int i);
bool weather_list_select(int i);

/* FoxClover 2.2.10: fire one shooting star immediately on the NOW sky. */
void weather_shoot_now(void);

/* Compact current line for other screens ("5C  CLEAR").  True only while
   the last successful fetch is fresh (10 min); never starts a fetch. */
bool weather_now_line(char *out, size_t n);

#ifdef __cplusplus
}
#endif
