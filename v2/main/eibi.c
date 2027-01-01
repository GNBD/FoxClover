/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * EiBi shortwave station database: download, lookup and UI entry points.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_littlefs.h"
#include "app.h"
#include "ui_asset.h"
#include "ui_hidden.h"
#include "display.h"
#include "ui.h"
#include "flashfs.h"
#include "net_bridge.h"

static const char *TAG = "eibi";

#define EIBI_DIR  "/flash"
#define EIBI_BIN  "/flash/eibi.bin"
#define EIBI_TMP  "/flash/eibi.tmp"

#define EIBI_FILE_VERSION 3u   /* v3: ITU + site code 추가 (v2 파일은 재다운로드) */
static const char EIBI_MAGIC[4] = {'E', 'I', 'B', 'I'};

static volatile int s_fail_code = EIBI_FAIL_NONE;
static volatile int s_fail_http;

int eibi_fail_code(void) { return s_fail_code; }
int eibi_fail_http(void) { return s_fail_http; }

void eibi_fail_msg(char *out, size_t n)
{
    eibi_fail_str(s_fail_code, s_fail_http, out, n);
}

static void eibi_fail(int code)
{
    s_fail_code = code;
}

typedef struct __attribute__((packed)) {
    char     magic[4];
    uint16_t version;
    uint16_t rec_size;
} eibi_file_hdr_t;

static bool eibi_header_ok(FILE *f)
{
    eibi_file_hdr_t h;
    if (fread(&h, 1, sizeof(h), f) != sizeof(h)) {
        return false;
    }
    return memcmp(h.magic, EIBI_MAGIC, sizeof(EIBI_MAGIC)) == 0 &&
           h.version == EIBI_FILE_VERSION &&
           h.rec_size == sizeof(eibi_rec_t);
}

/* /flash 는 flashfs(파일 관리자·애드온·언어팩)와 공유한다. */
esp_err_t eibi_fs_mount(void)
{
    return flashfs_mount();
}

bool eibi_available(void)
{
    FILE *f = fopen(EIBI_BIN, "rb");
    if (!f) {
        return false;
    }
    bool ok = eibi_header_ok(f);
    fclose(f);
    return ok;
}

/* 예전 버전의 DB 가 남아 있는지 (헤더 magic 은 맞는데 버전/레코드 크기가 다름).
   이런 파일은 읽지 않고 재다운로드를 안내한다. */
bool eibi_db_old(void)
{
    FILE *f = fopen(EIBI_BIN, "rb");
    if (!f) {
        return false;
    }
    eibi_file_hdr_t h;
    bool old = (fread(&h, 1, sizeof(h), f) == sizeof(h)) &&
               memcmp(h.magic, EIBI_MAGIC, sizeof(EIBI_MAGIC)) == 0 &&
               (h.version != EIBI_FILE_VERSION ||
                h.rec_size != sizeof(eibi_rec_t));
    fclose(f);
    return old;
}

bool eibi_parse_line(char *line, eibi_rec_t *out)
{
    return eibi_parse_line_p(line, out);
}

typedef struct {
    FILE *f;
    char line[220];
    int ll;
    int recs;
    bool werr;      /* fwrite/ferror 실패 → 커밋 금지 */
} eibi_ctx_t;

static void eibi_feed(eibi_ctx_t *e, const char *buf, int n)
{
    for (int i = 0; i < n; ++i) {
        char ch = buf[i];
        if (ch == '\r') {
            ch = ' ';
        }
        if (ch == '\n') {
            e->line[e->ll] = '\0';
            if (e->ll > 0 && isdigit((unsigned char)e->line[0])) {
                eibi_rec_t rec;
                if (eibi_parse_line(e->line, &rec)) {
                    if (fwrite(&rec, sizeof(rec), 1, e->f) != 1) {
                        e->werr = true;
                    }
                    ++e->recs;
                    s_eibi_entries = e->recs;
                }
            }
            e->ll = 0;
        } else if (e->ll < (int)sizeof(e->line) - 1) {
            e->line[e->ll++] = ch;
        }
    }
}

