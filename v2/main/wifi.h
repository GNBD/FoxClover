/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Wi-Fi lifecycle and the saved-network list (NVS namespace "wifi").
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

int         wifi_saved_count(void);
const char *wifi_saved_ssid(int idx);
const char *wifi_saved_pass(int idx);
void        wifi_saved_add(const char *ssid, const char *pass);
bool        wifi_saved_remove(int idx);
bool        wifi_saved_has(const char *ssid);
void        wifi_saved_auto_connect(void);
/* Start STA with the selected SSID, or the first saved network when none is
   selected. Works even while Wi-Fi is off (mode 0): it brings STA up through
   wifi_sta_connect(). Returns ESP_ERR_NOT_FOUND when nothing is saved. */
esp_err_t   wifi_saved_connect_first(void);

/* Deferred work from the Wi-Fi event task (saving the network, SNTP). */
void        wifi_pending_work(void);

#ifdef __cplusplus
}
#endif
