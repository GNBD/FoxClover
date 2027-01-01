/*
 * SPDX-License-Identifier: MIT
 * ui_web.c - FoxClover 2.2.11 built-in Layout Editor page and the /api/ui endpoints.
 *
 * The editor is a single self-contained page served at /ui (no external
 * assets, works on the device access point).  The API is JSON end to end:
 *
 *   GET  /ui                       editor HTML
 *   GET  /api/ui                   state: version, active layout, layouts[],
 *                                  theme, limits, enum name tables
 *   GET  /api/ui/list              alias of /api/ui (legacy path kept)
 *   GET  /api/ui/layout?name=X     one layout as JSON (names + #RRGGBB)
 *   POST /api/ui/layout?name=X[&activate=1]
 *                                  body = editor JSON; validated, converted to
 *                                  the device .layout TSV and saved atomically;
 *                                  activate=1 applies it live on the radio
 *   POST /api/ui/activate?name=X    apply a saved layout live (empty = default)
 *   POST /api/ui/delete?name=X      delete a saved layout
 *   POST /api/ui/reset              back to the built-in default UI (Clover)
 *
 * Removed in 2.2.11: the dead raw-TSV upload and the unused project-bundle
 * endpoints from the retired browser editor.
 *
 * MIT License. Copyright (c) miniradio Contributors &amp; FoxClover
 */
#include "ui_web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "app.h"
#include "ui.h"
#include "ui_runtime.h"
#include "version.h"
#include "ui_editor_page.h"

static const char *TAG = "ui_web";

#define UI_JSON_CAP   4096
#define UI_BODY_MAX   ULF_MAX_JSON
#define UI_FILE_CAP   ULF_MAX_FILE

static void *ui_alloc(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(n);
}

static bool auth_ok(httpd_req_t *req)
{
    return web_authorized(req);
}

static bool same_origin(httpd_req_t *req)
{
    char origin[128];
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK) {
        return true;                 /* same-origin fetch may omit Origin */
    }
    char host[64];
    const char *h = strstr(origin, "://");
    if (!h || httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) {
        return false;
    }
    return strcmp(h + 3, host) == 0;
}

static bool query(httpd_req_t *req, const char *key, char *out, size_t n)
{
    char q[256];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) {
        return false;
    }
    return httpd_query_key_value(q, key, out, n) == ESP_OK;
}

static char *read_body(httpd_req_t *req, size_t max, size_t *out_len)
{
    if (req->content_len <= 0 || req->content_len > max) {
        return NULL;
    }
    size_t len = (size_t)req->content_len;
    char *buf = (char *)ui_alloc(len + 1);
    if (!buf) {
        return NULL;
    }
    size_t got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            free(buf);
            return NULL;
        }
        got += (size_t)r;
    }
    buf[len] = '\0';
    *out_len = len;
    return buf;
}

static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t send_err(httpd_req_t *req, const char *status, const char *msg)
{
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"ok\":false,\"error\":\"%s\"}", msg ? msg : "error");
    httpd_resp_set_status(req, status);
    return send_json(req, buf);
}

/* 400 json error body used after the reason was parsed from the layout */
static esp_err_t send_invalid(httpd_req_t *req, const char *msg)
{
    return send_err(req, "400 Bad Request", msg ? msg : "invalid layout");
}

/* push a live reload to the main loop (web_poll -> webcmd) */
static void request_live_reload(void)
{
    web_cmd_t c;
    memset(&c, 0, sizeof(c));
    c.type = WEB_CMD_UI_RELOAD;
    web_cmd_push(&c);
}

