/*
 * SPDX-License-Identifier: MIT
 * ui_layout_fmt.h - FoxClover runtime layout model + format conversion.
 *
 * Pure C (no ESP-IDF dependency): shared by the firmware (ui_custom.c,
 * ui_runtime.c, ui_web.c) and the host tests.
 *
 * The on-device file (/flash/ui/<name>.layout) stays the classic text format:
 *
 *   UIR1
 *   PAL\t<b0>\t..\t<b15>              (16 RGB565 tokens, UI_P_* order)
 *   type x y w h modes fill stroke color font align bind chip max
 *        scale uid events [TAB] text
 *
 * The web editor and the /api/ui endpoints use a compact JSON model instead
 * (names for every enum, "#RRGGBB" hex colours).  ulf_json_to_layout() parses it,
 * ulf_tsv_emit() writes the device file, ulf_layout_to_json() serialises a
 * stored layout back to the editor.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ULF_SCREEN_W 320
#define ULF_SCREEN_H 170
#define ULF_MAX_WIDGETS 128
#define ULF_MAX_TEXT 63        /* bytes, without NUL */
#define ULF_MAX_EVENTS 159     /* bytes, without NUL */
#define ULF_MAX_FILE 16384
#define ULF_MAX_JSON 12288
#define ULF_PAL_COUNT 16

/* ---- widget enums (single source of truth for ui_custom.h) ---- */
typedef enum {
    UC_RECT = 0, UC_TEXT, UC_BAR, UC_LINE_W,
    UC_FREQ, UC_RSQ, UC_RDS, UC_SIG, UC_BANDMAP, UC_CUSTOM,
    UC_MENU_GUIDE, UC_WIFI, UC_DECODE, UC_BATT_ICON,
    UC_TYPE_COUNT
} uc_type_t;

typedef enum {
    UC_BG = 0, UC_PANEL, UC_FG, UC_MUTED, UC_LINE, UC_ACCENT, UC_ACCENTH,
    UC_OK, UC_WARN, UC_RED, UC_TRACK, UC_HSEL, UC_NONE,
    UC_COLOR_COUNT
} uc_color_t;

typedef enum { UC_TINY = 0, UC_SMALL, UC_LARGE, UC_FONT_COUNT } uc_font_t;
typedef enum { UC_AL_L = 0, UC_AL_C, UC_AL_R, UC_ALIGN_COUNT } uc_align_t;

/* 표시 모드 마스크 (0 = 모든 모드) */
#define UC_M_FM   0x01
#define UC_M_AM   0x02
#define UC_M_SSB  0x04
#define UC_M_ALL  0x07

typedef enum {
    UC_B_NONE = 0, UC_B_FREQ, UC_B_MODE, UC_B_BAND, UC_B_RSSI, UC_B_SNR,
    UC_B_CLOCK, UC_B_DATE, UC_B_PS, UC_B_RT, UC_B_PTY, UC_B_PRESET,
    UC_B_PNAME, UC_B_ATS, UC_B_BATT, UC_B_VOL, UC_B_BW, UC_B_STEP,
    UC_B_BFO, UC_B_AGC, UC_B_SM, UC_B_AFC, UC_B_AVC, UC_B_SQ,
    UC_B_STEREO, UC_B_LINE1, UC_B_LINE2, UC_B_LINE3, UC_B_EIBI, UC_B_TOAST,
    UC_B_WIFI, UC_B_STATUS, UC_B_BATTV, UC_B_SLEEP, UC_B_DECODE_LEVEL,
    UC_BIND_COUNT
} uc_bind_t;

/* ---- wire names (index == enum value) ---- */
static const char *const ULF_TYPE_NAMES[UC_TYPE_COUNT] = {
    "rect", "text", "bar", "line", "freq", "rsq", "rds", "sig", "bandmap",
    "custom", "menu", "wifi", "decode", "batt_icon"
};
static const char *const ULF_COLOR_NAMES[UC_COLOR_COUNT] = {
    "bg", "panel", "fg", "muted", "line", "accent", "accent_hi",
    "ok", "warn", "red", "track", "hsel", "none"
};
static const char *const ULF_FONT_NAMES[UC_FONT_COUNT] = {
    "tiny", "small", "large"
};
static const char *const ULF_ALIGN_NAMES[UC_ALIGN_COUNT] = {
    "left", "center", "right"
};
static const char *const ULF_BIND_NAMES[UC_BIND_COUNT] = {
    "none", "freq", "mode", "band", "rssi", "snr", "clock", "date", "ps",
    "rt", "pty", "preset", "pname", "ats", "batt", "vol", "bw", "step",
    "bfo", "agc", "sm", "afc", "avc", "sq", "stereo", "line1", "line2",
    "line3", "eibi", "toast", "wifi", "status", "battv", "sleep",
    "decode_level"
};
/* palette token names in UI_P_* order (ui.h) */
static const char *const ULF_PAL_NAMES[ULF_PAL_COUNT] = {
    "bg", "panel", "hl", "hsel", "cell", "line", "track", "fg", "muted",
    "accent", "accent_hi", "gold", "ok", "warn", "red", "blue"
};

