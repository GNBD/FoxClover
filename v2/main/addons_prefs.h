/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — pure helpers for the Add-ons menu preferences:
 *   /flash/addons/.autorun  one file name (boot auto-run, max 1)
 *   /flash/addons/.pins     one file name per line (pinned to the top)
 *
 * No ESP-IDF includes: the same helpers are compiled into addons.c and the
 * host unit test (test/host/test_v2213.py).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ADDONS_PREFS_NAME_MAX 48
#define ADDONS_PINS_MAX       64

typedef struct {
    char names[ADDONS_PINS_MAX][ADDONS_PREFS_NAME_MAX];
    int  count;
} addons_pins_t;

/* ----------------------------------------------------------- name rules */

static inline char addons_name_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static inline bool addons_name_is_lua(const char *name)
{
    if (!name) {
        return false;
    }
    size_t l = strlen(name);
    return l > 4 && strcmp(name + l - 4, ".lua") == 0;
}

/* A stored add-on file name: 1..47 chars, no path separator, not hidden,
   printable ASCII only, and always ending in ".lua". */
static inline bool addons_name_valid(const char *name)
{
    if (!name || !name[0] || name[0] == '.') {
        return false;
    }
    size_t l = strlen(name);
    if (l < 5 || l >= ADDONS_PREFS_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < l; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c >= 0x7f || c == '/' || c == '\\') {
            return false;
        }
    }
    return addons_name_is_lua(name);
}

static inline int addons_name_cmp(const char *a, const char *b)
{
    size_t i = 0;
    for (;; ++i) {
        char ca = addons_name_lower(a[i]);
        char cb = addons_name_lower(b[i]);
        if (ca != cb) {
            return (int)(unsigned char)ca - (int)(unsigned char)cb;
        }
        if (!ca) {
            return 0;
        }
    }
}

/* Trim, reject bad names, force the ".lua" suffix and cap the length.
   Returns true with the final name in out (out != input allowed). */
static inline bool addons_rename_normalize(const char *in, char *out,
                                           size_t cap)
{
    if (!in || !out || cap < 6) {
        return false;
    }
    while (*in == ' ') {
        ++in;
    }
    size_t n = strlen(in);
    while (n > 0 && in[n - 1] == ' ') {
        --n;
    }
    if (n == 0) {
        return false;
    }
    char tmp[ADDONS_PREFS_NAME_MAX];
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < sizeof(tmp); ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c < 0x20 || c >= 0x7f || c == '/' || c == '\\') {
            return false;
        }
        tmp[o++] = (char)c;
    }
    tmp[o] = '\0';
    if (o == 0 || tmp[0] == '.') {
        return false;
    }
    /* Force the .lua suffix (kept when already present). */
    if (!(o > 4 && strcmp(tmp + o - 4, ".lua") == 0)) {
        /* Drop a trailing dot so "foo." does not become "foo..lua". */
        if (tmp[o - 1] == '.') {
            --o;
            tmp[o] = '\0';
        }
        if (o == 0) {
            return false;
        }
        if (o + 4 >= sizeof(tmp)) {
            o = sizeof(tmp) - 5;       /* leave room for ".lua" + NUL */
        }
        memcpy(tmp + o, ".lua", 5);
        o += 4;
    }
    if (strlen(tmp) >= cap || !addons_name_valid(tmp)) {
        return false;
    }
    memcpy(out, tmp, strlen(tmp) + 1);
    return true;
}

/* ------------------------------------------------------------- pins list */

static inline void addons_pins_init(addons_pins_t *p)
{
    if (p) {
        p->count = 0;
    }
}

static inline bool addons_pins_contains(const addons_pins_t *p,
                                        const char *name)
{
    if (!p || !name || !name[0]) {
        return false;
    }
    for (int i = 0; i < p->count; ++i) {
        if (strcmp(p->names[i], name) == 0) {
            return true;
        }
    }
    return false;
}

static inline bool addons_pins_add(addons_pins_t *p, const char *name)
{
    if (!p || !addons_name_valid(name) || addons_pins_contains(p, name)) {
        return false;
    }
    if (p->count >= ADDONS_PINS_MAX) {
        return false;
    }
    snprintf(p->names[p->count], ADDONS_PREFS_NAME_MAX, "%s", name);
    ++p->count;
    return true;
}

static inline bool addons_pins_remove(addons_pins_t *p, const char *name)
{
    if (!p || !name) {
        return false;
    }
    for (int i = 0; i < p->count; ++i) {
        if (strcmp(p->names[i], name) == 0) {
            for (int k = i; k + 1 < p->count; ++k) {
                memcpy(p->names[k], p->names[k + 1], ADDONS_PREFS_NAME_MAX);
            }
            --p->count;
            return true;
        }
    }
    return false;
}

static inline bool addons_pins_rename(addons_pins_t *p, const char *old_name,
                                      const char *new_name)
{
    if (!p || !old_name || !new_name) {
        return false;
    }
    for (int i = 0; i < p->count; ++i) {
        if (strcmp(p->names[i], old_name) == 0) {
            snprintf(p->names[i], ADDONS_PREFS_NAME_MAX, "%s", new_name);
            /* Collapse a duplicate that could appear after the rename. */
            for (int k = 0; k < p->count; ++k) {
                if (k != i && strcmp(p->names[k], new_name) == 0) {
                    for (int j = k; j + 1 < p->count; ++j) {
                        memcpy(p->names[j], p->names[j + 1],
                               ADDONS_PREFS_NAME_MAX);
                    }
                    --p->count;
                    if (k < i) {
                        --i;
                    }
                    break;
                }
            }
            return true;
        }
    }
    return false;
}

