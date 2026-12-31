/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.6: boot splash selection policy (pure, host-testable).
 *
 * Rule: the animated Clover-Fox splash is shown ONLY on a genuine normal
 * cold boot. Every software / error / recovery / factory-reset / setup-finish
 * restart keeps the existing minimal wordmark wipe splash.
 */
#pragma once

#include <stdbool.h>

/* ESP-IDF esp_reset_reason_t numeric values (esp_system.h). Plain integers
 * keep this header free of ESP-IDF dependencies for host unit tests. */
#define SPLASH_RST_UNKNOWN      0
#define SPLASH_RST_POWERON      1
#define SPLASH_RST_EXT          2
#define SPLASH_RST_SW           3
#define SPLASH_RST_PANIC        4
#define SPLASH_RST_INT_WDT      5
#define SPLASH_RST_TASK_WDT     6
#define SPLASH_RST_WDT          7
#define SPLASH_RST_DEEPSLEEP    8
#define SPLASH_RST_BROWNOUT     9
#define SPLASH_RST_SDIO         10
#define SPLASH_RST_USB          11
#define SPLASH_RST_JTAG         12
#define SPLASH_RST_EFUSE        13
#define SPLASH_RST_PWR_GLITCH   14
#define SPLASH_RST_CPU_LOCKUP   15

/* Genuine normal boots:
 *   POWERON   - power applied (cold boot). A USB-powered cold start also
 *               reports POWERON, not USB (USB is a USB-peripheral reset).
 *   EXT       - external reset pin.
 *   DEEPSLEEP - the normal sleep-timer power-off path: main.c sleep_check()
 *               calls esp_deep_sleep_start() with all wake sources disabled,
 *               so the radio is switched back on by power and the chip reports
 *               DEEPSLEEP. This is a normal user boot, not an error.
 * Everything else (SW, PANIC, INT_WDT, TASK_WDT, WDT, BROWNOUT, SDIO, USB,
 * JTAG, EFUSE, PWR_GLITCH, CPU_LOCKUP, UNKNOWN) is a restart / recovery /
 * error and gets the wordmark splash. post_setup_or_reset forces the
 * wordmark splash (returning from setup, factory reset, crash dump present). */
static inline bool splash_use_clover_fox(int reset_reason, bool post_setup_or_reset)
{
    if (post_setup_or_reset) {
        return false;
    }
    return reset_reason == SPLASH_RST_POWERON ||
           reset_reason == SPLASH_RST_EXT ||
           reset_reason == SPLASH_RST_DEEPSLEEP;
}
