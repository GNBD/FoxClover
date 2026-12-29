/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.1.0 — Extras > Bands: pure propagation & band condition model.
 *
 * No ESP-IDF headers: compiled into the firmware (ui_bands.c, solar.c) and
 * checked by the host test (test/host/test_v210_bands.py), which mirrors the
 * arithmetic below and cross-checks it against this header with a real C
 * compile (zig cc) when a host compiler is available.
 *
 *	- Broadcast season (ITU HF seasons): B WINTER starts on the last Sunday
 *	  of October (01:00 UTC), A SUMMER starts on the last Sunday of March.
 *	  "B26 WINTER" = winter season that began October 2026.
 *	- Solar elevation at the receiver -> DAY / TWILIGHT / NIGHT + a 0..1
 *	  luminance ("dayness") that drives D-layer absorption.
 *	- Rating per band: BEST / GOOD / FAIR / POOR / BAD.
 *	    low  bands (80m 60m 49m 41m 40m): strong daytime D-layer absorption,
 *	         shine at night / grey line while Kp is quiet.
 *	    mid  bands (31m 30m 25m 22m 20m): versatile day/twilight/evening,
 *	         follow SFI and Kp.
 *	    high bands (19m 17m 16m 15m 13m 12m 10m): need SFI and daylight;
 *	         deep night or low SFI -> POOR/BAD.
 *	  Storm penalties: Kp (and G scale) degrade every band progressively
 *	  (Kp >= 6 -> STORM, most bands POOR/BAD); R >= 2 blackout degrades
 *	  daytime HF sharply.  Winter nudges low/mid up, summer nudges high up
 *	  and adds a daytime D-layer penalty for 80m/60m.
 *	- Missing SFI/Kp/scales (offline): neutral defaults (SFI 100, Kp 2,
 *	  R0, G0) are used so the screen still works from time + season; the UI
 *	  shows "--" for every missing live value and never invents one.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "dx_math.h"

/* ------------------------------------------------------------------ tuning */
/* Rating thresholds on the 0..100+ score (host test reads these). */
#define BM_TH_BEST   80.0
#define BM_TH_GOOD   62.0
#define BM_TH_FAIR   42.0
#define BM_TH_POOR   24.0

/* Low bands (absorption at the D layer). */
#define BM_LOW_BASE   22.0
#define BM_LOW_NIGHT  56.0
#define BM_WR_LOW      4.0
#define BM_SU_LOW     -2.0
#define BM_LOWEST_PEN  8.0   /* extra summer daytime penalty for 80m / 60m */

/* Mid bands. */
#define BM_MID_BASE    44.0
#define BM_MID_NIGHT   16.0
#define BM_WR_MID       2.0
#define BM_SU_MID      -1.0
#define BM_MID_SFI_BASE 75.0
#define BM_MID_SFI_K    0.22
#define BM_MID_SFI_MIN -10.0
#define BM_MID_SFI_MAX  26.0

/* High bands: score = BM_HIGH_BASE + BM_HIGH_DAY*dayness
 *         + clamp((SFI - t_band) * k_band, MIN, MAX) * (mix + (1-mix)*dayness)
 * Each high meter band has its own opening threshold t and slope k
 * (bm_high_params): 19m opens from SFI ~100, 10m only from ~125. */
#define BM_HIGH_BASE    10.0
#define BM_HIGH_DAY     67.0
#define BM_SU_HIGH       2.0
#define BM_HIGH_SFI_MIN -45.0
#define BM_HIGH_SFI_MAX  60.0
#define BM_HIGH_NIGHT_MIX 0.15  /* SFI weight left at full night: mix + (1-mix)*dayness */

/* Blackout (R scale) daytime factors per group. */
#define BM_R_MID_F   0.9
#define BM_R_HIGH_F  0.8

/* Offline defaults (never shown as live numbers). */
#define BM_SFI_DEFAULT 100
#define BM_KP_DEFAULT  2.0

/* ------------------------------------------------------------------ enums */
typedef enum {
    BM_BAD = 0,
    BM_POOR,
    BM_FAIR,
    BM_GOOD,
    BM_BEST
} bands_rating_t;

typedef enum {
    BM_SET_BC = 0,     /* broadcast meter bands (default) */
    BM_SET_HAM = 1     /* amateur bands */
} bands_set_t;

