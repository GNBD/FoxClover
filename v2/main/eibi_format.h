/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * EiBi schedule record + pure parsing / rotation / failure-code helpers.
 *
 * Pure C (no ESP-IDF headers) so the same code is compiled into the firmware
 * and into the host unit test (test/host/test_phase3_pure.c).
 *
 * eibi.txt column layout (verified against the live file, 618,727 B):
 *   [ 0..13] frequency kHz (float text, e.g. " 77.5")
 *   [14..22] time UTC      "HHMM-HHMM"
 *   [23..29] days / date   "Mo-Fr  " / "24Dec " / "Last7 "
 *   [30..33] ITU country   3 letters ("D  ", "CHN", "AUS")  -> rec.itu
 *   [34..65] station 25 + language 4 + target 3
 *   [66..  ] Remarks; the last token is the transmitter site code
 *            ("mf" Mainflingen, "ku" Kununurra ...)          -> rec.site
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct __attribute__((packed)) {
    uint16_t freq;
    uint8_t  sh, sm, eh, em;
    uint8_t  days;    /* bit0=Mon ... bit6=Sun, 0x7F=daily */
    uint8_t  week;    /* 0=every, 1..5=nth weekday, 0xFF=last */
    uint8_t  month;   /* 0=none, 1..12 */
    uint8_t  day;     /* 0=none, 1..31 */
    char     name[32];
    char     itu[4];  /* ITU country code, e.g. "D", "CHN" */
    char     site[8]; /* transmitter site code from Remarks, e.g. "mf" */
} eibi_rec_t;

typedef struct {
    char station[26];
    char lang[5];
    char target[5];
    char itu[4];
    char site[8];
} eibi_entry_t;

/* ------------------------------------------------------------ failure codes */

typedef enum {
    EIBI_FAIL_NONE = 0,
    EIBI_FAIL_NO_NET,
    EIBI_FAIL_LOW_MEM,
    EIBI_FAIL_TASK_ERR,
    EIBI_FAIL_FS_ERR,
    EIBI_FAIL_HTTP,
    EIBI_FAIL_TIMEOUT,
    EIBI_FAIL_WRITE_ERR,
    EIBI_FAIL_PARSE_0,
    EIBI_FAIL_RENAME_ERR,
} eibi_fail_t;

/* 짧은 실패 사유 문자열. EIBI_FAIL_HTTP 는 "HTTP 404" 처럼 상태 코드를 붙인다. */
static inline void eibi_fail_str(int code, int http, char *out, size_t n)
{
    if (!out || n == 0) {
        return;
    }
    switch (code) {
    case EIBI_FAIL_NO_NET:     snprintf(out, n, "NO NET"); break;
    case EIBI_FAIL_LOW_MEM:    snprintf(out, n, "LOW MEM"); break;
    case EIBI_FAIL_TASK_ERR:   snprintf(out, n, "TASK ERR"); break;
    case EIBI_FAIL_FS_ERR:     snprintf(out, n, "FS ERR"); break;
    case EIBI_FAIL_HTTP:       snprintf(out, n, "HTTP %d", http); break;
    case EIBI_FAIL_TIMEOUT:    snprintf(out, n, "TIMEOUT"); break;
    case EIBI_FAIL_WRITE_ERR:  snprintf(out, n, "WRITE ERR"); break;
    case EIBI_FAIL_PARSE_0:    snprintf(out, n, "PARSE 0"); break;
    case EIBI_FAIL_RENAME_ERR: snprintf(out, n, "RENAME ERR"); break;
    default:                   out[0] = '\0'; break;
    }
}

/* ------------------------------------------------------------ pure parsing */

static inline int eibi_wday_p(const char *s)
{
    static const char *const names[7] = {
        "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"
    };
    for (int i = 0; i < 7; ++i) {
        if (s[0] == names[i][0] && s[1] == names[i][1]) {
            return i;
        }
    }
    return -1;
}