/* RGB565 presets of the 4 built-in themes (ui_core.c s_themes[].___) */
static const uint16_t ULF_PAL_PRESETS[4][ULF_PAL_COUNT] = {
    /* Clover */
    { 0x08A3u, 0x1106u, 0x1988u, 0x19C6u, 0x1947u, 0x29EAu, 0x2188u, 0xE77Eu,
      0x8CD6u, 0x664Eu, 0x8F13u, 0xEE2Du, 0x664Eu, 0xED89u, 0xE34Du, 0x7D9Cu },
    /* Lavender */
    { 0x1063u, 0x18A5u, 0x20E7u, 0x2929u, 0x2106u, 0x398Bu, 0x2928u, 0xEF5Eu,
      0x9C96u, 0xBD7Eu, 0xDE7Fu, 0xEE2Du, 0xBD7Eu, 0xED89u, 0xE34Du, 0x7D9Cu },
    /* Blue */
    { 0x08A4u, 0x1105u, 0x1948u, 0x1189u, 0x1947u, 0x2A0Bu, 0x1989u, 0xE77Eu,
      0x8CD6u, 0x5D5Du, 0x9E5Eu, 0xEE2Du, 0x5D5Du, 0xED89u, 0xE34Du, 0x7D9Cu },
    /* Amber */
    { 0x1881u, 0x20C1u, 0x2902u, 0x3942u, 0x2902u, 0x49C4u, 0x2922u, 0xF75Bu,
      0xB510u, 0xED89u, 0xF66Fu, 0xEE2Du, 0xED89u, 0xF509u, 0xE34Du, 0x7D9Cu },
};
static const char *const ULF_PAL_PRESET_NAMES[4] = {
    "clover", "lavender", "blue", "amber"
};

/* fixed-size widget (no pointers into a parse buffer) */
typedef struct {
    uint8_t  type, fill, stroke, color, font, align, bind, chip, modes;
    uint16_t scale, max, uid;
    int16_t  x, y, w, h;
    char     text[ULF_MAX_TEXT + 1];
    char     events[ULF_MAX_EVENTS + 1];
} ulf_widget_t;

typedef struct {
    int  n;
    bool has_pal;
    uint16_t pal[ULF_PAL_COUNT];
    ulf_widget_t w[ULF_MAX_WIDGETS];
} ulf_layout_t;

static inline void ulf_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) {
        snprintf(err, cap, "%s", msg ? msg : "error");
    }
}

/* ------------------------------------------------------------ name lookup */
static inline int ulf_ci_eq(const char *a, const char *b, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return 0;
        }
    }
    return 1;
}

static inline int ulf_lookup(const char *const *names, int count,
                             const char *s, size_t len)
{
    for (int i = 0; i < count; ++i) {
        size_t nl = strlen(names[i]);
        if (nl == len && ulf_ci_eq(names[i], s, len)) {
            return i;
        }
    }
    return -1;
}

