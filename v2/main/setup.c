/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Factory setup (service) mode.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_check.h"
#include "esp_task_wdt.h"
#include "esp_sleep.h"
#include "esp_pm.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif_sntp.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_littlefs.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"

#include "board.h"
#include "si4732.h"
#include "si4732_patch.h"
#include "band.h"
#include "display.h"
#include "ui.h"
#include "splash.h"
#include "encoder.h"
#include "audio.h"
#include "storage.h"
#include "battery.h"
#include "rds.h"
#include "app.h"
#include "menu_data.h"
#include "mod_runtime.h"
#include "ui_runtime.h"
#include "weather.h"
#include "hmi.h"
#include "lang.h"
#include "ui_lang.h"
#include "ui_tokens.h"

static bool s_setup_btn_raw;
static bool s_setup_btn_stable;
static bool s_setup_btn_long;
static uint32_t s_setup_btn_raw_ms;
static uint32_t s_setup_btn_press_ms;

static bool setup_button_event(bool *long_press)
{
    uint32_t now = now_ms();
    bool pressed = (gpio_get_level((gpio_num_t)BOARD_ENC_PUSH_GPIO) == 0);
    if (pressed != s_setup_btn_raw) {
        s_setup_btn_raw = pressed;
        s_setup_btn_raw_ms = now;
    }
    if (s_setup_btn_raw != s_setup_btn_stable &&
        (now - s_setup_btn_raw_ms) >= 30) {
        s_setup_btn_stable = s_setup_btn_raw;
        if (s_setup_btn_stable) {
            s_setup_btn_press_ms = now;
            s_setup_btn_long = false;
        } else {
            bool lp = s_setup_btn_long || (now - s_setup_btn_press_ms) >= 800;
            if (long_press) {
                *long_press = lp;
            }
            return true;
        }
    }
    if (s_setup_btn_stable && pressed && !s_setup_btn_long &&
        (now - s_setup_btn_press_ms) >= 800) {
        s_setup_btn_long = true;
    }
    return false;
}

static void setup_service(void)
{
    web_poll();
    if (s_scan_running && s_scan_done) {
        s_scan_running = false;
        build_scan_arrays();
    }
    /* 설정 마법사는 재부팅하지 않는다: 값은 즉시 적용되고 부팅이 그대로 계속된다. */
}

static void setup_adjust_top(int *top, int cursor, int count, int rows)
{
    if (cursor < *top) {
        *top = cursor;
    }
    if (cursor >= *top + rows) {
        *top = cursor - rows + 1;
    }
    if (*top > count - rows) {
        *top = count - rows;
    }
    if (*top < 0) {
        *top = 0;
    }
}

static void setup_progress(int step, int total)
{
    char b[24];
    snprintf(b, sizeof(b), "%d LEFT", total - step);
    display_draw_text(6, 4, b, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TL);
    snprintf(b, sizeof(b), "%d/%d", step, total);
    display_draw_text(UI_W - 6, 4, b, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TR);
}

static void setup_progress_bottom(int step, int total)
{
    char b[24];
    snprintf(b, sizeof(b), "%d/%d", step, total);
    display_draw_text(6, UI_H - 10, b, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TL);
    snprintf(b, sizeof(b), "%d LEFT", total - step);
    display_draw_text(UI_W - 6, UI_H - 10, b, DISPLAY_FONT_TINY, UI_MUTED,
                      UI_BG, DISPLAY_DATUM_TR);
}

