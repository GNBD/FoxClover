/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.10 — Hidden Menu easter egg (About screen x 7 clicks).
 *
 * Five 100 % safe items (no eFuse, no factory reset, no erase):
 *   0  Live diagnostics (PSRAM / DRAM free, min free, largest block,
 *      uptime, reset reason, display_cmd_dropped(), chip temperature)
 *   1  Replay the 60 fps Clover-Fox splash
 *   2  Preview the themed HMI_ERROR screen
 *   3  FPS overlay toggle (tiny corner readout, 1 s refresh)
 *   4  Fire one weather shooting star immediately
 */
#include <stdio.h>
#include <string.h>

#include "esp_system.h"
#include "esp_heap_caps.h"
#include "driver/temperature_sensor.h"

#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "ui_tokens.h"
#include "app.h"
#include "hmi.h"
#include "lang.h"
#include "splash.h"
#include "weather.h"
#include "ui_hidden.h"

#define HIDDEN_ITEMS 5

/* Toggle lives in main.c so the main loop can draw the overlay. */
extern bool s_fps_overlay;
extern char s_reset_reason[16];

static int s_cur;
static bool s_diag;
static uint32_t s_diag_ms;

static temperature_sensor_handle_t s_ts;
static bool s_ts_tried;
static float s_ts_c;

static const char *const k_labels[HIDDEN_ITEMS] = {
    "Live diagnostics",
    "Replay 60fps splash",
    "Preview error screen",
    "FPS overlay",
    "Weather shooting star",
};

static const char *const k_subs[HIDDEN_ITEMS] = {
    "PSRAM/DRAM, uptime, reset, drop, temp",
    "Clover-Fox boot animation",
    "Themed HMI_ERROR mockup",
    "Tiny corner readout",
    "Fire one meteor now",
};

static void temp_poll(void)
{
    if (!s_ts_tried) {
        s_ts_tried = true;
        temperature_sensor_config_t cfg =
            TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
        if (temperature_sensor_install(&cfg, &s_ts) == ESP_OK) {
            if (temperature_sensor_enable(s_ts) != ESP_OK) {
                temperature_sensor_uninstall(s_ts);
                s_ts = NULL;
            }
        } else {
            s_ts = NULL;
        }
    }
    if (s_ts) {
        float c = 0;
        if (temperature_sensor_get_celsius(s_ts, &c) == ESP_OK) {
            s_ts_c = c;
        }
    }
}

void hidden_open(void)
{
    s_cur = 0;
    s_diag = false;
    s_hmi = HMI_HIDDEN;
    s_nav_ms = now_ms();
    hidden_redraw();
}

bool hidden_is_diag(void)
{
    return s_diag;
}

