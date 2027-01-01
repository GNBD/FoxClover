/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Space weather + air quality background cache (keyless endpoints).
 *   SFI : https://services.swpc.noaa.gov/products/summary/10cm-flux.json
 *   Kp  : https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json
 *   R/S/G: https://services.swpc.noaa.gov/products/noaa-scales.json
 *   AQ  : https://air-quality-api.open-meteo.com/v1/air-quality?...
 *
 * Fetches only when Wi-Fi STA/AP+STA is connected (or a BLE bridge is up),
 * with a long cache TTL (45 min), cached in /flash/prop.txt.  Never blocks the
 * main loop or radio tuning.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void solar_init(void);     /* load /flash cache (called lazily on first use) */
void solar_poll(void);     /* main loop: start a background fetch when stale */
void solar_kick(void);     /* ask for a refresh soon (Weather / Where? opened) */
bool solar_take_dirty(void); /* true once after new values arrived */

bool  solar_have_sfi(void);
int   solar_sfi(void);
bool  solar_have_kp(void);
float solar_kp(void);
bool  solar_have_pm(void);
float solar_pm10(void);
float solar_pm25(void);
/* FoxClover 2.2.10: US AQI from the same Open-Meteo air-quality response */
bool  solar_have_aqi(void);
float solar_us_aqi(void);
/* FoxClover 2.2.10: NOAA solar wind summary (speed / Bt / Bz) */
bool  solar_have_wind(void);
float solar_wind_km_s(void);
bool  solar_have_bt(void);
float solar_bt(void);
bool  solar_have_bz(void);
float solar_bz(void);

/* NOAA R / S / G scales (noaa-scales.json, current "0" object) */
bool solar_have_r(void);
int  solar_r(void);
bool solar_have_s(void);
int  solar_s(void);
bool solar_have_g(void);
int  solar_g(void);

/* "PM10 17  PM2.5 12" (or "PM10 --  PM2.5 --"); compact, ASCII. */
void solar_pm_line(char *out, size_t n);
/* "SFI 105  Kp 2.3" (or "--") */
void solar_sfi_kp_line(char *out, size_t n);

#ifdef __cplusplus
}
#endif
