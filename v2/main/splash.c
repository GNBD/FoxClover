/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * 부팅 스플래시 화면 + 복구 메뉴.
 * 좌상단 빌드번호, 우하단 버전, 중앙 워드마크.
 * 라디오 초기화가 끝나면 page_radio()가 화면을 덮어쓴다.
 *
 * 복구 메뉴:
 *   스플래시가 떠 있는 동안 엔코더를 누르면 RECOVERY 메뉴가 열린다.
 *   CONTINUE BOOT / FACTORY RESET(설정 전체 삭제 후 재부팅) 선택 가능.
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_system.h"
#include "esp_timer.h"
#include "driver/gpio.h"

#include "board.h"
#include "encoder.h"
#include "storage.h"

#include "display.h"
#include "lang.h"
#include "ui.h"
#include "app.h"

#include "ui_tokens.h"
#include "splash.h"
#include "ui_shell.h"

static uint32_t s_last_progress_ms;

/* 미니멀 스플래시: 테마 반응형 워드마크(Clover→"Clover", Lavender→"Fox",
   Blue/Amber→두 가지 색 "FoxClover") + 4px 진행 바 + 맨 아래 빌드 번호만.
   "Loading...", "GNBD", 버전 문구는 넣지 않는다. */
#define SP_BAR_X   60
#define SP_BAR_Y   118
#define SP_BAR_W   (UI_W - 120)
#define SP_BAR_H   4

static int s_sp_target;      /* 목표 퍼센트 */
static int s_sp_shown;       /* 지금까지 그려진 진행 (부드러운 보간) */

static void splash_bar_draw(int pct)
{
    if (pct < 0) { pct = 0; }
    if (pct > 100) { pct = 100; }
    /* 바 영역(60..260, 118..122)만 지우고 다시 그린다 — 이 영역만 dirty 가 된다. */
    display_fill_rect(SP_BAR_X - 1, SP_BAR_Y - 1, SP_BAR_W + 2, SP_BAR_H + 2,
                      UI_BG);
    display_fill_round_rect((int16_t)SP_BAR_X, (int16_t)SP_BAR_Y,
                            (uint16_t)SP_BAR_W, (uint16_t)SP_BAR_H, 2,
                            UI_TRACK);
    int fw = (SP_BAR_W - 2) * pct / 100;
    if (fw > 0) {
        display_fill_round_rect((int16_t)(SP_BAR_X + 1), (int16_t)(SP_BAR_Y + 1),
                                (uint16_t)fw, (uint16_t)(SP_BAR_H - 2), 1,
                                UI_ACC);
    }
}