static inline int ulf_ci_strcmp(const char *a, const char *b)
{
    while (*a && *b) {
        int ca = tolower((unsigned char)*a++);
        int cb = tolower((unsigned char)*b++);
        if (ca != cb) return ca - cb;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/* "#RRGGBB" (or "RRGGBB") -> RGB565.  returns -1 on bad input */
static inline int ulf_hex_to_rgb565(const char *s, size_t len)
{
    if (len == 7 && s[0] == '#') {
        ++s;
        --len;
    }
    if (len != 6) {
        return -1;
    }
    uint32_t v = 0;
    for (int i = 0; i < 6; ++i) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        v = (v << 4) | (uint32_t)d;
    }
    uint32_t r = (v >> 16) & 0xFF, g = (v >> 8) & 0xFF, b = v & 0xFF;
    return (int)((uint16_t)((((r >> 3) & 0x1F) << 11) |
                            (((g >> 2) & 0x3F) << 5) | ((b >> 3) & 0x1F)));
}

/* RGB565 -> "#RRGGBB" (8x3 expansion) */
static inline void ulf_rgb565_to_hex(uint16_t v, char out[8])
{
    unsigned r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    unsigned r8 = (r << 3) | (r >> 2);
    unsigned g8 = (g << 2) | (g >> 4);
    unsigned b8 = (b << 3) | (b >> 2);
    snprintf(out, 8, "#%02X%02X%02X", r8, g8, b8);
}

/* -------------------------------------------------------- widget validate */
static inline const char *ulf_widget_check(const ulf_widget_t *w)
{
    if (w->type >= UC_TYPE_COUNT) return "bad type";
    if (w->x < -4096 || w->x > 4096 || w->y < -4096 || w->y > 4096) return "bad position";
    if (w->w < 1 || w->w > 512 || w->h < 1 || w->h > 512) return "bad size";
    if (w->modes > UC_M_ALL) return "bad modes";
    if (w->fill >= UC_COLOR_COUNT || w->stroke >= UC_COLOR_COUNT ||
        w->color >= UC_COLOR_COUNT) return "bad color";
    if (w->font >= UC_FONT_COUNT) return "bad font";
    if (w->align >= UC_ALIGN_COUNT) return "bad align";
    if (w->bind >= UC_BIND_COUNT) return "bad bind";
    if (w->chip > 1) return "bad chip";
    if (w->scale < 50 || w->scale > 200) return "bad scale";
    if (strlen(w->text) > ULF_MAX_TEXT) return "text too long";
    if (strlen(w->events) > ULF_MAX_EVENTS) return "events too long";
    return NULL;
}

/* ---------------------------------------------------- TSV parse (device) */
typedef struct {
    const char *p;
    const char *end;
} ulf_scan_t;

static inline bool ulf_scan_line(ulf_scan_t *s, char *line, size_t cap)
{
    if (s->p >= s->end) {
        return false;
    }
    const char *nl = (const char *)memchr(s->p, '\n', (size_t)(s->end - s->p));
    const char *e = nl ? nl : s->end;
    size_t len = (size_t)(e - s->p);
    if (len && s->p[len - 1] == '\r') {
        --len;
    }
    if (len >= cap) {
        len = cap - 1;
    }
    memcpy(line, s->p, len);
    line[len] = '\0';
    s->p = nl ? nl + 1 : s->end;
    return true;
}

static inline bool ulf_parse_long(const char *s, long *out)
{
    if (!s || !s[0]) {
        return false;
    }
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0') {
        return false;
    }
    *out = v;
    return true;
}

/* Parse the device TSV layout.  Same acceptance rules as the firmware parser
 * so a file accepted here always loads on the radio. */
static inline bool ulf_tsv_parse(const char *text, size_t len,
                                 ulf_layout_t *out, char *err, size_t errcap)
{
    if (!text || !out || len == 0 || len > ULF_MAX_FILE) {
        ulf_err(err, errcap, "size");
        return false;
    }
    if (memchr(text, '\0', len)) {
        ulf_err(err, errcap, "binary");
        return false;
    }
    memset(out, 0, sizeof(*out));
    ulf_scan_t sc = { text, text + len };
    char line[512];
    while (ulf_scan_line(&sc, line, sizeof(line))) {
        size_t ll = strlen(line);
        if (!ll || line[0] == '#' || strcmp(line, "UIR1") == 0) {
            continue;
        }
        if (strncmp(line, "PAL\t", 4) == 0) {
            const char *tp = line + 4;
            int k = 0;
            while (k < ULF_PAL_COUNT) {
                const char *te = strchr(tp, '\t');
                size_t tl = te ? (size_t)(te - tp) : strlen(tp);
                char tok[16];
                if (tl >= sizeof(tok)) {
                    ulf_err(err, errcap, "bad palette");
                    return false;
                }
                memcpy(tok, tp, tl);
                tok[tl] = '\0';
                long v = 0;
                if (!ulf_parse_long(tok, &v) || v < 0 || v > 65535) {
                    ulf_err(err, errcap, "bad palette");
                    return false;
                }
                out->pal[k++] = (uint16_t)v;
                if (!te) {
                    tp = NULL;
                    break;
                }
                tp = te + 1;
            }
            if (k != ULF_PAL_COUNT || (tp && *tp)) {
                ulf_err(err, errcap, "bad palette");
                return false;
            }
            out->has_pal = true;
            continue;
        }
        if (out->n >= ULF_MAX_WIDGETS) {
            ulf_err(err, errcap, "too many widgets");
            return false;
        }
        /* split on tabs: 15 fields (legacy), 16 (v2 w/ scale) or 18 (+uid, events) */
        char *f[20];
        int tabs = 0;
        for (char *q = line; *q; ++q) {
            if (*q == '\t') {
                ++tabs;
            }
        }
        if (tabs != 14 && tabs != 15 && tabs != 17) {
            ulf_err(err, errcap, "bad fields");
            return false;
        }
        char *cur = line;
        for (int i = 0; i < tabs; ++i) {
            char *t = strchr(cur, '\t');
            if (!t) {
                ulf_err(err, errcap, "bad fields");
                return false;
            }
            *t = '\0';
            f[i] = cur;
            cur = t + 1;
        }
        f[tabs] = cur;
        long v[18] = {0};
        int nnum = (tabs == 17) ? 15 : tabs;
        for (int i = 0; i < nnum; ++i) {
            if (!ulf_parse_long(f[i], &v[i])) {
                ulf_err(err, errcap, "bad number");
                return false;
            }
        }
        ulf_widget_t *w = &out->w[out->n];
        memset(w, 0, sizeof(*w));
        if (v[0] < 0 || v[0] > UC_BATT_ICON) { ulf_err(err, errcap, "bad type"); return false; }
        if (v[3] < 1 || v[3] > 512 || v[4] < 1 || v[4] > 512) { ulf_err(err, errcap, "bad size"); return false; }
        w->type = (uint8_t)v[0];
        w->x = (int16_t)v[1];
        w->y = (int16_t)v[2];
        w->w = (int16_t)v[3];
        w->h = (int16_t)v[4];
        w->modes = (uint8_t)v[5];
        w->fill = (uint8_t)v[6];
        w->stroke = (uint8_t)v[7];
        w->color = (uint8_t)v[8];
        w->font = (uint8_t)v[9];
        w->align = (uint8_t)v[10];
        w->bind = (uint8_t)v[11];
        w->chip = (uint8_t)v[12];
        w->max = (uint16_t)v[13];
        w->scale = (tabs == 15 || tabs == 17) ? (uint16_t)v[14] : 100;
        w->uid = 0;
        const char *txt = f[tabs];
        if (tabs == 17) {
            long uid = 0;
            if (!ulf_parse_long(f[15], &uid) || uid < 0 || uid > 65535) {
                ulf_err(err, errcap, "bad uid");
                return false;
            }
            if (strlen(f[16]) > ULF_MAX_EVENTS) {
                ulf_err(err, errcap, "events too long");
                return false;
            }
            w->uid = (uint16_t)uid;
            snprintf(w->events, sizeof(w->events), "%s", f[16]);
            txt = f[17];
        }
        snprintf(w->text, sizeof(w->text), "%s", txt ? txt : "");
        const char *bad = ulf_widget_check(w);
        if (bad) {
            ulf_err(err, errcap, bad);
            return false;
        }
        ++out->n;
    }
    if (out->n == 0) {
        ulf_err(err, errcap, "empty");
        return false;
    }
    return true;
}