static void eibi_bridge_cb(const uint8_t *data, int len, void *ctx)
{
    eibi_feed((eibi_ctx_t *)ctx, (const char *)data, len);
}

#define EIBI_URL "http://www.eibispace.de/dx/eibi.txt"

/* STA 연결 상태이면 직접 HTTP 를 쓴다 (BLE 브리지는 느리다).
   STA 가 없을 때만 net_bridge(BLE) 로 내려간다. AP+STA 모드(3)도 STA 로 인정. */
static bool eibi_sta_ready(void)
{
    return s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3);
}

void eibi_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "EiBi download start");
    s_eibi_state = 1;
    s_fail_http = 0;
    eibi_fail(EIBI_FAIL_NONE);
    if (eibi_fs_mount() != ESP_OK) {
        eibi_fail(EIBI_FAIL_FS_ERR);
        s_eibi_state = 3;
        vTaskDelete(NULL);
        return;
    }

    FILE *f = fopen(EIBI_TMP, "wb");
    if (!f) {
        eibi_fail(EIBI_FAIL_FS_ERR);
        s_eibi_state = 3;
        vTaskDelete(NULL);
        return;
    }

    eibi_file_hdr_t hdr = {
        .magic = {'E', 'I', 'B', 'I'},
        .version = EIBI_FILE_VERSION,
        .rec_size = (uint16_t)sizeof(eibi_rec_t),
    };
    if (fwrite(&hdr, sizeof(hdr), 1, f) != 1) {
        fclose(f);
        remove(EIBI_TMP);
        eibi_fail(EIBI_FAIL_WRITE_ERR);
        s_eibi_state = 3;
        vTaskDelete(NULL);
        return;
    }

    int recs = 0;
    int expected = -1;
    bool ok = false;
    eibi_ctx_t ectx = { .f = f, .ll = 0, .recs = 0 };
    s_eibi_bytes = 0;

    if (eibi_sta_ready()) {
        esp_http_client_config_t cfg = {
            .url = EIBI_URL,
            .timeout_ms = 30000,
            .buffer_size = 2048,
            .crt_bundle_attach = esp_crt_bundle_attach,
        };
        bool opened = false;
        for (int attempt = 0; attempt < 2 && !opened; ++attempt) {
            esp_http_client_handle_t c = esp_http_client_init(&cfg);
            if (!c) {
                eibi_fail(EIBI_FAIL_LOW_MEM);
                break;
            }
            if (esp_http_client_open(c, 0) == ESP_OK) {
                opened = true;
                esp_http_client_fetch_headers(c);
                int status = esp_http_client_get_status_code(c);
                expected = (int)esp_http_client_get_content_length(c);
                ESP_LOGI(TAG, "EiBi HTTP %d, len %d (try %d)", status,
                         expected, attempt + 1);
                if (status != 200) {
                    s_fail_http = status;
                    eibi_fail(EIBI_FAIL_HTTP);
                } else {
                    static char buf[2048];
                    int n = 0;
                    while ((n = esp_http_client_read(c, buf, sizeof(buf))) > 0) {
                        s_eibi_bytes += n;
                        eibi_feed(&ectx, buf, n);
                    }
                    recs = ectx.recs;
                    if (n < 0) {
                        eibi_fail(EIBI_FAIL_TIMEOUT);
                    } else if (expected > 0 && s_eibi_bytes < expected) {
                        eibi_fail(EIBI_FAIL_TIMEOUT);
                    } else if (recs == 0) {
                        eibi_fail(EIBI_FAIL_PARSE_0);
                    } else {
                        ok = true;
                    }
                }
            } else {
                eibi_fail(EIBI_FAIL_TIMEOUT);
                /* 첫 시도 실패: 잠깐 쉬었다 한 번 더 */
                if (attempt == 0) {
                    vTaskDelay(pdMS_TO_TICKS(600));
                }
            }
            esp_http_client_close(c);
            esp_http_client_cleanup(c);
            if (!opened || ectx.werr) {
                /* 실패한 시도에서 이미 쓴 레코드가 있으면 두 번째 시도는 파일을
                   처음부터 다시 써야 한다 → 단순화: 재시도는 첫 연결 실패
                   (레코드 0)일 때만이라 파일 위치가 그대로다. */
                if (ectx.recs > 0) {
                    break;
                }
            }
        }
    } else if (net_bridge_available()) {
        int got = net_bridge_fetch(EIBI_URL, eibi_bridge_cb, &ectx, 40000);
        if (got > 0) {
            s_eibi_bytes = got;
            recs = ectx.recs;
            if (recs > 0) {
                ok = true;
            } else {
                eibi_fail(EIBI_FAIL_PARSE_0);
            }
        } else {
            eibi_fail(EIBI_FAIL_TIMEOUT);
        }
        ESP_LOGI(TAG, "EiBi bridge len=%d entries=%d", got, recs);
    } else {
        eibi_fail(EIBI_FAIL_NO_NET);
    }
    {
        long wpos = ftell(f);
        int ferr = ferror(f);
        if (ferr || ectx.werr) {
            ok = false;         /* 잘린 DB 를 커밋하지 않는다 */
            eibi_fail(EIBI_FAIL_WRITE_ERR);
        }
        ESP_LOGI(TAG, "EiBi write pos=%ld err=%d bytes=%d", wpos, ferr,
                 s_eibi_bytes);
    }
    fclose(f);

    if (ok && recs == 0) {
        ok = false;
        eibi_fail(EIBI_FAIL_PARSE_0);
    }
    if (ok) {
        ESP_LOGI(TAG, "EiBi download done (%d entries)", recs);
        remove(EIBI_BIN);
        if (rename(EIBI_TMP, EIBI_BIN) == 0) {
            FILE *chk = fopen(EIBI_BIN, "rb");
            long sz = -1;
            if (chk) {
                fseek(chk, 0, SEEK_END);
                sz = ftell(chk);
                fclose(chk);
            }
            ESP_LOGI(TAG, "EiBi renamed, size=%ld fopen=%d", sz, chk != NULL);
            s_eibi_state = 2;
            vTaskDelete(NULL);
            return;
        }
        ESP_LOGW(TAG, "EiBi rename failed");
        eibi_fail(EIBI_FAIL_RENAME_ERR);
    }
    remove(EIBI_TMP);
    s_eibi_state = 3;
    vTaskDelete(NULL);
}

