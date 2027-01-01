/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.12 — Lua add-on web page buffers.
 *
 * A running add-on calls mr.web_html(html) / mr.web_json(tbl_or_str); the
 * buffers live in PSRAM and are served by web.c at GET /addon (text/html)
 * and GET /addon/data (application/json) behind the normal web Basic Auth.
 * addon_web_clear() runs on add-on exit/error so no stale page or memory is
 * left behind. Caps: HTML 64 KiB, JSON 8 KiB.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ADDON_WEB_HTML_MAX (64 * 1024)   /* 65,536 B */
#define ADDON_WEB_JSON_MAX (8 * 1024)    /*  8,192 B */

/* Creates the mutex (called once from addons_init()). */
void addon_web_init(void);

/* Replace the buffer with a PSRAM copy. NULL / len 0 clears that buffer.
   Returns false (old buffer untouched) when len > cap or out of memory. */
bool addon_web_set_html(const char *html, size_t len);
bool addon_web_set_json(const char *json, size_t len);

/* Free both buffers. */
void addon_web_clear(void);

/* Borrowed read for the httpd handlers: takes the lock and returns the
   buffer pointer (NULL when empty) + length. Always follow with
   addon_web_unlock() — even when the pointer is NULL. */
const char *addon_web_html_lock(size_t *len);
const char *addon_web_json_lock(size_t *len);
void addon_web_unlock(void);

#ifdef __cplusplus
}
#endif
