/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Files — /flash file manager (list, .., run .lua, new folder, rename,
 * delete with a confirm sheet). Folders and files are read through
 * flashfs_list(); nothing here can leave /flash.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "ui_shell.h"
#include "app.h"
#include "hmi.h"
#include "flashfs.h"
#include "addons.h"
#include "lang.h"
#include "ui_runtime.h"
#include "ui_files.h"

#define FILES_ROWS 4

int  s_files_mode;
static char s_dir[96];
static int  s_cur;
static int  s_top;
static int  s_count;
static flashfs_entry_t s_list[FLASHFS_MAX_ENTRIES];
static bool s_confirm_yes;
static char s_pending[64];
static int  s_pending_kind;   /* 0 = new folder, 1 = rename */
/* 2.2.13: LittleFS usage is expensive (esp_littlefs_info walks the whole
   5.6 MB filesystem), so it is cached here and only read once per reload().
   Scrolling the list never calls flashfs_info() or flashfs_list(). */
static size_t s_fs_tot;
static size_t s_fs_used;

const char *files_dir(void)
{
    return s_dir;
}

static void reload(void)
{
    s_count = flashfs_list(s_dir, s_list, FLASHFS_MAX_ENTRIES);
    flashfs_info(&s_fs_tot, &s_fs_used);
    int rows = s_count + (s_dir[0] ? 1 : 0) + 1;
    if (s_cur >= rows) {
        s_cur = rows > 0 ? rows - 1 : 0;
    }
    if (s_cur < 0) {
        s_cur = 0;
    }
    if (s_cur < s_top) {
        s_top = s_cur;
    }
    if (s_cur >= s_top + FILES_ROWS) {
        s_top = s_cur - FILES_ROWS + 1;
    }
}

static void path_of(int idx, char *out, size_t n)
{
    int base = s_dir[0] ? 1 : 0;
    if (base && idx == 0) {
        out[0] = '\0';
        return;
    }
    const char *name = s_list[idx - base].name;
    if (s_dir[0]) {
        snprintf(out, n, "%s/%s", s_dir, name);
    } else {
        snprintf(out, n, "%s", name);
    }
}

/* 목록 행 수: (상위 폴더 "..") + 파일/폴더 + 맨 아래 "New folder" */
static int list_rows(void)
{
    return s_count + (s_dir[0] ? 1 : 0) + 1;
}

static bool idx_is_newfolder(int idx)
{
    return idx == list_rows() - 1;
}

static bool entry_is_txt(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && strcasecmp(name + n - 4, ".txt") == 0;
}

static bool entry_is_lua(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && strcasecmp(name + n - 4, ".lua") == 0;
}

static bool entry_is_layout(const char *name)
{
    size_t n = strlen(name);
    return n > 7 && strcasecmp(name + n - 7, ".layout") == 0;
}

static void files_draw(void);

/* .layout 파일을 읽어 런타임 레이아웃으로 적용한다.
   /flash/ui/<name>.layout 이면 바로 활성화하고, 다른 폴더에 있으면
   /flash/ui/<name>.layout 로 복사한 뒤 활성화한다. */
