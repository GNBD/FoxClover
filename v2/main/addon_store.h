/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure text codec for the per-add-on isolated key/value store
 * (mr.store_get / mr.store_set, FoxClover 2.2.5).
 *
 * No ESP-IDF headers: the same helpers are compiled into lua_mr.c and the
 * host unit test (test/host/test_v225.py store harness).
 *
 * File format: one record per line, '\n' terminated
 *     key=type:value
 * where type is 's' (string), 'n' (integer/float) or 'b' (0/1).
 * String values escape '\\', '\n' and '\r' as two characters so a value can
 * never break the line structure. Keys and the whole file are capped
 * (key 32 B, value 256 B, total 4096 B per add-on).
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ADDON_STORE_TOTAL_MAX 4096
#define ADDON_STORE_KEY_MAX   32
#define ADDON_STORE_VAL_MAX   256
#define ADDON_STORE_STEM_MAX  28

/* Key: 1..32 bytes of [A-Za-z0-9_.-]. No '=', ':' or control characters. */
static inline bool as_key_ok(const char *k)
{
    if (!k || !k[0]) {
        return false;
    }
    size_t n = 0;
    for (const char *p = k; *p; ++p, ++n) {
        char c = *p;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
        if (!ok || n >= ADDON_STORE_KEY_MAX) {
            return false;
        }
    }
    return true;
}

/* Escape a string value for one record line: '\\', '\n', '\r'.
   Returns escaped length, or 0 when it would not fit cap-1 bytes. */
static inline size_t as_escape(const char *in, size_t in_len, char *out,
                               size_t cap)
{
    if (!out || cap == 0) {
        return 0;
    }
    size_t o = 0;
    for (size_t i = 0; i < in_len; ++i) {
        char c = in[i];
        const char *rep = NULL;
        char tmp[3];
        if (c == '\\') {
            rep = "\\\\";
        } else if (c == '\n') {
            rep = "\\n";
        } else if (c == '\r') {
            rep = "\\r";
        } else if (c == '\0') {
            continue;               /* embedded NUL: skip */
        } else {
            tmp[0] = c;
            tmp[1] = '\0';
            rep = tmp;
        }
        size_t rl = strlen(rep);
        if (o + rl >= cap) {
            return 0;
        }
        memcpy(out + o, rep, rl);
        o += rl;
    }
    out[o] = '\0';
    return o;
}

/* Reverse of as_escape(). Returns decoded length. */
static inline size_t as_unescape(const char *in, size_t in_len, char *out,
                                 size_t cap)
{
    if (!out || cap == 0) {
        return 0;
    }
    size_t o = 0;
    for (size_t i = 0; i < in_len && o + 1 < cap; ++i) {
        char c = in[i];
        if (c == '\\' && i + 1 < in_len) {
            char n = in[++i];
            if (n == 'n') {
                c = '\n';
            } else if (n == 'r') {
                c = '\r';
            } else if (n == '\\') {
                c = '\\';
            } else {
                c = n;
            }
        }
        out[o++] = c;
    }
    out[o] = '\0';
    return o;
}

/* Format "key=type:rawval\n" (rawval already escaped for 's').
   Returns the line length, or 0 when it does not fit cap. */
static inline size_t as_format_line(const char *key, char type,
                                    const char *val, size_t vlen, char *out,
                                    size_t cap)
{
    if (!key || !val) {
        return 0;
    }
    int n = snprintf(out, cap, "%s=%c:", key, type);
    if (n < 0 || (size_t)n >= cap) {
        return 0;
    }
    size_t o = (size_t)n;
    if (o + vlen + 1 >= cap) {
        return 0;
    }
    memcpy(out + o, val, vlen);
    o += vlen;
    out[o++] = '\n';
    out[o] = '\0';
    return o;
}

/* Parse one line (without the trailing '\n') into key/type/rawvalue.
   Returns false for malformed lines or an invalid key. */
static inline bool as_parse_line(const char *line, size_t line_len, char *key,
                                 size_t kcap, char *type, char *val,
                                 size_t vcap)
{
    if (!line || line_len == 0) {
        return false;
    }
    const char *eq = (const char *)memchr(line, '=', line_len);
    if (!eq) {
        return false;
    }
    size_t kl = (size_t)(eq - line);
    if (kl == 0 || kl >= kcap || kl > ADDON_STORE_KEY_MAX) {
        return false;
    }
    memcpy(key, line, kl);
    key[kl] = '\0';
    if (!as_key_ok(key)) {
        return false;
    }
    size_t pos = kl + 1;
    if (pos + 2 > line_len || line[pos + 1] != ':') {
        return false;
    }
    char t = line[pos];
    if (t != 's' && t != 'n' && t != 'b') {
        return false;
    }
    pos += 2;
    size_t vl = line_len - pos;
    if (vl >= vcap) {
        return false;
    }
    memcpy(val, line + pos, vl);
    val[vl] = '\0';
    if (type) {
        *type = t;
    }
    return true;
}