static inline int eibi_month_p(const char *s)
{
    static const char *const names[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    for (int i = 0; i < 12; ++i) {
        if (strncmp(s, names[i], 3) == 0) {
            return i + 1;
        }
    }
    return 0;
}

static inline void eibi_parse_days_p(const char *raw, eibi_rec_t *out)
{
    char d[8];
    size_t n = strlen(raw);
    if (n > 7) {
        n = 7;
    }
    memcpy(d, raw, n);
    d[n] = '\0';

    char *p = d;
    while (*p == ' ') {
        ++p;
    }
    char *q = p + strlen(p);
    while (q > p && q[-1] == ' ') {
        *--q = '\0';
    }

    out->days = 0x7F;
    out->week = 0;
    out->month = 0;
    out->day = 0;
    if (!*p) {
        return;
    }

    size_t len = strlen(p);

    /* Last7 = last Sunday, 1.Fr = first Friday, 24Oct = exact date. */
    if (len == 5 && strncmp(p, "Last", 4) == 0 &&
        p[4] >= '1' && p[4] <= '7') {
        out->days = (uint8_t)(1u << (p[4] - '1'));
        out->week = 0xFF;
        return;
    }
    if (len == 4 && p[1] == '.' && p[0] >= '1' && p[0] <= '5') {
        int wd = eibi_wday_p(p + 2);
        if (wd >= 0) {
            out->days = (uint8_t)(1u << wd);
            out->week = (uint8_t)(p[0] - '0');
            return;
        }
    }
    if (isdigit((unsigned char)p[0])) {
        char *end = NULL;
        long dd = strtol(p, &end, 10);
        int mm = (end && *end) ? eibi_month_p(end) : 0;
        if (mm && dd >= 1 && dd <= 31) {
            out->month = (uint8_t)mm;
            out->day = (uint8_t)dd;
            return;
        }
    }

    bool numeric = true;
    uint8_t mask = 0;
    for (size_t i = 0; i < len; ++i) {
        if (p[i] < '1' || p[i] > '7') {
            numeric = false;
            break;
        }
        mask |= (uint8_t)(1u << (p[i] - '1'));
    }
    if (numeric && mask) {
        out->days = mask;
        return;
    }

    bool valid = true;
    mask = 0;
    for (size_t i = 0; i < len;) {
        if (p[i] == ',' || p[i] == ' ') {
            ++i;
            continue;
        }
        int a = eibi_wday_p(p + i);
        if (a < 0) {
            valid = false;
            break;
        }
        i += 2;
        if (i < len && p[i] == '-') {
            int b = (i + 2 < len) ? eibi_wday_p(p + i + 1) : -1;
            if (b < 0) {
                valid = false;
                break;
            }
            i += 3;
            for (int wd = a;; wd = (wd + 1) % 7) {
                mask |= (uint8_t)(1u << wd);
                if (wd == b) {
                    break;
                }
            }
        } else {
            mask |= (uint8_t)(1u << a);
        }
    }
    if (valid && mask) {
        out->days = mask;
    }
}

/* 이름/언어/대상/비고 문자열에서 뒤쪽 공백을 자른다. */
static inline void eibi_trim_p(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
}

/* 한 줄을 레코드로. ITU(30..33) 와 Remarks(66..) 끝 토큰(site)까지 읽는다. */
static inline bool eibi_parse_line_p(char *line, eibi_rec_t *out)
{
    if (!line || !out || strlen(line) < 34) {
        return false;
    }

    char fs[15];
    char ts[10];
    char ds[8];
    char isu[5];
    char nm[33];
    memcpy(fs, line, 14);
    memcpy(ts, line + 14, 9);
    memcpy(ds, line + 23, 7);
    fs[14] = '\0';
    ts[9] = '\0';
    ds[7] = '\0';
    snprintf(nm, sizeof(nm), "%s", line + 34);

    int isu_len = (int)(strlen(line) > 30 ? (strlen(line) > 34 ? 4 : strlen(line) - 30) : 0);
    if (isu_len > 4) {
        isu_len = 4;
    }
    memcpy(isu, line + 30, (size_t)isu_len);
    isu[isu_len] = '\0';

    int f = atoi(fs);
    if (f <= 0) {
        return false;
    }
    int sh, sm, eh, em;
    if (sscanf(ts, "%2d%2d-%2d%2d", &sh, &sm, &eh, &em) != 4) {
        return false;
    }
    if (strstr(nm, "Jammer") != NULL) {
        return false;
    }

    char *p = nm;
    while (*p == ' ' || *p == '\t') {
        ++p;
    }
    char *q = p + strlen(p);
    while (q > p && (q[-1] == ' ' || q[-1] == '\t')) {
        *--q = '\0';
    }
    for (char *t = p; *t; ++t) {
        unsigned char c = (unsigned char)*t;
        if (c < 32 || c > 126) {
            *t = ' ';
        }
    }

    out->freq = (uint16_t)(f > 65535 ? 65535 : f);
    out->sh = (uint8_t)(sh > 24 ? 24 : sh);
    out->sm = (uint8_t)(sm > 59 ? 59 : sm);
    out->eh = (uint8_t)(eh > 24 ? 24 : eh);
    out->em = (uint8_t)(em > 59 ? 59 : em);
    eibi_parse_days_p(ds, out);
    /* 이름 필드 뒤쪽의 안 쓰는 바이트를 0 으로: eibi_lookup_entries 가
       레코드를 32바이트 고정 폭(name+lang+target)으로 다시 읽는다. */
    memset(out->name, 0, sizeof(out->name));
    snprintf(out->name, sizeof(out->name), "%s", p);

    /* ITU country code */
    eibi_trim_p(isu);
    snprintf(out->itu, sizeof(out->itu), "%s", isu);

    /* Transmitter site code: last token of the Remarks column (line[66..]). */
    out->site[0] = '\0';
    if (strlen(line) > 66) {
        char rem[32];
        snprintf(rem, sizeof(rem), "%s", line + 66);
        eibi_trim_p(rem);
        char *last = NULL;
        char *tok = strtok(rem, " \t");
        while (tok) {
            last = tok;
            tok = strtok(NULL, " \t");
        }
        if (last) {                     /* 비고(Remarks) 끝 토큰 = 송신소 코드 */
            for (char *t = last; *t; ++t) {
                if (!isalnum((unsigned char)*t) && *t != '-' && *t != '/') {
                    *t = '\0';
                    break;
                }
            }
            snprintf(out->site, sizeof(out->site), "%s", last);
        }
    }
    return true;
}

/* 같은 주파수 후보 N개(>=2) 중 5초마다 다음 후보로: 경과/간격으로 다음 인덱스 계산.
   (순수 함수 — 호스트 테스트가 이 규칙을 검증한다) */
static inline int eibi_rot_next(int count, int idx, uint32_t elapsed_ms,
                                uint32_t interval_ms)
{
    if (count <= 1) {
        return 0;
    }
    if (idx < 0 || idx >= count) {
        idx = 0;
    }
    if (elapsed_ms < interval_ms) {
        return idx;
    }
    return (idx + 1) % count;
}