static void files_apply_layout(const char *path)
{
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t bl = strlen(base);
    if (bl <= 7) {
        toast("LAYOUT BAD NAME");
        files_draw();
        return;
    }
    char name[UI_RUNTIME_NAME_MAX + 1];
    size_t nl = bl - 7;
    if (nl > UI_RUNTIME_NAME_MAX) {
        nl = UI_RUNTIME_NAME_MAX;
    }
    memcpy(name, base, nl);
    name[nl] = '\0';
    if (!ui_runtime_valid_name(name)) {
        toast("LAYOUT BAD NAME");
        files_draw();
        return;
    }
    /* malformed/거대 파일 방어: /flash/ui 매핑 전에 크기부터 확인한다 */
    int fsz = flashfs_size(path);
    if (fsz <= 0 || fsz > UI_RUNTIME_MAX_FILE) {
        toast("LAYOUT TOO BIG");
        files_draw();
        return;
    }
    bool ok = false;
    if (strncmp(path, "ui/", 3) == 0) {
        ok = ui_runtime_activate(name);
    } else {
        char *text = heap_caps_malloc(UI_RUNTIME_MAX_FILE + 1,
                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!text) {
            toast("NO MEM");
            files_draw();
            return;
        }
        size_t len = 0;
        if (flashfs_read_file(path, text, UI_RUNTIME_MAX_FILE, &len) &&
            len > 0 && len == (size_t)fsz) {
            ok = ui_runtime_save(name, text, len, true) &&
                 ui_runtime_activate(name);
        }
        heap_caps_free(text);
    }
    if (!ok) {
        toast("LAYOUT ERROR");
        files_draw();
        return;
    }
    s_theme = UI_THEME_CUSTOM;
    ui_runtime_apply_theme();
    mark_change();
    toast("LAYOUT APPLIED");
    page_radio();
}

static void fmt_size(uint32_t sz, char *out, size_t n)
{
    if (sz < 1024) {
        snprintf(out, n, "%u B", (unsigned)sz);
    } else {
        snprintf(out, n, "%u K", (unsigned)((sz + 1023) / 1024));
    }
}

static void files_draw(void)
{
    display_fill_screen(UI_BG);
    char right[40];
    snprintf(right, sizeof(right), "/flash%s%s", s_dir[0] ? "/" : "",
             s_dir);
    ui_page_header(tr("Files"), right);

    size_t tot = s_fs_tot, used = s_fs_used;

    int base = s_dir[0] ? 1 : 0;
    int rows = list_rows();
    for (int i = 0; i < FILES_ROWS; ++i) {
        int idx = s_top + i;
        if (idx >= rows || idx < 0) {
            break;
        }
        int y = 24 + i * 31;
        bool cur = (idx == s_cur);
        uint16_t fill = cur ? UI_HSEL : UI_PANEL;
        display_fill_round_rect(6, (int16_t)y, UI_W - 12, 29, 12, fill);
        if (cur) {
            display_draw_round_rect(6, (int16_t)y, UI_W - 12, 29, 12, UI_ACC);
        }

        const char *label;
        bool dir = false;
        uint32_t size = 0;
        bool newfold = idx_is_newfolder(idx);
        if (newfold) {
            label = "New folder";
        } else if (base && idx == 0) {
            label = "..";
            dir = true;
        } else {
            label = s_list[idx - base].name;
            dir = s_list[idx - base].dir;
            size = s_list[idx - base].size;
        }

        /* 아이콘: 폴더는 사각, Lua 는 재생 삼각형, 그 외는 선 */
        if (newfold) {
            display_fill_round_rect(16, (int16_t)(y + 7), 18, 16, 4,
                                    cur ? UI_ACC_HI : UI_ACCENT_ALT_BG);
            display_fill_rect(24, (int16_t)(y + 11), 2, 8,
                              cur ? UI_ON_ACC : UI_ACCENT_ALT);
            display_fill_rect(21, (int16_t)(y + 14), 8, 2,
                              cur ? UI_ON_ACC : UI_ACCENT_ALT);
        } else if (base && idx == 0) {
            display_draw_line(18, (int16_t)(y + 14), 26, (int16_t)(y + 8),
                              cur ? UI_ACC_HI : UI_MUTED);
            display_draw_line(18, (int16_t)(y + 14), 26, (int16_t)(y + 20),
                              cur ? UI_ACC_HI : UI_MUTED);
        } else if (dir) {
            display_fill_round_rect(16, (int16_t)(y + 9), 16, 12, 3,
                                    cur ? UI_ACC_HI : UI_ACC);
            display_fill_round_rect(16, (int16_t)(y + 6), 8, 5, 2,
                                    cur ? UI_ACC_HI : UI_ACC);
        } else {
            display_draw_round_rect(17, (int16_t)(y + 7), 12, 16, 3,
                                    cur ? UI_ACC_HI : UI_MUTED);
        }

        char name[40];
        fit_text(name, sizeof(name), newfold ? tr("New folder") : label,
                 DISPLAY_FONT_SMALL, 190);
        display_draw_text(40, (int16_t)(y + 5), name, DISPLAY_FONT_SMALL,
                          (cur || newfold) ? UI_FG : UI_FG, fill,
                          DISPLAY_DATUM_TL);
        if (!dir && !newfold) {
            char sb[12];
            fmt_size(size, sb, sizeof(sb));
            display_draw_text(UI_W - 16, (int16_t)(y + 8), sb,
                              DISPLAY_FONT_TINY, cur ? UI_ACC_HI : UI_MUTED,
                              fill, DISPLAY_DATUM_TR);
        }
    }

    char foot[48];
    snprintf(foot, sizeof(foot), "%d/%d  %u/%uK", s_count + base,
             s_count + base, (unsigned)(used / 1024), (unsigned)(tot / 1024));
    display_draw_text(UI_W / 2, UI_H - 10, foot, DISPLAY_FONT_TINY, UI_MUTED,
                      UI_BG, DISPLAY_DATUM_TC);
    if (s_files_mode == 0) {
        display_draw_text(UI_W / 2, UI_H - 21,
                          tr("turn: move   press: actions   hold: back"),
                          DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TC);
    } else {
        display_draw_text(UI_W / 2, UI_H - 21,
                          s_files_mode == 1 ? "pick a file to rename"
                                            : "pick a file to delete",
                          DISPLAY_FONT_TINY, UI_WARN, UI_BG,
                          DISPLAY_DATUM_TC);
    }
}

