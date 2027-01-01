/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure error text splitter for the non-fatal error screen (HMI_ERROR).
 * No ESP-IDF headers — compiled into ui/ui_error.c and host-tested.
 *
 * Input  : source ("ADD-ON ERROR"), msg = mr_lua_exec() error string, e.g.
 *          E_RUNTIME: [string "addons/yuri_meteor3.lua"]:97: bad argument
 *          #2 to 'line' (no integer)
 * Output : code   = "E_RUNTIME"
 *          loc    = "addons/yuri_meteor3.lua (line 97)"
 *          detail = "bad argument #2 to 'line' (no integer)"
 * Anything that does not match a known shape is passed through verbatim:
 * the code falls back to `source` and the whole message becomes detail.
 */
#pragma once

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UIER_CODE_CAP   24
#define UIER_LOC_CAP    64
#define UIER_DETAIL_CAP 160

typedef struct {
    char code[UIER_CODE_CAP];
    char loc[UIER_LOC_CAP];
    char detail[UIER_DETAIL_CAP];
} uier_parts_t;

static inline void uier_parse(const char *source, const char *msg,
                              uier_parts_t *p)
{
    if (!p) {
        return;
    }
    memset(p, 0, sizeof(*p));
    const char *s = msg ? msg : "";
    const char *c = strchr(s, ':');
    if (c && c != s && (size_t)(c - s) < UIER_CODE_CAP - 1) {
        bool tok = true;
        for (const char *q = s; q < c; ++q) {
            char ch = *q;
            if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                  ch == '_')) {
                tok = false;
                break;
            }
        }
        if (tok && (c[1] == ' ' || c[1] == '\0')) {
            size_t n = (size_t)(c - s);
            memcpy(p->code, s, n);
            p->code[n] = '\0';
            s = c + 1;
            while (*s == ' ') {
                ++s;
            }
        }
    }
    if (!p->code[0]) {
        /* Bare code token without a message, e.g. "E_EXIT" / "E_NOMEM". */
        bool bare = (*s != '\0');
        size_t bn = 0;
        for (const char *q = s; *q; ++q) {
            char ch = *q;
            if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                  ch == '_')) {
                bare = false;
                break;
            }
            ++bn;
        }
        if (bare && bn > 0 && bn < UIER_CODE_CAP) {
            memcpy(p->code, s, bn);
            p->code[bn] = '\0';
            s = "";
        } else {
            snprintf(p->code, sizeof(p->code), "%s",
                     (source && source[0]) ? source : "ERROR");
        }
    }

    /* Typical Lua chunk location: [string "addons/file.lua"]:97: message */
    static const char k_pre[] = "[string \"";
    if (strncmp(s, k_pre, sizeof(k_pre) - 1) == 0) {
        const char *q = s + (sizeof(k_pre) - 1);
        const char *e = strstr(q, "\"]:");
        if (e) {
            size_t n = (size_t)(e - q);
            if (n > UIER_LOC_CAP - 20) {
                n = UIER_LOC_CAP - 20;
            }
            char file[48];
            memcpy(file, q, n);
            file[n] = '\0';
            const char *ln = e + 3;
            unsigned line = 0;
            bool have_line = false;
            while (*ln >= '0' && *ln <= '9') {
                have_line = true;
                if (line < 100000u) {
                    line = line * 10u + (unsigned)(*ln - '0');
                }
                ++ln;
            }
            if (have_line) {
                snprintf(p->loc, sizeof(p->loc), "%s (line %u)", file, line);
            } else {
                snprintf(p->loc, sizeof(p->loc), "%s", file);
            }
            if (*ln == ':') {
                ++ln;
            }
            while (*ln == ' ') {
                ++ln;
            }
            snprintf(p->detail, sizeof(p->detail), "%s", ln);
            return;
        }
    }
    snprintf(p->detail, sizeof(p->detail), "%s", s);
}

#ifdef __cplusplus
}
#endif
