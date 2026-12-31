/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure line wrap for the non-fatal fullscreen error screen (HMI_ERROR).
 * No ESP-IDF headers: the same helper is compiled into ui/ui_error.c and the
 * host unit test (test/host/test_v225.py error-wrap harness).
 *
 * uier_wrap() greedily fills each output line while the measured width of the
 * candidate prefix stays <= maxw. When a line has to break inside a word, it
 * falls back to the last space seen so words stay whole when possible. The
 * width callback measures a substring (len bytes) in caller units (pixels in
 * the firmware, bytes in the host test).
 */
#pragma once

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_ERROR_WRAP_LINES 6
#define UI_ERROR_LINE_CAP   48

static inline int uier_wrap(const char *msg, int maxw,
                            int (*wfn)(const char *, int),
                            char lines[][UI_ERROR_LINE_CAP], int max_lines)
{
    if (!msg || !wfn || !lines || max_lines <= 0) {
        return 0;
    }
    int n = 0;
    const char *p = msg;
    while (*p && n < max_lines) {
        while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') {
            ++p;
        }
        if (!*p) {
            break;
        }
        int slen = (int)strlen(p);
        int len = 0;
        int last_space = -1;
        while (len < slen && len < UI_ERROR_LINE_CAP - 1) {
            if (wfn(p, len + 1) > maxw) {
                break;
            }
            if (p[len] == ' ') {
                last_space = len;
            }
            ++len;
        }
        if (len == 0) {
            len = 1;                /* a single glyph wider than maxw: progress */
        }
        if (len < slen && len > 0 && p[len] != ' ' && last_space > 0) {
            len = last_space;       /* prefer breaking at the last space */
        }
        int l = len;
        while (l > 0 && (p[l - 1] == ' ' || p[l - 1] == '\n' ||
                         p[l - 1] == '\r' || p[l - 1] == '\t')) {
            --l;
        }
        if (l > 0) {
            memcpy(lines[n], p, (size_t)l);
            lines[n][l] = '\0';
            ++n;
        }
        p += len;
    }
    return n;
}

#ifdef __cplusplus
}
#endif