void files_open(int mode)
{
    s_files_mode = mode;
    s_cur = 0;
    s_top = 0;
    reload();
    s_hmi = HMI_FILES;
    s_nav_ms = now_ms();
    files_draw();
}

void files_redraw(void)
{
    files_draw();
}

static void set_dir(const char *d)
{
    snprintf(s_dir, sizeof(s_dir), "%s", d ? d : "");
    s_cur = 0;
    s_top = 0;
    reload();
}

void files_move(int d)
{
    int rows = list_rows();
    if (rows <= 0) {
        return;
    }
    s_cur = (s_cur + d + rows) % rows;
    /* 2.2.13: only move the 4-row window — no flash scan per encoder step */
    if (s_cur < s_top) {
        s_top = s_cur;
    }
    if (s_cur >= s_top + FILES_ROWS) {
        s_top = s_cur - FILES_ROWS + 1;
    }
    files_draw();
}

void files_back(void)
{
    if (s_files_mode != 0) {
        shell_return();
        return;
    }
    if (s_dir[0]) {
        char up[96];
        snprintf(up, sizeof(up), "%s", s_dir);
        char *slash = strrchr(up, '/');
        if (slash) {
            *slash = '\0';
        } else {
            up[0] = '\0';
        }
        set_dir(up);
        files_draw();
        return;
    }
    shell_return();
}

/* 이름 입력 키패드 열기 (새 폴더/이름 변경) */
void files_open_keypad(int kind)
{
    extern int s_kp_return;
    s_kp_return = s_hmi;
    s_pending_kind = kind;
    s_kp_mode = KP_MODE_FILE_NAME;
    memset(&s_kp, 0, sizeof(s_kp));
    s_kp.title = kind == 0 ? "NEW FOLDER" : "RENAME";
    s_kp.subtitle = s_dir;
    if (kind == 1 && s_pending[0]) {
        const char *bs = strrchr(s_pending, '/');
        bs = bs ? bs + 1 : s_pending;
        snprintf(s_kp.text, sizeof(s_kp.text), "%s", bs);
        s_kp.len = (int)strlen(s_kp.text);
    }
    s_hmi = HMI_KEYPAD;
    s_nav_ms = now_ms();
    ui_draw_keypad(&s_kp);
}

