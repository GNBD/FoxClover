/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * 실행형(add-on app) Lua 애드온.
 *
 *   -- @name <label>
 *   -- @wifi            네트워크가 필요하면 선언 (독점 모드에서 Wi-Fi 허용)
 *   -- @hold            (2.2.12) 길게 누름을 종료 대신 "long" 입력으로 전달.
 *                       선언한 애드온은 직접 종료(mr.exit())를 구현해야 한다.
 *                       선언하지 않으면(기본) 길게 누름 = 즉시 종료(레거시).
 *
 * 설치 과정은 없다. /flash 어디에 있든 .lua 파일을 Files 화면에서 고르면
 * 그 자리에서 실행되고, 끝나면(또는 길게 눌러 나가면) 메인 라디오로 돌아온다.
 *
 * 평소 메모리 사용은 0 이다. Lua VM, 스크립트 버퍼는 실행할 때만 PSRAM 에서
 * 할당하고, 애드온 태스크 스택은 내부 RAM 에서 잡는다(PSRAM 스택은 플래시를
 * 읽는 호출과 함께 쓸 수 없다). 종료 시 전부 해제한다.
 *
 * Unknown sources OF F 는 펌웨어에 들어 있는 예제만 실행한다
 * ( /flash/addons/.trust 의 CRC 목록으로 판별 ).
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "addon_catalog.h"
#include "addons_prefs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 스크립트는 PSRAM 에 올리므로 크게 잡아도 내부 RAM 을 쓰지 않는다.
   FoxClover 2.2.2: raised 64 KiB -> 128 KiB.
   FoxClover 2.2.10: raised 128 KiB -> 512 KiB (allocated by actual file size). */
#define ADDON_SCRIPT_MAX (512 * 1024)

/* input codes shared with the Lua poll_input() */
enum {
    ADDON_IN_LEFT = -1,
    ADDON_IN_RIGHT = 1,
    ADDON_IN_CLICK = 2,
    ADDON_IN_LONG = 3,
};

void addons_init(void);

bool addons_unknown_sources(void);
void addons_set_unknown_sources(bool on);
bool addons_root(void);
void addons_set_root(bool on);

/* 헤더만 읽어 네트워크 필요 여부(-- @wifi)를 돌려준다. */
bool addons_wants_wifi(const char *path);
/* 헤더만 읽어 -- @hold 선언 여부를 돌려준다 (2.2.12). */
bool addons_wants_hold(const char *path);
/* 펌웨어 예제(.trust CRC 목록)인지 검사. */
bool addons_is_trusted(const char *path);

/* Files 화면에서 .lua 를 실행. 실패하면 addons_last_error() 참고. */
bool addons_run_path(const char *path);
bool addons_app_active(void);
bool addons_capture_input(void);
void addons_input(int code);
bool addons_take_input(int *code);
bool addons_wait_input(int *code, uint32_t timeout_ms);
void addons_request_exit(void);
bool addons_exit_requested(void);
bool addons_take_done(void);

/* 독점 모드: 애드온이 도는 동안 다른 기능/백그라운드 작업을 멈춘다. */
void addons_restore_system(void);
/* 2.2.1: 애드온 입력 링 비우기 */
void addons_clear_input(void);
void addons_loading_screen(const char *msg);
void addons_stop_all(void);
const char *addons_last_error(void);
bool addons_take_error(char *out, size_t n);

/* mr.toast: 화면 아래 알약 (애드온 앱 전용) */
void addons_toast(const char *msg);

/* FoxClover 2.2.3 — Get Add-ons (native C only; Lua stays read-only).
   Catalog struct lives in PSRAM (addons_catalog_alloc/free). */
addon_catalog_t *addons_catalog_alloc(void);
void addons_catalog_free(addon_catalog_t *c);
/* Whitelisted catalog fetch + parse. Returns item count (>0) or -1 (c->err). */
int addons_catalog_refresh(addon_catalog_t *c);
/* Download one validated catalog entry, verify size + SHA-256, install it
   atomically in /flash/addons and register its CRC in the trust list.
   Never runs the script. Returns 0 on success, -1 with err filled. */
int addons_catalog_install(const addon_remote_item_t *it, char *err,
                           size_t n);
/* True when /flash/addons/<file> exists. */
bool addons_catalog_installed(const char *file);
/* Releases the temporary Wi-Fi STA that the downloader brought up (if any). */
void addons_catalog_end(void);

/* ---- FoxClover 2.2.13: boot auto-run (.autorun) + pins (.pins) ---- */
/* Reads /flash/addons/.autorun. Returns true with the valid .lua name in out
   (empty/invalid/missing file -> false). */
bool addons_autorun_get(char *out, size_t n);
/* Saves (or clears when name is NULL/"") the single boot auto-run add-on. */
bool addons_autorun_set(const char *name);
void addons_autorun_clear(void);
/* Loaded pin list (PSRAM, lazy). Never NULL after the first call. */
const addons_pins_t *addons_pins_get(void);
bool addons_pin_is(const char *name);
/* Toggles a pin, saves .pins and returns the new pinned state. */
bool addons_pin_toggle(const char *name);
bool addons_pins_rename_entry(const char *old_name, const char *new_name);
bool addons_pins_remove_entry(const char *name);
/* Runs the saved auto-run add-on once at boot after splash/radio/setup.
   Skips this boot only (setting kept) on an abnormal reset / coredump or
   after the boot RECOVERY menu's CONTINUE BOOT. */
bool addons_boot_autorun(bool abnormal_reset, bool recovery_continue);
/* Keep /flash/addons/.trust in sync with Rename / Delete. */
bool addons_trust_rename(const char *old_name, const char *new_name);
bool addons_trust_remove(const char *name);
/* Rename / remove the per-add-on store file addons/.data/<stem>.kv. */
void addons_store_rename(const char *old_name, const char *new_name);
void addons_store_remove(const char *name);

#ifdef __cplusplus
}
#endif
