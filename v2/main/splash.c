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

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_core_dump.h"
#include "driver/gpio.h"

#include "board.h"
#include "encoder.h"
#include "storage.h"

#include "display.h"
#include "aafont.h"
#include "lang.h"
#include "ui.h"
#include "app.h"

#include "ui_tokens.h"
#include "splash.h"
#include "splash_policy.h"
#include "splash_fox.h"
#include "splash_fox_text.h"
#include "ui_shell.h"

/* 미니멀 스플래시 (FoxClover 2.1.0): 테마 반응형 워드마크(Clover→"Clover",
   Lavender→"Fox", Blue/Amber→두 가지 색 "FoxClover") 왼→오른쪽 색 채우기
   + 맨 아래 빌드 번호만. 로딩 바는 없다. "Loading...", "GNBD", 버전
   문구는 넣지 않는다.
   부팅 마지막 페이드 전환(ui_boot_reveal 의 120/240 ms)은 그대로 둔다. */
#define SP_WORD_Y   60

static const char *TAG = "splash";

static uint32_t s_last_progress_ms;
static int s_sp_target;      /* 목표 퍼센트 */
static int s_sp_shown;       /* 지금까지 칠한 진행 (부드러운 보간) */

/* 워드마크 밴드만 다시 그린다 — 회색 바탕 위에 pct 만큼 왼쪽부터 테마 색.
   (ui_core.c: ui_draw_splash_wipe → 가로 클립으로 색 채우기) */
static void splash_word_draw(int pct)
{
    ui_draw_splash_wipe(UI_W / 2, SP_WORD_Y, (int)DISPLAY_FONT_LARGE, UI_BG,
                        pct);
}

