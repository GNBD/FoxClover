/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.7: boot splash selection policy (pure, host-testable).
 *
 * Rule: the animated Clover-Fox splash is shown on a genuine normal boot.
 * A software reset (ESP_RST_SW) is a normal boot too: the DBFM dual-boot
 * chain-boots FoxClover via esp_restart(). Intentional in-firmware restarts
 * (factory reset, recovery) set the one-shot skip token so they still get
 * the minimal wordmark wipe splash. Every error / watchdog / brownout /
 * recovery reset, a post-setup second splash and a crash dump keep the
 * wordmark splash as well.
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
 *   SW        - software reset via esp_restart(). DBFM (ats-mini-dualboot)
 *               chain-boots FoxClover with esp_restart(), so EVERY normal
 *               DBFM boot arrives as SW. 2.2.7 allows it and relies on the
 *               one-shot skip token (skip_next_boot) for intentional
 *               in-firmware restarts instead of rejecting SW blindly.
 * Everything else (PANIC, INT_WDT, TASK_WDT, WDT, BROWNOUT, SDIO, USB,
 * JTAG, EFUSE, PWR_GLITCH, CPU_LOCKUP, UNKNOWN) is an error / recovery and
 * gets the wordmark splash. post_setup_or_reset forces the wordmark splash
 * (returning from setup, crash dump present); skip_next_boot forces it for
 * an intentional software restart (one-shot RTC_NOINIT token). */
static inline bool splash_use_clover_fox(int reset_reason, bool post_setup_or_reset,
                                         bool skip_next_boot)
{
    if (post_setup_or_reset || skip_next_boot) {
        return false;
    }
    return reset_reason == SPLASH_RST_POWERON ||
           reset_reason == SPLASH_RST_EXT ||
           reset_reason == SPLASH_RST_DEEPSLEEP ||
           reset_reason == SPLASH_RST_SW;
}