static esp_err_t api_state(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    char names[32][UI_RUNTIME_NAME_MAX + 1];
    int n = ui_runtime_list(names, 32);
    char *out = (char *)ui_alloc(UI_JSON_CAP);
    if (!out) return send_err(req, "500 Internal Server Error", "no memory");
    int p = snprintf(out, UI_JSON_CAP,
        "{\"ok\":true,\"version\":\"%s\",\"active\":\"%s\",\"theme\":%d,"
        "\"theme_name\":\"%s\",\"custom_ui\":%s,\"layouts\":[",
        app_version_short(),
        ui_runtime_enabled() ? ui_runtime_active_name() : "",
        (int)s_theme, ui_theme_def_name(s_theme),
        ui_runtime_enabled() ? "true" : "false");
    for (int i = 0; i < n && p < UI_JSON_CAP - 48; ++i) {
        p += snprintf(out + p, UI_JSON_CAP - p, "%s\"%s\"", i ? "," : "", names[i]);
    }
    p += snprintf(out + p, UI_JSON_CAP - p,
        "],\"limits\":{\"widgets\":%d,\"screen\":[%d,%d],\"text\":%d,"
        "\"events\":%d,\"bytes\":%d},\"types\":[",
        ULF_MAX_WIDGETS, ULF_SCREEN_W, ULF_SCREEN_H, ULF_MAX_TEXT,
        ULF_MAX_EVENTS, ULF_MAX_FILE);
    for (int i = 0; i < UC_TYPE_COUNT && p < UI_JSON_CAP - 32; ++i) {
        p += snprintf(out + p, UI_JSON_CAP - p, "%s\"%s\"", i ? "," : "",
                      ULF_TYPE_NAMES[i]);
    }
    p += snprintf(out + p, UI_JSON_CAP - p, "],\"colors\":[");
    for (int i = 0; i < UC_COLOR_COUNT && p < UI_JSON_CAP - 32; ++i) {
        p += snprintf(out + p, UI_JSON_CAP - p, "%s\"%s\"", i ? "," : "",
                      ULF_COLOR_NAMES[i]);
    }
    p += snprintf(out + p, UI_JSON_CAP - p, "],\"fonts\":[");
    for (int i = 0; i < UC_FONT_COUNT && p < UI_JSON_CAP - 32; ++i) {
        p += snprintf(out + p, UI_JSON_CAP - p, "%s\"%s\"", i ? "," : "",
                      ULF_FONT_NAMES[i]);
    }
    p += snprintf(out + p, UI_JSON_CAP - p, "],\"aligns\":[");
    for (int i = 0; i < UC_ALIGN_COUNT && p < UI_JSON_CAP - 32; ++i) {
        p += snprintf(out + p, UI_JSON_CAP - p, "%s\"%s\"", i ? "," : "",
                      ULF_ALIGN_NAMES[i]);
    }
    p += snprintf(out + p, UI_JSON_CAP - p, "],\"binds\":[");
    for (int i = 0; i < UC_BIND_COUNT && p < UI_JSON_CAP - 32; ++i) {
        p += snprintf(out + p, UI_JSON_CAP - p, "%s\"%s\"", i ? "," : "",
                      ULF_BIND_NAMES[i]);
    }
    snprintf(out + p, UI_JSON_CAP - p, "]}");
    esp_err_t e = send_json(req, out);
    free(out);
    return e;
}

static esp_err_t api_layout_get(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    char name[UI_RUNTIME_NAME_MAX + 1];
    if (!query(req, "name", name, sizeof(name))) {
        return send_err(req, "400 Bad Request", "name required");
    }
    if (!ui_runtime_valid_name(name)) {
        return send_err(req, "400 Bad Request", "bad name");
    }
    char *text = NULL;
    size_t len = 0;
    if (!ui_runtime_read(name, "layout", &text, &len)) {
        return send_err(req, "404 Not Found", "not found");
    }
    ulf_layout_t *lay = (ulf_layout_t *)ui_alloc(sizeof(ulf_layout_t));
    char *out = (char *)ui_alloc(UI_BODY_MAX + 1024);
    char err[40] = "";
    bool ok = lay && out &&
              ulf_tsv_parse(text, len, lay, err, sizeof(err)) &&
              ulf_layout_to_json(lay, name, out, UI_BODY_MAX + 1024, NULL);
    free(text);
    free(lay);
    if (!ok) {
        free(out);
        return send_err(req, "404 Not Found", "invalid layout");
    }
    esp_err_t e = send_json(req, out);
    free(out);
    return e;
}