void files_apply_name(const char *name)
{
    char path[128];
    if (!name || !name[0]) {
        files_open(s_files_mode);
        return;
    }
    if (s_pending_kind == 0) {
        if (s_dir[0]) {
            snprintf(path, sizeof(path), "%s/%s", s_dir, name);
        } else {
            snprintf(path, sizeof(path), "%s", name);
        }
        if (!flashfs_mkdir(path)) {
            toast("MKDIR FAILED");
        }
        files_open(0);
    } else {
        if (s_dir[0]) {
            snprintf(path, sizeof(path), "%s/%s", s_dir, name);
        } else {
            snprintf(path, sizeof(path), "%s", name);
        }
        if (!flashfs_rename(s_pending, path)) {
            toast("RENAME FAILED");
        }
        files_open(0);
    }
}

static void confirm_draw(void)
{
    char msg[80];
    snprintf(msg, sizeof(msg), "%s", s_pending);
    ui_draw_confirm(tr("Delete"), msg, s_confirm_yes);
}

/* --------------------------------------------------- 항목 동작 시트
 * 파일/폴더를 누르면 컨텍스트 시트가 열린다:
 *   .lua    : Run / Language pack / Rename / Delete / Back
 *   .layout : Apply / Rename / Delete / Back
 *   .txt    : View / Rename / Delete / Back
 *   폴더    : Open / Rename / Delete / Back
 *   기타    : Rename / Delete / Back
 * 상단바는 시트 위에 고정되고, 닫으면 목록을 통째로 다시 그린다.
 */
enum {
    FA_RUN = 0, FA_LANG, FA_APPLY, FA_VIEW, FA_OPEN,
    FA_RENAME, FA_DELETE, FA_BACK
};

static char    s_act_path[128];
static char    s_act_title[48];
static char    s_act_sub[64];
static uint8_t s_act_ids[5];
static int     s_act_n;
static int     s_act_cur;

static void act_add(uint8_t id, const char *label)
{
    if (s_act_n < 5) {
        (void)label;
        s_act_ids[s_act_n++] = id;
    }
}

static const char *act_label(uint8_t id)
{
    switch (id) {
    case FA_RUN:    return "Run";
    case FA_LANG:   return "Language pack";
    case FA_APPLY:  return "Apply";
    case FA_VIEW:   return "View";
    case FA_OPEN:   return "Open";
    case FA_RENAME: return "Rename";
    case FA_DELETE: return "Delete";
    default:        return "Back";
    }
}

static void files_action_open_current(void)
{
    int base = s_dir[0] ? 1 : 0;
    path_of(s_cur, s_act_path, sizeof(s_act_path));
    const flashfs_entry_t *en = &s_list[s_cur - base];
    snprintf(s_act_title, sizeof(s_act_title), "%s", en->name);
    const char *basep = strrchr(s_act_path, '/');
    if (basep) {
        snprintf(s_act_sub, sizeof(s_act_sub), "/flash/%.*s",
                 (int)(basep - s_act_path), s_act_path);
    } else {
        snprintf(s_act_sub, sizeof(s_act_sub), "/flash");
    }
    s_act_n = 0;
    s_act_cur = 0;
    if (en->dir) {
        act_add(FA_OPEN, NULL);
        act_add(FA_RENAME, NULL);
        act_add(FA_DELETE, NULL);
        act_add(FA_BACK, NULL);
    } else if (entry_is_lua(en->name)) {
        act_add(FA_RUN, NULL);
        act_add(FA_LANG, NULL);
        act_add(FA_RENAME, NULL);
        act_add(FA_DELETE, NULL);
        act_add(FA_BACK, NULL);
    } else if (entry_is_layout(en->name)) {
        act_add(FA_APPLY, NULL);
        act_add(FA_RENAME, NULL);
        act_add(FA_DELETE, NULL);
        act_add(FA_BACK, NULL);
    } else if (entry_is_txt(en->name)) {
        act_add(FA_VIEW, NULL);
        act_add(FA_RENAME, NULL);
        act_add(FA_DELETE, NULL);
        act_add(FA_BACK, NULL);
    } else {
        act_add(FA_RENAME, NULL);
        act_add(FA_DELETE, NULL);
        act_add(FA_BACK, NULL);
    }
    s_hmi = HMI_FILES_ACTION;
    s_nav_ms = now_ms();
    files_action_draw();
}

