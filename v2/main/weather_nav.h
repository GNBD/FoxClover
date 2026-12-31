/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.6: Weather 4-page navigation helper (pure, host-testable).
 *
 * Pages: 0 NOW -> 1 7-DAY -> 2 SPACE / DX -> 3 LOCATIONS -> 0 NOW
 * (and the reverse direction).
 *
 * Page 3 (LOCATIONS) is a scrolling list of `total` rows (2 fixed rows:
 * Current Location (IP) and + Add City, plus 0..10 saved cities). Passing the
 * top row while turning back leaves to page 2 (SPACE / DX); passing the last
 * row while turning forward wraps to page 0 (NOW). Turning within the list
 * just moves the cursor (no wrap-around) and scrolls the window cleanly.
 */
#pragma once

#include <stdbool.h>

#define WEATHER_NAV_PAGES    4
#define WEATHER_NAV_LOC_ROWS 6

typedef struct {
    int page;
    int loc_cur;
    int loc_top;
} weather_nav_t;

/* Largest valid first visible row for a list of `total` rows. */
static inline int weather_nav_max_top(int total)
{
    if (total <= WEATHER_NAV_LOC_ROWS) {
        return 0;
    }
    return total - WEATHER_NAV_LOC_ROWS;
}

/* Keep loc_top so that loc_cur stays visible (column of up to 6 rows). */
static inline void weather_nav_fix_top(weather_nav_t *n, int total)
{
    if (!n) {
        return;
    }
    if (n->loc_cur < 0) {
        n->loc_cur = 0;
    }
    if (n->loc_cur > total - 1) {
        n->loc_cur = total - 1;
    }
    if (n->loc_top < 0) {
        n->loc_top = 0;
    }
    if (n->loc_cur < n->loc_top) {
        n->loc_top = n->loc_cur;
    } else if (n->loc_cur >= n->loc_top + WEATHER_NAV_LOC_ROWS) {
        n->loc_top = n->loc_cur - WEATHER_NAV_LOC_ROWS + 1;
    }
    int max_top = weather_nav_max_top(total);
    if (n->loc_top > max_top) {
        n->loc_top = max_top;
    }
}

/* One encoder step (d > 0 forward, d < 0 backward) on the 4 Weather pages.
 * `total` is 2 + saved city count (>= 2). */
static inline void weather_nav_move(weather_nav_t *n, int d, int total)
{
    if (!n || d == 0) {
        return;
    }
    if (total < 1) {
        total = 1;
    }
    if (n->page == 3) {
        if (d < 0 && n->loc_cur <= 0) {
            /* top row, turning back: escape to SPACE / DX */
            n->page = 2;
            return;
        }
        if (d > 0 && n->loc_cur >= total - 1) {
            /* last row, turning forward: escape to NOW */
            n->page = 0;
            return;
        }
        n->loc_cur += (d > 0) ? 1 : -1;
        weather_nav_fix_top(n, total);
        return;
    }
    int np = (n->page + (d > 0 ? 1 : -1) + WEATHER_NAV_PAGES) % WEATHER_NAV_PAGES;
    n->page = np;
    if (np == 3) {
        if (d > 0) {
            /* entering from SPACE / DX: start at the top */
            n->loc_cur = 0;
            n->loc_top = 0;
        } else {
            /* entering from NOW: start at the last row, scrolled to show it */
            n->loc_cur = total - 1;
            n->loc_top = weather_nav_max_top(total);
        }
    }
}