/* ------------------------------------------------------- TSV emit (file) */
static inline bool ulf_tsv_emit(const ulf_layout_t *lay, char *out, size_t cap,
                                size_t *out_len)
{
    if (!lay || !out || !out_len || lay->n < 1 || lay->n > ULF_MAX_WIDGETS) {
        return false;
    }
    size_t p = 0;
    int r = snprintf(out, cap, "UIR1\n");
    if (r < 0 || (size_t)r >= cap) return false;
    p = (size_t)r;
    if (lay->has_pal) {
        r = snprintf(out + p, cap - p, "PAL");
        if (r < 0) return false;
        p += (size_t)r;
        for (int i = 0; i < ULF_PAL_COUNT; ++i) {
            r = snprintf(out + p, cap - p, "\t%u", (unsigned)lay->pal[i]);
            if (r < 0 || p + (size_t)r >= cap) return false;
            p += (size_t)r;
        }
        r = snprintf(out + p, cap - p, "\n");
        if (r < 0 || p + (size_t)r >= cap) return false;
        p += (size_t)r;
    }
    for (int i = 0; i < lay->n; ++i) {
        const ulf_widget_t *w = &lay->w[i];
        if (ulf_widget_check(w)) {
            return false;
        }
        if (strchr(w->text, '\t') || strchr(w->text, '\n') ||
            strchr(w->events, '\t') || strchr(w->events, '\n')) {
            return false;
        }
        bool ext = (w->uid != 0) || (w->events[0] != '\0');
        if (ext) {
            r = snprintf(out + p, cap - p,
                         "%u\t%d\t%d\t%d\t%d\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%s\t%s\n",
                         w->type, w->x, w->y, w->w, w->h, w->modes, w->fill,
                         w->stroke, w->color, w->font, w->align, w->bind,
                         w->chip, w->max, w->scale, (unsigned)w->uid,
                         w->events, w->text);
        } else {
            r = snprintf(out + p, cap - p,
                         "%u\t%d\t%d\t%d\t%d\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%s\n",
                         w->type, w->x, w->y, w->w, w->h, w->modes, w->fill,
                         w->stroke, w->color, w->font, w->align, w->bind,
                         w->chip, w->max, w->scale, w->text);
        }
        if (r < 0 || p + (size_t)r >= cap) {
            return false;
        }
        p += (size_t)r;
    }
    *out_len = p;
    return true;
}

/* --------------------------------------------------- minimal JSON scanner */
typedef struct {
    const char *p;
    const char *end;
} ulf_json_t;