static void splash_draw(int reveal)
{
    (void)reveal;
    display_fill_screen(UI_BG);

    /* 테마 반응형 워드마크를 가운데 정렬 (회색 + 진행만큼 테마 색) */
    splash_word_draw(s_sp_shown);

    /* 맨 아래: 작고 차분한 빌드 번호만 */
    display_draw_text(UI_W / 2, 154, app_build_no(), DISPLAY_FONT_TINY,
                      UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* FoxClover 2.2.6: Clover-Fox animated splash (genuine normal boot only,
   see splash_policy.h). The final frame stays on screen while the rest of
   the boot initializes, until ui_boot_reveal() fades to the radio page.
   Every other restart keeps the existing wordmark wipe splash.
   FoxClover 2.2.7: DBFM chain-boots via esp_restart() -> ESP_RST_SW is a
   normal boot. Intentional in-firmware restarts set this one-shot token
   (RTC_NOINIT: lives in RTC slow memory, 0 B of DRAM .bss, keeps its value
   across esp_restart() and is garbage/cleared on power-off). */
#define SPLASH_SKIP_MAGIC 0x4658534Bu
RTC_NOINIT_ATTR static uint32_t s_splash_skip_magic;

static bool s_cfox_active;
static int  s_cfox_used_ms;
static bool s_splash_called_once;
/* 2.2.13: true when the boot RECOVERY menu was answered with CONTINUE BOOT.
   main.c uses it to skip the boot auto-run add-on for this boot only. */
static bool s_recovery_continue;

static bool splash_btn_down(void);
static void splash_wait_btn_release(void);
static void splash_recovery_menu(void);

/* FoxClover 2.2.8: 60 fps Clover-Fox splash.
   - renders straight into the existing PSRAM display sprite (swap565 words,
     byte-swapped logical RGB565), so the per-frame frame-buffer copy is gone
   - settled layers are painted into the background buffer once: leaf layer
     505 ms, stem 560 ms, build number 760 ms, whole emblem 1220 ms, wordmark
     1300 ms -> nothing animated is recomputed, 0 B steady-state after free
   - only the dirty rect of the layers alive at time t is copied, drawn and
     pushed to the panel (32% of the screen on average instead of 100%)
   - esp_timer_get_time() paced in 60 fps slots; late slots are skipped, the
     button is polled every frame, and the exact frame rate is logged */
#define CFOX_FPS 60

static void cfox_play(void)
{
    const size_t bytes = (size_t)FX_W * (size_t)FX_H * sizeof(uint16_t);
    uint16_t *sprite = display_sprite_words();
    uint16_t *bg = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint32_t *leaf_patch = (uint32_t *)heap_caps_malloc(
        (size_t)FX_LEAF_PATCH_N * sizeof(uint32_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bg || !sprite) {
        if (bg) heap_caps_free(bg);
        if (leaf_patch) heap_caps_free(leaf_patch);
        s_cfox_active = false;
        s_sp_target = 0;
        s_sp_shown = 0;
        splash_draw(0);
        display_flush();
        s_cfox_used_ms = 0;
        return;
    }

    const char *build = app_build_no();
    fx_scene_t scene;
    fx_scene_init(&scene, bg, leaf_patch, FX_W, FX_H);

    /* sparse glyph caches: the non-transparent pixels of the wordmark and the
       build number, rasterised once from the same AA font tables */
    fx_text_cache_t word, bld;
    uint32_t *word_px = NULL, *bld_px = NULL;
    fx_tc_wordmark(&word, NULL, 0, FX_W, FX_H);
    fx_tc_build(&bld, NULL, 0, FX_W, FX_H, build);
    if (word.count > 0) {
        word_px = (uint32_t *)heap_caps_malloc((size_t)word.count * sizeof(uint32_t),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (bld.count > 0) {
        bld_px = (uint32_t *)heap_caps_malloc((size_t)bld.count * sizeof(uint32_t),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (word_px) fx_tc_wordmark(&word, word_px, word.count, FX_W, FX_H);
    else fx_tc_reset(&word, NULL, 0);
    if (bld_px) fx_tc_build(&bld, bld_px, bld.count, FX_W, FX_H, build);
    else fx_tc_reset(&bld, NULL, 0);

    const int64_t t0 = esp_timer_get_time();
    int last_frame = -1;
    int frames = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        int elapsed = (int)((now - t0) / 1000);
        if (elapsed >= FX_T_TOTAL) {
            break;
        }
        int frame = (int)(((now - t0) * CFOX_FPS) / 1000000);
        if (frame != last_frame) {
            last_frame = frame;
            fx_rect_t r = fx_scene_draw(&scene, sprite, elapsed, &word, &bld,
                                        frames == 0);
            if (!fx_rect_empty(r)) {
                display_mark_dirty((int16_t)r.x, (int16_t)r.y,
                                   (uint16_t)r.w, (uint16_t)r.h);
                display_flush();
            }
            frames++;
        }
        if (splash_btn_down()) {
            splash_wait_btn_release();
            splash_recovery_menu();
            break;
        }
        int64_t next_us = t0 + ((int64_t)(frame + 1) * 1000000) / CFOX_FPS;
        int64_t remain = next_us - esp_timer_get_time();
        if (remain > 1500) {
            vTaskDelay((TickType_t)((remain - 1000) / 1000));
        } else {
            taskYIELD();
        }
    }
    int loop_ms = (int)((esp_timer_get_time() - t0) / 1000);

    /* resting frame, full screen (also repairs the sprite after an early
       exit into the recovery menu) */
    fx_scene_draw(&scene, sprite, FX_T_TOTAL, &word, &bld, 1);
    display_invalidate_all();
    display_flush();

    s_cfox_used_ms = (int)((esp_timer_get_time() - t0) / 1000);
    if (frames > 0 && loop_ms > 0) {
        ESP_LOGI(TAG, "cfox splash: %d frames in %d ms (%.1f fps)",
                 frames, loop_ms, (float)frames * 1000.0f / (float)loop_ms);
    }
    if (word_px) heap_caps_free(word_px);
    if (bld_px) heap_caps_free(bld_px);
    if (leaf_patch) heap_caps_free(leaf_patch);
    heap_caps_free(bg);
}


void splash_replay_cfox(void)
{
    if (!display_has_sprite()) {
        return;
    }
    s_cfox_active = true;
    s_cfox_used_ms = 0;
    cfox_play();
    s_cfox_active = false;
    s_sp_target = 0;
    s_sp_shown = 0;
}

void splash_mark_skip_next_boot(void)
{
    s_splash_skip_magic = SPLASH_SKIP_MAGIC;
}

void splash_show(void)
{
    bool post = s_splash_called_once;
    s_splash_called_once = true;
    /* one-shot: read and clear immediately so it never leaks to a later boot */
    bool skip_next = (s_splash_skip_magic == SPLASH_SKIP_MAGIC);
    s_splash_skip_magic = 0;
    bool use_fox = splash_use_clover_fox((int)esp_reset_reason(), post, skip_next);
    if (use_fox) {
        /* a crash dump present means the last run ended abnormally */
        size_t ca = 0, cs = 0;
        if (esp_core_dump_image_get(&ca, &cs) == ESP_OK && cs > 0) {
            use_fox = false;
        }
    }
    if (use_fox && display_has_sprite()) {
        s_cfox_active = true;
        s_cfox_used_ms = 0;
        cfox_play();
        return;
    }
    s_cfox_active = false;
    s_sp_target = 0;
    s_sp_shown = 0;
    splash_draw(0);
    display_flush();
}

/* 진행: 목표값까지 ease-out 으로 부드럽게 채우고, 중간 프레임에서는
   워드마크 밴드만 flush 한다 (화면 전체 재전송 없음). */
void splash_progress(const char *label, int pct)
{
    (void)label;
    if (s_cfox_active) {
        return;      /* the animated final frame stays until ui_boot_reveal */
    }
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
            splash_word_draw(v);
            display_flush();          /* dirty = 워드마크 밴드만 */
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
    splash_mark_skip_next_boot();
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
                s_recovery_continue = true;   /* CONTINUE BOOT: skip auto-run */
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
    int window_us = 1500000;
    if (s_cfox_active) {
        /* the animated loop already watched the button while playing;
           only wait the remainder of the 1.5 s recovery window */
        int remain_ms = 1500 - s_cfox_used_ms;
        if (remain_ms <= 0) {
            return;
        }
        window_us = remain_ms * 1000;
    }
    int64_t t0 = esp_timer_get_time();
    while ((esp_timer_get_time() - t0) < window_us) {
        if (splash_btn_down()) {
            splash_wait_btn_release();
            splash_recovery_menu();
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* 2.2.13: consume the "RECOVERY menu -> CONTINUE BOOT" flag for this boot. */
bool splash_take_recovery_continue(void)
{
    bool v = s_recovery_continue;
    s_recovery_continue = false;
    return v;
}