/* Find the record line for key in buf[0..*len-1].
   On success sets *off (start of line) and *ll (line length without '\n'). */
static inline bool as_find_line(const char *buf, uint16_t len, const char *key,
                                uint16_t *off, uint16_t *ll)
{
    if (!buf || !key || !key[0]) {
        return false;
    }
    size_t kl = strlen(key);
    uint16_t p = 0;
    while (p < len) {
        uint16_t e = p;
        while (e < len && buf[e] != '\n') {
            ++e;
        }
        size_t linelen = (size_t)(e - p);
        if (linelen > kl + 2 && buf[p + kl] == '=' &&
            memcmp(buf + p, key, kl) == 0) {
            if (off) {
                *off = p;
            }
            if (ll) {
                *ll = (uint16_t)linelen;
            }
            return true;
        }
        p = (uint16_t)(e + 1);
    }
    return false;
}

/* Look up key: copies type and raw (still escaped) value. */
static inline bool as_get_raw(const char *buf, uint16_t len, const char *key,
                              char *type, char *val, size_t vcap)
{
    uint16_t off = 0, ll = 0;
    if (!as_find_line(buf, len, key, &off, &ll)) {
        return false;
    }
    char k[ADDON_STORE_KEY_MAX + 1];
    return as_parse_line(buf + off, ll, k, sizeof(k), type, val, vcap);
}

/* Remove the line at [off, off+ll) including its trailing '\n' (if any). */
static inline void as_delete_line(char *buf, uint16_t *len, uint16_t off,
                                  uint16_t ll)
{
    if (!buf || !len || off >= *len) {
        return;
    }
    size_t end = (size_t)off + ll;
    if (end < *len && buf[end] == '\n') {
        ++end;
    }
    if (end > *len) {
        end = *len;
    }
    size_t tail = (size_t)*len - end;
    if (tail > 0) {
        memmove(buf + off, buf + end, tail);
    }
    *len = (uint16_t)(*len - (end - off));
    buf[*len] = '\0';
}

/* Insert or replace key with "key=type:val\n" (val length vlen).
   Returns false (buffer untouched) when the total cap would be exceeded. */
static inline bool as_upsert_line(char *buf, uint16_t *len, const char *key,
                                  char type, const char *val, size_t vlen,
                                  uint16_t total_max)
{
    if (!buf || !len || !key || !val) {
        return false;
    }
    char line[ADDON_STORE_KEY_MAX + ADDON_STORE_VAL_MAX + 16];
    size_t nl = as_format_line(key, type, val, vlen, line, sizeof(line));
    if (nl == 0) {
        return false;
    }
    uint16_t off = 0, ll = 0;
    bool found = as_find_line(buf, *len, key, &off, &ll);
    size_t cur = *len;
    if (found) {
        size_t end = (size_t)off + ll;
        if (end < cur && buf[end] == '\n') {
            ++end;
        }
        if ((cur - (end - off)) + nl > total_max) {
            return false;           /* cap check BEFORE modifying the buffer */
        }
        as_delete_line(buf, len, off, ll);
    } else if (cur + nl > total_max) {
        return false;
    }
    memcpy(buf + *len, line, nl);
    *len = (uint16_t)(*len + nl);
    buf[*len] = '\0';
    return true;
}

/* Sanitized file stem for an add-on script path:
   basename -> strip ".lua" -> keep only [A-Za-z0-9_-] (others -> '_')
   -> at most 28 chars; empty becomes "addon". No '.', '/', '\\' can remain,
   so the result can never leave /flash/addons/.data or hit "..". */
static inline void as_stem_from_path(const char *path, char *out, size_t cap)
{
    if (!out || cap == 0) {
        return;
    }
    out[0] = '\0';
    if (!path) {
        path = "";
    }
    const char *base = path;
    for (const char *p = path; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    size_t bl = strlen(base);
    if (bl > 4 && (base[bl - 4] == '.') &&
        (base[bl - 3] == 'l' || base[bl - 3] == 'L') &&
        (base[bl - 2] == 'u' || base[bl - 2] == 'U') &&
        (base[bl - 1] == 'a' || base[bl - 1] == 'A')) {
        bl -= 4;
    }
    size_t o = 0;
    for (size_t i = 0; i < bl && o + 1 < cap && o < ADDON_STORE_STEM_MAX; ++i) {
        unsigned char c = (unsigned char)base[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-';
        out[o++] = ok ? (char)c : '_';
    }
    out[o] = '\0';
    if (o == 0) {
        snprintf(out, cap, "addon");
    }
}

#ifdef __cplusplus
}
#endif