static inline void j_ws(ulf_json_t *j)
{
    while (j->p < j->end &&
           (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) {
        ++j->p;
    }
}

static inline const char *j_skip_value(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) {
        ++p;
    }
    if (p >= end) {
        return NULL;
    }
    if (*p == '"') {
        ++p;
        while (p < end) {
            if (*p == '\\' && p + 1 < end) {
                p += 2;
                continue;
            }
            if (*p == '"') {
                return p + 1;
            }
            ++p;
        }
        return NULL;
    }
    if (*p == '{' || *p == '[') {
        int depth = 0;
        while (p < end) {
            char c = *p;
            if (c == '"') {
                ++p;
                while (p < end) {
                    if (*p == '\\' && p + 1 < end) { p += 2; continue; }
                    if (*p == '"') { ++p; break; }
                    ++p;
                }
                continue;
            }
            if (c == '{' || c == '[') {
                ++depth;
            } else if (c == '}' || c == ']') {
                if (--depth == 0) {
                    return p + 1;
                }
            }
            ++p;
        }
        return NULL;
    }
    /* number / true / false / null */
    while (p < end && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
        ++p;
    }
    return p;
}

/* find key in the object at [p, end); returns pointer to the value start */
static inline const char *j_find(const char *p, const char *end, const char *key)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) {
        ++p;
    }
    if (p >= end || *p != '{') {
        return NULL;
    }
    ++p;
    size_t kl = strlen(key);
    while (p < end) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',')) {
            ++p;
        }
        if (p >= end || *p == '}') {
            return NULL;
        }
        if (*p != '"') {
            return NULL;
        }
        const char *ks = p + 1;
        const char *ke = ks;
        while (ke < end && *ke != '"') {
            if (*ke == '\\' && ke + 1 < end) {
                ke += 2;
                continue;
            }
            ++ke;
        }
        if (ke >= end) {
            return NULL;
        }
        p = ke + 1;
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) {
            ++p;
        }
        if (p >= end || *p != ':') {
            return NULL;
        }
        ++p;
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) {
            ++p;
        }
        const char *ve = j_skip_value(p, end);
        if (!ve) {
            return NULL;
        }
        if ((size_t)(ke - ks) == kl && strncmp(ks, key, kl) == 0) {
            return p;
        }
        p = ve;
    }
    return NULL;
}

/* string value (basic unescape of \" \\ \/ \n \t) */
static inline bool j_str_val(const char *v, const char *end, char *out, size_t cap)
{
    if (!v || v >= end || *v != '"') {
        return false;
    }
    ++v;
    size_t o = 0;
    bool overflow = false;
    while (v < end && *v != '"') {
        char c = *v++;
        if (c == '\\' && v < end) {
            char e = *v++;
            c = (e == 'n') ? '\n' : (e == 't') ? '\t' : e;
        }
        if (o + 1 < cap) {
            out[o++] = c;
        } else {
            overflow = true;
        }
    }
    if (cap) {
        out[o] = '\0';
    }
    return v < end && *v == '"' && !overflow;
}

static inline bool j_int_val(const char *v, const char *end, long *out)
{
    if (!v || v >= end) {
        return false;
    }
    if (*v == '"') {
        ++v;
    }
    char *e = NULL;
    long n = strtol(v, &e, 10);
    if (e == v) {
        return false;
    }
    (void)end;
    *out = n;
    return true;
}

typedef struct { const char *p; const char *end; } ulf_iter_t;

/* start iterating array; returns false when missing / not an array */
static inline bool j_iter_begin(const char *v, const char *end, ulf_iter_t *it)
{
    if (!v || v >= end || *v != '[') {
        return false;
    }
    it->p = v + 1;
    it->end = end;
    return true;
}

/* next array element [*s, *e); false at ']' */
static inline bool j_iter_next(ulf_iter_t *it, const char **s, const char **e)
{
    while (it->p < it->end &&
           (*it->p == ' ' || *it->p == '\t' || *it->p == '\n' ||
            *it->p == '\r' || *it->p == ',')) {
        ++it->p;
    }
    if (it->p >= it->end || *it->p == ']') {
        return false;
    }
    const char *ve = j_skip_value(it->p, it->end);
    if (!ve) {
        return false;
    }
    *s = it->p;
    *e = ve;
    it->p = ve;
    return true;
}