void files_action_draw(void)
{
    display_fill_screen(UI_BG);

    int n = s_act_n > 0 ? s_act_n : 1;
    int h = 30 + n * 21 + 4;
    int y0 = (UI_H - h) / 2;
    if (y0 < 20) {
        y0 = 20;        /* 상단바(0..17)를 가리지 않는다 */
    }
    const int x = 34;
    const int w = 252;
    display_fill_round_rect(x, (int16_t)y0, w, (uint16_t)h, 16, UI_PANEL);
    display_draw_round_rect(x, (int16_t)y0, w, (uint16_t)h, 16, UI_LINE);

    char tb[44];
    fit_text(tb, sizeof(tb), s_act_title, DISPLAY_FONT_SMALL, w - 28);
    display_draw_text(UI_W / 2, (int16_t)(y0 + 3), tb, DISPLAY_FONT_SMALL,
                      UI_FG, UI_PANEL, DISPLAY_DATUM_TC);
    char sb[44];
    fit_text(sb, sizeof(sb), s_act_sub, DISPLAY_FONT_TINY, w - 28);
    display_draw_text(UI_W / 2, (int16_t)(y0 + 19), sb, DISPLAY_FONT_TINY,
                      UI_MUTED, UI_PANEL, DISPLAY_DATUM_TC);

    for (int i = 0; i < s_act_n; ++i) {
        int y = y0 + 32 + i * 21;
        bool on = (i == s_act_cur);
        uint16_t bg = on ? UI_ACC : UI_CELL;
        display_fill_round_rect(44, (int16_t)y, 232, 19, 9, bg);
        if (!on) {
            display_draw_round_rect(44, (int16_t)y, 232, 19, 9, UI_LINE);
        }
        const char *lb = act_label(s_act_ids[i]);
        char lbuf[24];
        fit_text(lbuf, sizeof(lbuf), tr(lb), DISPLAY_FONT_SMALL, 212);
        display_draw_text(UI_W / 2, (int16_t)(y + 1), lbuf, DISPLAY_FONT_SMALL,
                          on ? UI_ON_ACC : UI_FG, bg, DISPLAY_DATUM_TC);
    }

    display_draw_text(UI_W / 2, UI_H - 10,
                      "turn: select   press: ok   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    ui_topbar_draw(tr("Files"), s_act_sub);
}

void files_action_move(int d)
{
    if (s_act_n <= 0) {
        return;
    }
    s_act_cur = (s_act_cur + d + s_act_n) % s_act_n;
    files_action_draw();
}

void files_action_back(void)
{
    files_open(0);
}

void files_action_ok(void)
{
    if (s_act_n <= 0) {
        files_open(0);
        return;
    }
    uint8_t id = s_act_ids[s_act_cur];
    switch (id) {
    case FA_RUN:
        if (addons_run_path(s_act_path)) {
            s_hmi = HMI_LUA;
            display_fill_screen(UI_BG);
            display_flush();
            return;
        }
        toast(addons_last_error());
        files_open(0);
        return;
    case FA_LANG: {
        char code[8];
        if (lang_install_file(s_act_path, code, sizeof(code))) {
            char msg[24];
            snprintf(msg, sizeof(msg), "LANG %s", code);
            toast(msg);
        } else {
            toast(tr("Language pack failed"));
        }
        files_open(0);
        return;
    }
    case FA_APPLY:
        files_apply_layout(s_act_path);
        return;
    case FA_VIEW:
        files_view_open(s_act_path);
        return;
    case FA_OPEN:
        set_dir(s_act_path);
        files_open(0);
        return;
    case FA_RENAME: {
        const char *name = strrchr(s_act_path, '/');
        name = name ? name + 1 : s_act_path;
        snprintf(s_pending, sizeof(s_pending), "%s", s_act_path);
        (void)name;
        files_open_keypad(1);
        return;
    }
    case FA_DELETE:
        snprintf(s_pending, sizeof(s_pending), "%s", s_act_path);
        s_confirm_yes = false;
        s_hmi = HMI_FILES_CONFIRM;
        confirm_draw();
        return;
    case FA_BACK:
    default:
        files_open(0);
        return;
    }
}

void files_press(void)
{
    int base = s_dir[0] ? 1 : 0;
    int rows = list_rows();
    if (rows <= 0) {
        return;
    }
    if (s_cur >= rows) {
        s_cur = rows - 1;
    }
    if (s_files_mode == 2) {          /* (레거시) 삭제 모드 */
        if (base && s_cur == 0) {
            files_back();
            return;
        }
        if (idx_is_newfolder(s_cur)) {
            return;
        }
        char path[128];
        path_of(s_cur, path, sizeof(path));
        snprintf(s_pending, sizeof(s_pending), "%s", path);
        s_confirm_yes = false;
        s_hmi = HMI_FILES_CONFIRM;
        confirm_draw();
        return;
    }
    if (s_files_mode == 1) {          /* (레거시) 이름 변경 모드 */
        if (base && s_cur == 0) {
            files_back();
            return;
        }
        if (idx_is_newfolder(s_cur)) {
            return;
        }
        char path[128];
        path_of(s_cur, path, sizeof(path));
        snprintf(s_pending, sizeof(s_pending), "%s", path);
        const char *name = s_list[s_cur - base].name;
        snprintf(s_kp.text, sizeof(s_kp.text), "%s", name);
        files_open_keypad(1);
        return;
    }

    /* 목록 맨 아래: New folder (기존 키패드 방식 그대로) */
    if (idx_is_newfolder(s_cur)) {
        files_open_keypad(0);
        return;
    }
    /* ".." 행: 바로 상위 폴더로 */
    if (base && s_cur == 0) {
        files_back();
        return;
    }
    /* 파일/폴더: 실행·적용·열기 + 이름 변경 + 삭제 + 뒤로 시트 */
    files_action_open_current();
}

/* ------------------------------------------------------ .lua 선택 시트
 * 설치 과정 없이 세 가지만 둔다: 실행 / 언어팩 / 뒤로.
 */

static char s_lua_path[128];
static int  s_lua_cur;

static const char *const s_lua_opts[3] = {"Run", "Language pack", "Back"};

static void lua_sheet_draw(void)
{
    const char *base = strrchr(s_lua_path, '/');
    ui_draw_choice("LUA", base ? base + 1 : s_lua_path, s_lua_opts, 3,
                   s_lua_cur);
}

void files_lua_open(const char *path)
{
    snprintf(s_lua_path, sizeof(s_lua_path), "%s", path ? path : "");
    s_lua_cur = 0;
    s_hmi = HMI_FILES_LUA;
    s_nav_ms = now_ms();
    lua_sheet_draw();
}

void files_lua_move(int d)
{
    s_lua_cur = (s_lua_cur + d + 3) % 3;
    lua_sheet_draw();
}

void files_lua_ok(void)
{
    if (s_lua_cur == 0) {
        if (addons_run_path(s_lua_path)) {
            s_hmi = HMI_LUA;
            display_fill_screen(UI_BG);
            display_flush();
            return;
        }
        toast(addons_last_error());
        files_open(0);
        return;
    }
    if (s_lua_cur == 1) {
        char code[8];
        if (lang_install_file(s_lua_path, code, sizeof(code))) {
            char msg[24];
            snprintf(msg, sizeof(msg), "LANG %s", code);
            toast(msg);
        } else {
            toast(tr("Language pack failed"));
        }
        files_open(0);
        return;
    }
    files_open(0);
}

void files_lua_back(void)
{
    files_open(0);
}

void files_lua_redraw(void)
{
    lua_sheet_draw();
}

/* ------------------------------------------------------------ 텍스트 보기 */

#define VIEW_ROWS 7
#define VIEW_COLS 44
#define VIEW_MAX_LINES 128
static char s_view_buf[4096];
static char s_view_name[48];
static int  s_view_lines;
static int  s_view_page;
static uint16_t s_line_off[VIEW_MAX_LINES];
static uint8_t  s_line_len[VIEW_MAX_LINES];

static void view_layout(void)
{
    s_view_lines = 0;
    int n = (int)strlen(s_view_buf);
    int i = 0;
    /* 44자 단위로 나누되 UTF-8 문자 중간에서 자르지 않는다 */
    while (i < n && s_view_lines < VIEW_MAX_LINES) {
        int len = n - i;
        if (len > VIEW_COLS) {
            len = VIEW_COLS;
            /* 다음 바이트가 연속 바이트면 마지막 문자를 이전 줄로 넘긴다 */
            while (len > 1 &&
                   (((unsigned char)s_view_buf[i + len]) & 0xC0) == 0x80) {
                --len;
            }
        }
        for (int k = 0; k < len; ++k) {
            if (s_view_buf[i + k] == '\n' || s_view_buf[i + k] == '\r') {
                s_view_buf[i + k] = ' ';
            }
        }
        s_line_off[s_view_lines] = (uint16_t)i;
        s_line_len[s_view_lines] = (uint8_t)len;
        ++s_view_lines;
        i += len;
    }
}

void files_view_draw(void)
{
    display_fill_screen(UI_BG);
    ui_page_header(s_view_name, "/flash");
    int pages = (s_view_lines + VIEW_ROWS - 1) / VIEW_ROWS;
    if (pages < 1) {
        pages = 1;
    }
    for (int i = 0; i < VIEW_ROWS; ++i) {
        int ln = s_view_page * VIEW_ROWS + i;
        if (ln >= s_view_lines) {
            break;
        }
        int y = 24 + i * 20;
        char buf[VIEW_COLS + 1];
        int len = s_line_len[ln];
        int room = (int)strlen(s_view_buf) - (int)s_line_off[ln];
        if (len > room) {
            len = room;             /* 마지막 청크: 남은 바이트까지만 */
        }
        if (len < 0) {
            len = 0;
        }
        memcpy(buf, s_view_buf + s_line_off[ln], (size_t)len);
        buf[len] = '\0';
        char *nl = strchr(buf, '\0');
        (void)nl;
        display_draw_text(8, (int16_t)y, buf, DISPLAY_FONT_TINY, UI_FG, UI_BG,
                          DISPLAY_DATUM_TL);
    }
    char foot[24];
    snprintf(foot, sizeof(foot), "%d/%d", s_view_page + 1, pages);
    display_draw_text(UI_W - 8, UI_H - 10, foot, DISPLAY_FONT_TINY, UI_ACC_HI,
                      UI_BG, DISPLAY_DATUM_TR);
    display_draw_text(8, UI_H - 10, "turn: page   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
}

void files_view_open(const char *path)
{
    s_view_buf[0] = '\0';
    size_t len = 0;
    if (!flashfs_read_file(path, s_view_buf, sizeof(s_view_buf), &len)) {
        toast("READ FAILED");
        files_draw();
        return;
    }
    const char *base = strrchr(path, '/');
    snprintf(s_view_name, sizeof(s_view_name), "%s", base ? base + 1 : path);
    s_view_page = 0;
    view_layout();
    s_hmi = HMI_FILES_VIEW;
    s_nav_ms = now_ms();
    files_view_draw();
}

void files_view_move(int d)
{
    int pages = (s_view_lines + VIEW_ROWS - 1) / VIEW_ROWS;
    if (pages < 1) {
        return;
    }
    s_view_page = (s_view_page + d + pages) % pages;
    files_view_draw();
}

void files_view_back(void)
{
    files_open(0);
}

void files_confirm_move(int d)
{
    s_confirm_yes = (d > 0);
    confirm_draw();
}

void files_confirm_ok(void)
{
    if (s_confirm_yes) {
        if (!flashfs_remove(s_pending)) {
            toast("DELETE FAILED");
        }
    }
    files_open(0);
}