void eibi_download_start(void)
{
    s_fail_http = 0;
    eibi_fail(EIBI_FAIL_NONE);
    if (!eibi_sta_ready() && !net_bridge_available()) {
        eibi_fail(EIBI_FAIL_NO_NET);
        toast("NO NET");
        return;
    }
    if (s_eibi_state == 1) {
        toast("EIBI BUSY");
        return;
    }
    s_eibi_state = 1;
    /* 내부 RAM 스택 최소화: 8 KB 로 시도(첫 펌웨어 10 KB), 실패 시 6 KB.
       (스택은 내부 RAM — 플래시를 읽는 HTTP/파일 호출과 함께 안전) */
    BaseType_t rc = xTaskCreate(eibi_task, "eibi", 8192, NULL, 5, NULL);
    if (rc != pdPASS) {
        rc = xTaskCreate(eibi_task, "eibi", 6144, NULL, 5, NULL);
    }
    if (rc != pdPASS) {
        s_eibi_state = 3;
        eibi_fail(EIBI_FAIL_LOW_MEM);
        return;
    }
    toast("EIBI DL...");
}

static bool eibi_day_match(const eibi_rec_t *rec, int64_t utc)
{
    int64_t days = utc / 86400;
    int64_t sod = utc % 86400;
    if (sod < 0) {
        sod += 86400;
        days -= 1;
    }
    int minute = (int)(sod / 60);
    int start = rec->sh * 60 + rec->sm;
    int end = rec->eh * 60 + rec->em;

    int64_t day_for_mask = days;
    bool in_time;
    if (start <= end) {
        in_time = (minute >= start && minute < end);
    } else {
        in_time = (minute >= start || minute < end);
        if (minute < end) {
            day_for_mask = days - 1;
        }
    }
    if (!in_time) {
        return false;
    }

    int y, m, d;
    civil_from_days(day_for_mask, &y, &m, &d);
    if (rec->month) {
        return rec->month == m && rec->day == d;
    }

    int wday = (int)(((day_for_mask % 7) + 7 + 3) % 7);
    if (!(rec->days & (1u << wday))) {
        return false;
    }
    if (rec->week == 0xFF) {
        return (d + 7) > days_in_month(y, m);
    }
    if (rec->week) {
        return ((d - 1) / 7 + 1) == rec->week;
    }
    return true;
}

