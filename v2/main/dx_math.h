/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure spherical / solar geometry for the Where? screen (DX map).
 *
 *   - great-circle distance (km) and initial bearing (°) between receiver
 *     and transmitter
 *   - intermediate point on the great circle (for drawing the arc)
 *   - subsolar latitude/longitude and the day/night terminator curve
 *     (grey line)
 *   - equirectangular projection used by the compact offline world map
 *
 * No ESP-IDF headers: compiled both into the firmware (ui_where.c) and the
 * host unit test (test/host/test_phase3_pure.c).
 */
#pragma once

#include <math.h>
#include <stdint.h>

#define DX_EARTH_KM 6371.0
#define DX_PI       3.14159265358979

static inline double dx_deg2rad(double d) { return d * (DX_PI / 180.0); }
static inline double dx_rad2deg(double r) { return r * (180.0 / DX_PI); }

/* Great-circle distance in km (haversine). */
static inline double dx_gc_distance_km(double lat1, double lon1,
                                       double lat2, double lon2)
{
    double p1 = dx_deg2rad(lat1), p2 = dx_deg2rad(lat2);
    double dp = dx_deg2rad(lat2 - lat1);
    double dl = dx_deg2rad(lon2 - lon1);
    double a = sin(dp / 2) * sin(dp / 2) +
               cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    if (a > 1.0) a = 1.0;
    if (a < 0.0) a = 0.0;
    return 2.0 * DX_EARTH_KM * asin(sqrt(a));
}

/* Initial bearing from point 1 to point 2, degrees clockwise from north 0..360. */
static inline double dx_gc_bearing_deg(double lat1, double lon1,
                                       double lat2, double lon2)
{
    double p1 = dx_deg2rad(lat1), p2 = dx_deg2rad(lat2);
    double dl = dx_deg2rad(lon2 - lon1);
    double y = sin(dl) * cos(p2);
    double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
    double b = dx_rad2deg(atan2(y, x));
    if (b < 0.0) b += 360.0;
    if (b >= 360.0) b -= 360.0;
    return b;
}

/* Intermediate point (fraction f, 0..1) on the great circle from 1 to 2. */
static inline void dx_gc_point(double lat1, double lon1, double lat2,
                               double lon2, double f,
                               double *out_lat, double *out_lon)
{
    double p1 = dx_deg2rad(lat1), l1 = dx_deg2rad(lon1);
    double p2 = dx_deg2rad(lat2), l2 = dx_deg2rad(lon2);
    double d = dx_gc_distance_km(lat1, lon1, lat2, lon2) / DX_EARTH_KM;
    if (d < 1e-9) {
        *out_lat = lat1;
        *out_lon = lon1;
        return;
    }
    double a = sin((1.0 - f) * d) / sin(d);
    double b = sin(f * d) / sin(d);
    double x = a * cos(p1) * cos(l1) + b * cos(p2) * cos(l2);
    double y = a * cos(p1) * sin(l1) + b * cos(p2) * sin(l2);
    double z = a * sin(p1) + b * sin(p2);
    *out_lat = dx_rad2deg(atan2(z, sqrt(x * x + y * y)));
    *out_lon = dx_rad2deg(atan2(y, x));
}

/* Solar declination (deg) for day-of-year (1..366), approximate ±0.4°. */
static inline double dx_solar_decl_deg(int day_of_year)
{
    return 23.44 * sin(2.0 * DX_PI * (284.0 + (double)day_of_year) / 365.0);
}

/* Subsolar longitude (deg, -180..180) for UTC hours 0..24.
   UTC 12:00 -> 0° (Greenwich), UTC 00:00 -> 180°. */
static inline double dx_subsolar_lon_deg(double utc_hours)
{
    double lon = (12.0 - utc_hours) * 15.0;
    while (lon > 180.0) lon -= 360.0;
    while (lon < -180.0) lon += 360.0;
    return lon;
}

/* Day/night terminator latitude (deg) at longitude lon (for declination dec).
   cos(zenith)=0: sin(lat)sin(dec)+cos(lat)cos(dec)cos(dlon)=0. */
static inline double dx_terminator_lat_deg(double lon, double subsolar_lon,
                                           double decl_deg)
{
    double dlon = dx_deg2rad(lon - subsolar_lon);
    double dec = dx_deg2rad(decl_deg);
    double den = sin(dec);
    if (fabs(den) < 1e-6) {
        /* Equinox: terminator runs along meridians; return pole-side limit */
        return (cos(dlon) > 0.0) ? -89.0 : 89.0;
    }
    double lat = dx_rad2deg(atan2(-cos(dlon) * cos(dec), den));
    if (lat > 89.0) lat = 89.0;
    if (lat < -89.0) lat = -89.0;
    return lat;
}

/* Solar elevation at (lat, lon) in degrees (to test a point day/night). */
static inline double dx_solar_elev_deg(double lat, double lon,
                                       double subsolar_lon, double decl_deg)
{
    double p = dx_deg2rad(lat), d = dx_deg2rad(decl_deg);
    double dl = dx_deg2rad(lon - subsolar_lon);
    double s = sin(p) * sin(d) + cos(p) * cos(d) * cos(dl);
    if (s > 1.0) s = 1.0;
    if (s < -1.0) s = -1.0;
    return dx_rad2deg(asin(s));
}

/* Equirectangular map projection for the compact world map:
   lon -180..180 -> 0..w, lat +85..-85 -> 0..h. */
#define DX_MAP_LAT_TOP 85.0
#define DX_MAP_LAT_BOT -85.0

static inline double dx_map_x(double lon, double w)
{
    return (lon + 180.0) * w / 360.0;
}

static inline double dx_map_y(double lat, double h)
{
    if (lat > DX_MAP_LAT_TOP) lat = DX_MAP_LAT_TOP;
    if (lat < DX_MAP_LAT_BOT) lat = DX_MAP_LAT_BOT;
    return (DX_MAP_LAT_TOP - lat) * h / (DX_MAP_LAT_TOP - DX_MAP_LAT_BOT);
}
