/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.12 — Lua add-on web page buffers (/addon, /addon/data).
 * The add-on task writes (mr.web_html / mr.web_json); the httpd task reads
 * under the same mutex.  Buffers are PSRAM-only and freed on replace/clear.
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

void addon_web_clear(void)
{
    addon_web_set_html(NULL, 0);
    addon_web_set_json(NULL, 0);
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