int64_t eibi_utc_now(void)
{
    if (!s_clock_set) {
        return 0;
    }
    return s_clock_base + (int64_t)((now_ms() - s_clock_ms0) / 1000);
}

typedef struct {
    uint16_t freq_khz;
    uint8_t  tol_khz;
    const char *name;
} activity_entry_t;

static const activity_entry_t s_activity[] = {
    {  1840, 1, "FT8" },
    {  3573, 1, "FT8" },
    {  5357, 1, "FT8" },
    {  7074, 1, "FT8" },
    { 10136, 1, "FT8" },
    { 14074, 1, "FT8" },
    { 18100, 1, "FT8" },
    { 21074, 1, "FT8" },
    { 24915, 1, "FT8" },
    { 28074, 1, "FT8" },
    {  3575, 1, "FT4" },
    {  7047, 1, "FT4" },
    { 10140, 1, "FT4" },
    { 14080, 1, "FT4" },
    { 18104, 1, "FT4" },
    { 21140, 1, "FT4" },
    { 24919, 1, "FT4" },
    { 28180, 1, "FT4" },
    {  1842, 1, "JS8" },
    {  3578, 1, "JS8" },
    {  7078, 1, "JS8" },
    { 10130, 1, "JS8" },
    { 14078, 1, "JS8" },
    { 18078, 1, "JS8" },
    { 21078, 1, "JS8" },
    { 24922, 1, "JS8" },
    { 28078, 1, "JS8" },
    {  3730, 2, "SSTV" },
    {  7171, 2, "SSTV" },
    { 14230, 2, "SSTV" },
    { 21340, 2, "SSTV" },
    { 28680, 2, "SSTV" },
    { 29600, 2, "10m FM" },
};

static const uint16_t s_cb_khz[40] = {
    26965, 26975, 26985, 27005, 27015, 27025, 27035, 27055, 27065, 27075,
    27085, 27105, 27115, 27125, 27135, 27155, 27165, 27175, 27185, 27205,
    27215, 27225, 27255, 27235, 27245, 27265, 27275, 27285, 27295, 27305,
    27315, 27325, 27335, 27345, 27355, 27365, 27375, 27385, 27395, 27405,
};

static void activity_append(char *out, size_t n, const char *name, int *count)
{
    size_t used = strlen(out);
    if (used) {
        if (used + 3 >= n) {
            return;
        }
        strncat(out, " / ", n - used - 1);
        used += 3;
    }
    if (used >= n) {
        return;
    }
    strncat(out, name, n - used - 1);
    (*count)++;
}