enum { BM_GRP_LOW = 0, BM_GRP_MID = 1, BM_GRP_HIGH = 2 };

enum { BM_PHASE_DAY = 0, BM_PHASE_TWILIGHT = 1, BM_PHASE_NIGHT = 2 };

typedef enum {
    BM_OV_POOR = 0,
    BM_OV_FAIR,
    BM_OV_GOOD,
    BM_OV_GREAT,
    BM_OV_STORM
} bands_overall_t;

/* radio_mode_t values (band.h) — repeated so this header stays standalone. */
#define BM_MODE_AM  1
#define BM_MODE_LSB 2
#define BM_MODE_USB 3

/* ------------------------------------------------------------------ tables */
#define BM_BF_LOWEST 0x01u   /* 80m / 60m: extra summer daytime penalty */

typedef struct {
    const char *name;      /* meter band label */
    uint16_t    freq_khz;  /* safe jump frequency (within the meter band) */
    uint8_t     mode;      /* BM_MODE_* */
    uint8_t     group;     /* BM_GRP_* */
    uint8_t     flags;     /* BM_BF_* */
    int8_t      offset;    /* group score nudge for this band */
} bands_entry_t;

#define BM_BAND_COUNT 9

/* Broadcast meter bands.  41m uses 7405 kHz (inside 7100-7600 kHz) so the
   jump does not land on the upper edge of the 40m amateur band (7300 kHz). */
static const bands_entry_t BM_BC_BANDS[BM_BAND_COUNT] = {
    { "60m",  4900, BM_MODE_AM, BM_GRP_LOW,  BM_BF_LOWEST, -3 },
    { "49m",  6055, BM_MODE_AM, BM_GRP_LOW,  0,             0 },
    { "41m",  7405, BM_MODE_AM, BM_GRP_LOW,  0,             1 },
    { "31m",  9580, BM_MODE_AM, BM_GRP_MID,  0,             2 },
    { "25m", 11800, BM_MODE_AM, BM_GRP_MID,  0,             4 },
    { "22m", 13700, BM_MODE_AM, BM_GRP_MID,  0,             5 },
    { "19m", 15195, BM_MODE_AM, BM_GRP_HIGH, 0,             0 },
    { "16m", 17800, BM_MODE_AM, BM_GRP_HIGH, 0,             0 },
    { "13m", 21500, BM_MODE_AM, BM_GRP_HIGH, 0,             0 },
};

/* Amateur bands: voice-friendly LSB below 10 MHz (80m 3700, 40m 7050);
   60m keeps the 5357 kHz USB activity spot; 30m and up use the busiest
   USB calling spots (10136 / 14074 / 18100 / 21074 / 24915 / 28074). */
static const bands_entry_t BM_HAM_BANDS[BM_BAND_COUNT] = {
    { "80m",  3700, BM_MODE_LSB, BM_GRP_LOW,  BM_BF_LOWEST, -6 },
    { "60m",  5357, BM_MODE_USB, BM_GRP_LOW,  BM_BF_LOWEST, -3 },
    { "40m",  7050, BM_MODE_LSB, BM_GRP_LOW,  0,             2 },
    { "30m", 10136, BM_MODE_USB, BM_GRP_MID,  0,             0 },
    { "20m", 14074, BM_MODE_USB, BM_GRP_MID,  0,             3 },
    { "17m", 18100, BM_MODE_USB, BM_GRP_HIGH, 0,             0 },
    { "15m", 21074, BM_MODE_USB, BM_GRP_HIGH, 0,             0 },
    { "12m", 24915, BM_MODE_USB, BM_GRP_HIGH, 0,             0 },
    { "10m", 28074, BM_MODE_USB, BM_GRP_HIGH, 0,             0 },
};

static inline const bands_entry_t *bands_table(bands_set_t set, int *count)
{
    if (count) {
        *count = BM_BAND_COUNT;
    }
    return (set == BM_SET_HAM) ? BM_HAM_BANDS : BM_BC_BANDS;
}

