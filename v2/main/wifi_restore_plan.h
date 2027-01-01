/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 GNBD
 *
 * Pure decision table for restoring Wi-Fi after an exclusive Lua add-on exits.
 *
 * Before an add-on starts, addons.c records the Wi-Fi mode (0 off, 1 AP,
 * 2 STA, 3 AP+STA) and the selected STA network. While the add-on runs it may
 * bring Wi-Fi up itself (-- @wifi / mr.wifi_*); a -- @wifi add-on such as
 * fox_websdr.lua connects STA and stays connected while the phone/PC browser
 * uses its page.
 *
 * The old restore called wifi_sta_connect() unconditionally on the way out.
 * That runs wifi_boot() -> esp_wifi_stop() + http_stop() + set_config() +
 * esp_wifi_connect() on top of an active, healthy connection, dropping the
 * browser session and churning the STA retry logic. This header decides
 * whether anything must be done at all (NOOP = leave the live connection
 * alone) so both the firmware and the host tests share one rule set.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    WIFI_RESTORE_NOOP = 0,   /* already in the desired state - do not touch */
    WIFI_RESTORE_OFF,        /* wifi_off() */
    WIFI_RESTORE_AP,         /* wifi_start_ap() */
    WIFI_RESTORE_STA,        /* wifi_sta_connect() */
    WIFI_RESTORE_APSTA,      /* wifi_start_apsta() */
} wifi_restore_op_t;

/*
 * prev_mode     Wi-Fi mode before the add-on started (0/1/2/3)
 * cur_mode      Wi-Fi mode now (0/1/2/3)
 * cur_started   esp_wifi is started (s_wifi_started)
 * sta_connected current STA association has an IP (s_sta_connected)
 * same_ssid     s_wifi_ssid still equals the network selected before
 */
static inline wifi_restore_op_t wifi_restore_plan(uint8_t prev_mode,
                                                  uint8_t cur_mode,
                                                  bool cur_started,
                                                  bool sta_connected,
                                                  bool same_ssid)
{
    switch (prev_mode) {
    case 0:
        /* Wi-Fi was off: anything the add-on brought up is shut down again. */
        return (cur_mode == 0 || !cur_started) ? WIFI_RESTORE_NOOP
                                               : WIFI_RESTORE_OFF;
    case 1:
        return (cur_mode == 1 && cur_started) ? WIFI_RESTORE_NOOP
                                              : WIFI_RESTORE_AP;
    case 2:
        if (cur_mode == 2 && cur_started && sta_connected && same_ssid) {
            return WIFI_RESTORE_NOOP;
        }
        return WIFI_RESTORE_STA;
    case 3:
        if (cur_mode == 3 && cur_started && sta_connected && same_ssid) {
            return WIFI_RESTORE_NOOP;
        }
        return WIFI_RESTORE_APSTA;
    default:
        return WIFI_RESTORE_NOOP;
    }
}