/* Parse newline-separated names (CR/LF tolerant). Invalid, hidden or
   duplicate entries are ignored. Existing contents are replaced. */
static inline void addons_pins_parse(addons_pins_t *p, const char *text,
                                     size_t len)
{
    if (!p) {
        return;
    }
    p->count = 0;
    if (!text) {
        return;
    }
    size_t pos = 0;
    while (pos < len) {
        size_t e = pos;
        while (e < len && text[e] != '\n') {
            ++e;
        }
        size_t n = e - pos;
        if (n > 0 && text[pos + n - 1] == '\r') {
            --n;
        }
        char line[ADDONS_PREFS_NAME_MAX];
        if (n > 0 && n < sizeof(line)) {
            memcpy(line, text + pos, n);
            line[n] = '\0';
            if (addons_name_valid(line)) {
                (void)addons_pins_add(p, line);
            }
        }
        pos = e + 1;
    }
}

/* Serialise one name per line. Returns the byte length written (always
   NUL terminated when cap > 0), or -1 when the buffer is too small. */
static inline int addons_pins_serialize(const addons_pins_t *p, char *out,
                                        size_t cap)
{
    if (!out || cap == 0) {
        return -1;
    }
    out[0] = '\0';
    if (!p || p->count <= 0) {
        return 0;
    }
    size_t o = 0;
    for (int i = 0; i < p->count; ++i) {
        size_t l = strlen(p->names[i]);
        if (o + l + 2 > cap) {
            return -1;
        }
        memcpy(out + o, p->names[i], l);
        o += l;
        out[o++] = '\n';
    }
    out[o] = '\0';
    return (int)o;
}

/* --------------------------------------------------------- autorun file */

/* Parse the .autorun contents: first non-empty line, trailing CR/LF
   stripped, must be a valid .lua name. Empty / invalid -> false. */
static inline bool addons_autorun_parse(const char *text, size_t len,
                                        char *out, size_t cap)
{
    if (out && cap) {
        out[0] = '\0';
    }
    if (!text || !out || cap < 6) {
        return false;
    }
    size_t pos = 0;
    while (pos < len) {
        size_t e = pos;
        while (e < len && text[e] != '\n') {
            ++e;
        }
        size_t n = e - pos;
        while (n > 0 && text[pos + n - 1] == '\r') {
            --n;
        }
        if (n > 0) {
            if (n >= cap) {
                return false;
            }
            char line[ADDONS_PREFS_NAME_MAX];
            if (n >= sizeof(line)) {
                return false;
            }
            memcpy(line, text + pos, n);
            line[n] = '\0';
            if (!addons_name_valid(line)) {
                return false;
            }
            memcpy(out, line, n + 1);
            return true;
        }
        pos = e + 1;
    }
    return false;
}

/* Apply a rename to the autorun name string. Returns true when cur was
   old_name and has been replaced with new_name. */
static inline bool addons_autorun_after_rename(char *cur, size_t cap,
                                                const char *old_name,
                                                const char *new_name)
{
    if (!cur || !old_name || !new_name) {
        return false;
    }
    if (strcmp(cur, old_name) != 0) {
        return false;
    }
    if (strlen(new_name) >= cap) {
        cur[0] = '\0';
        return true;
    }
    memcpy(cur, new_name, strlen(new_name) + 1);
    return true;
}

/* Apply a delete to the autorun name string. Returns true when cur was
   name and has been cleared. */
static inline bool addons_autorun_after_delete(char *cur, const char *name)
{
    if (!cur || !name || strcmp(cur, name) != 0) {
        return false;
    }
    cur[0] = '\0';
    return true;
}

/* Boot auto-run policy. The one saved add-on runs once at boot after the
   splash, radio init and setup are complete. It is skipped for THIS boot
   only (the setting itself is kept) when:
 *   - the previous reset was abnormal (panic / WDT / brownout) or a
 *     coredump was present, or
 *   - the user opened the boot RECOVERY menu and chose CONTINUE BOOT, or
 *   - the saved name or the file itself is missing.
 */
typedef enum {
    ADDONS_BOOT_RUN = 0,
    ADDONS_BOOT_SKIP_EMPTY,
    ADDONS_BOOT_SKIP_RESET,
    ADDONS_BOOT_SKIP_RECOVERY,
    ADDONS_BOOT_SKIP_MISSING,
} addons_boot_decision_t;

static inline addons_boot_decision_t addons_autorun_decide(
    bool have_name, bool file_present, bool reset_bad, bool recovery_continue)
{
    if (!have_name) {
        return ADDONS_BOOT_SKIP_EMPTY;
    }
    if (reset_bad) {
        return ADDONS_BOOT_SKIP_RESET;
    }
    if (recovery_continue) {
        return ADDONS_BOOT_SKIP_RECOVERY;
    }
    if (!file_present) {
        return ADDONS_BOOT_SKIP_MISSING;
    }
    return ADDONS_BOOT_RUN;
}

#ifdef __cplusplus
}
#endif
