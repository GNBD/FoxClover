/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Add-on Settings. 애드온은 설치 목록 없이 Files 화면에서 .lua 를 골라
 * 바로 실행하므로, 이 화면에는 실행 정책만 둔다.
 *   - Unknown sources : 서드파티 .lua 실행 허용
 *   - Root            : /flash 전체 읽기·GPIO·I2C·밝기 등 시스템 API 허용
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

#include "esp_heap_caps.h"
#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "app.h"
#include "hmi.h"
#include "addons.h"
#include "flashfs.h"
#include "lang.h"
#include "ui_addons.h"
#include "ui_shell.h"

/* ---- /flash/addons 의 .lua 자동 목록 (Add-ons 메뉴, FoxClover 2.2.0) ---- */
static struct {
    char     name[ADDONS_MENU_NAME_MAX];
    uint32_t size;
} s_menu[ADDONS_MENU_MAX];
static int s_menu_n;

static int menu_name_cmp(const char *a, const char *b)
{
    int c = strcasecmp(a, b);
    return c ? c : strcmp(a, b);
}

/* /flash/addons/ 를 스캔해 *.lua 만 알파벳순으로 보관한다. .trust 같은
   숨김 파일과 디렉터리·비-lua 파일은 제외. 임시 flashfs_entry_t 버퍼는
   PSRAM 에서 잡고 바로 해제해 내부 RAM 을 건드리지 않는다. */
int addons_menu_scan(void)
{
    s_menu_n = 0;
    if (!flashfs_ready()) {
        return 0;
    }
    flashfs_entry_t *list = (flashfs_entry_t *)heap_caps_malloc(
        sizeof(flashfs_entry_t) * FLASHFS_MAX_ENTRIES,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!list) {
        return 0;
    }
    int n = flashfs_list("addons", list, FLASHFS_MAX_ENTRIES);
    for (int i = 0; i < n && s_menu_n < ADDONS_MENU_MAX; ++i) {
        if (list[i].dir) {
            continue;
        }
        const char *nm = list[i].name;
        if (nm[0] == '.') {
            continue;                       /* .trust / hidden */
        }
        size_t l = strlen(nm);
        if (l < 5 || strcasecmp(nm + l - 4, ".lua") != 0) {
            continue;                       /* .lua 만 */
        }
        snprintf(s_menu[s_menu_n].name, sizeof(s_menu[0].name), "%s", nm);
        s_menu[s_menu_n].size = list[i].size;
        ++s_menu_n;
    }
    heap_caps_free(list);
    /* 알파벳순 삽입 정렬 (대소문자 무시) */
    for (int i = 1; i < s_menu_n; ++i) {
        int j = i - 1;
        while (j >= 0 && menu_name_cmp(s_menu[j].name, s_menu[j + 1].name) > 0) {
            char tn[ADDONS_MENU_NAME_MAX];
            memcpy(tn, s_menu[j].name, sizeof(tn));
            memcpy(s_menu[j].name, s_menu[j + 1].name, sizeof(tn));
            memcpy(s_menu[j + 1].name, tn, sizeof(tn));
            uint32_t ts = s_menu[j].size;
            s_menu[j].size = s_menu[j + 1].size;
            s_menu[j + 1].size = ts;
            --j;
        }
    }
    return s_menu_n;
}

int addons_menu_count(void)
{
    return s_menu_n;
}

const char *addons_menu_name(int idx)
{
    if (idx < 0 || idx >= s_menu_n) {
        return "";
    }
    return s_menu[idx].name;
}

uint32_t addons_menu_size(int idx)
{
    if (idx < 0 || idx >= s_menu_n) {
        return 0;
    }
    return s_menu[idx].size;
}

bool addons_menu_run(int idx)
{
    const char *nm = addons_menu_name(idx);
    if (!nm || !nm[0]) {
        return false;
    }
    char path[64];
    snprintf(path, sizeof(path), "addons/%s", nm);
    return addons_run_path(path);
}

static void draw_switch(int x, int y, bool on)
{
    display_fill_round_rect((int16_t)x, (int16_t)y, 32, 16, 8,
                            on ? UI_OK : UI_TRACK);
    display_fill_round_rect((int16_t)(on ? x + 16 : x + 2),
                            (int16_t)(y + 2), 12, 12, 6,
                            on ? UI_FG : UI_MUTED);
}

/* ------------------------------------------------- Add-on Settings ------ */

static int s_set_cur;

void addons_settings_draw(void)
{
    display_fill_screen(UI_BG);
    ui_page_header(tr("Add-on Settings"), "");

    static const char *const keys[2] = {"Unknown sources", "Root"};
    for (int i = 0; i < 3; ++i) {
        int y = 30 + i * 30;
        bool cur = (i == s_set_cur);
        uint16_t fill = cur ? UI_HSEL : UI_PANEL;
        display_fill_round_rect(6, (int16_t)y, UI_W - 12, 26, 11, fill);
        if (cur) {
            display_draw_round_rect(6, (int16_t)y, UI_W - 12, 26, 11, UI_ACC);
        }
        if (i < 2) {
            display_draw_text(18, (int16_t)(y + 6), tr(keys[i]),
                              DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG,
                              fill, DISPLAY_DATUM_TL);
            bool on = (i == 0) ? addons_unknown_sources() : addons_root();
            draw_switch(UI_W - 50, y + 5, on);
        } else {
            display_draw_text(18, (int16_t)(y + 6), tr("Back"),
                              DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG,
                              fill, DISPLAY_DATUM_TL);
        }
    }
    display_draw_text(UI_W / 2, 128, tr("Put .lua in /addons"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    display_draw_text(UI_W / 2, 140, tr("they appear above automatically"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    display_draw_text(UI_W / 2, UI_H - 10,
                      tr("turn: move   press: change   hold: back"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

void addons_settings_open(void)
{
    s_set_cur = 0;
    s_hmi = HMI_ADDON_SET;
    s_nav_ms = now_ms();
    addons_settings_draw();
}

void addons_settings_move(int d)
{
    s_set_cur = (s_set_cur + d + 3) % 3;
    addons_settings_draw();
}

void addons_settings_press(void)
{
    if (s_set_cur == 0) {
        addons_set_unknown_sources(!addons_unknown_sources());
    } else if (s_set_cur == 1) {
        addons_set_root(!addons_root());
    } else {
        shell_return();
        return;
    }
    addons_settings_draw();
}