static void diag_draw(void)
{
    display_fill_screen(UI_BG);
    ui_topbar_draw(tr("LIVE DIAGNOSTICS"), "1s");

    panel(6, 22, 308, 132, 12, UI_PANEL, UI_LINE);
    char row[64];

    size_t ps_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t ps_min = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
    size_t ps_blk = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    snprintf(row, sizeof(row), "PSRAM free %uK  blk %uK  min %uK",
             (unsigned)(ps_free / 1024), (unsigned)(ps_blk / 1024),
             (unsigned)(ps_min / 1024));
    display_draw_text(16, 30, row, DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);

    size_t dr_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t dr_blk = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    size_t dr_min = (size_t)esp_get_minimum_free_heap_size();
    snprintf(row, sizeof(row), "DRAM  free %uK  blk %uK  min %uK",
             (unsigned)(dr_free / 1024), (unsigned)(dr_blk / 1024),
             (unsigned)(dr_min / 1024));
    display_draw_text(16, 44, row, DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);

    uint32_t up = now_ms() / 1000u;
    snprintf(row, sizeof(row), "Uptime  %02u:%02u:%02u   %s",
             (unsigned)((up / 3600u) % 100u), (unsigned)((up / 60u) % 60u),
             (unsigned)(up % 60u), s_reset_reason);
    display_draw_text(16, 58, row, DISPLAY_FONT_TINY, UI_ACC_HI, UI_PANEL,
                      DISPLAY_DATUM_TL);

    snprintf(row, sizeof(row), "Display cmd dropped  %lu",
             (unsigned long)display_cmd_dropped());
    display_draw_text(16, 72, row, DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);

    temp_poll();
    if (s_ts) {
        snprintf(row, sizeof(row), "Chip temp  %.1f C", (double)s_ts_c);
    } else {
        snprintf(row, sizeof(row), "Chip temp  --");
    }
    display_draw_text(16, 86, row, DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);

    snprintf(row, sizeof(row), "CPU  %d MHz", s_cpu_mhz);
    display_draw_text(16, 100, row, DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);

    snprintf(row, sizeof(row), "FPS overlay  %s", s_fps_overlay ? "ON" : "OFF");
    display_draw_text(16, 114, row, DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);

    display_draw_text(16, 132, "Safe read-only diagnostics",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL,
                      DISPLAY_DATUM_TL);

    display_draw_text((int16_t)(UI_W / 2), UI_H - 10,
                      "turn: back to menu   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    display_flush();
}

void hidden_redraw(void)
{
    if (s_diag) {
        diag_draw();
        return;
    }
    display_fill_screen(UI_BG);
    ui_topbar_draw("HIDDEN MENU", "ABOUT x7");

    for (int i = 0; i < HIDDEN_ITEMS; ++i) {
        int y = 24 + i * 25;
        bool sel = (i == s_cur);
        uint16_t fill = sel ? UI_HSEL : UI_PANEL;
        panel(6, y, 308, 23, 8, fill, sel ? UI_ACC : UI_LINE);

        char num[8];
        snprintf(num, sizeof(num), "%d", i + 1);
        display_draw_text(18, (int16_t)(y + 6), num, DISPLAY_FONT_TINY,
                          sel ? UI_ACC_HI : UI_MUTED, fill, DISPLAY_DATUM_TL);
        display_draw_text(34, (int16_t)(y + 2), k_labels[i], DISPLAY_FONT_SMALL,
                          UI_FG, fill, DISPLAY_DATUM_TL);
        const char *sub = k_subs[i];
        char dyn[36];
        if (i == 3) {
            snprintf(dyn, sizeof(dyn), "%s  (%s)", sub,
                     s_fps_overlay ? "ON" : "OFF");
            sub = dyn;
        }
        display_draw_text(34, (int16_t)(y + 14), sub, DISPLAY_FONT_TINY,
                          UI_MUTED, fill, DISPLAY_DATUM_TL);
    }
    display_draw_text((int16_t)(UI_W / 2), UI_H - 10,
                      "turn: move   press: run   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    display_flush();
}

void hidden_move(int d)
{
    if (s_diag) {
        s_diag = false;
        hidden_redraw();
        return;
    }
    if (d == 0) {
        return;
    }
    s_cur = (s_cur + (d > 0 ? 1 : -1) + HIDDEN_ITEMS) % HIDDEN_ITEMS;
    hidden_redraw();
}

void hidden_press(bool long_press)
{
    if (long_press) {
        if (s_diag) {
            s_diag = false;
            hidden_redraw();
            return;
        }
        page_set();
        return;
    }
    if (s_diag) {
        s_diag = false;
        hidden_redraw();
        return;
    }
    switch (s_cur) {
    case 0:
        s_diag = true;
        s_diag_ms = now_ms();
        diag_draw();
        break;
    case 1:
        splash_replay_cfox();
        page_radio();
        break;
    case 2:
        ui_error_show("ADD-ON ERROR",
                      "E_RUNTIME: [string \"addons/yuri_meteor3.lua\"]:97: "
                      "bad argument #2 to 'line' (no integer)");
        break;
    case 3:
        s_fps_overlay = !s_fps_overlay;
        hidden_redraw();
        break;
    case 4:
        weather_shoot_now();
        toast("SHOOTING STAR");
        hidden_redraw();
        break;
    default:
        break;
    }
}

void hidden_tick(uint32_t now)
{
    if (s_hmi != HMI_HIDDEN || !s_diag) {
        return;
    }
    if ((uint32_t)(now - s_diag_ms) < 1000u) {
        return;
    }
    s_diag_ms = now;
    diag_draw();
}
