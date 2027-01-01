/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.3 — "Get Add-ons" whitelist + tiny catalog JSON reader.
 *
 * Pure C (no ESP-IDF / mbedTLS headers) so the host test can compile this
 * exact header and exercise the allow-list and the real example-addons
 * index.json. Only these URLs may ever be fetched by the downloader:
 *   https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/index.json
 *   https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/<file>.lua
 * where <file> is validated by ac_filename_ok() (lowercase letters, digits,
 * '_', '-', '.', ends in ".lua", 5..40 chars, never starts with '.', no "..",
 * no '/', '\\', '?', '#', '%', or any other character).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ADDON_RAW_BASE \
    "https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/"
#define ADDON_CATALOG_URL ADDON_RAW_BASE "index.json"
#define ADDON_CATALOG_MAX (32u * 1024u)        /* catalog JSON cap (PSRAM) */
#define ADDON_SCRIPT_BYTES_MAX (512u * 1024u)  /* same as ADDON_SCRIPT_MAX (2.2.10) */
#define ADDON_CATALOG_MAX_ITEMS 16

typedef struct {
    char     file[40];
    char     title[64];
    char     title_ko[64];
    uint32_t bytes;
    char     sha256[65];
} addon_remote_item_t;

typedef struct {
    int                 count;
    char                err[48];
    addon_remote_item_t item[ADDON_CATALOG_MAX_ITEMS];
} addon_catalog_t;

/* 64 lowercase hex characters, NUL-terminated (exactly 64). */
static inline bool ac_hex_lower64(const char *s)
{
    if (!s) {
        return false;
    }
    for (int i = 0; i < 64; ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return s[64] == '\0';
}

/* Validated catalog file name (see header comment). */
static inline bool ac_filename_ok(const char *s)
{
    if (!s) {
        return false;
    }
    size_t n = strlen(s);
    if (n < 5 || n > 40) {
        return false;
    }
    if (strcmp(s + n - 4, ".lua") != 0) {
        return false;
    }
    if (s[0] == '.') {
        return false;
    }
    if (strstr(s, "..") != NULL) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        char c = s[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-' || c == '.';
        if (!ok) {
            return false;
        }
    }
    return true;
}

/* The only URLs the downloader is allowed to request. */
static inline bool ac_url_allowed(const char *url)
{
    if (!url) {
        return false;
    }
    const size_t bl = sizeof(ADDON_RAW_BASE) - 1;
    if (strncmp(url, ADDON_RAW_BASE, bl) != 0) {
        return false;
    }
    const char *rest = url + bl;
    if (strcmp(rest, "index.json") == 0) {
        return true;
    }
    return ac_filename_ok(rest);
}

/* Redirect targets must stay inside the same whitelisted directory. */
static inline bool ac_redirect_allowed(const char *loc)
{
    return ac_url_allowed(loc);
}

/* Compare a 64-hex SHA-256 string against a 32-byte digest. */
static inline bool ac_sha256_hex_eq(const char *hex, const uint8_t digest[32])
{
    static const char d[] = "0123456789abcdef";
    if (!hex || !digest) {
        return false;
    }
    for (int i = 0; i < 32; ++i) {
        if (hex[i * 2] != d[digest[i] >> 4] ||
            hex[i * 2 + 1] != d[digest[i] & 0x0f]) {
            return false;
        }
    }
    return hex[64] == '\0';
}

/* ------------------------------------------------------------ JSON ---- */

static inline const char *ac_skip_ws(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        ++p;
    }
    return p;
}

static inline int ac_hex4(const char *p)
{
    int v = 0;
    for (int i = 0; i < 4; ++i) {
        char c = p[i];
        int d;
        if (c >= '0' && c <= '9') {
            d = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            d = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            d = c - 'A' + 10;
        } else {
            return -1;
        }
        v = (v << 4) | d;
    }
    return v;
}

/* Read a JSON string starting at *pp (which must point at '"'). Writes a
   UTF-8, NUL-terminated copy truncated safely to cap-1 bytes. Returns the
   pointer just past the closing quote, or NULL on malformed input. */