/* ------------------------------------------------------------------ dates */
/* Days since 1970-01-01 (Howard Hinnant's civil calendar formula). */
static inline int64_t bm_days_from_civil(int y, int m, int d)
{
    y -= (m <= 2);
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

/* 0 = Sunday .. 6 = Saturday. */
static inline int bm_weekday(int y, int m, int d)
{
    int64_t z = bm_days_from_civil(y, m, d);
    int w = (int)((z + 4) % 7);     /* 1970-01-01 was a Thursday */
    if (w < 0) {
        w += 7;
    }
    return w;
}

static inline int bm_last_sunday(int year, int month, int last_day)
{
    int w = bm_weekday(year, month, last_day);
    return last_day - w;
}

typedef struct {
    bool winter;    /* true = B season, false = A season */
    int  code;      /* two-digit season year, e.g. 26 */
} bands_season_t;

static inline bands_season_t bands_season_of(int year, int month, int day)
{
    bands_season_t s;
    int su_mar = bm_last_sunday(year, 3, 31);
    int su_oct = bm_last_sunday(year, 10, 31);
    int64_t d = bm_days_from_civil(year, month, day);
    int64_t mar = bm_days_from_civil(year, 3, su_mar);
    int64_t oct = bm_days_from_civil(year, 10, su_oct);
    s.winter = (d >= oct) || (d < mar);
    int yy = year % 100;
    if (s.winter && d < mar) {
        yy = (year - 1) % 100;      /* B season that began last October */
    }
    if (yy < 0) {
        yy += 100;
    }
    s.code = yy;
    return s;
}

/* "B26 WINTER" / "A26 SUMMER" using the caller's words (translated in UI). */
static inline void bands_season_text(const bands_season_t *s,
                                     const char *winter_word,
                                     const char *summer_word,
                                     char *out, size_t n)
{
    if (!out || n == 0) {
        return;
    }
    if (s->code < 0 || s->code > 99) {
        snprintf(out, n, "----");
        return;
    }
    snprintf(out, n, "%c%02d %s", s->winter ? 'B' : 'A', s->code,
             s->winter ? (winter_word ? winter_word : "WINTER")
                       : (summer_word ? summer_word : "SUMMER"));
}

static inline void bands_season_label(int year, int month, int day,
                                      char *out, size_t n)
{
    bands_season_t s = bands_season_of(year, month, day);
    bands_season_text(&s, "WINTER", "SUMMER", out, n);
}

/* ------------------------------------------------------------------ env */
typedef struct {
    int    year, month, day;   /* local date (season label) */
    double lat_deg, lon_deg;   /* receiver coordinates */
    int64_t utc_min;           /* minutes since epoch UTC; < 0 = clock not set */
    bool   have_sfi; int   sfi;
    bool   have_kp;  double kp;
    bool   have_r;   int   r;
    bool   have_s;   int   s;
    bool   have_g;   int   g;
} bands_cond_t;

typedef struct {
    bands_season_t season;
    int    phase;              /* BM_PHASE_* */
    double elevation_deg;      /* solar elevation at the receiver */
    double dayness;            /* 0 = night .. 1 = day */
    bool   time_ok;            /* clock + date are real */
    bool   live;               /* SFI and Kp both came from space weather */
    int    sfi;                /* resolved value (BM_SFI_DEFAULT when offline) */
    double kp;                 /* resolved value (BM_KP_DEFAULT when offline) */
    int    r;                  /* 0..5 (0 when unknown) */
    int    s;                  /* 0..5 (0 when unknown) */
    int    g;                  /* 0..5 (0 when unknown) */
} bands_env_t;

static inline void bands_compute_env(const bands_cond_t *c, bands_env_t *e)
{
    memset(e, 0, sizeof(*e));
    e->time_ok = (c->year >= 2000 && c->utc_min >= 0);
    if (c->year >= 2000) {
        e->season = bands_season_of(c->year, c->month, c->day);
    } else {
        e->season.winter = true;
        e->season.code = -1;           /* unknown date -> "----" */
    }

    double utc_h = 12.0;
    if (c->utc_min >= 0) {
        double mins = (double)(c->utc_min % 1440);
        if (mins < 0.0) {
            mins += 1440.0;
        }
        utc_h = mins / 60.0;
    }
    int doy = 1;
    if (c->year >= 2000) {
        int64_t d = bm_days_from_civil(c->year, c->month, c->day);
        int64_t j = bm_days_from_civil(c->year, 1, 1);
        doy = (int)(d - j) + 1;
        if (doy < 1) {
            doy = 1;
        }
        if (doy > 366) {
            doy = 366;
        }
    }
    double decl = dx_solar_decl_deg(doy);
    double slon = dx_subsolar_lon_deg(utc_h);
    e->elevation_deg = dx_solar_elev_deg(c->lat_deg, c->lon_deg, slon, decl);
    if (e->elevation_deg >= 6.0) {
        e->phase = BM_PHASE_DAY;
    } else if (e->elevation_deg <= -6.0) {
        e->phase = BM_PHASE_NIGHT;
    } else {
        e->phase = BM_PHASE_TWILIGHT;
    }
    double dn = (e->elevation_deg + 6.0) / 16.0;
    if (dn < 0.0) {
        dn = 0.0;
    }
    if (dn > 1.0) {
        dn = 1.0;
    }
    e->dayness = dn;

    e->sfi = (c->have_sfi && c->sfi >= 50 && c->sfi <= 400) ? c->sfi
                                                            : BM_SFI_DEFAULT;
    e->kp = (c->have_kp && c->kp >= 0.0 && c->kp <= 9.5) ? c->kp
                                                          : BM_KP_DEFAULT;
    e->r = (c->have_r && c->r >= 0 && c->r <= 5) ? c->r : 0;
    e->s = (c->have_s && c->s >= 0 && c->s <= 5) ? c->s : 0;
    e->g = (c->have_g && c->g >= 0 && c->g <= 5) ? c->g : 0;
    e->live = (c->have_sfi && c->have_kp);
}

/* ------------------------------------------------------------------ model */
static inline int bm_kp_pen(double kp)
{
    if (kp <= 2.0) {
        return 0;
    }
    if (kp <= 3.0) {
        return 8;
    }
    if (kp <= 4.0) {
        return 16;
    }
    if (kp <= 5.0) {
        return 26;
    }
    if (kp <= 6.0) {
        return 36;
    }
    if (kp <= 7.0) {
        return 46;
    }
    return 56;
}

static inline int bm_r_pen(int r)
{
    switch (r) {
    case 0:
    case 1:  return 0;
    case 2:  return 16;
    case 3:  return 30;
    case 4:  return 44;
    default: return 56;
    }
}

/* Effective Kp: the G scale is the geomagnetic storm level (G1..G5 = Kp 5..9). */
static inline double bm_eff_kp(const bands_env_t *e)
{
    double kp = e->kp;
    if (e->g >= 1) {
        double gkp = 4.0 + (double)e->g;
        if (gkp > kp) {
            kp = gkp;
        }
    }
    return kp;
}

/* High band opening threshold (SFI) and slope per meter band. */
static inline void bm_high_params(const char *name, double *t, double *k)
{
    if (strcmp(name, "19m") == 0) {
        *t = 100.0; *k = 1.05;
    } else if (strcmp(name, "17m") == 0) {
        *t = 108.0; *k = 1.10;
    } else if (strcmp(name, "16m") == 0) {
        *t = 112.0; *k = 1.15;
    } else if (strcmp(name, "15m") == 0) {
        *t = 114.0; *k = 1.20;
    } else if (strcmp(name, "13m") == 0) {
        *t = 118.0; *k = 1.25;
    } else if (strcmp(name, "12m") == 0) {
        *t = 122.0; *k = 1.30;
    } else {
        *t = 125.0; *k = 1.35;      /* 10m */
    }
}

static inline double bands_score(const bands_env_t *e, const bands_entry_t *b)
{
    double day = e->dayness;
    double sfi = (double)e->sfi;
    double s = 0.0;

    if (b->group == BM_GRP_LOW) {
        s = BM_LOW_BASE + BM_LOW_NIGHT * (1.0 - day) +
            (e->season.winter ? BM_WR_LOW : BM_SU_LOW) + (double)b->offset;
        if ((b->flags & BM_BF_LOWEST) && !e->season.winter) {
            s -= BM_LOWEST_PEN * day;
        }
        s -= (double)bm_kp_pen(bm_eff_kp(e)) + (double)bm_r_pen(e->r) * day;
    } else if (b->group == BM_GRP_MID) {
        double sf = (sfi - BM_MID_SFI_BASE) * BM_MID_SFI_K;
        if (sf < BM_MID_SFI_MIN) {
            sf = BM_MID_SFI_MIN;
        }
        if (sf > BM_MID_SFI_MAX) {
            sf = BM_MID_SFI_MAX;
        }
        s = BM_MID_BASE + BM_MID_NIGHT * (1.0 - day) + sf +
            (e->season.winter ? BM_WR_MID : BM_SU_MID) + (double)b->offset;
        s -= (double)bm_kp_pen(bm_eff_kp(e)) + (double)bm_r_pen(e->r) * day * BM_R_MID_F;
    } else {
        double ht = 125.0, hk = 1.35;
        bm_high_params(b->name, &ht, &hk);
        double sh = (sfi - ht) * hk;
        if (sh < BM_HIGH_SFI_MIN) {
            sh = BM_HIGH_SFI_MIN;
        }
        if (sh > BM_HIGH_SFI_MAX) {
            sh = BM_HIGH_SFI_MAX;
        }
        s = BM_HIGH_BASE + BM_HIGH_DAY * day +
            sh * (BM_HIGH_NIGHT_MIX + (1.0 - BM_HIGH_NIGHT_MIX) * day);
        if (!e->season.winter) {
            s += BM_SU_HIGH;
        }
        s -= (double)bm_kp_pen(bm_eff_kp(e)) + (double)bm_r_pen(e->r) * day * BM_R_HIGH_F;
    }
    if (s < 0.0) {
        s = 0.0;
    }
    return s;
}

static inline bands_rating_t bands_rate_score(double s)
{
    if (s >= BM_TH_BEST) {
        return BM_BEST;
    }
    if (s >= BM_TH_GOOD) {
        return BM_GOOD;
    }
    if (s >= BM_TH_FAIR) {
        return BM_FAIR;
    }
    if (s >= BM_TH_POOR) {
        return BM_POOR;
    }
    return BM_BAD;
}

static inline bands_rating_t bands_rate(const bands_env_t *e,
                                        const bands_entry_t *b)
{
    return bands_rate_score(bands_score(e, b));
}

static inline const char *bands_rating_name(bands_rating_t r)
{
    switch (r) {
    case BM_BEST: return "BEST";
    case BM_GOOD: return "GOOD";
    case BM_FAIR: return "FAIR";
    case BM_POOR: return "POOR";
    default:      return "BAD";
    }
}

static inline const char *bands_phase_name(int phase)
{
    switch (phase) {
    case BM_PHASE_DAY:      return "DAY";
    case BM_PHASE_TWILIGHT: return "TWILIGHT";
    default:                return "NIGHT";
    }
}

static inline bool bands_storm(const bands_env_t *e)
{
    return bm_eff_kp(e) >= 6.0;
}

/* R >= 2: solar radiation storm / radio blackout alert ("R2!"). */
static inline bool bands_r_alert(const bands_env_t *e)
{
    return e->r >= 2;
}

/* G >= 1 with no stronger R alert ("G1!"). */
static inline bool bands_g_alert(const bands_env_t *e)
{
    return e->g >= 1 && e->r < 2;
}

/* One-word overall summary for the header.  It follows the second-best band
   of the table (a single standout band cannot carry the whole board):
     second-best BEST -> GREAT, GOOD -> GOOD, FAIR -> FAIR, else POOR;
     a geomagnetic storm (effective Kp >= 6) -> STORM. */
static inline bands_overall_t bands_overall(const bands_env_t *e,
                                            bands_set_t set)
{
    if (bands_storm(e)) {
        return BM_OV_STORM;
    }
    int n = 0;
    const bands_entry_t *t = bands_table(set, &n);
    int top1 = 0, top2 = 0;
    for (int i = 0; i < n; ++i) {
        int r = (int)bands_rate(e, &t[i]);
        if (r >= top1) {
            top2 = top1;
            top1 = r;
        } else if (r > top2) {
            top2 = r;
        }
    }
    if (top2 >= BM_BEST) {
        return BM_OV_GREAT;
    }
    if (top2 >= BM_GOOD) {
        return BM_OV_GOOD;
    }
    if (top2 >= BM_FAIR) {
        return BM_OV_FAIR;
    }
    return BM_OV_POOR;
}

static inline const char *bands_overall_name(bands_overall_t o)
{
    switch (o) {
    case BM_OV_GREAT: return "GREAT";
    case BM_OV_GOOD:  return "GOOD";
    case BM_OV_FAIR:  return "FAIR";
    case BM_OV_STORM: return "STORM";
    default:          return "POOR";
    }
}

/* ------------------------------------------------- noaa-scales.json parser
 * https://services.swpc.noaa.gov/products/noaa-scales.json
 *   {"0": {"DateStamp": "2026-12-29", "TimeStamp": "06:15:00",
 *          "R": {"Scale": "0", "Text": "none", ...},
 *          "S": {"Scale": "0", ...},
 *          "G": {"Scale": null, ...}},        <- G can be null on "0"
 *    "1": {..."G": {"Scale": "0", ...}}, ...}
 * The "0" object is the current value; missing (null) entries fall back to
 * the forecast objects "1".."3".  Unparseable entries stay -1.
 */
typedef struct {
    int r, s, g;    /* 0..5, or -1 unknown */
} bands_scales_t;

static inline bool bm_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* Find the JSON object value of quoted_key within [p, end).
   Returns the '{' pointer and sets *obj_end to the matching '}'. */
static inline const char *bm_json_obj(const char *p, const char *end,
                                      const char *quoted_key,
                                      const char **obj_end)
{
    if (!p || !quoted_key) {
        return NULL;
    }
    size_t kl = strlen(quoted_key);
    while (p < end) {
        const char *q = strstr(p, quoted_key);
        if (!q || q + kl > end) {
            return NULL;
        }
        const char *c = q + kl;
        while (c < end && bm_ws(*c)) {
            ++c;
        }
        if (c < end && *c == ':') {
            ++c;
            while (c < end && bm_ws(*c)) {
                ++c;
            }
            if (c < end && *c == '{') {
                int depth = 0;
                for (const char *r = c; *r; ++r) {
                    if (*r == '{') {
                        ++depth;
                    } else if (*r == '}') {
                        if (--depth == 0) {
                            if (obj_end) {
                                *obj_end = r;
                            }
                            return c;
                        }
                    }
                }
                return NULL;
            }
        }
        p = q + kl;
    }
    return NULL;
}

/* Scale digit ("Scale": "0".."5") inside the section object quoted_sec. */
static inline int bm_json_scale(const char *obj, const char *end,
                                const char *quoted_sec)
{
    const char *se = NULL;
    const char *sub = bm_json_obj(obj, end, quoted_sec, &se);
    if (!sub) {
        return -1;
    }
    const char *p = sub;
    const char *val = NULL;
    while (p && p + 7 <= se) {
        const char *q = strstr(p, "\"Scale\"");
        if (!q || q + 7 > se) {
            break;
        }
        const char *c = q + 7;
        while (c < se && bm_ws(*c)) {
            ++c;
        }
        if (c < se && *c == ':') {
            val = c + 1;
            break;
        }
        p = q + 7;
    }
    if (!val) {
        return -1;
    }
    while (val < se && bm_ws(*val)) {
        ++val;
    }
    if (val < se && *val == '"') {
        ++val;
        if (val < se && *val >= '0' && *val <= '5' && (val + 1) < se &&
            val[1] == '"') {
            return *val - '0';
        }
    }
    return -1;      /* null / missing / unexpected value */
}

static inline bool bands_parse_scales(const char *json, bands_scales_t *out)
{
    if (!out) {
        return false;
    }
    out->r = -1;
    out->s = -1;
    out->g = -1;
    if (!json || !*json) {
        return false;
    }
    static const char *const KEYS[4] = { "\"0\"", "\"1\"", "\"2\"", "\"3\"" };
    static const char *const SECS[3] = { "\"R\"", "\"S\"", "\"G\"" };
    int *dst[3] = { &out->r, &out->s, &out->g };
    const char *end_all = json + strlen(json);
    for (int si = 0; si < 3; ++si) {
        for (int ki = 0; ki < 4; ++ki) {
            const char *oe = NULL;
            const char *obj = bm_json_obj(json, end_all, KEYS[ki], &oe);
            if (!obj) {
                continue;
            }
            int v = bm_json_scale(obj, oe, SECS[si]);
            if (v >= 0) {
                *dst[si] = v;
                break;
            }
        }
    }
    return (out->r >= 0 || out->s >= 0 || out->g >= 0);
}