/* "fm,am" | "all" | "0".."7" -> mask, or -1 on an unknown token */
static inline int ulf_parse_modes(const char *s, long num)
{
    if (!s || !s[0]) {
        return (num < 0 || num > UC_M_ALL) ? -1 : (int)num;
    }
    if (ulf_ci_strcmp(s, "all") == 0) {
        return 0;
    }
    int mask = 0;
    const char *p = s;
    while (*p) {
        while (*p == ',' || *p == ' ') ++p;
        const char *q = p;
        while (*q && *q != ',' && *q != ' ') ++q;
        size_t l = (size_t)(q - p);
        if (l == 0) break;
        if (l == 2 && ulf_ci_eq(p, "fm", 2)) mask |= UC_M_FM;
        else if (l == 2 && ulf_ci_eq(p, "am", 2)) mask |= UC_M_AM;
        else if (l == 3 && ulf_ci_eq(p, "ssb", 3)) mask |= UC_M_SSB;
        else return -1;
        p = q;
    }
    return mask;
}

/* ------------------------------------------------- JSON -> layout (editor) */
static inline bool ulf_json_to_layout(const char *json, size_t len,
                                      ulf_layout_t *out, char *err, size_t errcap)
{
    if (!json || !out || len == 0 || len > ULF_MAX_JSON) {
        ulf_err(err, errcap, "size");
        return false;
    }
    memset(out, 0, sizeof(*out));
    const char *end = json + len;
    const char *root = json;
    while (root < end && (*root == ' ' || *root == '\t' || *root == '\n' || *root == '\r')) {
        ++root;
    }

    /* palette: "clover" | "lavender" | "blue" | "amber" | "custom" (+ colors[]) */
    char pnam[16] = "";
    const char *pv = j_find(root, end, "palette");
    if (pv) {
        if (!j_str_val(pv, end, pnam, sizeof(pnam))) {
            ulf_err(err, errcap, "bad palette");
            return false;
        }
    } else {
        snprintf(pnam, sizeof(pnam), "clover");
    }
    int pi = ulf_lookup(ULF_PAL_PRESET_NAMES, 4, pnam, strlen(pnam));
    if (pi >= 0) {
        memcpy(out->pal, ULF_PAL_PRESETS[pi], sizeof(out->pal));
        out->has_pal = true;
    } else if (ulf_ci_strcmp(pnam, "custom") == 0) {
        const char *cv = j_find(root, end, "colors");
        ulf_iter_t it;
        if (!j_iter_begin(cv, end, &it)) {
            ulf_err(err, errcap, "palette colors missing");
            return false;
        }
        int k = 0;
        const char *s, *e;
        while (k < ULF_PAL_COUNT && j_iter_next(&it, &s, &e)) {
            char hx[16];
            if (!j_str_val(s, e, hx, sizeof(hx))) {
                ulf_err(err, errcap, "bad color");
                return false;
            }
            int c = ulf_hex_to_rgb565(hx, strlen(hx));
            if (c < 0) {
                ulf_err(err, errcap, "bad color");
                return false;
            }
            out->pal[k++] = (uint16_t)c;
        }
        if (k != ULF_PAL_COUNT) {
            ulf_err(err, errcap, "need 16 colors");
            return false;
        }
        out->has_pal = true;
    } else {
        ulf_err(err, errcap, "unknown palette");
        return false;
    }

    const char *wv = j_find(root, end, "widgets");
    ulf_iter_t it;
    if (!j_iter_begin(wv, end, &it)) {
        ulf_err(err, errcap, "widgets missing");
        return false;
    }
    const char *s, *e;
    while (j_iter_next(&it, &s, &e)) {
        if (out->n >= ULF_MAX_WIDGETS) {
            ulf_err(err, errcap, "too many widgets");
            return false;
        }
        ulf_widget_t *w = &out->w[out->n];
        memset(w, 0, sizeof(*w));
        w->scale = 100;
        w->fill = UC_NONE;
        w->stroke = UC_NONE;
        w->color = UC_FG;

        char nm[48];
        const char *v = j_find(s, e, "type");
        if (!j_str_val(v, e, nm, sizeof(nm)) ||
            (pi = ulf_lookup(ULF_TYPE_NAMES, UC_TYPE_COUNT, nm, strlen(nm))) < 0 ||
            pi == UC_TYPE_COUNT) {
            ulf_err(err, errcap, "bad type");
            return false;
        }
        w->type = (uint8_t)pi;

        long n = 0;
        v = j_find(s, e, "x"); if (j_int_val(v, e, &n)) w->x = (int16_t)n; else if (v) { ulf_err(err, errcap, "bad x"); return false; }
        v = j_find(s, e, "y"); if (j_int_val(v, e, &n)) w->y = (int16_t)n; else if (v) { ulf_err(err, errcap, "bad y"); return false; }
        v = j_find(s, e, "w"); if (j_int_val(v, e, &n)) w->w = (int16_t)n; else if (v) { ulf_err(err, errcap, "bad w"); return false; }
        v = j_find(s, e, "h"); if (j_int_val(v, e, &n)) w->h = (int16_t)n; else if (v) { ulf_err(err, errcap, "bad h"); return false; }
        if (j_find(s, e, "w") == NULL || j_find(s, e, "h") == NULL) {
            ulf_err(err, errcap, "missing size");
            return false;
        }

        v = j_find(s, e, "modes");
        if (v) {
            int mm = 0;
            if (*v == '"') {
                char ms[32];
                if (!j_str_val(v, e, ms, sizeof(ms))) { ulf_err(err, errcap, "bad modes"); return false; }
                mm = ulf_parse_modes(ms, 0);
            } else if (j_int_val(v, e, &n)) {
                mm = ulf_parse_modes(NULL, n);
            } else {
                ulf_err(err, errcap, "bad modes");
                return false;
            }
            if (mm < 0) { ulf_err(err, errcap, "bad modes"); return false; }
            w->modes = (uint8_t)mm;
        }

        static const char *const cfields[3] = { "fill", "stroke", "color" };
        for (int ci = 0; ci < 3; ++ci) {
            v = j_find(s, e, cfields[ci]);
            if (!v) continue;
            if (!j_str_val(v, e, nm, sizeof(nm))) { ulf_err(err, errcap, "bad color"); return false; }
            pi = ulf_lookup(ULF_COLOR_NAMES, UC_COLOR_COUNT, nm, strlen(nm));
            if (pi < 0) { ulf_err(err, errcap, "bad color"); return false; }
            if (ci == 0) w->fill = (uint8_t)pi;
            else if (ci == 1) w->stroke = (uint8_t)pi;
            else w->color = (uint8_t)pi;
        }
        v = j_find(s, e, "font");
        if (v) {
            if (!j_str_val(v, e, nm, sizeof(nm)) ||
                (pi = ulf_lookup(ULF_FONT_NAMES, UC_FONT_COUNT, nm, strlen(nm))) < 0) {
                ulf_err(err, errcap, "bad font");
                return false;
            }
            w->font = (uint8_t)pi;
        }
        v = j_find(s, e, "align");
        if (v) {
            if (!j_str_val(v, e, nm, sizeof(nm)) ||
                (pi = ulf_lookup(ULF_ALIGN_NAMES, UC_ALIGN_COUNT, nm, strlen(nm))) < 0) {
                ulf_err(err, errcap, "bad align");
                return false;
            }
            w->align = (uint8_t)pi;
        }
        v = j_find(s, e, "bind");
        if (v) {
            if (!j_str_val(v, e, nm, sizeof(nm)) ||
                (pi = ulf_lookup(ULF_BIND_NAMES, UC_BIND_COUNT, nm, strlen(nm))) < 0) {
                ulf_err(err, errcap, "bad bind");
                return false;
            }
            w->bind = (uint8_t)pi;
        }
        v = j_find(s, e, "chip");
        if (v) {
            if (strncmp(v, "true", 4) == 0) w->chip = 1;
            else if (strncmp(v, "false", 5) == 0) w->chip = 0;
            else if (j_int_val(v, e, &n)) w->chip = (uint8_t)(n != 0);
            else { ulf_err(err, errcap, "bad chip"); return false; }
        }
        v = j_find(s, e, "max");
        if (v) {
            if (!j_int_val(v, e, &n) || n < 0 || n > 65535) { ulf_err(err, errcap, "bad max"); return false; }
            w->max = (uint16_t)n;
        }
        v = j_find(s, e, "scale");
        if (v) {
            if (!j_int_val(v, e, &n)) { ulf_err(err, errcap, "bad scale"); return false; }
            w->scale = (uint16_t)(n == 0 ? 100 : n);
        }
        v = j_find(s, e, "uid");
        if (v) {
            if (!j_int_val(v, e, &n) || n < 0 || n > 65535) { ulf_err(err, errcap, "bad uid"); return false; }
            w->uid = (uint16_t)n;
        }
        v = j_find(s, e, "text");
        if (v) {
            char tb[512];
            if (!j_str_val(v, e, tb, sizeof(tb))) {
                ulf_err(err, errcap, (strlen(tb) > ULF_MAX_TEXT) ? "text too long" : "bad text");
                return false;
            }
            size_t tl = strlen(tb);
            if (tl > ULF_MAX_TEXT) {
                ulf_err(err, errcap, "text too long");
                return false;
            }
            memcpy(w->text, tb, tl + 1);
        }
        v = j_find(s, e, "events");
        if (v) {
            char eb[512];
            if (!j_str_val(v, e, eb, sizeof(eb))) {
                ulf_err(err, errcap, "events too long");
                return false;
            }
            size_t el = strlen(eb);
            if (el > ULF_MAX_EVENTS) {
                ulf_err(err, errcap, "events too long");
                return false;
            }
            memcpy(w->events, eb, el + 1);
        }
        const char *bad = ulf_widget_check(w);
        if (bad) {
            ulf_err(err, errcap, bad);
            return false;
        }
        if (strchr(w->text, '\t') || strchr(w->text, '\n') ||
            strchr(w->events, '\t') || strchr(w->events, '\n')) {
            ulf_err(err, errcap, "control character");
            return false;
        }
        ++out->n;
    }
    if (out->n == 0) {
        ulf_err(err, errcap, "no widgets");
        return false;
    }
    return true;
}

