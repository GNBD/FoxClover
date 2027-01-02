/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — Lua add-on web buffers (/addon, /addon/data) and the
 * browser -> add-on command ring (POST /addon/cmd -> mr.web_poll()).
 * The add-on task writes/reads; the httpd task reads/writes under the same
 * mutex. Buffers are PSRAM-only and freed on replace/clear.
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "addon_web.h"

static char *s_html;
static size_t s_html_len;
static char *s_json;
static size_t s_json_len;
static SemaphoreHandle_t s_lock;

/* PSRAM ring: one contiguous block of SLOTS x CMD_MAX bytes, allocated on
   the first push and freed by addon_web_cmd_clear(). */
static char *s_cmd_mem;
static uint16_t s_cmd_len[ADDON_WEB_CMD_SLOTS];
static int s_cmd_head;      /* next slot to pop */
static int s_cmd_count;

void addon_web_init(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
    }
}

static void web_take(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void web_give(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

static bool web_set(char **slot, size_t *slot_len, const char *data,
                    size_t len, size_t cap)
{
    char *nb = NULL;
    if (data && len > 0) {
        if (len > cap) {
            return false;                       /* too large: keep old */
        }
        nb = (char *)heap_caps_malloc(len + 1,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!nb) {
            return false;                       /* out of memory: keep old */
        }
        memcpy(nb, data, len);
        nb[len] = '\0';
    }
    web_take();
    char *old = *slot;
    *slot = nb;
    *slot_len = nb ? len : 0;
    web_give();
    /* Only the lock holder ever reads a buffer, so after the swap and
       release no reader can reach the old pointer any more. */
    if (old) {
        heap_caps_free(old);
    }
    return true;
}

bool addon_web_set_html(const char *html, size_t len)
{
    return web_set(&s_html, &s_html_len, html, len, ADDON_WEB_HTML_MAX);
}

bool addon_web_set_json(const char *json, size_t len)
{
    return web_set(&s_json, &s_json_len, json, len, ADDON_WEB_JSON_MAX);
}

/* ---- command ring ---- */

static void cmd_clear_locked(void)
{
    if (s_cmd_mem) {
        heap_caps_free(s_cmd_mem);
        s_cmd_mem = NULL;
    }
    memset(s_cmd_len, 0, sizeof(s_cmd_len));
    s_cmd_head = 0;
    s_cmd_count = 0;
}

bool addon_web_cmd_push(const char *data, size_t len)
{
    if (!data || len == 0 || len > ADDON_WEB_CMD_MAX) {
        return false;
    }
    web_take();
    if (s_cmd_count >= ADDON_WEB_CMD_SLOTS) {
        web_give();
        return false;                       /* full: keep the older ones */
    }
    if (!s_cmd_mem) {
        s_cmd_mem = (char *)heap_caps_malloc(
            (size_t)ADDON_WEB_CMD_SLOTS * ADDON_WEB_CMD_MAX,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_cmd_mem) {
            web_give();
            return false;
        }
    }
    int slot = (s_cmd_head + s_cmd_count) % ADDON_WEB_CMD_SLOTS;
    memcpy(s_cmd_mem + (size_t)slot * ADDON_WEB_CMD_MAX, data, len);
    s_cmd_len[slot] = (uint16_t)len;
    ++s_cmd_count;
    web_give();
    return true;
}

char *addon_web_cmd_pop(size_t *len)
{
    if (len) {
        *len = 0;
    }
    web_take();
    if (s_cmd_count <= 0 || !s_cmd_mem) {
        web_give();
        return NULL;
    }
    int slot = s_cmd_head;
    size_t n = s_cmd_len[slot];
    char *out = (char *)heap_caps_malloc(n + 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!out) {
        web_give();
        return NULL;
    }
    memcpy(out, s_cmd_mem + (size_t)slot * ADDON_WEB_CMD_MAX, n);
    out[n] = '\0';
    s_cmd_len[slot] = 0;
    s_cmd_head = (s_cmd_head + 1) % ADDON_WEB_CMD_SLOTS;
    --s_cmd_count;
    if (s_cmd_count == 0) {
        /* Empty queue: release the ring memory right away. */
        heap_caps_free(s_cmd_mem);
        s_cmd_mem = NULL;
        s_cmd_head = 0;
    }
    web_give();
    if (len) {
        *len = n;
    }
    return out;
}

void addon_web_cmd_free(char *msg)
{
    if (msg) {
        heap_caps_free(msg);
    }
}

void addon_web_cmd_clear(void)
{
    web_take();
    cmd_clear_locked();
    web_give();
}

int addon_web_cmd_count(void)
{
    int n;
    web_take();
    n = s_cmd_count;
    web_give();
    return n;
}

void addon_web_clear(void)
{
    addon_web_set_html(NULL, 0);
    addon_web_set_json(NULL, 0);
    addon_web_cmd_clear();
}

const char *addon_web_html_lock(size_t *len)
{
    web_take();
    if (len) {
        *len = s_html ? s_html_len : 0;
    }
    return s_html;
}

const char *addon_web_json_lock(size_t *len)
{
    web_take();
    if (len) {
        *len = s_json ? s_json_len : 0;
    }
    return s_json;
}

void addon_web_unlock(void)
{
    web_give();
}