static void splash_draw(int reveal)
{
    (void)reveal;
    display_fill_screen(UI_BG);

    /* 테마 반응형 워드마크를 가운데 정렬 (ui_core.c: ui_draw_splash_brand) */
    ui_draw_splash_brand(UI_W / 2, 60, (int)DISPLAY_FONT_LARGE, UI_BG);

    splash_bar_draw(s_sp_shown);

    /* 맨 아래: 작고 차분한 빌드 번호만 */
    display_draw_text(UI_W / 2, 154, app_build_no(), DISPLAY_FONT_TINY,
                      UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

void splash_show(void)
{
    s_sp_target = 0;
    s_sp_shown = 0;
    splash_draw(0);
    display_flush();
}

/* 진행 막대: 목표값까지 ease-out 으로 부드럽게 채우고, 중간 프레임에서는
   바 사각형만 flush 한다 (화면 전체 재전송 없음). */
void splash_progress(const char *label, int pct)
{
    (void)label;
    if (pct < 0) { pct = 0; }
    if (pct > 100) { pct = 100; }
    if (pct > s_sp_target) {
        s_sp_target = pct;
    }
    const int steps = 6;
    int from = s_sp_shown;
    int to = s_sp_target;
    if (to != from) {
        for (int i = 1; i <= steps; ++i) {
            int t = i * 1000 / steps;
            int u = 1000 - t;
            /* ease-out quad: 빠르게 시작해 부드럽게 멈춘다 */
            int e = 1000 - (u * u) / 1000;
            int v = from + (to - from) * e / 1000;
            if (i == steps) {
                v = to;
            }
            if ((uint32_t)(now_ms() - s_last_progress_ms) < 8u && i < steps) {
                s_sp_shown = v;
                continue;
            }
            s_last_progress_ms = now_ms();
            s_sp_shown = v;
            splash_bar_draw(v);
            display_flush();          /* dirty = 바 영역만 */
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

/* ------------------------------------------------------------ 복구 메뉴 */

static bool splash_btn_down(void)
{
    return gpio_get_level((gpio_num_t)BOARD_ENC_PUSH_GPIO) == 0;
}

static void splash_wait_btn_release(void)
{
    int64_t t0 = esp_timer_get_time();
    while (splash_btn_down() && (esp_timer_get_time() - t0) < 3000000) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static int splash_menu_2(const char *title, const char *l1, const char *l2,
                         const char *hint, int cur)
{
    display_fill_screen(UI_BG);
    display_fill_rect(0, 0, UI_W, 22, UI_PANEL);
    display_draw_text(10, 7, title, DISPLAY_FONT_SMALL, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TL);
    display_draw_text(UI_W - 10, 8, hint, DISPLAY_FONT_TINY, UI_MUTED,
                      UI_PANEL, DISPLAY_DATUM_TR);

    const char *items[2] = { l1, l2 };
    for (int i = 0; i < 2; ++i) {
        int y = 54 + i * 34;
        bool on = (i == cur);
        display_fill_round_rect(10, (int16_t)y, UI_W - 20, 28, 10,
                                on ? UI_HSEL : UI_PANEL);
        display_draw_text(22, (int16_t)(y + 6), items[i], DISPLAY_FONT_SMALL,
                          on ? UI_ACC_HI : UI_FG,
                          on ? UI_HSEL : UI_PANEL, DISPLAY_DATUM_TL);
    }
    display_flush();
    return cur;
}

static void splash_confirm_draw(int cur)
{
    display_fill_screen(UI_BG);
    display_fill_rect(0, 0, UI_W, 22, UI_PANEL);
    display_draw_text(10, 7, "FACTORY RESET", DISPLAY_FONT_SMALL, UI_WARN,
                      UI_PANEL, DISPLAY_DATUM_TL);

    display_draw_text(10, 34, "Erase all settings (NVS only)?",
                      DISPLAY_FONT_SMALL, UI_FG, UI_BG, DISPLAY_DATUM_TL);
    display_draw_text(10, 52, "Presets, ATS, Wi-Fi, configs",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TL);

    const char *items[2] = { "CANCEL", "RESET" };
    for (int i = 0; i < 2; ++i) {
        int x = 40 + i * 140;
        bool on = (i == cur);
        display_fill_round_rect((int16_t)x, 104, 100, 30, 10,
                                on ? (i ? UI_RED : UI_HSEL) : UI_PANEL);
        display_draw_text((int16_t)(x + 50), 111, items[i],
                          DISPLAY_FONT_SMALL, on ? UI_FG : UI_MUTED,
                          on ? (i ? UI_RED : UI_HSEL) : UI_PANEL,
                          DISPLAY_DATUM_TC);
    }
    display_flush();
}

static void splash_reset_progress(void)
{
    static const char *const steps[] = {
        "Stopping radio", "Clearing settings", "Erasing presets",
        "Resetting Wi-Fi", "Rebooting"
    };
    const int total = (int)(sizeof(steps) / sizeof(steps[0]));

    display_fill_screen(UI_BG);
    display_fill_rect(0, 0, UI_W, 22, UI_PANEL);
    display_draw_text(10, 7, "FACTORY RESET IN PROGRESS", DISPLAY_FONT_SMALL,
                      UI_WARN, UI_PANEL, DISPLAY_DATUM_TL);
    display_draw_text(10, 26, "DO NOT POWER OFF", DISPLAY_FONT_SMALL, UI_RED,
                      UI_BG, DISPLAY_DATUM_TL);

    for (int i = 0; i < total; ++i) {
        int y = 52 + i * 20;
        display_draw_text(18, (int16_t)(y + 4), ">", DISPLAY_FONT_TINY,
                          UI_ACC_HI, UI_BG, DISPLAY_DATUM_TL);
        display_draw_text(32, y, steps[i], DISPLAY_FONT_SMALL, UI_FG, UI_BG,
                          DISPLAY_DATUM_TL);
        display_flush();
        if (i == 1) {
            storage_factory_reset();
        }
        vTaskDelay(pdMS_TO_TICKS(220));
    }
    display_flush();
    vTaskDelay(pdMS_TO_TICKS(150));
    esp_restart();
}

static void splash_recovery_menu(void)
{
    int cur = 0;
    splash_menu_2("RECOVERY", "CONTINUE BOOT", "FACTORY RESET",
                  "turn: select   press: ok", cur);

    for (;;) {
        if (encoder_get_delta() != 0) {
            cur ^= 1;
            splash_menu_2("RECOVERY", "CONTINUE BOOT", "FACTORY RESET",
                          "turn: select   press: ok", cur);
            vTaskDelay(pdMS_TO_TICKS(120));
        }
        if (splash_btn_down()) {
            splash_wait_btn_release();
            if (cur == 0) {
                return;
            }
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    int sel = 0;
    splash_confirm_draw(sel);
    for (;;) {
        if (encoder_get_delta() != 0) {
            sel ^= 1;
            splash_confirm_draw(sel);
            vTaskDelay(pdMS_TO_TICKS(120));
        }
        if (splash_btn_down()) {
            splash_wait_btn_release();
            if (sel == 1) {
                splash_reset_progress();
            }
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void splash_service_input(void)
{
    /* 스플래시가 떠 있는 동안 클릭하면 복구 메뉴 */
    int64_t t0 = esp_timer_get_time();
    while ((esp_timer_get_time() - t0) < 1500000) {
        if (splash_btn_down()) {
            splash_wait_btn_release();
            splash_recovery_menu();
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