/* ------------------------------------------------- layout -> JSON (editor) */
static inline size_t j_cat_str(char *out, size_t p, size_t cap, const char *s)
{
    if (!out || p + 1 >= cap) return p;
    out[p++] = '"';
    for (; s && *s && p + 8 < cap; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            out[p++] = '\\';
            out[p++] = (char)c;
        } else if (c < 0x20) {
            out[p++] = ' ';
        } else {
            out[p++] = (char)c;
        }
    }
    if (p + 1 < cap) {
        out[p++] = '"';
    }
    out[p] = '\0';
    return p;
}

static inline size_t j_cat(char *out, size_t p, size_t cap, const char *fmt, ...)
{
    if (p >= cap) {
        return p;
    }
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return p;
    }
    if ((size_t)n >= cap - p) {
        n = (int)(cap - p - 1);
    }
    memcpy(out + p, tmp, (size_t)n);
    p += (size_t)n;
    out[p] = '\0';
    return p;
}

/* which preset matches the palette (or "custom") */
static inline const char *ulf_palette_preset(const uint16_t *pal)
{
    for (int i = 0; i < 4; ++i) {
        if (memcmp(pal, ULF_PAL_PRESETS[i], sizeof(ULF_PAL_PRESETS[i])) == 0) {
            return ULF_PAL_PRESET_NAMES[i];
        }
    }
    return "custom";
}