static inline const char *ac_json_string(const char **pp, const char *e,
                                         char *out, size_t cap)
{
    const char *p = *pp;
    if (!out || cap == 0 || p >= e || *p != '"') {
        return NULL;
    }
    ++p;
    size_t o = 0;
    while (p < e) {
        unsigned char c = (unsigned char)*p++;
        if (c == '"') {
            size_t t = (o < cap) ? o : cap - 1;
            out[t] = '\0';
            /* never leave a torn UTF-8 sequence at the truncation point */
            while (t > 0) {
                unsigned char b = (unsigned char)out[t - 1];
                if (b < 0x80) {
                    break;
                }
                if ((b & 0xC0) == 0xC0) {
                    out[--t] = '\0';
                    break;
                }
                size_t s = t;
                while (s > 0 && ((unsigned char)out[s - 1] & 0xC0) == 0x80) {
                    --s;
                }
                if (s == 0) {
                    out[0] = '\0';
                    break;
                }
                unsigned char lead = (unsigned char)out[s - 1];
                size_t need = (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : 2;
                if (t - (s - 1) < need) {
                    t = s - 1;
                    out[t] = '\0';
                }
                break;
            }
            *pp = p;
            return p;
        }
        char tmp[4];
        size_t tn = 0;
        if (c == '\\') {
            if (p >= e) {
                return NULL;
            }
            char esc = *p++;
            if (esc == 'u') {
                if (e - p < 4) {
                    return NULL;
                }
                int v = ac_hex4(p);
                if (v < 0) {
                    return NULL;
                }
                p += 4;
                if (v < 0x80) {
                    tmp[tn++] = (char)v;
                } else if (v < 0x800) {
                    tmp[tn++] = (char)(0xC0 | (v >> 6));
                    tmp[tn++] = (char)(0x80 | (v & 0x3F));
                } else {
                    tmp[tn++] = (char)(0xE0 | (v >> 12));
                    tmp[tn++] = (char)(0x80 | ((v >> 6) & 0x3F));
                    tmp[tn++] = (char)(0x80 | (v & 0x3F));
                }
            } else {
                tmp[tn++] = (esc == 'n') ? '\n' : (esc == 't') ? '\t'
                         : (esc == 'r') ? '\r' : (esc == 'b') ? '\b'
                         : (esc == 'f') ? '\f' : esc;
            }
        } else {
            tmp[tn++] = (char)c;
        }
        for (size_t i = 0; i < tn; ++i) {
            if (o + 1 < cap) {
                out[o] = tmp[i];
            }
            ++o;
        }
    }
    return NULL;
}

/* Find "key": <value> inside [ob, oe) and return a pointer to the value. */
static inline const char *ac_find_key(const char *ob, const char *oe,
                                      const char *key)
{
    size_t kl = strlen(key);
    for (const char *p = ob; p < oe; ++p) {
        if (*p != '"') {
            continue;
        }
        if (p > ob && p[-1] == '\\') {
            continue;
        }
        const char *q = p + 1;
        if ((size_t)(oe - q) < kl + 1 || strncmp(q, key, kl) != 0 ||
            q[kl] != '"') {
            continue;
        }
        const char *r = ac_skip_ws(q + kl + 1, oe);
        if (r < oe && *r == ':') {
            return ac_skip_ws(r + 1, oe);
        }
    }
    return NULL;
}

/* Extract a JSON string field into out (cap). Returns true when present and
   well-formed. */
static inline bool ac_get_str(const char *ob, const char *oe, const char *key,
                              char *out, size_t cap)
{
    const char *v = ac_find_key(ob, oe, key);
    if (!v || v >= oe || *v != '"') {
        return false;
    }
    return ac_json_string(&v, oe, out, cap) != NULL;
}

/* Extract an unsigned integer field with a range check. */
static inline bool ac_get_u32(const char *ob, const char *oe, const char *key,
                              uint32_t min, uint32_t max, uint32_t *out)
{
    const char *v = ac_find_key(ob, oe, key);
    if (!v || v >= oe || *v < '0' || *v > '9') {
        return false;
    }
    uint64_t x = 0;
    while (v < oe && *v >= '0' && *v <= '9') {
        x = x * 10u + (uint64_t)(*v - '0');
        if (x > max) {
            return false;
        }
        ++v;
    }
    if (x < min) {
        return false;
    }
    *out = (uint32_t)x;
    return true;
}

/* Parse the index.json "addons" array. Invalid / oversized / duplicate
   entries are skipped; returns the number of usable entries (>=1) or -1. */
static inline int ac_parse_catalog(const char *json, size_t len,
                                   addon_catalog_t *cat)
{
    if (!cat) {
        return -1;
    }
    cat->count = 0;
    cat->err[0] = '\0';
    if (!json || len == 0) {
        snprintf(cat->err, sizeof(cat->err), "empty catalog");
        return -1;
    }
    const char *end = json + len;
    const char *p = ac_find_key(json, end, "addons");
    if (!p || p >= end || *p != '[') {
        snprintf(cat->err, sizeof(cat->err), "bad catalog");
        return -1;
    }
    ++p;
    while (p < end) {
        p = ac_skip_ws(p, end);
        if (p >= end) {
            break;
        }
        if (*p == ']') {
            break;
        }
        if (*p == ',') {
            ++p;
            continue;
        }
        if (*p != '{') {
            ++p;
            continue;
        }
        /* Matching close brace, string-aware. */
        const char *ob = p + 1;
        const char *q = p + 1;
        int d = 1;
        bool in_str = false;
        while (q < end && d > 0) {
            char c = *q;
            if (in_str) {
                if (c == '\\' && q + 1 < end) {
                    ++q;
                } else if (c == '"') {
                    in_str = false;
                }
            } else if (c == '"') {
                in_str = true;
            } else if (c == '{') {
                ++d;
            } else if (c == '}') {
                --d;
            }
            ++q;
        }
        if (d != 0) {
            break;
        }
        const char *oe = q - 1;

        addon_remote_item_t it;
        memset(&it, 0, sizeof(it));
        bool ok = ac_get_str(ob, oe, "file", it.file, sizeof(it.file)) &&
                  ac_filename_ok(it.file) &&
                  ac_get_str(ob, oe, "sha256", it.sha256, sizeof(it.sha256)) &&
                  ac_hex_lower64(it.sha256) &&
                  ac_get_u32(ob, oe, "bytes", 1, ADDON_SCRIPT_BYTES_MAX,
                             &it.bytes);
        if (ok) {
            if (!ac_get_str(ob, oe, "title", it.title, sizeof(it.title)) ||
                !it.title[0]) {
                snprintf(it.title, sizeof(it.title), "%s", it.file);
            }
            if (!ac_get_str(ob, oe, "title_ko", it.title_ko,
                            sizeof(it.title_ko))) {
                it.title_ko[0] = '\0';
            }
            bool dup = false;
            for (int i = 0; i < cat->count; ++i) {
                if (strcmp(cat->item[i].file, it.file) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup && cat->count < ADDON_CATALOG_MAX_ITEMS) {
                cat->item[cat->count++] = it;
            }
        }
        p = q;
    }
    if (cat->count == 0) {
        snprintf(cat->err, sizeof(cat->err), "no add-ons in catalog");
        return -1;
    }
    return cat->count;
}
