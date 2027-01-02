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
#include "addons_sheet_layout.h"
#include "addons_prefs.h"

/* ---- /flash/addons 의 .lua 자동 목록 (Add-ons 메뉴, FoxClover 2.2.0) ---- */
static struct {
    char     name[ADDONS_MENU_NAME_MAX];
    uint32_t size;
} s_menu[ADDONS_MENU_MAX];
static bool s_pinned[ADDONS_MENU_MAX];
static int s_menu_n;

static int menu_name_cmp(const char *a, const char *b)
{
    int c = strcasecmp(a, b);
    return c ? c : strcmp(a, b);
}

/* /flash/addons/ 를 스캔해 *.lua 만 보관한다. .trust 같은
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
        s_pinned[s_menu_n] = addons_pin_is(nm);
        ++s_menu_n;
    }
    heap_caps_free(list);
    /* 핀 먼저 + 각 그룹 안은 알파벋순 삽입 정렬 */
    for (int i = 1; i < s_menu_n; ++i) {
        int j = i - 1;
        while (j >= 0 && ((s_pinned[j + 1] != s_pinned[j])
                              ? s_pinned[j + 1]
                              : menu_name_cmp(s_menu[j + 1].name,
                                              s_menu[j].name) < 0)) {
            char tn[ADDONS_MENU_NAME_MAX];
            memcpy(tn, s_menu[j].name, sizeof(tn));
            memcpy(s_menu[j].name, s_menu[j + 1].name, sizeof(tn));
            memcpy(s_menu[j + 1].name, tn, sizeof(tn));
            uint32_t ts = s_menu[j].size;
            s_menu[j].size = s_menu[j + 1].size;
            s_menu[j + 1].size = ts;
            bool tp = s_pinned[j];
            s_pinned[j] = s_pinned[j + 1];
            s_pinned[j + 1] = tp;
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

bool addons_menu_is_pinned(int idx)
{
    if (idx < 0 || idx >= s_menu_n) {
        return false;
    }
    return s_pinned[idx];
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

    char auto_name[ADDONS_PREFS_NAME_MAX];
    bool auto_on = addons_autorun_get(auto_name, sizeof(auto_name));

    static const char *const keys[3] = {"Unknown sources", "Root", "Auto-run"};
    for (int i = 0; i < 4; ++i) {
        int y = 26 + i * 28;
        bool cur = (i == s_set_cur);
        uint16_t fill = cur ? UI_HSEL : UI_PANEL;
        display_fill_round_rect(6, (int16_t)y, UI_W - 12, 25, 10, fill);
        if (cur) {
            display_draw_round_rect(6, (int16_t)y, UI_W - 12, 25, 10, UI_ACC);
        }
        if (i < 3) {
            display_draw_text(18, (int16_t)(y + 5), tr(keys[i]),
                              DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG,
                              fill, DISPLAY_DATUM_TL);
            if (i == 2) {
                char v[32];
                fit_text(v, sizeof(v), auto_on ? auto_name : "OFF",
                         DISPLAY_FONT_TINY, 150);
                display_draw_text(UI_W - 14, (int16_t)(y + 9), v,
                                  DISPLAY_FONT_TINY,
                                  auto_on ? UI_ACC_HI : UI_MUTED, fill,
                                  DISPLAY_DATUM_TR);
            } else {
                bool on = (i == 0) ? addons_unknown_sources() : addons_root();
                draw_switch(UI_W - 50, y + 5, on);
            }
        } else {
            display_draw_text(18, (int16_t)(y + 5), tr("Back"),
                              DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG,
                              fill, DISPLAY_DATUM_TL);
        }
    }
    display_draw_text(UI_W / 2, 144, tr("Put .lua in /addons"),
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
    s_set_cur = (s_set_cur + d + 4) % 4;
    addons_settings_draw();
}

void addons_settings_press(void)
{
    if (s_set_cur == 0) {
        addons_set_unknown_sources(!addons_unknown_sources());
    } else if (s_set_cur == 1) {
        addons_set_root(!addons_root());
    } else if (s_set_cur == 2) {
        char cur[ADDONS_PREFS_NAME_MAX];
        if (addons_autorun_get(cur, sizeof(cur))) {
            addons_autorun_clear();
            toast("AUTO-RUN OFF");
        } else {
            toast("SET FROM ADD-ONS LIST");
        }
    } else {
        shell_return();
        return;
    }
    addons_settings_draw();
}

/* ------------------------------------- 2.2.13 Add-ons 항목 동작 시트 ----
 * 목록에서 .lua 를 누르면 열리는 6줄 시트(상단바 0..17, 힌트 y=160,
 * 버튼은 addons_sheet_layout.h 의 계산으로 겹치지 않게 배치):
 *   0 Run (기본 선택)   1 Auto-run ON / OFF   2 Pin / Unpin
 *   3 Rename             4 Delete             5 Back
 */
enum {
    AA_RUN = 0, AA_AUTORUN, AA_PIN, AA_RENAME, AA_DELETE, AA_BACK
};

static char s_aa_name[ADDONS_MENU_NAME_MAX];
static int  s_aa_idx;              /* addons_menu index at open time */
static int  s_aa_cur;

/* Rename/Delete confirm state (see HMI_ADDON_CONFIRM below). */
static int  s_cf_kind;             /* 1 = delete, 2 = rename */
static bool s_cf_yes;
static char s_rn_old[ADDONS_MENU_NAME_MAX];
static char s_rn_new[ADDONS_MENU_NAME_MAX];

static bool aa_autorun_is_here(void)
{
    char cur[ADDONS_PREFS_NAME_MAX];
    return addons_autorun_get(cur, sizeof(cur)) &&
           strcmp(cur, s_aa_name) == 0;
}

static void aa_label(int i, char *out, size_t n)
{
    switch (i) {
    case AA_RUN:     snprintf(out, n, "Run"); break;
    case AA_AUTORUN: snprintf(out, n, "%s", aa_autorun_is_here()
                                                 ? "Auto-run OFF"
                                                 : "Auto-run ON"); break;
    case AA_PIN:     snprintf(out, n, "%s", addons_pin_is(s_aa_name)
                                                 ? "Unpin" : "Pin"); break;
    case AA_RENAME:  snprintf(out, n, "Rename"); break;
    case AA_DELETE:  snprintf(out, n, "Delete"); break;
    default:         snprintf(out, n, "Back"); break;
    }
}

void addons_act_draw(void)
{
    display_fill_screen(UI_BG);
    display_fill_round_rect(ADDONS_SHEET_LEFT, ADDONS_SHEET_PANEL_Y,
                            ADDONS_SHEET_PANEL_W, ADDONS_SHEET_PANEL_H,
                            14, UI_PANEL);
    display_draw_round_rect(ADDONS_SHEET_LEFT, ADDONS_SHEET_PANEL_Y,
                            ADDONS_SHEET_PANEL_W, ADDONS_SHEET_PANEL_H,
                            14, UI_LINE);
    for (int i = 0; i < ADDONS_SHEET_ROWS; ++i) {
        int y = addons_sheet_row_y(i);
        bool on = (i == s_aa_cur);
        uint16_t bg = on ? UI_ACC : UI_CELL;
        display_fill_round_rect(ADDONS_SHEET_BTN_X, (int16_t)y,
                                ADDONS_SHEET_BTN_W, ADDONS_SHEET_ROW_H, 8, bg);
        if (!on) {
            display_draw_round_rect(ADDONS_SHEET_BTN_X, (int16_t)y,
                                    ADDONS_SHEET_BTN_W, ADDONS_SHEET_ROW_H, 8,
                                    UI_LINE);
        }
        char raw[32], lab[32];
        aa_label(i, raw, sizeof(raw));
        fit_text(lab, sizeof(lab), tr(raw), DISPLAY_FONT_SMALL, 240);
        display_draw_text(UI_W / 2, (int16_t)(y + 1), lab, DISPLAY_FONT_SMALL,
                          on ? UI_ON_ACC : UI_FG, bg, DISPLAY_DATUM_TC);
    }
    display_draw_text(UI_W / 2, ADDONS_HINT_Y,
                      "turn: select   press: ok   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    ui_topbar_draw(tr("Add-ons"), s_aa_name);
}

void addons_act_redraw(void)
{
    addons_act_draw();
}

void addons_act_open(int idx)
{
    const char *nm = addons_menu_name(idx);
    if (!nm || !nm[0]) {
        shell_return();
        return;
    }
    snprintf(s_aa_name, sizeof(s_aa_name), "%s", nm);
    s_aa_idx = idx;
    s_aa_cur = AA_RUN;
    s_hmi = HMI_ADDON_ACT;
    s_nav_ms = now_ms();
    addons_act_draw();
}

void addons_act_move(int d)
{
    s_aa_cur = (s_aa_cur + d + ADDONS_SHEET_ROWS) % ADDONS_SHEET_ROWS;
    addons_act_draw();
}

void addons_act_back(void)
{
    shell_return();
}

void addons_act_press(void)
{
    switch (s_aa_cur) {
    case AA_RUN: {
        char path[80];
        snprintf(path, sizeof(path), "addons/%s", s_aa_name);
        if (addons_run_path(path)) {
            s_hmi = HMI_LUA;
            display_fill_screen(UI_BG);
            display_flush();
            return;
        }
        toast(addons_last_error());
        shell_return();
        return;
    }
    case AA_AUTORUN: {
        if (aa_autorun_is_here()) {
            addons_autorun_clear();
            toast("AUTO-RUN OFF");
        } else if (addons_autorun_set(s_aa_name)) {
            toast("AUTO-RUN ON");
        } else {
            toast("AUTO-RUN FAILED");
        }
        addons_act_draw();
        return;
    }
    case AA_PIN: {
        bool now = addons_pin_toggle(s_aa_name);
        toast(now ? "PINNED" : "UNPINNED");
        addons_act_draw();
        return;
    }
    case AA_RENAME: {
        s_kp_return = HMI_ADDON_ACT;
        s_kp_mode = KP_MODE_ADDON_NAME;
        memset(&s_kp, 0, sizeof(s_kp));
        s_kp.title = "RENAME";
        s_kp.subtitle = "/addons";
        snprintf(s_kp.text, sizeof(s_kp.text), "%s", s_aa_name);
        size_t l = strlen(s_kp.text);
        if (l > 4) {
            s_kp.text[l - 4] = '\0';    /* show the stem; .lua is forced back */
        }
        s_kp.len = (int)strlen(s_kp.text);
        s_hmi = HMI_KEYPAD;
        s_nav_ms = now_ms();
        ui_draw_keypad(&s_kp);
        return;
    }
    case AA_DELETE:
        s_cf_kind = 1;                  /* 1 = delete, 2 = rename */
        s_cf_yes = false;
        s_hmi = HMI_ADDON_CONFIRM;
        s_nav_ms = now_ms();
        addons_confirm_draw();
        return;
    default:
        shell_return();
        return;
    }
}

/* ---- Rename / Delete confirm (HMI_ADDON_CONFIRM) ---- */

void addons_confirm_draw(void)
{
    char msg[112];
    if (s_cf_kind == 2) {
        snprintf(msg, sizeof(msg), "%.47s -> %.47s", s_rn_old, s_rn_new);
        ui_draw_confirm(tr("Rename"), msg, s_cf_yes);
    } else {
        snprintf(msg, sizeof(msg), "%.79s", s_aa_name);
        ui_draw_confirm(tr("Delete"), msg, s_cf_yes);
    }
}

void addons_confirm_move(int d)
{
    s_cf_yes = (d > 0);
    addons_confirm_draw();
}

void addons_confirm_back(void)
{
    shell_return();
}

/* Keypad OK (KP_MODE_ADDON_NAME): trim/force .lua/check collision, then ask
   one more time on the confirm screen. */
void addons_rename_begin(const char *input)
{
    char out[ADDONS_MENU_NAME_MAX];
    s_hmi = HMI_ADDON_ACT;
    s_nav_ms = now_ms();
    if (!addons_rename_normalize(input, out, sizeof(out))) {
        toast("BAD NAME");
        addons_act_draw();
        return;
    }
    if (strcmp(out, s_aa_name) == 0) {
        addons_act_draw();
        return;
    }
    char path[80];
    snprintf(path, sizeof(path), "addons/%s", out);
    if (flashfs_size(path) >= 0) {
        toast("NAME EXISTS");
        addons_act_draw();
        return;
    }
    snprintf(s_rn_old, sizeof(s_rn_old), "%s", s_aa_name);
    snprintf(s_rn_new, sizeof(s_rn_new), "%s", out);
    s_cf_kind = 2;
    s_cf_yes = false;
    s_hmi = HMI_ADDON_CONFIRM;
    s_nav_ms = now_ms();
    addons_confirm_draw();
}

void addons_confirm_press(void)
{
    if (!s_cf_yes) {
        shell_return();
        return;
    }
    if (s_cf_kind == 2) {
        char from[80], to[80];
        snprintf(from, sizeof(from), "addons/%s", s_rn_old);
        snprintf(to, sizeof(to), "addons/%s", s_rn_new);
        if (!flashfs_rename(from, to)) {
            toast("RENAME FAILED");
            shell_return();
            return;
        }
        char an[ADDONS_PREFS_NAME_MAX];
        if (addons_autorun_get(an, sizeof(an)) &&
            addons_autorun_after_rename(an, sizeof(an), s_rn_old, s_rn_new)) {
            addons_autorun_set(an);
        }
        addons_pins_rename_entry(s_rn_old, s_rn_new);
        addons_trust_rename(s_rn_old, s_rn_new);
        addons_store_rename(s_rn_old, s_rn_new);
        toast("RENAMED");
        shell_return();
        return;
    }
    char path[80];
    snprintf(path, sizeof(path), "addons/%s", s_aa_name);
    if (!flashfs_remove(path)) {
        toast("DELETE FAILED");
        shell_return();
        return;
    }
    char an[ADDONS_PREFS_NAME_MAX];
    if (addons_autorun_get(an, sizeof(an)) &&
        addons_autorun_after_delete(an, s_aa_name)) {
        addons_autorun_clear();
    }
    addons_pins_remove_entry(s_aa_name);
    addons_trust_remove(s_aa_name);
    addons_store_remove(s_aa_name);
    toast("DELETED");
    shell_return();
}

/* ------------------------------------------- Get Add-ons (2.2.3) --------
 * Catalog list from the whitelisted FoxClover repository index.json.
 * Every download is done by native C (addons_catalog_*); Lua stays
 * read-only, files land in /flash/addons and are never auto-executed.
 *   turn : move cursor (4 rows/page)
 *   press: download + SHA-256 verify + install (or retry catalog load)
 *   hold : back to the Add-ons screen
 */
#define GET_ROWS 4
/* PSRAM catalog cache (allocated on open, freed on back). */
static addon_catalog_t *s_get_cat;
static int      s_get_cur;
static char     s_get_msg[56];
static uint8_t  s_get_kind;   /* 0 none, 1 ok, 2 error */

static void get_busy(const char *line1, const char *line2)
{
    display_fill_screen(UI_BG);
    ui_page_header(tr("Get Add-ons"), "");
    display_fill_round_rect(14, 50, UI_W - 28, 70, 12, UI_PANEL);
    display_draw_round_rect(14, 50, UI_W - 28, 70, 12, UI_LINE);
    char l1[40];
    fit_text(l1, sizeof(l1), line1 ? line1 : "", DISPLAY_FONT_SMALL, UI_W - 48);
    display_draw_text(UI_W / 2, 66, l1, DISPLAY_FONT_SMALL, UI_FG, UI_PANEL,
                      DISPLAY_DATUM_TC);
    if (line2 && line2[0]) {
        char l2[48];
        fit_text(l2, sizeof(l2), line2, DISPLAY_FONT_TINY, UI_W - 48);
        display_draw_text(UI_W / 2, 90, l2, DISPLAY_FONT_TINY, UI_MUTED,
                          UI_PANEL, DISPLAY_DATUM_TC);
    }
    display_flush();
}

static void get_fetch_catalog(void)
{
    if (!s_get_cat) {
        s_get_cat = addons_catalog_alloc();
    }
    if (!s_get_cat) {
        s_get_kind = 2;
        snprintf(s_get_msg, sizeof(s_get_msg), "%s", tr("LOW MEM"));
        return;
    }
    get_busy(tr("Loading catalog..."), tr("FoxClover catalog"));
    int n = addons_catalog_refresh(s_get_cat);
    if (n < 1) {
        s_get_kind = 2;
        snprintf(s_get_msg, sizeof(s_get_msg), "%s",
                 s_get_cat->err[0] ? s_get_cat->err : tr("Download failed"));
    } else {
        s_get_kind = 0;
        s_get_msg[0] = '\0';
        s_get_cur = 0;
    }
}

void addons_get_draw(void)
{
    display_fill_screen(UI_BG);
    int n = s_get_cat ? s_get_cat->count : 0;
    int pages = (n + GET_ROWS - 1) / GET_ROWS;
    if (pages < 1) {
        pages = 1;
    }
    int page = (n > 0) ? (s_get_cur / GET_ROWS) : 0;
    char pg[10];
    pg[0] = '\0';
    if (pages > 1) {
        snprintf(pg, sizeof(pg), "%d/%d", page + 1, pages);
    }
    ui_page_header(tr("Get Add-ons"), pg);

    if (!s_get_cat || n == 0) {
        display_fill_round_rect(12, 42, UI_W - 24, 82, 12, UI_PANEL);
        display_draw_round_rect(12, 42, UI_W - 24, 82, 12, UI_LINE);
        display_draw_text(UI_W / 2, 54, tr("Catalog not loaded"),
                          DISPLAY_FONT_SMALL, UI_FG, UI_PANEL,
                          DISPLAY_DATUM_TC);
        char em[48];
        fit_text(em, sizeof(em),
                 s_get_msg[0] ? s_get_msg : tr("press: load catalog"),
                 DISPLAY_FONT_TINY, UI_W - 44);
        display_draw_text(UI_W / 2, 76, em, DISPLAY_FONT_TINY, UI_WARN,
                          UI_PANEL, DISPLAY_DATUM_TC);
        display_draw_text(UI_W / 2, 96, tr("press: retry   hold: back"),
                          DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL,
                          DISPLAY_DATUM_TC);
    } else {
        int top = page * GET_ROWS;
        const int x0 = 6;
        const int w = UI_W - 12;
        bool ko = (strcmp(lang_code(), "ko") == 0);
        for (int i = 0; i < GET_ROWS; ++i) {
            int idx = top + i;
            if (idx >= n) {
                break;
            }
            const addon_remote_item_t *it = &s_get_cat->item[idx];
            int y = 23 + i * 31;
            bool cur = (idx == s_get_cur);
            uint16_t fill = cur ? UI_HSEL : UI_PANEL;
            display_fill_round_rect(x0, (int16_t)y, w, 28, 11, fill);
            if (cur) {
                display_draw_round_rect(x0, (int16_t)y, w, 28, 11, UI_ACC);
            }
            const char *title = (ko && it->title_ko[0]) ? it->title_ko
                                                        : it->title;
            char tb[40];
            fit_text(tb, sizeof(tb), title, DISPLAY_FONT_SMALL, w - 96);
            display_draw_text(x0 + 10, (int16_t)(y + 4), tb,
                              DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG, fill,
                              DISPLAY_DATUM_TL);
            char sb[48];
            snprintf(sb, sizeof(sb), "%.32s", it->file);
            display_draw_text(x0 + 10, (int16_t)(y + 16), sb,
                              DISPLAY_FONT_TINY, UI_MUTED, fill,
                              DISPLAY_DATUM_TL);
            /* size (right top) */
            char sz[16];
            if (it->bytes >= 1024) {
                snprintf(sz, sizeof(sz), "%u.%uK",
                         (unsigned)(it->bytes / 1024),
                         (unsigned)((it->bytes % 1024) * 10 / 1024));
            } else {
                snprintf(sz, sizeof(sz), "%u B", (unsigned)it->bytes);
            }
            int right = x0 + w - 8;
            display_draw_text((int16_t)right, (int16_t)(y + 5), sz,
                              DISPLAY_FONT_TINY, cur ? UI_FG : UI_MUTED, fill,
                              DISPLAY_DATUM_TR);
            bool inst = addons_catalog_installed(it->file);
            display_draw_text((int16_t)right, (int16_t)(y + 16),
                              inst ? tr("Installed") : tr("Get"),
                              DISPLAY_FONT_TINY,
                              inst ? UI_OK : UI_ACC_HI, fill,
                              DISPLAY_DATUM_TR);
        }
    }
    /* Bottom status line only for list results: when no catalog is loaded
       (or the list is empty) the same message is already drawn inside the
       centered box above (y=76), so don't print it twice. */
    if (s_get_cat && n > 0 && s_get_msg[0] && s_get_kind) {
        char m[48];
        fit_text(m, sizeof(m), s_get_msg, DISPLAY_FONT_TINY, UI_W - 20);
        display_draw_text(UI_W / 2, 148, m, DISPLAY_FONT_TINY,
                          (s_get_kind == 1) ? UI_OK : UI_WARN, UI_BG,
                          DISPLAY_DATUM_TC);
    }
    display_draw_text(UI_W / 2, UI_H - 10,
                      tr("turn: move   press: download   hold: back"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

void addons_get_open(void)
{
    s_get_cur = 0;
    s_get_msg[0] = '\0';
    s_get_kind = 0;
    s_hmi = HMI_ADDON_GET;
    s_nav_ms = now_ms();
    if (!s_get_cat || s_get_cat->count == 0) {
        get_fetch_catalog();
    }
    addons_get_draw();
}

void addons_get_move(int d)
{
    int n = s_get_cat ? s_get_cat->count : 0;
    if (n <= 0) {
        return;
    }
    s_get_cur = (s_get_cur + d + n) % n;
    addons_get_draw();
}

void addons_get_press(void)
{
    if (!s_get_cat || s_get_cat->count <= 0) {
        get_fetch_catalog();
        addons_get_draw();
        return;
    }
    const addon_remote_item_t *it = &s_get_cat->item[s_get_cur];
    char sub[64];
    snprintf(sub, sizeof(sub), "%s  %u B", it->file, (unsigned)it->bytes);
    get_busy(tr("Downloading & verifying..."), sub);
    char err[48];
    err[0] = '\0';
    if (addons_catalog_install(it, err, sizeof(err)) == 0) {
        s_get_kind = 1;
        snprintf(s_get_msg, sizeof(s_get_msg), "%s %s", tr("Installed"),
                 it->file);
    } else {
        s_get_kind = 2;
        snprintf(s_get_msg, sizeof(s_get_msg), "%s",
                 err[0] ? err : tr("Download failed"));
    }
    addons_get_draw();
}

void addons_get_back(void)
{
    if (s_get_cat) {
        addons_catalog_free(s_get_cat);
        s_get_cat = NULL;
    }
    addons_catalog_end();
    shell_return();
}