static void setup_draw_options(const char *title, const char *const *labels,
                               int count, int cursor, int top,
                               const char *hint, int step, int total)
{
    display_fill_screen(UI_BG);
    ui_options_t o;
    memset(&o, 0, sizeof(o));
    o.title = title;
    o.labels = labels;
    o.count = count;
    o.cursor = cursor;
    o.top = top;
    o.sel = cursor;
    ui_draw_options(&o);
    setup_progress(step, total);
    if (hint) {
        display_draw_text(UI_W / 2, UI_H - 10, hint, DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    }
}

static bool setup_wait_options(const char *title, const char *const *labels,
                               int count, int *value, const char *hint,
                               bool *cancelled, int step, int total)
{
    int cursor = *value;
    if (cursor < 0) {
        cursor = 0;
    }
    if (cursor >= count) {
        cursor = count - 1;
    }
    int top = 0;
    setup_adjust_top(&top, cursor, count, UI_OPT_ROWS);
    int drawn = -1;
    int drawn_top = -1;
    while (1) {
        setup_service();
        int d = encoder_get_delta();
        if (d) {
            cursor = wrap(cursor + d, count);
            setup_adjust_top(&top, cursor, count, UI_OPT_ROWS);
        }
        if (cursor != drawn || top != drawn_top) {
            setup_draw_options(title, labels, count, cursor, top, hint,
                               step, total);
            display_flush();
            drawn = cursor;
            drawn_top = top;
        }
        bool lp = false;
        if (setup_button_event(&lp)) {
            if (lp) {
                if (cancelled) {
                    *cancelled = true;
                    return false;
                }
                continue;
            }
            *value = cursor;
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static bool setup_keypad(const char *ssid, char *out, size_t n)
{
    ui_keypad_t kp;
    memset(&kp, 0, sizeof(kp));
    kp.title = "WI-FI PASSWORD";
    kp.subtitle = ssid;
    ui_draw_keypad(&kp);
    display_flush();
    while (1) {
        setup_service();
        int d = encoder_get_delta();
        if (d) {
            kp.cursor = wrap(kp.cursor + d, UI_KEY_COUNT);
            ui_draw_keypad(&kp);
            display_flush();
        }
        bool lp = false;
        if (setup_button_event(&lp)) {
            if (lp) {
                return false;
            }
            int idx = kp.cursor;
            if (idx < 40) {
                char c = ui_keypad_char(idx, kp.shift, kp.sym);
                if (c && kp.len < UI_KEY_TEXT_MAX - 1) {
                    kp.text[kp.len++] = c;
                    kp.text[kp.len] = '\0';
                }
            } else if (idx == UI_KEY_DEL) {
                if (kp.len > 0) {
                    kp.text[--kp.len] = '\0';
                }
            } else if (idx == UI_KEY_SHIFT) {
                kp.shift = !kp.shift;
            } else if (idx == UI_KEY_SYM) {
                kp.sym = !kp.sym;
            } else if (idx == UI_KEY_SPACE) {
                if (kp.len < UI_KEY_TEXT_MAX - 1) {
                    kp.text[kp.len++] = ' ';
                    kp.text[kp.len] = '\0';
                }
            } else if (idx == UI_KEY_OK) {
                snprintf(out, n, "%s", kp.text);
                return true;
            }
            ui_draw_keypad(&kp);
            display_flush();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* 언어 단계: 5x2 국기 그리드. 고르면 바로 적용하고 다음 단계로 넘어간다. */
static void setup_lang_step(int step, int total)
{
    int cur = lang_index_of_current();
    int drawn = -1;
    while (1) {
        setup_service();
        int d = encoder_get_delta();
        if (d) {
            cur = (cur + d + 10) % 10;
        }
        if (cur != drawn) {
            lang_step_draw(cur, step, total);
            display_flush();
            drawn = cur;
        }
        bool lp = false;
        if (setup_button_event(&lp)) {
            if (lp) {
                return;                 /* hold: keep the current language */
            }
            if (cur < lang_count()) {
                char name[24];
                snprintf(name, sizeof(name), "%s", lang_name_at(cur));
                lang_set(lang_code_at(cur));
                toast(name);
                /* 토스트가 사라질 때까지 잠깐 머문다 (0.8초) */
                uint32_t t0 = now_ms();
                while ((now_ms() - t0) < 800u) {
                    setup_service();
                    toast_redraw();
                    display_flush();
                    vTaskDelay(pdMS_TO_TICKS(20));
                }
            }
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* ---- FoxClover 2.2.0: 옛 "miniradio" NVS 저장 가져오기 확인 ----
   START / SKIP 를 누를 때 옛 미니라디오 네임스페이스에 유효한 저장 데이터가
   있고 새 "foxclover" 에는 아직 저장된 것이 없으면 YES/NO 를 묻는다.
   조용한 자동 이전은 하지 않고, 원본 "miniradio" 는 절대 지우지 않는다. */
static void setup_import_draw(int cur)
{
    display_fill_screen(UI_BG);
    display_fill_round_rect(14, 32, UI_W - 28, 108, 16, UI_PANEL);
    display_draw_round_rect(14, 32, UI_W - 28, 108, 16, UI_LINE);
    display_draw_text(UI_W / 2, 40, "OLD SAVE FOUND", DISPLAY_FONT_SMALL,
                      UI_ACC_HI, UI_PANEL, DISPLAY_DATUM_TC);
    display_draw_text(UI_W / 2, 58, "Import to FoxClover?",
                      DISPLAY_FONT_SMALL, UI_FG, UI_PANEL, DISPLAY_DATUM_TC);
    display_draw_text(UI_W / 2, 75, "miniradio save -> kept as is",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL, DISPLAY_DATUM_TC);
    static const char *const opts[2] = {"NO", "YES"};
    for (int i = 0; i < 2; ++i) {
        int x = 52 + i * 116;
        bool on = (cur == i);
        display_fill_round_rect((int16_t)x, 96, 100, 24, 11,
                                on ? UI_ACC : UI_CELL);
        if (!on) {
            display_draw_round_rect((int16_t)x, 96, 100, 24, 11, UI_LINE);
        }
        display_draw_text((int16_t)(x + 50), 100, opts[i],
                          DISPLAY_FONT_SMALL, on ? UI_ON_ACC : UI_FG,
                          on ? UI_ACC : UI_CELL, DISPLAY_DATUM_TC);
    }
    display_draw_text(UI_W / 2, UI_H - 10,
                      "turn: select   press: ok   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* 1 = YES, 0 = NO, -1 = hold (되돌아가기) */
static int setup_import_confirm(void)
{
    int cur = 1;                /* 기본 커서 YES */
    int drawn = -1;
    while (1) {
        setup_service();
        int d = encoder_get_delta();
        if (d) {
            cur = (cur + (d > 0 ? 1 : -1) + 2) % 2;
        }
        if (cur != drawn) {
            setup_import_draw(cur);
            display_flush();
            drawn = cur;
        }
        bool lp = false;
        if (setup_button_event(&lp)) {
            return lp ? -1 : cur;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static void setup_scan_wait(void)
{
    ui_draw_wifi_scanning(0);
    setup_progress_bottom(4, 6);
    display_flush();
    wifi_scan_start();
    uint32_t t0 = now_ms();
    int dots = -1;
    while (!s_scan_done && (now_ms() - t0) < 12000u) {
        setup_service();
        int nd = (int)((now_ms() - t0) / 250u);
        if (nd != dots) {
            dots = nd;
            ui_draw_wifi_scanning(nd);
            setup_progress_bottom(4, 6);
            display_flush();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (!s_scan_done) {
        s_scan_running = false;
    }
    build_scan_arrays();
}

void setup_mode(void)
{
    if (wifi_start_apsta() != ESP_OK) {
        s_wifi_mode = 0;
    }

    int welcome_sel = 0;
    (void)encoder_get_delta();
    ui_draw_setup_welcome("FoxClover", app_version(), 1, 6,
                          welcome_sel);
    display_flush();
    while (1) {
        setup_service();
        int wd = encoder_get_delta();
        if (wd) {
            welcome_sel = (welcome_sel + (wd > 0 ? 1 : -1) + 2) % 2;
            ui_draw_setup_welcome("FoxClover", app_version(), 1, 6,
                                  welcome_sel);
            display_flush();
        }
        bool lp = false;
        if (setup_button_event(&lp)) {
            bool skip = (welcome_sel == 1);
            if (storage_legacy_has_data() && !storage_has_saved_data()) {
                int yes = setup_import_confirm();
                if (yes < 0) {
                    continue;               /* hold: 묻기를 다시 */
                }
                if (yes == 1) {
                    if (storage_import_legacy() == ESP_OK) {
                        reload_state_after_import();
                        if (s_wifi_started) {
                            wifi_off();
                        }
                        /* 가져온 Wi-Fi 모드(0/1/2)를 그대로 남긴다 — main 의
                           부팅 경로가 그 값으로 AP/STA 를 올린다. */
                        uint8_t wm = (s_ext.wifi_mode <= 2) ? s_ext.wifi_mode : 0;
                        s_wifi_mode = wm;
                        s_ui.wifi_state = wm;
                        s_setup_done = true;
                        storage_save_setup_done(true);
                        do_save();
                        splash_show();
                        return;             /* YES: 셋업을 곧바로 마침 */
                    }
                    toast("IMPORT FAILED");
                    toast_redraw();
                    display_flush();
                }
                /* NO: 아래의 일반 경로 (첫 셋업 START / 건너뛰기 SKIP) */
            }
            if (skip) {
                /* 건너뛰기: Wi-Fi APSTA 정리 후 그대로 부팅 계속 (재부팅 없음) */
                if (s_wifi_started) {
                    wifi_off();
                }
                s_wifi_mode = 0;
                s_setup_done = true;
                storage_save_setup_done(true);
                do_save();
                splash_show();
                return;
            }
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    /* 2/6 언어 — 기본은 English, 고르면 바로 적용하고 3/6 로 넘어간다 */
    setup_lang_step(2, 6);

    static char tzbuf[27][12];
    static const char *tzlab[27];
    for (int i = 0; i < 27; ++i) {
        snprintf(tzbuf[i], sizeof(tzbuf[i]), "UTC%+d", i - 12);
        tzlab[i] = tzbuf[i];
    }
    int tz = s_utc_min / 60 + 12;
    if (tz < 0) tz = 0;
    if (tz > 26) tz = 26;
    setup_wait_options("TIME ZONE", tzlab, 27, &tz,
                       "turn: change  press: next  web: 192.168.4.1",
                       NULL, 3, 6);
    s_utc_min = (int16_t)((tz - 12) * 60);

    bool wifi_used = false;
    static const char *const wifi_choices[] = {"CONNECT", "SKIP"};
    int choice = 0;
    setup_wait_options("WI-FI", wifi_choices, 2, &choice,
                       "turn: change  press: next", NULL, 4, 6);
    if (choice == 0) {
        setup_scan_wait();
        const char *names[16];
        bool secure[16];
        int rssi[16];
        int count = 0;
        bool no_nets = false;
        for (int i = 0; i < 16 && i < (int)s_scan_n; ++i) {
            names[count] = s_scan_buf[i];
            secure[count] = s_scan_secure[i];
            rssi[count] = s_scan_rssi[i];
            ++count;
        }
        if (count == 0) {
            names[0] = "NO NETWORKS";
            secure[0] = false;
            rssi[0] = 0;
            count = 1;
            no_nets = true;
        }
        int cursor = 0;
        int top = 0;
        int drawn = -1;
        int drawn_top = -1;
        while (1) {
            setup_service();
            int d = encoder_get_delta();
            if (d) {
                cursor = wrap(cursor + d, count);
                setup_adjust_top(&top, cursor, count, 5);
            }
            if (cursor != drawn || top != drawn_top) {
                ui_draw_wifi_list("WI-FI",
                                  "turn: move  press: connect  hold: skip",
                                  names, secure, rssi, count, cursor, top);
                setup_progress_bottom(4, 6);
                display_flush();
                drawn = cursor;
                drawn_top = top;
            }
            bool lp = false;
            if (!setup_button_event(&lp)) {
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            if (lp || no_nets) {
                wifi_used = false;
                break;
            }
            char ssid[33];
            snprintf(ssid, sizeof(ssid), "%s", names[cursor]);
            char pass[65] = "";
            if (secure[cursor]) {
                if (!setup_keypad(ssid, pass, sizeof(pass))) {
                    drawn = -1;
                    continue;
                }
            }
            snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", ssid);
            snprintf(s_wifi_pass, sizeof(s_wifi_pass), "%s", pass);
            if (wifi_setup_connect(s_wifi_ssid, s_wifi_pass) == ESP_OK) {
                wifi_used = true;
                display_fill_screen(UI_BG);
                display_draw_text(UI_W / 2, 60, "CONNECTING...",
                                  DISPLAY_FONT_SMALL, UI_FG, UI_BG,
                                  DISPLAY_DATUM_TC);
                display_draw_text(UI_W / 2, 84, ssid, DISPLAY_FONT_TINY,
                                  UI_ACC_HI, UI_BG, DISPLAY_DATUM_TC);
                setup_progress_bottom(4, 6);
                display_flush();
                uint32_t t0 = now_ms();
                while (!s_sta_connected && (now_ms() - t0) < 7000u) {
                    setup_service();
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
            }
            break;
        }
    }

    static const char *const unit_labels[] = {"MHz", "kHz"};
    int unit = s_unit_mode ? 1 : 0;
    setup_wait_options("FREQUENCY UNIT", unit_labels, 2, &unit,
                       "turn: change  press: next", NULL, 5, 6);
    s_unit_mode = unit ? 1 : 0;
    s_ui.unit_mode = s_unit_mode;

    /* 단일 다크 테마: 테마 선택 단계는 없다. */
    theme_apply_index(0);

    static const char *const batt_labels[] = {
        "ICON", "VOLT", "PERCENT", "% + ICON", "V + ICON"
    };
    int batt = s_batt_view;
    setup_wait_options("BATTERY DISPLAY", batt_labels, 5, &batt,
                       "turn: change  press: next", NULL, 6, 6);
    if (batt < 0) batt = 0;
    if (batt > 4) batt = 4;
    s_batt_view = (uint8_t)batt;
    s_ui.batt_view = s_batt_view;

    /* 언어·테마 즉시 적용 */
    theme_apply_index(0);
    lang_set(lang_code());

    s_wifi_mode = wifi_used ? 2 : 0;
    if (wifi_used) {
        /* 이미 APSTA 로 붙어 있으면 AP 를 내리고 STA 전용으로 정리한다. */
        if (s_wifi_mode == 2 && s_wifi_started && !s_sta_connected) {
            wifi_sta_connect();
        }
    } else if (s_wifi_started) {
        wifi_off();
    }
    s_setup_done = true;
    storage_save_setup_done(true);
    do_save();
    /* 재부팅 없이 부팅 흐름을 이어 간다 (app_main 이 이어서 배터리/라디오를
       초기화하고 ui_boot_reveal() 로 메인 화면을 띄운다). */
    splash_show();
}
