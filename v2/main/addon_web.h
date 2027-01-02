/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — Lua add-on web page buffers + command ring.
 *
 * A running add-on calls mr.web_html(html) / mr.web_json(tbl_or_str); the
 * buffers live in PSRAM and are served by web.c at GET /addon (text/html)
 * and GET /addon/data (application/json) behind the normal web Basic Auth.
 *
 * Browser -> add-on commands arrive at POST /addon/cmd and wait in an
 * 8-slot x 2 KiB PSRAM ring buffer (no internal RAM). The add-on drains
 * it with mr.web_poll(); an empty queue returns nil. addon_web_clear()
 * runs on add-on exit/error and before every run, freeing the page buffers
 * and the command ring together.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ADDON_WEB_HTML_MAX (64 * 1024)   /* 65,536 B */
#define ADDON_WEB_JSON_MAX (8 * 1024)    /*  8,192 B */
#define ADDON_WEB_CMD_MAX 2048           /* per-message cap */
#define ADDON_WEB_CMD_SLOTS 8            /* 8 x 2 KiB PSRAM ring */

/* Creates the mutex (called once from addons_init()). */
void addon_web_init(void);

/* Replace the buffer with a PSRAM copy. NULL / len 0 clears that buffer.
   Returns false (old buffer untouched) when len > cap or out of memory. */
bool addon_web_set_html(const char *html, size_t len);
bool addon_web_set_json(const char *json, size_t len);

/* Free both page buffers and the command ring (queue is emptied). */
void addon_web_clear(void);

/* Borrowed read for the httpd handlers: takes the lock and returns the
   buffer pointer (NULL when empty) + length. Always follow with
   addon_web_unlock() — even when the pointer is NULL. */
const char *addon_web_html_lock(size_t *len);
const char *addon_web_json_lock(size_t *len);
void addon_web_unlock(void);

/* ---- POST /addon/cmd -> mr.web_poll() ring (PSRAM, oldest first) ---- */

/* Queue one command (1..ADDON_WEB_CMD_MAX bytes). Returns false when the
   queue is full, len is 0 or too large, or PSRAM is exhausted. */
bool addon_web_cmd_push(const char *data, size_t len);

/* Pop the oldest command into a fresh PSRAM copy (len excludes the NUL).
   Returns NULL when the queue is empty. Free with addon_web_cmd_free(). */
char *addon_web_cmd_pop(size_t *len);
void  addon_web_cmd_free(char *msg);

/* Discard every queued command and free the ring storage. */
void addon_web_cmd_clear(void);

/* Number of queued commands (0..ADDON_WEB_CMD_SLOTS). */
int addon_web_cmd_count(void);

#ifdef __cplusplus
}
#endif