static int activity_lookup(uint16_t freq, char *out, size_t n)
{
    int count = 0;
    for (size_t i = 0; i < sizeof(s_activity) / sizeof(s_activity[0]); ++i) {
        int diff = (int)freq - (int)s_activity[i].freq_khz;
        if (diff < 0) {
            diff = -diff;
        }
        if (diff <= (int)s_activity[i].tol_khz) {
            activity_append(out, n, s_activity[i].name, &count);
        }
    }
    if (freq >= 26965u && freq <= 27405u) {
        for (int i = 0; i < 40; ++i) {
            int diff = (int)freq - (int)s_cb_khz[i];
            if (diff < 0) {
                diff = -diff;
            }
            if (diff <= 4) {
                char label[20];
                if (i == 8) {
                    snprintf(label, sizeof(label), "CB CH9 EMERG");
                } else if (i == 18) {
                    snprintf(label, sizeof(label), "CB CH19 CALL");
                } else {
                    snprintf(label, sizeof(label), "CB CH%d", i + 1);
                }
                activity_append(out, n, label, &count);
                break;
            }
        }
    }
    return count;
}

int eibi_lookup(uint16_t freq, int64_t utc, char *out, size_t n)
{
    out[0] = '\0';
    int count = activity_lookup(freq, out, n);
    if (utc <= 0) {
        return count;
    }
    FILE *f = fopen(EIBI_BIN, "rb");
    if (!f) {
        return count;
    }
    if (!eibi_header_ok(f)) {
        fclose(f);
        return count;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return count;
    }
    long size = ftell(f);
    long total = (size - (long)sizeof(eibi_file_hdr_t)) /
                 (long)sizeof(eibi_rec_t);
    long lo = 0;
    long hi = total > 0 ? total : 0;
    eibi_rec_t rec;

    while (lo < hi) {
        long mid = (lo + hi) / 2;
        long off = (long)sizeof(eibi_file_hdr_t) +
                   mid * (long)sizeof(rec);
        if (fseek(f, off, SEEK_SET) != 0) {
            break;
        }
        if (fread(&rec, sizeof(rec), 1, f) != 1) {
            break;
        }
        if (rec.freq < freq) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    long off = (long)sizeof(eibi_file_hdr_t) + lo * (long)sizeof(rec);
    if (fseek(f, off, SEEK_SET) == 0) {
        while (fread(&rec, sizeof(rec), 1, f) == 1 && rec.freq == freq) {
            if (!eibi_day_match(&rec, utc)) {
                continue;
            }
            if (strstr(out, rec.name) != NULL && rec.name[0]) {
                continue;
            }
            size_t used = strlen(out);
            size_t add = strlen(rec.name) + (count ? 3 : 0);
            if (used + add + 1 >= n) {
                break;
            }
            if (count) {
                strncat(out, " / ", n - used - 1);
            }
            strncat(out, rec.name, n - strlen(out) - 1);
            ++count;
        }
    }
    fclose(f);
    return count;
}

static void eibi_trim(char *s)
{
    eibi_trim_p(s);
}

int eibi_lookup_entries(uint16_t freq, int64_t utc, eibi_entry_t *out, int max)
{
    if (!out || max <= 0 || utc <= 0) {
        return 0;
    }
    FILE *f = fopen(EIBI_BIN, "rb");
    if (!f) {
        return 0;
    }
    if (!eibi_header_ok(f)) {
        fclose(f);
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0;
    }
    long size = ftell(f);
    long total = (size - (long)sizeof(eibi_file_hdr_t)) /
                 (long)sizeof(eibi_rec_t);
    long lo = 0;
    long hi = total > 0 ? total : 0;
    eibi_rec_t rec;

    while (lo < hi) {
        long mid = (lo + hi) / 2;
        long off = (long)sizeof(eibi_file_hdr_t) +
                   mid * (long)sizeof(rec);
        if (fseek(f, off, SEEK_SET) != 0) {
            break;
        }
        if (fread(&rec, sizeof(rec), 1, f) != 1) {
            break;
        }
        if (rec.freq < freq) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }

    long off = (long)sizeof(eibi_file_hdr_t) + lo * (long)sizeof(rec);
    int count = 0;
    if (fseek(f, off, SEEK_SET) == 0) {
        while (fread(&rec, sizeof(rec), 1, f) == 1 && rec.freq == freq) {
            if (!eibi_day_match(&rec, utc)) {
                continue;
            }
            char raw[33];
            memcpy(raw, rec.name, 32);
            raw[32] = '\0';
            eibi_entry_t e;
            memset(&e, 0, sizeof(e));
            memcpy(e.station, raw, 25);
            memcpy(e.lang, raw + 25, 4);
            memcpy(e.target, raw + 29, 3);
            eibi_trim(e.station);
            eibi_trim(e.lang);
            eibi_trim(e.target);
            if (e.station[0] == '\0') {
                continue;
            }
            /* ITU 국가 코드 + 송신소 사이트 코드 (eibi.txt v3 레코드) */
            char it[4] = {0};
            memcpy(it, rec.itu, sizeof(rec.itu));
            it[3] = '\0';
            eibi_trim(it);
            snprintf(e.itu, sizeof(e.itu), "%s", it);
            char st[8] = {0};
            memcpy(st, rec.site, sizeof(rec.site));
            st[7] = '\0';
            eibi_trim(st);
            snprintf(e.site, sizeof(e.site), "%s", st);
            /* 같은 방송국이 여러 번 나오면 한 번만 */
            bool dup = false;
            for (int k = 0; k < count; ++k) {
                if (strcmp(out[k].station, e.station) == 0) {
                    dup = true;
                    break;
                }
            }
            if (dup) {
                continue;
            }
            if (count < max) {
                out[count++] = e;
            }
        }
    }
    fclose(f);
    return count;
}

static void eibi_refresh_impl(bool draw)
{
    if (s_hold_ring) {
        return;
    }
    static uint32_t last_freq;
    static int64_t last_utc_min = -1;
    static char last_name[120];

    int64_t utc = eibi_utc_now();
    int64_t utc_min = utc / 60;

    if (!s_eibi_force && s_ui.freq_hz == last_freq &&
        utc_min == last_utc_min) {
        return;
    }
    s_eibi_force = false;
    last_freq = s_ui.freq_hz;
    last_utc_min = utc_min;

    char name[120] = {0};
    if (s_ui.mode != RADIO_MODE_FM && eibi_available()) {
        eibi_lookup((uint16_t)(s_ui.freq_hz / 1000), utc, name, sizeof(name));
    }
    int minute = (int)(((utc % 86400) + 86400) % 86400 / 60);
    ESP_LOGI(TAG, "EIBI %u kHz @ UTC %d min -> %s",
             (unsigned)(s_ui.freq_hz / 1000), minute,
             name[0] ? name : "(none)");
    if (strcmp(name, last_name) == 0) {
        return;
    }
    snprintf(last_name, sizeof(last_name), "%s", name);
    snprintf(s_station, sizeof(s_station), "%s", name);
    s_ui.station = s_station[0] ? s_station : NULL;

    if (draw && s_hmi == HMI_TUNE) {
        /* 방송국 줄은 히어로 영역에만 있다: 부분 갱신 */
        ui_asset_freq(&s_ui);
    }
}

void eibi_refresh(void)
{
    eibi_refresh_impl(true);
}

/* 부팅 스플래시가 떠 있는 동안: 그리기 없이 방송국 이름/캐시만 미리 채운다.
   (스플래시 픽셀 위에 메인 화면 조각이 그려지는 것을 막는다) */
void eibi_prefill_boot(void)
{
    eibi_refresh_impl(false);
}

int eibi_record_count(void)
{
    FILE *f = fopen(EIBI_BIN, "rb");
    if (!f) {
        return 0;
    }
    if (!eibi_header_ok(f) || fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0;
    }
    long sz = ftell(f);
    fclose(f);
    long data = sz - (long)sizeof(eibi_file_hdr_t);
    return (data > 0) ? (int)(data / (long)sizeof(eibi_rec_t)) : 0;
}

void open_eibi_app(void)
{
    s_eibi_cursor = 0;
    s_hmi = HMI_EIBI;
    s_nav_ms = now_ms();
    ui_draw_eibi_app(s_eibi_cursor, eibi_available(), eibi_record_count());
}

bool eibi_read_record(int idx, eibi_rec_t *out)
{
    if (!out || idx < 0) {
        return false;
    }
    FILE *f = fopen(EIBI_BIN, "rb");
    if (!f) {
        return false;
    }
    if (!eibi_header_ok(f)) {
        fclose(f);
        return false;
    }
    long off = (long)sizeof(eibi_file_hdr_t) +
               (long)idx * (long)sizeof(*out);
    bool ok = (fseek(f, off, SEEK_SET) == 0) &&
              (fread(out, sizeof(*out), 1, f) == 1);
    fclose(f);
    return ok;
}

void open_eibi_view(void)
{
    s_eibi_view_cur = 0;
    s_eibi_view_top = 0;
    s_hmi = HMI_EIBI_VIEW;
    s_nav_ms = now_ms();
    ui_draw_eibi_view(s_eibi_view_cur, s_eibi_view_top,
                      eibi_record_count());
}

static int s_about_page;
/* 2.2.10: hidden menu easter egg — 7 short presses on About. */
#define ABOUT_HIDDEN_CLICKS 7
static int s_about_clicks;

static void about_draw(void)
{
    ui_draw_about(app_version(), app_idf_version(), app_build_no(),
                  s_about_page);
    /* subtle progress dots while the hidden-menu sequence is in progress */
    if (s_about_clicks > 0 && s_about_clicks < ABOUT_HIDDEN_CLICKS) {
        for (int i = 0; i < ABOUT_HIDDEN_CLICKS; ++i) {
            int x = UI_W / 2 - 24 + i * 8;
            display_fill_circle((int16_t)x, (int16_t)(UI_H - 3),
                                (uint16_t)(i < s_about_clicks ? 2 : 1),
                                (i < s_about_clicks) ? UI_ACC : UI_LINE);
        }
    }
}

void open_about(void)
{
    s_about_page = 0;
    s_about_clicks = 0;
    s_hmi = HMI_ABOUT;
    s_nav_ms = now_ms();
    about_draw();
}

void about_page_move(int dir)
{
    s_about_page = (s_about_page + (dir > 0 ? 1 : -1) + 4) % 4;
    about_draw();
}

/* Short press on About: count clicks; the 7th opens the Hidden Menu.
   Returns true when the hidden menu was opened. */
bool about_press(void)
{
    if (s_about_clicks >= ABOUT_HIDDEN_CLICKS - 1) {
        s_about_clicks = 0;
        hidden_open();
        return true;
    }
    ++s_about_clicks;
    s_nav_ms = now_ms();
    about_draw();
    return false;
}

/* Status 페이지는 1초마다 실제 값을 다시 읽어 갱신한다. */
void about_tick(uint32_t now)
{
    static uint32_t last;
    if (s_hmi != HMI_ABOUT || s_about_page != 3) {
        return;
    }
    if ((now - last) < 1000u) {
        return;
    }
    last = now;
    about_draw();
}

void open_eibi_confirm(void)
{
    s_eibi_yes = false;
    s_hmi = HMI_EIBI_CONFIRM;
    s_nav_ms = now_ms();
    ui_draw_confirm("EIBI DOWNLOAD", "Download schedule now?", false);
}

void eibi_app_action(void)
{
    s_hmi = HMI_EIBI_DL;
    s_eibi_dl_ms = now_ms();
    s_eibi_entries = 0;
    s_eibi_bytes = 0;
    ui_draw_eibi_dl(0, 0, 0);
    eibi_download_start();
    if (s_eibi_state != 1) {
        open_eibi_app();
    }
}