static inline bool ulf_layout_to_json(const ulf_layout_t *lay, const char *name,
                                      char *out, size_t cap, size_t *out_len)
{
    if (!lay || !out || cap < 256) {
        return false;
    }
    const uint16_t *pal = lay->has_pal ? lay->pal : ULF_PAL_PRESETS[0];
    size_t p = 0;
    p = j_cat(out, p, cap, "{\"ok\":true,\"name\":");
    p = j_cat_str(out, p, cap, name ? name : "");
    p = j_cat(out, p, cap, ",\"palette\":\"%s\",\"colors\":[",
              ulf_palette_preset(pal));
    for (int i = 0; i < ULF_PAL_COUNT && p + 24 < cap; ++i) {
        char hx[8];
        ulf_rgb565_to_hex(pal[i], hx);
        p = j_cat(out, p, cap, "%s\"%s\"", i ? "," : "", hx);
    }
    p = j_cat(out, p, cap, "],\"widgets\":[");
    for (int i = 0; i < lay->n && p + 256 < cap; ++i) {
        const ulf_widget_t *w = &lay->w[i];
        p = j_cat(out, p, cap, "%s{\"type\":\"%s\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"modes\":%u,\"fill\":\"%s\",\"stroke\":\"%s\",\"color\":\"%s\",\"font\":\"%s\",\"align\":\"%s\",\"bind\":\"%s\",\"chip\":%s,\"max\":%u,\"scale\":%u,\"uid\":%u,\"text\":",
                  i ? "," : "",
                  ULF_TYPE_NAMES[w->type < UC_TYPE_COUNT ? w->type : 0],
                  w->x, w->y, w->w, w->h, (unsigned)w->modes,
                  ULF_COLOR_NAMES[w->fill < UC_COLOR_COUNT ? w->fill : UC_NONE],
                  ULF_COLOR_NAMES[w->stroke < UC_COLOR_COUNT ? w->stroke : UC_NONE],
                  ULF_COLOR_NAMES[w->color < UC_COLOR_COUNT ? w->color : UC_FG],
                  ULF_FONT_NAMES[w->font < UC_FONT_COUNT ? w->font : 0],
                  ULF_ALIGN_NAMES[w->align < UC_ALIGN_COUNT ? w->align : 0],
                  ULF_BIND_NAMES[w->bind < UC_BIND_COUNT ? w->bind : 0],
                  w->chip ? "true" : "false", (unsigned)w->max,
                  (unsigned)(w->scale ? w->scale : 100), (unsigned)w->uid);
        p = j_cat_str(out, p, cap, w->text);
        p = j_cat(out, p, cap, ",\"events\":");
        p = j_cat_str(out, p, cap, w->events);
        p = j_cat(out, p, cap, "}");
    }
    p = j_cat(out, p, cap, "]}");
    if (out_len) {
        *out_len = p;
    }
    return true;
}

#ifdef __cplusplus
}
#endif