static esp_err_t api_save(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    if (!same_origin(req)) return send_err(req, "403 Forbidden", "origin");
    char name[UI_RUNTIME_NAME_MAX + 1];
    if (!query(req, "name", name, sizeof(name))) {
        return send_err(req, "400 Bad Request", "name required");
    }
    if (!ui_runtime_valid_name(name)) {
        return send_err(req, "400 Bad Request", "bad name");
    }
    char ow[8] = "";
    bool overwrite = !query(req, "overwrite", ow, sizeof(ow)) ||
                     strcmp(ow, "0") != 0;
    if (!overwrite && ui_runtime_has(name)) {
        return send_err(req, "409 Conflict", "exists");
    }
    char act[8] = "";
    bool activate = (query(req, "activate", act, sizeof(act)) &&
                     strcmp(act, "1") == 0) ||
                    (query(req, "apply", act, sizeof(act)) &&
                     strcmp(act, "1") == 0);

    size_t len = 0;
    char *body = read_body(req, UI_BODY_MAX, &len);
    if (!body) return send_err(req, "400 Bad Request", "body missing or too large");

    ulf_layout_t *lay = (ulf_layout_t *)ui_alloc(sizeof(ulf_layout_t));
    char *tsv = (char *)ui_alloc(UI_FILE_CAP);
    char err[40] = "";
    bool ok = lay && tsv;
    size_t tlen = 0;
    if (ok) {
        ok = ulf_json_to_layout(body, len, lay, err, sizeof(err));
    }
    free(body);
    if (!ok) {
        free(lay);
        free(tsv);
        ESP_LOGW(TAG, "layout rejected (%s): %s", name, err);
        return send_invalid(req, err[0] ? err : "no memory");
    }
    ok = ulf_tsv_emit(lay, tsv, UI_FILE_CAP, &tlen) &&
         ui_runtime_save(name, tsv, tlen, true);
    int nw = lay->n;
    free(lay);
    free(tsv);
    if (!ok) {
        return send_err(req, "500 Internal Server Error", "save failed");
    }
    bool live = false;
    if (activate && ui_runtime_activate(name)) {
        s_theme = UI_THEME_CUSTOM;
        ui_runtime_apply_theme();
        mark_change();
        request_live_reload();
        live = true;
    }
    ESP_LOGI(TAG, "layout saved: %s (%d widgets, %u bytes, live=%d)",
             name, nw, (unsigned)tlen, (int)live);
    char resp[160];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"name\":\"%s\",\"widgets\":%d,\"bytes\":%u,"
             "\"active\":%s}", name, nw, (unsigned)tlen,
             live ? "true" : "false");
    return send_json(req, resp);
}

/* switch the radio to the built-in default UI (Clover theme) */
static void reset_to_default(void)
{
    ui_runtime_reset();
    s_theme = 0;
    ui_theme_set(0);
    mark_change();
    request_live_reload();
}

static esp_err_t api_activate(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    if (!same_origin(req)) return send_err(req, "403 Forbidden", "origin");
    char name[UI_RUNTIME_NAME_MAX + 1] = "";
    (void)query(req, "name", name, sizeof(name));
    if (!name[0] || strcmp(name, "default") == 0 ||
        strcmp(name, "builtin") == 0) {
        reset_to_default();
        return send_json(req, "{\"ok\":true,\"active\":\"\",\"theme\":\"Clover\"}");
    }
    if (!ui_runtime_valid_name(name)) {
        return send_err(req, "400 Bad Request", "bad name");
    }
    if (!ui_runtime_activate(name)) {
        return send_err(req, "404 Not Found", "not found or invalid layout");
    }
    s_theme = UI_THEME_CUSTOM;
    ui_runtime_apply_theme();
    mark_change();
    request_live_reload();
    ESP_LOGI(TAG, "activated: %s", name);
    char resp[160];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"active\":\"%s\",\"theme\":\"Custom\"}", name);
    return send_json(req, resp);
}

static esp_err_t api_reset(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    if (!same_origin(req)) return send_err(req, "403 Forbidden", "origin");
    reset_to_default();
    ESP_LOGI(TAG, "reset to built-in default UI");
    return send_json(req, "{\"ok\":true,\"active\":\"\",\"theme\":\"Clover\"}");
}

static esp_err_t api_delete(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    if (!same_origin(req)) return send_err(req, "403 Forbidden", "origin");
    char name[UI_RUNTIME_NAME_MAX + 1];
    if (!query(req, "name", name, sizeof(name))) {
        return send_err(req, "400 Bad Request", "name required");
    }
    if (!ui_runtime_valid_name(name)) {
        return send_err(req, "400 Bad Request", "bad name");
    }
    bool was_active = ui_runtime_enabled() &&
                      strcmp(ui_runtime_active_name(), name) == 0;
    if (!ui_runtime_delete(name)) {
        return send_err(req, "404 Not Found", "not found");
    }
    if (was_active) {
        reset_to_default();
    }
    char resp[160];
    snprintf(resp, sizeof(resp),
             "{\"ok\":true,\"deleted\":\"%s\",\"active\":\"\"}", name);
    return send_json(req, resp);
}

static esp_err_t asset_handler(httpd_req_t *req)
{
    if (!auth_ok(req)) return web_require_auth(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control",
                       "no-store, no-cache, must-revalidate, max-age=0");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");
    httpd_resp_set_hdr(req, "Expires", "0");
    return httpd_resp_send(req, UI_EDITOR_HTML, strlen(UI_EDITOR_HTML));
}

esp_err_t ui_web_register(httpd_handle_t server)
{
    static httpd_uri_t ui_root = {
        .uri = "/ui", .method = HTTP_GET, .handler = asset_handler,
    };
    static httpd_uri_t ui_index = {
        .uri = "/ui/", .method = HTTP_GET, .handler = asset_handler,
    };
    static httpd_uri_t state = {
        .uri = "/api/ui", .method = HTTP_GET, .handler = api_state,
    };
    static httpd_uri_t list = {
        .uri = "/api/ui/list", .method = HTTP_GET, .handler = api_state,
    };
    static httpd_uri_t layout_get = {
        .uri = "/api/ui/layout", .method = HTTP_GET, .handler = api_layout_get,
    };
    static httpd_uri_t layout_post = {
        .uri = "/api/ui/layout", .method = HTTP_POST, .handler = api_save,
    };
    static httpd_uri_t activate = {
        .uri = "/api/ui/activate", .method = HTTP_POST, .handler = api_activate,
    };
    static httpd_uri_t reset = {
        .uri = "/api/ui/reset", .method = HTTP_POST, .handler = api_reset,
    };
    static httpd_uri_t del = {
        .uri = "/api/ui/delete", .method = HTTP_POST, .handler = api_delete,
    };
    httpd_register_uri_handler(server, &ui_root);
    httpd_register_uri_handler(server, &ui_index);
    httpd_register_uri_handler(server, &state);
    httpd_register_uri_handler(server, &list);
    httpd_register_uri_handler(server, &layout_get);
    httpd_register_uri_handler(server, &layout_post);
    httpd_register_uri_handler(server, &activate);
    httpd_register_uri_handler(server, &reset);
    httpd_register_uri_handler(server, &del);

    ESP_LOGI(TAG, "layout editor + /api/ui ready");
    return ESP_OK;
}
