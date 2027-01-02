/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * The `mr` module for Lua add-ons (docs/lua-api.md).
 *
 * Permissions belong to the running script, not to the call site: a state
 * created for an app or a background service carries one mr_ctx_t with the
 * Root bit snapshot, and every API checks it before touching hardware or
 * files outside /flash/addons.
 *
 * No API exposes eFuse, Secure Boot or flash encryption - they are not
 * reachable from Lua at all.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <strings.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_rom_sys.h"
#include "esp_adc/adc_oneshot.h"
#include "driver/gpio.h"

#include "lauxlib.h"
#include "lualib.h"

#include "si4732.h"
#include "si4732_patch.h"
#include "band.h"
#include "display.h"
#include "ui.h"
#include "ui_tokens.h"
#include "app.h"
#include "audio.h"
#include "hmi.h"
#include "storage.h"
#include "flashfs.h"
#include "lang.h"
#include "addons.h"
#include "wifi.h"
#include "audio_stream.h"
#include "addon_web.h"
#include "rf_tone.h"
#include "mic_input.h"
#include "eibi.h"
#include "hmi.h"
#include "solar.h"
#include "weather.h"
#include "adc_theory.h"
#include "addon_store.h"
#include "lua_mr.h"

#define LUA_MEM_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define LUA_MAX_INSTRUCTIONS 8000000
/* Lua VM 힙 상한 (PSRAM). 넘으면 Lua 메모리 오류로 pcall 이 잡고 라디오로 복귀.
   내부 RAM 으로의 폴백은 하지 않는다 — 라디오 코어 메모리를 지키기 위해. */
#define LUA_MEM_LIMIT (2048u * 1024u)
static size_t s_lua_mem_used;

typedef struct {
    bool app;
    bool root;
    char file[64];
    int  budget;
    /* 2.2.5: per-add-on key/value store (PSRAM, lazily loaded; flushed to
       /flash/addons/.data/<stem>.kv once on close when dirty). */
    char    *store;
    uint16_t store_len;
    uint16_t store_pad;
    bool     store_dirty;
} mr_ctx_t;

static char s_err[160];
static bool s_exec_exited;   /* 2.2.3: top-level E_EXIT / mr.exit() seen */
static lua_State *s_L;
static mr_ctx_t *s_ctx;

static void *psram_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    (void)ud;
    /* Lua 5.4 allocator contract: when ptr == NULL, osize is a type tag
       (LUA_TSTRING, ...), NOT a block size. Only a non-NULL block has an
       accounted size of osize. Counting the tag as freed bytes under-counted
       live usage and let actual PSRAM drift past the 1 MiB cap (2.2.2). */
    size_t old = (ptr != NULL) ? osize : 0;

    if (nsize == 0) {
        if (ptr != NULL) {
            heap_caps_free(ptr);
        }
        s_lua_mem_used = (s_lua_mem_used >= old) ? (s_lua_mem_used - old) : 0;
        return NULL;
    }

    size_t base = (s_lua_mem_used >= old) ? (s_lua_mem_used - old) : 0;
    /* Reject before touching the heap; guard against overflow in base+nsize */
    if (nsize > LUA_MEM_LIMIT || base > LUA_MEM_LIMIT - nsize) {
        return NULL;    /* E_MEM 을 lua_pcall 이 오류로 돌려준다 */
    }
    void *p = heap_caps_realloc(ptr, nsize, LUA_MEM_CAPS);
    if (!p) {
        /* realloc failed: the old block (if any) is still alive and still
           counted — leave the counter unchanged. */
        return NULL;
    }
    s_lua_mem_used = base + nsize;
    return p;
}

static mr_ctx_t *ctx(lua_State *L)
{
    return *(mr_ctx_t **)lua_getextraspace(L);
}

static void hook_count(lua_State *L, lua_Debug *ar)
{
    (void)ar;
    mr_ctx_t *c = ctx(L);
    if (addons_exit_requested()) {
        luaL_error(L, "E_EXIT");
    }
    if (c && --c->budget <= 0) {
        luaL_error(L, "E_BUDGET: instruction budget exceeded");
    }
}

static void reset_budget(lua_State *L)
{
    mr_ctx_t *c = ctx(L);
    if (c) {
        c->budget = LUA_MAX_INSTRUCTIONS;
    }
}

const char *mr_lua_error(void)
{
    return s_err;
}

/* ------------------------------------------------------------ 권한 */

static int deny_root(lua_State *L, const char *api)
{
    addons_toast(tr("Root required"));
    snprintf(s_err, sizeof(s_err), "root required: %s", api);
    lua_pushnil(L);
    lua_pushstring(L, s_err);
    return 2;
}

static int deny_app(lua_State *L)
{
    lua_pushnil(L);
    lua_pushstring(L, "app only");
    return 2;
}

/* 애드온은 /flash 읽기 전용이다 (샌드박스 규칙). 데이터를 저장하는 곳은
   2.2.5에 추가된 애드온별 격리 저장소 mr.store_get/store_set 뿐이고,
   그 파일은 addons/.data/<파일명>.kv 하나로 제한된다. */
static int deny_ro(lua_State *L)
{
    lua_pushnil(L);
    lua_pushstring(L, "read-only add-on");
    return 2;
}

/* ------------------------------------------------------------- 라디오 */

static int l_get_freq(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)s_ui.freq_hz);
    return 1;
}

static int l_set_freq(lua_State *L)
{
    lua_Integer hz = luaL_checkinteger(L, 1);
    /* The ceiling only rejects values no band can reach: the current band
       still decides where the dial lands, so FM broadcast (64-108 MHz) and
       the VHF air band go through band_clamp_freq like every other screen. */
    if (hz < 0 || hz > 200000000) {
        return luaL_error(L, "E_ARG: bad frequency");
    }
    s_ui.freq_hz = band_clamp_freq(s_ui.band_idx, (uint32_t)hz);
    radio_tune();
    addon_rsq_invalidate();      /* 2.2.1: 새 주파수에서 바로 RSQ 를 읽도록 */
    s_freq_dirty = true;
    mark_change();
    s_ui.preset_slot = preset_index_for_freq(s_ui.freq_hz, s_ui.band_idx);
    lua_pushinteger(L, (lua_Integer)s_ui.freq_hz);
    return 1;
}

static int l_get_band(lua_State *L)
{
    lua_pushinteger(L, s_ui.band_idx);
    lua_pushstring(L, band_table[s_ui.band_idx].name);
    return 2;
}

static int l_get_band_name(lua_State *L)
{
    lua_pushstring(L, band_table[s_ui.band_idx].name);
    return 1;
}

static int l_set_band(lua_State *L)
{
    int idx = (int)luaL_checkinteger(L, 1);
    if (idx < 0 || (size_t)idx >= band_count) {
        return luaL_error(L, "E_ARG: band index");
    }
    set_band(idx);
    addon_rsq_invalidate();
    lua_pushinteger(L, s_ui.band_idx);
    lua_pushstring(L, band_table[s_ui.band_idx].name);
    return 2;
}

static const char *mode_name(radio_mode_t m)
{
    switch (m) {
    case RADIO_MODE_FM:  return "FM";
    case RADIO_MODE_AM:  return "AM";
    case RADIO_MODE_LSB: return "LSB";
    default:             return "USB";
    }
}

static int l_get_mode(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)((int)s_ui.mode - (int)RADIO_MODE_AM));
    lua_pushstring(L, mode_name(s_ui.mode));
    return 2;
}

static int l_set_mode(lua_State *L)
{
    int idx;
    if (lua_isstring(L, 1)) {
        const char *m = lua_tostring(L, 1);
        if (strcasecmp(m, "FM") == 0) {
            idx = 0;
        } else if (strcasecmp(m, "AM") == 0) {
            idx = 1;
        } else if (strcasecmp(m, "LSB") == 0) {
            idx = 2;
        } else if (strcasecmp(m, "USB") == 0) {
            idx = 3;
        } else {
            return luaL_error(L, "E_ARG: mode name");
        }
    } else {
        idx = (int)luaL_checkinteger(L, 1);
    }
    if (idx < 0 || idx > 3) {
        return luaL_error(L, "E_ARG: mode index");
    }
    radio_mode_t m = (idx == 0) ? RADIO_MODE_FM
                                : (radio_mode_t)((int)RADIO_MODE_AM + (idx - 1));
    if (band_table[s_ui.band_idx].default_mode == RADIO_MODE_FM) {
        m = RADIO_MODE_FM;
    }
    s_ui.mode = m;
    sync_step();
    apply_step_snap();
    radio_ensure_mode();
    radio_tune();
    addon_rsq_invalidate();
    mark_change();
    lua_pushinteger(L, (lua_Integer)((int)s_ui.mode - (int)RADIO_MODE_AM));
    lua_pushstring(L, mode_name(s_ui.mode));
    return 2;
}

static int l_get_vol(lua_State *L)
{
    lua_pushinteger(L, audio_get_volume());
    return 1;
}

static int l_set_vol(lua_State *L)
{
    int v = (int)luaL_checkinteger(L, 1);
    if (v < 0) { v = 0; }
    if (v > 63) { v = 63; }
    s_ui.volume = (uint8_t)v;
    radio_set_volume();
    mark_change();
    lua_pushinteger(L, v);
    return 1;
}

/* 2.2.1: 라이브 RSQ. 실행형 애드온 문맥이면 20 ms 캐시를 거쳐 칩에서
   직접 읽는다 (기존 스크립트도 자동으로 실시간 값). */
static bool addon_live_rsq(lua_State *L, si4732_rsq_t *r)
{
    mr_ctx_t *c = ctx(L);
    if (c && c->app) {
        return addon_rsq_refresh(r);
    }
    return false;
}

static int l_get_rssi(lua_State *L)
{
    si4732_rsq_t r;
    if (addon_live_rsq(L, &r)) {
        lua_pushinteger(L, r.rssi);
        return 1;
    }
    lua_pushinteger(L, s_ui.have_rsq ? s_ui.rsq.rssi : 0);
    return 1;
}

static int l_get_snr(lua_State *L)
{
    si4732_rsq_t r;
    if (addon_live_rsq(L, &r)) {
        lua_pushinteger(L, r.snr);
        return 1;
    }
    lua_pushinteger(L, s_ui.have_rsq ? s_ui.rsq.snr : 0);
    return 1;
}

/* mr.read_rsq() -> { rssi=int, snr=int, valid=bool, freq_hz=int } (1 회 I2C) */
static int l_read_rsq(lua_State *L)
{
    si4732_rsq_t r;
    bool ok = addon_live_rsq(L, &r);
    lua_newtable(L);
    lua_pushinteger(L, ok ? r.rssi : 0);
    lua_setfield(L, -2, "rssi");
    lua_pushinteger(L, ok ? r.snr : 0);
    lua_setfield(L, -2, "snr");
    lua_pushboolean(L, ok && r.valid);
    lua_setfield(L, -2, "valid");
    lua_pushinteger(L, (lua_Integer)s_ui.freq_hz);
    lua_setfield(L, -2, "freq_hz");
    return 1;
}

/* mr.get_eibi() -> { name, country, site, lang, target } | nil.
   클럭 미설정 / DB 없음 / 현재 주파수·모드에 맞는 레코드 없음이면 nil. */
static int l_get_eibi(lua_State *L)
{
    if (!eibi_available() || s_ui.mode == RADIO_MODE_FM ||
        s_ui.freq_hz < 1000u) {
        lua_pushnil(L);
        return 1;
    }
    int64_t utc = eibi_utc_now();
    if (utc <= 0) {
        lua_pushnil(L);
        return 1;
    }
    uint16_t khz = (uint16_t)(s_ui.freq_hz / 1000u);
    eibi_entry_t ent[4];
    memset(ent, 0, sizeof(ent));
    int n = eibi_lookup_entries(khz, utc, ent, 4);
    if (n <= 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushstring(L, ent[0].station);
    lua_setfield(L, -2, "name");
    lua_pushstring(L, ent[0].itu);
    lua_setfield(L, -2, "country");
    lua_pushstring(L, ent[0].site);
    lua_setfield(L, -2, "site");
    lua_pushstring(L, ent[0].lang);
    lua_setfield(L, -2, "lang");
    lua_pushstring(L, ent[0].target);
    lua_setfield(L, -2, "target");
    return 1;
}

/* mr.get_time() -> { set, hour, min, sec, year, mon, day, wday,
                     utc_hour, utc_min, utc_sec, epoch }.
   시계가 맞춰지지 않았으면 set=false 와 0 값들 (크래시 없음). */
static int l_get_time(lua_State *L)
{
    bool set = s_clock_set;
    int64_t utc = 0, local = 0;
    if (set) {
        utc = clock_utc_now();
        local = utc + (int64_t)s_utc_min * 60;
    }
    int64_t dday = local / 86400;
    int64_t drem = local % 86400;
    if (drem < 0) {
        drem += 86400;
        dday -= 1;
    }
    int yy = 0, mo = 0, dd = 0;
    if (set) {
        civil_from_days(dday, &yy, &mo, &dd);
    }
    int wday = (int)((dday + 4) % 7);   /* 0 = 일요일 (1970-01-01 = 목요일) */
    if (wday < 0) {
        wday += 7;
    }
    int64_t urem = utc % 86400;
    if (urem < 0) {
        urem += 86400;
    }
    lua_newtable(L);
    lua_pushboolean(L, set);
    lua_setfield(L, -2, "set");
    lua_pushinteger(L, set ? (lua_Integer)(drem / 3600) : 0);
    lua_setfield(L, -2, "hour");
    lua_pushinteger(L, set ? (lua_Integer)((drem / 60) % 60) : 0);
    lua_setfield(L, -2, "min");
    lua_pushinteger(L, set ? (lua_Integer)(drem % 60) : 0);
    lua_setfield(L, -2, "sec");
    lua_pushinteger(L, set ? yy : 0);
    lua_setfield(L, -2, "year");
    lua_pushinteger(L, set ? mo : 0);
    lua_setfield(L, -2, "mon");
    lua_pushinteger(L, set ? dd : 0);
    lua_setfield(L, -2, "day");
    lua_pushinteger(L, set ? wday : 0);
    lua_setfield(L, -2, "wday");
    lua_pushinteger(L, set ? (lua_Integer)(urem / 3600) : 0);
    lua_setfield(L, -2, "utc_hour");
    lua_pushinteger(L, set ? (lua_Integer)((urem / 60) % 60) : 0);
    lua_setfield(L, -2, "utc_min");
    lua_pushinteger(L, set ? (lua_Integer)(urem % 60) : 0);
    lua_setfield(L, -2, "utc_sec");
    lua_pushinteger(L, set ? (lua_Integer)utc : 0);
    lua_setfield(L, -2, "epoch");
    return 1;
}

static int l_seek(lua_State *L)
{
    bool up = lua_toboolean(L, 1) != 0;
    if (!seek_start(up)) {
        lua_pushnil(L);
        lua_pushstring(L, "seek busy");
        return 2;
    }
    lua_pushinteger(L, (lua_Integer)s_ui.freq_hz);
    return 1;
}

static int l_get_step(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)eff_step_hz());
    return 1;
}

static int l_set_step(lua_State *L)
{
    int v = (int)luaL_checkinteger(L, 1);
    int slot = mode_slot(s_ui.mode);
    int n = step_count(slot);
    int idx = -1;
    for (int i = 0; i < n; ++i) {
        if ((int)step_at(slot, i) == v) {
            idx = i;
        }
    }
    if (idx < 0 && v >= 0 && v < n) {
        idx = v;
    }
    if (idx < 0) {
        return luaL_error(L, "E_ARG: step");
    }
    set_step_idx_cur(idx);
    sync_step();
    apply_step_snap();
    radio_tune();
    mark_change();
    lua_pushinteger(L, (lua_Integer)eff_step_hz());
    return 1;
}

static int l_get_bw(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)s_bw[mode_slot(s_ui.mode)]);
    return 1;
}

static int l_set_bw(lua_State *L)
{
    int idx = (int)luaL_checkinteger(L, 1);
    if (idx < 0 || idx > bw_max()) {
        return luaL_error(L, "E_ARG: bandwidth");
    }
    s_bw[mode_slot(s_ui.mode)] = (uint8_t)idx;
    bw_apply();
    sync_step();
    mark_change();
    lua_pushinteger(L, idx);
    return 1;
}

static int l_get_bfo(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)s_bfo);
    return 1;
}

static int l_set_bfo(lua_State *L)
{
    int hz = (int)luaL_checkinteger(L, 1);
    if (hz < -BFO_MAX_HZ) { hz = -BFO_MAX_HZ; }
    if (hz > BFO_MAX_HZ) { hz = BFO_MAX_HZ; }
    s_bfo = hz;
    if (band_is_ssb(s_ui.mode)) {
        si4732_set_bfo(&s_radio, radio_bfo_value());
    }
    sync_step();
    mark_change();
    lua_pushinteger(L, hz);
    return 1;
}

static int l_scan_ats(lua_State *L)
{
    if (!s_radio_ok || s_ui.mode != RADIO_MODE_FM) {
        lua_pushnil(L);
        lua_pushstring(L, "FM only");
        return 2;
    }
    ats_start();
    uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
    while (s_ats != ATS_IDLE && s_ats != ATS_DONE) {
        vTaskDelay(pdMS_TO_TICKS(50));
        if ((uint32_t)(esp_timer_get_time() / 1000) - t0 >
            (uint32_t)SEEK_TIMEOUT + 20000u) {
            ats_cancel();
            lua_pushnil(L);
            lua_pushstring(L, "timeout");
            return 2;
        }
        if (addons_exit_requested()) {
            ats_cancel();
            return luaL_error(L, "E_EXIT");
        }
    }
    lua_pushinteger(L, s_ats_list.count);
    return 1;
}

/* 2.2.1 수정: 예전 l_get_mute 는 !s_squelch_muted 를 돌려줘 극성이 반대였고
   (뮤트 중이 아니면 true = '소리 켜짐'), l_set_mute 가 건 하드 뮤트는 전혀
   보지 않았다. 이제 칩의 RX_HARD_MUTE 실제 값(true = 음소거)을 읽는다. */
static int l_get_mute(lua_State *L)
{
    lua_pushboolean(L, radio_mute_is_muted());
    return 1;
}

static int l_set_mute(lua_State *L)
{
    bool on = lua_toboolean(L, 1) != 0;
    if (s_radio_ok) {
        radio_set_mute(on);
    }
    lua_pushboolean(L, on);
    return 1;
}

static int l_get_agc(lua_State *L)
{
    lua_pushinteger(L, s_agc_idx);
    return 1;
}

static int l_set_agc(lua_State *L)
{
    int v = (int)luaL_checkinteger(L, 1);
    if (v < -1 || v > agc_max_idx()) {
        return luaL_error(L, "E_ARG: agc");
    }
    s_agc_idx = (int8_t)v;
    agc_apply();
    mark_change();
    lua_pushinteger(L, v);
    return 1;
}

static int l_get_avc(lua_State *L)
{
    lua_pushinteger(L, s_avc);
    return 1;
}

static int l_set_avc(lua_State *L)
{
    int v = (int)luaL_checkinteger(L, 1);
    if (v < 12) { v = 12; }
    if (v > 90) { v = 90; }
    s_avc = (uint8_t)v;
    dsp_apply();
    mark_change();
    lua_pushinteger(L, v);
    return 1;
}

static int l_get_softmute(lua_State *L)
{
    lua_pushinteger(L, s_softmute);
    return 1;
}

static int l_set_softmute(lua_State *L)
{
    int v = (int)luaL_checkinteger(L, 1);
    if (v < 0) { v = 0; }
    if (v > 63) { v = 63; }
    s_softmute = (uint8_t)v;
    dsp_apply();
    mark_change();
    lua_pushinteger(L, v);
    return 1;
}

static int l_get_deemph(lua_State *L)
{
    lua_pushinteger(L, s_deemph_75 ? 75 : 50);
    return 1;
}

static int l_set_deemph(lua_State *L)
{
    bool on;
    if (lua_isboolean(L, 1)) {
        on = lua_toboolean(L, 1) != 0;
    } else {
        int v = (int)luaL_checkinteger(L, 1);
        on = (v != 50);
    }
    s_deemph_75 = on;
    si4732_set_deemphasis(&s_radio, on);
    mark_change();
    lua_pushinteger(L, on ? 75 : 50);
    return 1;
}

static int l_get_stereo(lua_State *L)
{
    lua_pushboolean(L, !s_stereo_force);
    return 1;
}

static int l_set_stereo(lua_State *L)
{
    bool on = lua_toboolean(L, 1) != 0;
    s_stereo_force = !on;
    si4732_set_stereo(&s_radio, s_stereo_force);
    mark_change();
    lua_pushboolean(L, on);
    return 1;
}

static int l_get_rds(lua_State *L)
{
    if (s_ui.mode != RADIO_MODE_FM || !s_rds.ps_valid) {
        lua_pushnil(L);
        lua_pushnil(L);
        return 2;
    }
    lua_pushstring(L, s_rds.ps);
    lua_pushstring(L, s_rds.rt_valid ? s_rds.rt : "");
    return 2;
}

static int l_get_batt(lua_State *L)
{
    if (!s_ui.have_battery && !s_batt.millivolt) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, s_batt.millivolt);
    lua_pushinteger(L, s_batt.percent);
    return 2;
}

/* --------------------------------------------------------------- 프리셋 */

static int l_preset_count(lua_State *L)
{
    int used = 0;
    for (int i = 0; i < STORAGE_PRESET_SLOTS; ++i) {
        if (s_presets.slot[i].freq_hz) {
            ++used;
        }
    }
    lua_pushinteger(L, STORAGE_PRESET_SLOTS);
    lua_pushinteger(L, used);
    return 2;
}

static int l_preset_get(lua_State *L)
{
    int i = (int)luaL_checkinteger(L, 1) - 1;
    if (i < 0 || i >= STORAGE_PRESET_SLOTS || !s_presets.slot[i].freq_hz) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushinteger(L, s_presets.slot[i].freq_hz);
    lua_setfield(L, -2, "hz");
    lua_pushinteger(L, s_presets.slot[i].band);
    lua_setfield(L, -2, "band");
    lua_pushinteger(L, s_presets.slot[i].mode);
    lua_setfield(L, -2, "mode");
    lua_pushstring(L, preset_name_at(i));
    lua_setfield(L, -2, "name");
    return 1;
}

static int l_preset_save(lua_State *L)
{
    int i = (int)luaL_checkinteger(L, 1) - 1;
    if (i < 0 || i >= STORAGE_PRESET_SLOTS) {
        return luaL_error(L, "E_ARG: slot");
    }
    s_presets.slot[i].freq_hz = s_ui.freq_hz;
    s_presets.slot[i].band = (uint8_t)s_ui.band_idx;
    s_presets.slot[i].mode = (uint8_t)s_ui.mode;
    if (s_presets.count < i + 1) {
        s_presets.count = (uint8_t)(i + 1);
    }
    if (lua_isstring(L, 2)) {
        snprintf(s_pnames.name[i], STORAGE_NAME_LEN, "%s", lua_tostring(L, 2));
        storage_save_names(&s_pnames);
    }
    storage_save_presets(&s_presets);
    mark_change_force();        /* 2.2.2: explicit save inside an add-on */
    lua_pushboolean(L, true);
    return 1;
}

static int l_preset_recall(lua_State *L)
{
    int i = (int)luaL_checkinteger(L, 1) - 1;
    if (i < 0 || i >= STORAGE_PRESET_SLOTS || !s_presets.slot[i].freq_hz) {
        lua_pushnil(L);
        return 1;
    }
    if (s_presets.slot[i].band != s_ui.band_idx) {
        s_ui.band_idx = s_presets.slot[i].band;
    }
    s_ui.freq_hz = s_presets.slot[i].freq_hz;
    s_ui.mode = (radio_mode_t)s_presets.slot[i].mode;
    sync_step();
    apply_step_snap();
    radio_apply();
    addon_rsq_invalidate();
    mark_change();
    lua_pushinteger(L, (lua_Integer)s_ui.freq_hz);
    return 1;
}

/* ------------------------------------------------------------- SI4732 */

static int l_si_get_prop(lua_State *L)
{
    int prop = (int)luaL_checkinteger(L, 1);
    uint16_t v = 0;
    if (!s_radio_ok) {
        lua_pushnil(L);
        return 1;
    }
    if (si4732_get_property(&s_radio, (uint16_t)prop, &v) != ESP_OK) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushinteger(L, v);
    return 1;
}

static int l_si_set_prop(lua_State *L)
{
    int prop = (int)luaL_checkinteger(L, 1);
    int val = (int)luaL_checkinteger(L, 2);
    if (!ctx(L)->root) {
        return deny_root(L, "si_set_prop");
    }
    if (prop < 0 || prop > 0xFFFF || val < 0 || val > 0xFFFF) {
        return luaL_error(L, "E_ARG: property");
    }
    if (!s_radio_ok) {
        lua_pushboolean(L, false);
        return 1;
    }
    lua_pushboolean(L, si4732_set_property(&s_radio, (uint16_t)prop,
                                           (uint16_t)val) == ESP_OK);
    return 1;
}

/* ------------------------------------------------------------- 표시 */

static int color_arg(lua_State *L, int idx, uint16_t fallback)
{
    if (lua_isnil(L, idx) || !lua_isnumber(L, idx)) {
        return fallback;
    }
    return (uint16_t)lua_tointeger(L, idx);
}

static int l_clear(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    display_fill_screen((uint16_t)color_arg(L, 1, UI_BG));
    return 0;
}

static int l_rect(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int x = (int)luaL_checkinteger(L, 1);
    int y = (int)luaL_checkinteger(L, 2);
    int w = (int)luaL_checkinteger(L, 3);
    int h = (int)luaL_checkinteger(L, 4);
    uint16_t col = (uint16_t)color_arg(L, 5, UI_PANEL);
    int r = lua_isnumber(L, 6) ? (int)lua_tointeger(L, 6) : 0;
    if (r > 0) {
        display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w,
                                (uint16_t)h, (uint16_t)r, col);
    } else {
        display_fill_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h, col);
    }
    return 0;
}

static int l_text(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int x = (int)luaL_checkinteger(L, 1);
    int y = (int)luaL_checkinteger(L, 2);
    const char *s = luaL_checkstring(L, 3);
    uint16_t col = (uint16_t)color_arg(L, 4, UI_FG);
    int sz = lua_isnumber(L, 5) ? (int)lua_tointeger(L, 5) : 15;
    /* 선택형 6번째 인자 bg: 카드/커스텀 배경 위에도 깔끔한 글자를 그린다.
       5인자 호출은 그대로 UI_BG (= 100% 하위 호환). */
    uint16_t bg = (uint16_t)color_arg(L, 6, UI_BG);
    display_font_t f = (sz <= 8) ? DISPLAY_FONT_TINY
                     : (sz >= 26) ? DISPLAY_FONT_LARGE
                     : DISPLAY_FONT_SMALL;
    display_draw_text((int16_t)x, (int16_t)y, s, f, col, bg,
                      DISPLAY_DATUM_TL);
    return 0;
}

static int l_line(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int x1 = (int)luaL_checkinteger(L, 1);
    int y1 = (int)luaL_checkinteger(L, 2);
    int x2 = (int)luaL_checkinteger(L, 3);
    int y2 = (int)luaL_checkinteger(L, 4);
    display_draw_line((int16_t)x1, (int16_t)y1, (int16_t)x2, (int16_t)y2,
                      (uint16_t)color_arg(L, 5, UI_FG));
    return 0;
}

static int l_pixel(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int x = (int)luaL_checkinteger(L, 1);
    int y = (int)luaL_checkinteger(L, 2);
    display_fill_rect((int16_t)x, (int16_t)y, 1, 1,
                      (uint16_t)color_arg(L, 3, UI_FG));
    return 0;
}

static void circle_points(lua_State *L, int cx, int cy, int r, uint16_t col,
                          bool fill)
{
    if (fill) {
        for (int dy = -r; dy <= r; ++dy) {
            int dx = 0;
            while (dx * dx + dy * dy <= r * r) {
                ++dx;
            }
            --dx;
            display_fill_rect((int16_t)(cx - dx), (int16_t)(cy + dy),
                              (uint16_t)(2 * dx + 1), 1, col);
        }
        return;
    }
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        display_fill_rect((int16_t)(cx + x), (int16_t)(cy + y), 1, 1, col);
        display_fill_rect((int16_t)(cx + y), (int16_t)(cy + x), 1, 1, col);
        display_fill_rect((int16_t)(cx - y), (int16_t)(cy + x), 1, 1, col);
        display_fill_rect((int16_t)(cx - x), (int16_t)(cy + y), 1, 1, col);
        display_fill_rect((int16_t)(cx - x), (int16_t)(cy - y), 1, 1, col);
        display_fill_rect((int16_t)(cx - y), (int16_t)(cy - x), 1, 1, col);
        display_fill_rect((int16_t)(cx + y), (int16_t)(cy - x), 1, 1, col);
        display_fill_rect((int16_t)(cx + x), (int16_t)(cy - y), 1, 1, col);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x) + 1;
        }
    }
    (void)L;
}

static int l_circle(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int cx = (int)luaL_checkinteger(L, 1);
    int cy = (int)luaL_checkinteger(L, 2);
    int r = (int)luaL_checkinteger(L, 3);
    circle_points(L, cx, cy, r, (uint16_t)color_arg(L, 4, UI_FG), false);
    return 0;
}

static int l_fill_circle(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int cx = (int)luaL_checkinteger(L, 1);
    int cy = (int)luaL_checkinteger(L, 2);
    int r = (int)luaL_checkinteger(L, 3);
    circle_points(L, cx, cy, r, (uint16_t)color_arg(L, 4, UI_ACC), true);
    return 0;
}

static int l_toast(lua_State *L)
{
    addons_toast(luaL_checkstring(L, 1));
    return 0;
}

static int l_flush(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    /* 2.2.5: mr.flush([sync]) — 기본은 이전과 같은 비동기(즉시 반환).
       sync == true 면 이 호출 전에 낸 그리기 명령이 패널까지 나갈 때까지
       기다린다(최대 150 ms). 종료 요청을 받으면 바로 빠진다. */
    bool sync = false;
    if (lua_isboolean(L, 1)) {
        sync = lua_toboolean(L, 1) != 0;
    } else if (lua_isnumber(L, 1)) {
        sync = lua_tointeger(L, 1) != 0;
    }
    if (!sync) {
        display_flush();
        return 0;
    }
    uint32_t seq = display_flush_request();
    if (seq == 0) {
        lua_pushboolean(L, 1);
        return 1;
    }
    uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
    bool ok = false;
    while ((uint32_t)(esp_timer_get_time() / 1000) - t0 < 150u) {
        if (display_flush_done(seq)) {
            ok = true;
            break;
        }
        if (addons_exit_requested()) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

/* 2.2.5: mr.disp_dropped() — 화면 명령 큐가 가득 차 버린 그리기 요청 수.
   워터폴/스펙트럼처럼 자주 그리는 애드온이 자체 진단(부드러움 조절)에 쓴다. */
static int l_disp_dropped(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)display_cmd_dropped());
    return 1;
}

static int l_rgb(lua_State *L)
{
    int r = (int)luaL_checkinteger(L, 1);
    int g = (int)luaL_checkinteger(L, 2);
    int b = (int)luaL_checkinteger(L, 3);
    lua_pushinteger(L, (lua_Integer)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) |
                                     ((b) >> 3)));
    return 1;
}

/* --------------------------------------------------------- 표시·시스템 */

static int l_get_brightness(lua_State *L)
{
    lua_pushinteger(L, s_brightness);
    return 1;
}

static int l_set_brightness(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "set_brightness");
    }
    int v = (int)luaL_checkinteger(L, 1);
    if (v < 10) { v = 10; }
    if (v > 100) { v = 100; }
    s_auto_bright = false;
    s_brightness = (uint8_t)v;
    brightness_apply();
    mark_change();
    lua_pushinteger(L, v);
    return 1;
}

static int l_get_theme(lua_State *L)
{
    lua_pushinteger(L, s_theme);
    return 1;
}

static int l_set_theme(lua_State *L)
{
    int v = (int)luaL_checkinteger(L, 1);
    /* 0/3=Light, 1=Black, 2=White, 4=Dark, 5=Green, 7=Blue, 8=Amber,
       9=Coral. 6 은 커스텀 레이아웃 전용이라 애드온에서는 막는다. */
    if (v < 0 || v > 9 || v == UI_THEME_CUSTOM) {
        return luaL_error(L, "E_ARG: theme");
    }
    s_theme = (uint8_t)v;
    ui_theme_set(v);
    mark_change();
    lua_pushinteger(L, v);
    return 1;
}

static int l_save_settings(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "save_settings");
    }
    /* flash 쓰기는 메인 루프가 한다.
       2.2.2: explicit save — bypasses the add-on auto-save guard. */
    mark_change_force();
    lua_pushboolean(L, true);
    return 1;
}

static int l_power_off(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "power_off");
    }
    board_amp(false);
    radio_set_mute(true);
    display_set_backlight(false);
    s_screen_off = true;
    lua_pushboolean(L, true);
    return 1;
}

/* ------------------------------------------------------------- GPIO */

static const int s_gpio_allow[] = {11, 12, 13, 14};

static bool gpio_allowed(int pin)
{
    for (size_t i = 0; i < sizeof(s_gpio_allow) / sizeof(s_gpio_allow[0]); ++i) {
        if (s_gpio_allow[i] == pin) {
            return true;
        }
    }
    return false;
}

static int l_gpio_mode(lua_State *L)
{
    int pin = (int)luaL_checkinteger(L, 1);
    const char *mode = luaL_checkstring(L, 2);
    if (!ctx(L)->root) {
        return deny_root(L, "gpio_mode");
    }
    if (!gpio_allowed(pin)) {
        lua_pushnil(L);
        lua_pushfstring(L, "%d is reserved on this board", pin);
        return 2;
    }
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode = strcmp(mode, "out") == 0 ? GPIO_MODE_OUTPUT
                                         : GPIO_MODE_INPUT,
        .pull_up_en = strcmp(mode, "pullup") == 0 ? GPIO_PULLUP_ENABLE
                                                  : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&cfg);
    lua_pushboolean(L, true);
    return 1;
}

static int l_gpio_read(lua_State *L)
{
    int pin = (int)luaL_checkinteger(L, 1);
    if (!ctx(L)->root) {
        return deny_root(L, "gpio_read");
    }
    if (!gpio_allowed(pin)) {
        lua_pushnil(L);
        lua_pushfstring(L, "%d is reserved on this board", pin);
        return 2;
    }
    lua_pushinteger(L, gpio_get_level((gpio_num_t)pin));
    return 1;
}

static int l_gpio_write(lua_State *L)
{
    int pin = (int)luaL_checkinteger(L, 1);
    int val = lua_toboolean(L, 2) ? 1 : 0;
    if (!ctx(L)->root) {
        return deny_root(L, "gpio_write");
    }
    if (!gpio_allowed(pin)) {
        lua_pushnil(L);
        lua_pushfstring(L, "%d is reserved on this board", pin);
        return 2;
    }
    gpio_set_level((gpio_num_t)pin, val);
    lua_pushboolean(L, true);
    return 1;
}

/* ------------------------------------------------------------- I2C */

static int l_i2c_write(lua_State *L)
{
    int addr = (int)luaL_checkinteger(L, 1);
    if (!ctx(L)->root) {
        return deny_root(L, "i2c_write");
    }
    if (addr == 0x11) {
        lua_pushnil(L);
        lua_pushstring(L, "0x11 is the SI4732");
        return 2;
    }
    if (addr < 0x08 || addr > 0x77) {
        return luaL_error(L, "E_ARG: address");
    }
    luaL_checktype(L, 2, LUA_TTABLE);
    uint8_t buf[32];
    int n = (int)luaL_len(L, 2);
    if (n < 1 || n > 32) {
        return luaL_error(L, "E_ARG: 1..32 bytes");
    }
    for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, 2, i);
        buf[i - 1] = (uint8_t)lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = (uint16_t)addr,
        .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t dev = NULL;
    if (i2c_master_bus_add_device(s_i2c_bus, &dc, &dev) != ESP_OK) {
        lua_pushboolean(L, false);
        return 1;
    }
    esp_err_t err = i2c_master_transmit(dev, buf, (size_t)n, 50);
    i2c_master_bus_rm_device(dev);
    lua_pushboolean(L, err == ESP_OK);
    return 1;
}

static int l_i2c_read(lua_State *L)
{
    int addr = (int)luaL_checkinteger(L, 1);
    int len = (int)luaL_checkinteger(L, 2);
    if (!ctx(L)->root) {
        return deny_root(L, "i2c_read");
    }
    if (addr == 0x11) {
        lua_pushnil(L);
        lua_pushstring(L, "0x11 is the SI4732");
        return 2;
    }
    if (addr < 0x08 || addr > 0x77 || len < 1 || len > 32) {
        return luaL_error(L, "E_ARG: address/length");
    }
    i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = (uint16_t)addr,
        .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t dev = NULL;
    if (i2c_master_bus_add_device(s_i2c_bus, &dc, &dev) != ESP_OK) {
        lua_pushnil(L);
        return 1;
    }
    uint8_t buf[32];
    esp_err_t err = i2c_master_receive(dev, buf, (size_t)len, 50);
    i2c_master_bus_rm_device(dev);
    if (err != ESP_OK) {
        lua_pushnil(L);
        lua_pushstring(L, "i2c read failed");
        return 2;
    }
    lua_pushlstring(L, (const char *)buf, (size_t)len);
    return 1;
}

/* ------------------------------------------------------------- 파일 */

static bool path_ok(lua_State *L, const char *p, char *full, size_t n)
{
    if (!flashfs_path(p, full, n)) {
        lua_pushnil(L);
        lua_pushstring(L, "outside /flash");
        return false;
    }
    if (!ctx(L)->root) {
        if (strncmp(full, "/flash/addons/", 14) != 0 ||
            strstr(full, "/.") != NULL) {
            addons_toast(tr("Root required"));
            lua_pushnil(L);
            lua_pushstring(L, "root required: fs path");
            return false;
        }
    }
    return true;
}

static int l_fs_list(lua_State *L)
{
    const char *dir = lua_isstring(L, 1) ? lua_tostring(L, 1) : "addons";
    char full[176];
    if (!path_ok(L, dir, full, sizeof(full))) {
        return 2;
    }
    /* 목록 버퍼는 실행 중에만 PSRAM 에서 잡는다 (평소 0 바이트). */
    flashfs_entry_t *list = heap_caps_malloc(
        sizeof(flashfs_entry_t) * FLASHFS_MAX_ENTRIES, MALLOC_CAP_SPIRAM);
    if (!list) {
        lua_pushnil(L);
        lua_pushstring(L, "no memory");
        return 2;
    }
    int n = flashfs_list(dir, list, FLASHFS_MAX_ENTRIES);
    lua_newtable(L);
    for (int i = 0; i < n; ++i) {
        lua_newtable(L);
        lua_pushstring(L, list[i].name);
        lua_setfield(L, -2, "name");
        lua_pushinteger(L, list[i].size);
        lua_setfield(L, -2, "size");
        lua_pushboolean(L, list[i].dir);
        lua_setfield(L, -2, "dir");
        size_t ln = strlen(list[i].name);
        lua_pushboolean(L, !list[i].dir && ln > 4 &&
                           strcasecmp(list[i].name + ln - 4, ".lua") == 0);
        lua_setfield(L, -2, "lua");
        lua_rawseti(L, -2, i + 1);
    }
    heap_caps_free(list);
    return 1;
}

static int l_fs_read(lua_State *L)
{
    const char *p = luaL_checkstring(L, 1);
    char full[176];
    if (!path_ok(L, p, full, sizeof(full))) {
        return 2;
    }
    /* 2.2.10: allocate the actual file size (+1 NUL) from PSRAM, not the
       512 KiB cap, so small reads stay tiny. */
    int fsz = flashfs_size(p);
    if (fsz < 0 || fsz > ADDON_SCRIPT_MAX) {
        lua_pushnil(L);
        lua_pushstring(L, fsz < 0 ? "read failed" : "file too large");
        return 2;
    }
    char *buf = heap_caps_malloc((size_t)fsz + 1, MALLOC_CAP_SPIRAM);
    if (!buf) {
        lua_pushnil(L);
        lua_pushstring(L, "no memory");
        return 2;
    }
    size_t len = 0;
    bool ok = flashfs_read_file(p, buf, (size_t)fsz + 1, &len);
    if (ok) {
        lua_pushlstring(L, buf, len);
        heap_caps_free(buf);
        return 1;
    }
    heap_caps_free(buf);
    lua_pushnil(L);
    lua_pushstring(L, "read failed");
    return 2;
}

static int l_fs_write(lua_State *L)
{
    return deny_ro(L);
}

static int l_fs_size(lua_State *L)
{
    const char *p = luaL_checkstring(L, 1);
    char full[176];
    if (!path_ok(L, p, full, sizeof(full))) {
        return 2;
    }
    lua_pushinteger(L, flashfs_size(p));
    return 1;
}

static int l_fs_remove(lua_State *L)
{
    return deny_ro(L);
}

static int l_fs_mkdir(lua_State *L)
{
    return deny_ro(L);
}

/* ------------------------------------------------------------- 입력/시간 */

static const char *ev_name(int code)
{
    switch (code) {
    case ADDON_IN_LEFT:  return "left";
    case ADDON_IN_RIGHT: return "right";
    case ADDON_IN_CLICK: return "click";
    case ADDON_IN_LONG:  return "long";
    default:             return NULL;
    }
}

static int l_poll_input(lua_State *L)
{
    int code;
    if (!addons_take_input(&code)) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, ev_name(code));
    lua_pushinteger(L, code == ADDON_IN_LEFT ? -1
                      : code == ADDON_IN_RIGHT ? 1 : 0);
    return 2;
}

static int l_input_text(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    /* 펌웨어 공용 4x10 쿼티 키보드를 그대로 쓴다:
       소문자/대문자(aA), 기호(!@#), DEL, SPC, OK, 길게 누르면 취소. */
    const char *prompt = lua_isstring(L, 1) ? lua_tostring(L, 1) : "TEXT";
    const char *def = lua_isstring(L, 2) ? lua_tostring(L, 2) : "";

    ui_keypad_t kp;
    memset(&kp, 0, sizeof(kp));
    kp.title = prompt;
    kp.subtitle = NULL;
    snprintf(kp.text, sizeof(kp.text), "%s", def);
    kp.len = (int)strlen(kp.text);
    kp.cursor = 0;

    for (;;) {
        ui_draw_keypad(&kp);
        display_flush();

        int code;
        if (!addons_wait_input(&code, 60000)) {
            lua_pushnil(L);          /* 시간 초과 = 취소 */
            return 1;
        }
        if (code == ADDON_IN_LONG) {
            lua_pushnil(L);          /* 취소 */
            return 1;
        }
        if (code == ADDON_IN_LEFT) {
            kp.cursor = (kp.cursor + UI_KEY_COUNT - 1) % UI_KEY_COUNT;
        } else if (code == ADDON_IN_RIGHT) {
            kp.cursor = (kp.cursor + 1) % UI_KEY_COUNT;
        } else if (code == ADDON_IN_CLICK) {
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
                lua_pushstring(L, kp.text);
                return 1;
            }
        }
    }
}

static int l_millis(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)(esp_timer_get_time() / 1000));
    return 1;
}

static int l_sleep(lua_State *L)
{
    int ms = (int)luaL_checkinteger(L, 1);
    if (ms < 0) { ms = 0; }
    if (ms > 600000) { ms = 600000; }
    uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
    while ((uint32_t)(esp_timer_get_time() / 1000) - t0 < (uint32_t)ms) {
        if (addons_exit_requested()) {
            return luaL_error(L, "E_EXIT");
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return 0;
}

static int l_exit(lua_State *L)
{
    return luaL_error(L, "E_EXIT");
}

static int l_log(lua_State *L)
{
    /* 로그는 파일 대신 펌웨어 로그로만 남긴다(애드온은 /flash 쓰기 금지). */
    const char *msg = luaL_checkstring(L, 1);
    ESP_LOGI("addon", "%s: %s", ctx(L)->file, msg);
    return 0;
}

/* --------------------------------------------------------- 웹 라디오/I2S */

static int l_i2s_setup(lua_State *L)
{
    /* 2.2.5: I2S 핀을 직접 여는 것은 GPIO 와 같은 Root 전용 하드웨어 접근이다. */
    if (!ctx(L)->root) {
        return deny_root(L, "i2s_setup");
    }
    int bclk = (int)luaL_checkinteger(L, 1);
    int lrck = (int)luaL_checkinteger(L, 2);
    int din = (int)luaL_checkinteger(L, 3);
    int mclk = (int)luaL_optinteger(L, 4, -1);
    int rate = (int)luaL_optinteger(L, 5, 44100);
    lua_pushboolean(L,
                    audio_stream_setup(bclk, lrck, din, mclk, rate) == ESP_OK);
    return 1;
}

/* 2.2.12: mr.audio_play(url) -> true | false, err (err from the engine). */
static int l_audio_play(lua_State *L)
{
    const char *u = luaL_checkstring(L, 1);
    esp_err_t e = audio_stream_play(u);
    if (e == ESP_OK) {
        lua_pushboolean(L, true);
        return 1;
    }
    lua_pushboolean(L, false);
    lua_pushstring(L, audio_stream_last_error());
    return 2;
}

static int l_audio_stop(lua_State *L)
{
    (void)L;
    audio_stream_stop();
    return 0;
}

/* mr.audio_vol(pct) / legacy alias mr.audio_volume(pct): software gain 0..100 */
static int l_audio_volume(lua_State *L)
{
    audio_stream_set_volume((int)luaL_checkinteger(L, 1));
    return 0;
}

static int l_audio_active(lua_State *L)
{
    lua_pushboolean(L, audio_stream_active());
    return 1;
}

/* 2.2.12: mr.audio_state() -> state[, err].
   "off" | "idle" | "connecting" | "playing" | "error", plus the last
   error string when there is one (otherwise nil). */
static int l_audio_state(lua_State *L)
{
    lua_pushstring(L, audio_stream_state_name());
    const char *e = audio_stream_last_error();
    if (e && e[0]) {
        lua_pushstring(L, e);
    } else {
        lua_pushnil(L);
    }
    return 2;
}

/* ---------------------------------------- 2.2.12: 애드온 /addon 웹 페이지 */
/* mr.web_html(html | nil) -> true | false, err.  Empty/nil clears it.
   Cap ADDON_WEB_HTML_MAX (64 KiB). Served at GET /addon. */
static int l_web_html(lua_State *L)
{
    if (lua_isnoneornil(L, 1)) {
        addon_web_set_html(NULL, 0);
        lua_pushboolean(L, true);
        return 1;
    }
    size_t len = 0;
    const char *s = luaL_checklstring(L, 1, &len);
    if (len == 0) {
        addon_web_set_html(NULL, 0);
        lua_pushboolean(L, true);
        return 1;
    }
    if (len > ADDON_WEB_HTML_MAX) {
        lua_pushboolean(L, false);
        lua_pushstring(L, "html too large (max 65536)");
        return 2;
    }
    if (!addon_web_set_html(s, len)) {
        lua_pushboolean(L, false);
        lua_pushstring(L, "out of memory");
        return 2;
    }
    lua_pushboolean(L, true);
    return 1;
}

/* Tiny JSON writer for mr.web_json(tbl). Bounded by the 8 KiB buffer. */
typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   overflow;
    bool   cyclic;
    int    depth;
    const void *seen[12];
} jenc_t;

static void je_raw(jenc_t *e, const char *s, size_t n)
{
    if (e->overflow) {
        return;
    }
    if (n > e->cap - e->len) {
        e->overflow = true;
        return;
    }
    memcpy(e->buf + e->len, s, n);
    e->len += n;
}

static void je_str(jenc_t *e, const char *s, size_t n)
{
    je_raw(e, "\"", 1);
    for (size_t i = 0; i < n && !e->overflow; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') {
            char b[2];
            b[0] = '\\';
            b[1] = (char)c;
            je_raw(e, b, 2);
        } else if (c == '\n') {
            je_raw(e, "\\n", 2);
        } else if (c == '\r') {
            je_raw(e, "\\r", 2);
        } else if (c == '\t') {
            je_raw(e, "\\t", 2);
        } else if (c < 0x20) {
            char b[8];
            int k = snprintf(b, sizeof(b), "\\u%04x", (unsigned)c);
            je_raw(e, b, (size_t)k);
        } else {
            je_raw(e, (const char *)&c, 1);
        }
    }
    je_raw(e, "\"", 1);
}

static void je_val(jenc_t *e, lua_State *L, int idx);

static void je_table(jenc_t *e, lua_State *L, int idx)
{
    idx = lua_absindex(L, idx);
    const void *ptr = lua_topointer(L, idx);
    if (e->depth >= 12) {
        e->cyclic = true;
        return;
    }
    for (int i = 0; i < e->depth; ++i) {
        if (e->seen[i] == ptr) {
            e->cyclic = true;
            return;
        }
    }
    e->seen[e->depth++] = ptr;

    lua_Integer n = (lua_Integer)lua_rawlen(L, idx);
    bool arr = n > 0;
    if (arr) {
        bool all_int = true;
        lua_pushnil(L);
        while (lua_next(L, idx) != 0) {
            if (lua_type(L, -2) != LUA_TNUMBER || !lua_isinteger(L, -2)) {
                all_int = false;
            } else {
                lua_Integer k = lua_tointeger(L, -2);
                if (k < 1 || k > n) {
                    all_int = false;
                }
            }
            lua_pop(L, 1);
        }
        arr = all_int;
    }
    if (arr) {
        je_raw(e, "[", 1);
        for (lua_Integer k = 1; k <= n && !e->overflow; ++k) {
            if (k > 1) {
                je_raw(e, ",", 1);
            }
            lua_rawgeti(L, idx, (int)k);
            je_val(e, L, -1);
            lua_pop(L, 1);
        }
        je_raw(e, "]", 1);
    } else {
        je_raw(e, "{", 1);
        bool first = true;
        lua_pushnil(L);
        while (!e->overflow && !e->cyclic && lua_next(L, idx) != 0) {
            if (!first) {
                je_raw(e, ",", 1);
            }
            first = false;
            if (lua_type(L, -2) == LUA_TSTRING) {
                size_t kl = 0;
                const char *ks = lua_tolstring(L, -2, &kl);
                je_str(e, ks, kl);
            } else if (lua_isinteger(L, -2)) {
                char kb[24];
                int kn = snprintf(kb, sizeof(kb), "\"%ld\"",
                                  (long)lua_tointeger(L, -2));
                je_raw(e, kb, (size_t)kn);
            } else {
                je_raw(e, "\"?\"", 3);
            }
            je_raw(e, ":", 1);
            je_val(e, L, -1);
            lua_pop(L, 1);
        }
        je_raw(e, "}", 1);
    }
    e->depth--;
}

static void je_val(jenc_t *e, lua_State *L, int idx)
{
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL:
        je_raw(e, "null", 4);
        break;
    case LUA_TBOOLEAN:
        if (lua_toboolean(L, idx)) {
            je_raw(e, "true", 4);
        } else {
            je_raw(e, "false", 5);
        }
        break;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) {
            char b[24];
            int k = snprintf(b, sizeof(b), "%ld", (long)lua_tointeger(L, idx));
            je_raw(e, b, (size_t)k);
        } else {
            char b[40];
            int k = snprintf(b, sizeof(b), "%.7g", (double)lua_tonumber(L, idx));
            je_raw(e, b, (size_t)k);
        }
        break;
    case LUA_TSTRING: {
        size_t l = 0;
        const char *s = lua_tolstring(L, idx, &l);
        je_str(e, s, l);
        break;
    }
    case LUA_TTABLE:
        je_table(e, L, idx);
        break;
    default:
        je_raw(e, "null", 4);
        break;
    }
}

/* mr.web_json(tbl_or_str | nil) -> true | false, err.  Empty/nil clears it.
   Cap ADDON_WEB_JSON_MAX (8 KiB). Served at GET /addon/data. */
static int l_web_json(lua_State *L)
{
    if (lua_isnoneornil(L, 1)) {
        addon_web_set_json(NULL, 0);
        lua_pushboolean(L, true);
        return 1;
    }
    int type = lua_type(L, 1);
    if (type == LUA_TSTRING) {
        size_t len = 0;
        const char *s = lua_tolstring(L, 1, &len);
        if (len == 0) {
            addon_web_set_json(NULL, 0);
            lua_pushboolean(L, true);
            return 1;
        }
        if (len > ADDON_WEB_JSON_MAX) {
            lua_pushboolean(L, false);
            lua_pushstring(L, "json too large (max 8192)");
            return 2;
        }
        if (!addon_web_set_json(s, len)) {
            lua_pushboolean(L, false);
            lua_pushstring(L, "out of memory");
            return 2;
        }
        lua_pushboolean(L, true);
        return 1;
    }
    if (type != LUA_TTABLE) {
        lua_pushboolean(L, false);
        lua_pushstring(L, "expected table or string");
        return 2;
    }
    char *tmp = heap_caps_malloc(ADDON_WEB_JSON_MAX + 1,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) {
        lua_pushboolean(L, false);
        lua_pushstring(L, "out of memory");
        return 2;
    }
    jenc_t e;
    memset(&e, 0, sizeof(e));
    e.buf = tmp;
    e.cap = ADDON_WEB_JSON_MAX;
    je_val(&e, L, 1);
    const char *why = NULL;
    if (e.cyclic) {
        why = "json: cyclic or too deep table";
    } else if (e.overflow) {
        why = "json too large (max 8192)";
    } else if (!addon_web_set_json(tmp, e.len)) {
        why = "out of memory";
    }
    heap_caps_free(tmp);
    if (why) {
        lua_pushboolean(L, false);
        lua_pushstring(L, why);
        return 2;
    }
    lua_pushboolean(L, true);
    return 1;
}

/* mr.web_url() -> "http://<ip>/addon" | nil when Wi-Fi is down. */
static int l_web_url(lua_State *L)
{
    const char *ip = wifi_ip_str();
    if (!ip || !ip[0]) {
        lua_pushnil(L);
        return 1;
    }
    char url[48];
    snprintf(url, sizeof(url), "http://%s/addon", ip);
    lua_pushstring(L, url);
    return 1;
}

/* mr.web_poll() -> oldest POST /addon/cmd message (string) or nil when the
   queue is empty. One message per call, max 2 KiB. */
static int l_web_poll(lua_State *L)
{
    size_t len = 0;
    char *msg = addon_web_cmd_pop(&len);
    if (!msg) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, msg, len);
    addon_web_cmd_free(msg);
    return 1;
}

/* ------------------------------------- 2.2.13: 실험 RF/EMI 결합 멜로디 ----
 * Root 전용. 허용 핀 GPIO 11..14, 케이스 내부 극미약 결합 실험 전용. */
static int l_rf_tone(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "rf_tone");
    }
    lua_Integer hz = luaL_checkinteger(L, 1);
    lua_Integer ms = luaL_checkinteger(L, 2);
    int pin;
    if (lua_isnoneornil(L, 3)) {
        pin = rf_tone_free_pin();
        if (pin < 0) {
            lua_pushnil(L);
            lua_pushstring(L, "no free GPIO 11..14");
            return 2;
        }
    } else {
        pin = (int)luaL_checkinteger(L, 3);
    }
    lua_Integer carrier = luaL_optinteger(L, 4, 0);
    if (hz < 0 || hz > RF_TONE_MAX_HZ || ms < 1 || ms > RF_TONE_MAX_MS) {
        return luaL_error(L, "E_ARG: rf_tone hz/ms");
    }
    if (carrier < 0 || carrier > (lua_Integer)RF_TONE_CARRIER_MAX) {
        return luaL_error(L, "E_ARG: carrier");
    }
    char err[48];
    err[0] = '\0';
    if (!rf_tone_tone((uint16_t)hz, (uint16_t)ms, pin, (uint32_t)carrier,
                      err, sizeof(err))) {
        lua_pushnil(L);
        lua_pushstring(L, err[0] ? err : "rf_tone failed");
        return 2;
    }
    lua_pushboolean(L, true);
    return 1;
}

/* mr.rf_play(notes [, pin [, carrier_hz]]): notes = { {hz=440, ms=200}, ... }
   (positional {hz, ms} also accepted; hz 0 = rest). Non-blocking. */
static int l_rf_play(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "rf_play");
    }
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer n = (lua_Integer)luaL_len(L, 1);
    if (n < 1 || n > RF_TONE_MAX_NOTES) {
        return luaL_error(L, "E_ARG: 1..%d notes", RF_TONE_MAX_NOTES);
    }
    int pin;
    if (lua_isnoneornil(L, 2)) {
        pin = rf_tone_free_pin();
        if (pin < 0) {
            lua_pushnil(L);
            lua_pushstring(L, "no free GPIO 11..14");
            return 2;
        }
    } else {
        pin = (int)luaL_checkinteger(L, 2);
    }
    lua_Integer carrier = luaL_optinteger(L, 3, 0);
    if (carrier < 0 || carrier > (lua_Integer)RF_TONE_CARRIER_MAX) {
        return luaL_error(L, "E_ARG: carrier");
    }
    rf_note_t notes[RF_TONE_MAX_NOTES];
    uint32_t total = 0;
    for (lua_Integer i = 1; i <= n; ++i) {
        lua_rawgeti(L, 1, (lua_Integer)i);
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            return luaL_error(L, "notes must be {hz, ms} tables");
        }
        lua_getfield(L, -1, "hz");
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_rawgeti(L, -1, 1);
        }
        lua_Integer hz = luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "ms");
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_rawgeti(L, -1, 2);
        }
        lua_Integer ms = luaL_checkinteger(L, -1);
        lua_pop(L, 1);
        lua_pop(L, 1);              /* the note table */
        if (hz < 0 || hz > RF_TONE_MAX_HZ || ms < 1 || ms > RF_TONE_MAX_MS) {
            return luaL_error(L, "E_ARG: note hz/ms");
        }
        total += (uint32_t)ms;
        if (total > RF_TONE_TOTAL_MS_MAX) {
            return luaL_error(L, "E_ARG: melody too long");
        }
        notes[i - 1].hz = (uint16_t)hz;
        notes[i - 1].ms = (uint16_t)ms;
    }
    char err[48];
    err[0] = '\0';
    if (!rf_tone_play(notes, (int)n, pin, (uint32_t)carrier, err,
                      sizeof(err))) {
        lua_pushnil(L);
        lua_pushstring(L, err[0] ? err : "rf_play failed");
        return 2;
    }
    lua_pushboolean(L, true);
    return 1;
}

static int l_rf_stop(lua_State *L)
{
    rf_tone_stop();
    lua_pushboolean(L, true);
    return 1;
}

/* ------------------- 2.2.13: 실험 외부 I2S 마이크 입력 (실기기 미검증) ----
 * Root 전용, GPIO 11..14, 단독 RX 채널. */
static int l_mic_setup(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "mic_setup");
    }
    int bclk = (int)luaL_checkinteger(L, 1);
    int lrck = (int)luaL_checkinteger(L, 2);
    int din = (int)luaL_checkinteger(L, 3);
    int rate = (int)luaL_optinteger(L, 4, MIC_RATE_DEFAULT);
    char err[48];
    err[0] = '\0';
    if (!mic_input_setup(bclk, lrck, din, rate, err, sizeof(err))) {
        lua_pushnil(L);
        lua_pushstring(L, err[0] ? err : "mic_setup failed");
        return 2;
    }
    lua_pushboolean(L, true);
    return 1;
}

/* mr.mic_level() -> rms, peak (each 0..1000) | nil, err */
static int l_mic_level(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "mic_level");
    }
    int rms = 0, peak = 0;
    if (!mic_input_level(&rms, &peak)) {
        lua_pushnil(L);
        lua_pushstring(L, mic_input_active() ? "mic read failed"
                                             : "mic not set up");
        return 2;
    }
    lua_pushinteger(L, rms);
    lua_pushinteger(L, peak);
    return 2;
}

static int l_mic_stop(lua_State *L)
{
    mic_input_stop();
    lua_pushboolean(L, true);
    return 1;
}

/* ------------------------------------------------------------- 네트워크 */
static int l_wifi_on(lua_State *L)
{
    const char *mode = lua_isstring(L, 1) ? lua_tostring(L, 1) : "sta";
    esp_err_t err;
    if (strcasecmp(mode, "ap") == 0) {
        err = wifi_start_ap();
    } else if (wifi_saved_count() > 0) {
        if (s_wifi_mode == 2 || s_wifi_mode == 3) {
            /* 이미 STA 가 떠 있고 스캔 결과가 있으면 그 중 가장 센 저장 AP 로 */
            wifi_saved_auto_connect();
            err = ESP_OK;
        } else {
            /* 꺼져 있거나(mode 0) AP-only: 스캔 결과가 없으므로 STA 를
               wifi_sta_connect() 로 직접 올린다 (저장 목록 첫 AP 사용). */
            err = wifi_saved_connect_first();
        }
    } else if (s_wifi_ssid[0]) {
        err = wifi_sta_connect();
    } else {
        err = wifi_start_ap();   /* 저장된 AP 가 없으면 AP 로 연다 */
    }
    if (err == ESP_OK && s_wifi_mode == 2) {
        /* 바로 이어지는 mr.http_get() 이 동작하도록 IP 를 잠깐 기다린다(최대 6 s).
           got-ip 플래그는 메인 루프가 곧 지우는 일회성 토스트용이라
           연결 상태를 뜻하는 s_sta_connected 를 본다. */
        uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
        while (!s_sta_connected && !addons_exit_requested() &&
               (uint32_t)(esp_timer_get_time() / 1000) - t0 < 6000u) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    lua_pushboolean(L, err == ESP_OK);
    return 1;
}

static int l_wifi_off(lua_State *L)
{
    (void)L;
    wifi_off();
    lua_pushboolean(L, true);
    return 1;
}

static int l_wifi_status(lua_State *L)
{
    lua_newtable(L);
    lua_pushstring(L, s_wifi_mode == 1 ? "ap"
                      : s_wifi_mode == 2 ? "sta"
                      : s_wifi_mode == 3 ? "apsta" : "off");
    lua_setfield(L, -2, "mode");
    lua_pushstring(L, s_wifi_ssid);
    lua_setfield(L, -2, "ssid");
    lua_pushstring(L, s_sta_ip);
    lua_setfield(L, -2, "ip");
    lua_pushinteger(L, s_wifi_rssi);
    lua_setfield(L, -2, "rssi");
    return 1;
}

/* http(s)://host... 에서 host 가 로컬 주소인지 (AP-only 모드에서도 허용) */
static bool url_is_local_host(const char *url)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    return strncasecmp(p, "192.168.4.", 10) == 0 ||
           strncasecmp(p, "localhost", 9) == 0 ||
           strncasecmp(p, "127.0.0.1", 9) == 0;
}

static int l_http_get(lua_State *L)
{
    const char *url = luaL_checkstring(L, 1);
    int cap = lua_isnumber(L, 2) ? (int)lua_tointeger(L, 2) : 4096;
    if (cap < 64) { cap = 64; }
    if (cap > 65536) { cap = 65536; }
    if (s_wifi_mode == 0) {
        lua_pushnil(L);
        lua_pushstring(L, "Wi-Fi is off");
        return 2;
    }
    if (s_wifi_mode == 1 && !url_is_local_host(url)) {
        lua_pushnil(L);          /* AP-only: 인터넷(STA) 없음 */
        lua_pushstring(L, "AP only (no STA)");
        return 2;
    }
    char *buf = heap_caps_malloc((size_t)cap + 1, MALLOC_CAP_SPIRAM);
    if (!buf) {
        lua_pushnil(L);
        lua_pushstring(L, "no memory");
        return 2;
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 10000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 1024,
        .buffer_size_tx = 2048,   /* 2.2.11: long add-on URLs (IDF default 512) */
        .user_agent = "FoxClover/2.2",
    };
    esp_http_client_handle_t cl = esp_http_client_init(&cfg);
    if (!cl) {
        heap_caps_free(buf);
        lua_pushnil(L);
        lua_pushstring(L, "bad URL");
        return 2;
    }
    int got = 0;
    int status = 0;
    char why[32] = "";
    bool exited = false;
    /* 최초 요청 + 최대 3회 리다이렉트 (301/302/303/307/308) */
    for (int hop = 0; hop <= 3; ++hop) {
        if (addons_exit_requested()) {
            exited = true;
            break;
        }
        got = 0;
        why[0] = '\0';
        esp_err_t err = esp_http_client_open(cl, 0);
        if (err != ESP_OK) {
            snprintf(why, sizeof(why), "open failed (%d)", (int)err);
            status = 0;
            break;
        }
        esp_http_client_fetch_headers(cl);
        int r;
        while (got < cap && (r = esp_http_client_read(cl, buf + got,
                                                      cap - got)) > 0) {
            got += r;
            if (addons_exit_requested()) {   /* 종료 요청: 8초 대기 없이 중단 */
                exited = true;
                break;
            }
        }
        esp_http_client_close(cl);
        status = esp_http_client_get_status_code(cl);
        if (exited) {
            break;
        }
        bool redirect = (status == 301 || status == 302 || status == 303 ||
                         status == 307 || status == 308);
        if (!redirect || hop == 3) {
            break;
        }
        if (esp_http_client_set_redirection(cl) != ESP_OK) {
            snprintf(why, sizeof(why), "bad redirect");
            break;
        }
    }
    esp_http_client_cleanup(cl);
    if (exited) {
        /* 2.2.10: long-press exit during a fetch ends the add-on cleanly
           (E_EXIT) instead of handing back an empty body that could raise a
           spurious E_RUNTIME error screen. */
        heap_caps_free(buf);
        return luaL_error(L, "E_EXIT");
    }
    buf[got] = '\0';
    lua_pushlstring(L, buf, (size_t)got);
    lua_pushinteger(L, status);
    /* 세 번째 값: 실패 사유 (성공이면 nil). 두 값만 쓰던 스크립트도 그대로 돈다. */
    if (status == 200 && got > 0) {
        lua_pushnil(L);
    } else if (why[0]) {
        lua_pushstring(L, why);
    } else if (status != 200) {
        lua_pushfstring(L, "http %d", status);
    } else {
        lua_pushstring(L, "empty body");
    }
    heap_caps_free(buf);
    return 3;
}

/* ------------------------------------------------- 2.2.2 new APIs */

/* mr.scroll_rect(x, y, w, h, dx, dy[, fill_col]) — one deferred command: shift
   pixels inside the clipped rectangle (positive dx/dy = right/down) and fill
   the vacated area with fill_col (default UI_BG). Bounds are clamped inside
   display_scroll_rect(); |dx| >= w or |dy| >= h fills the whole rect. */
static int l_scroll_rect(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int x = (int)luaL_checkinteger(L, 1);
    int y = (int)luaL_checkinteger(L, 2);
    int w = (int)luaL_checkinteger(L, 3);
    int h = (int)luaL_checkinteger(L, 4);
    int dx = (int)luaL_checkinteger(L, 5);
    int dy = (int)luaL_checkinteger(L, 6);
    uint16_t fill = (uint16_t)color_arg(L, 7, UI_BG);
    if (w <= 0 || h <= 0) {
        return 0;
    }
    if (w > 4096) { w = 4096; }
    if (h > 4096) { h = 4096; }
    if (x < -32768) { x = -32768; }
    if (x > 32767) { x = 32767; }
    if (y < -32768) { y = -32768; }
    if (y > 32767) { y = 32767; }
    if (dx < -32768) { dx = -32768; }
    if (dx > 32767) { dx = 32767; }
    if (dy < -32768) { dy = -32768; }
    if (dy > 32767) { dy = 32767; }
    display_scroll_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                        (int16_t)dx, (int16_t)dy, fill);
    return 0;
}

/* mr.text_w(s[, sz]) — rendered pixel width matching mr.text() font tiers:
   sz <= 8 TINY, 9..25 SMALL, >= 26 LARGE, including Korean/Cyrillic cells. */
static int l_text_w(lua_State *L)
{
    const char *s = luaL_checkstring(L, 1);
    int sz = lua_isnumber(L, 2) ? (int)lua_tointeger(L, 2) : 15;
    display_font_t f = (sz <= 8) ? DISPLAY_FONT_TINY
                     : (sz >= 26) ? DISPLAY_FONT_LARGE
                     : DISPLAY_FONT_SMALL;
    lua_pushinteger(L, (lua_Integer)display_text_width_raw(s, f));
    return 1;
}

/* mr.get_lang() — current language code ("en", "ko", "ru", "de", "pt", ...) */
static int l_get_lang(lua_State *L)
{
    lua_pushstring(L, lang_code());
    return 1;
}

/* mr.get_band_range() — min_hz, max_hz, step_hz for the current band */
static int l_get_band_range(lua_State *L)
{
    int idx = (int)s_ui.band_idx;
    if (idx < 0 || (size_t)idx >= band_count) {
        idx = 0;
    }
    lua_pushinteger(L, (lua_Integer)band_table[idx].min_hz);
    lua_pushinteger(L, (lua_Integer)band_table[idx].max_hz);
    lua_pushinteger(L, (lua_Integer)band_table[idx].step_hz);
    return 3;
}

/* mr.get_location() -> { lat=, lon=, name= }. Reads the stored weather
   location: "lat,lon" is parsed directly, a city name uses the last resolved
   coordinates, and an empty setting returns the neutral Seoul default. */
static int l_get_location(lua_State *L)
{
    float lat = weather_lat();
    float lon = weather_lon();
    const char *name = s_weather_location;
    if (strchr(name, ',')) {
        float la = lat, lo = lon;
        if (sscanf(name, "%f,%f", &la, &lo) == 2) {
            lat = la;
            lon = lo;
        }
    } else if (name[0] == '\0' || strcasecmp(name, "AUTO") == 0) {
        /* 2.2.5: AUTO (IP 자동 위치)면 실제로 해석된 도시 이름을 돌려준다
           (원시 "AUTO" 문자열을 넘기지 않는다). IP 감지 실패 시 서울. */
        if (weather_city()[0]) {
            name = weather_city();
        } else {
            name = "SEOUL";
            lat = 37.5665f;
            lon = 126.9780f;
        }
    }
    lua_newtable(L);
    lua_pushnumber(L, (lua_Number)lat);
    lua_setfield(L, -2, "lat");
    lua_pushnumber(L, (lua_Number)lon);
    lua_setfield(L, -2, "lon");
    lua_pushstring(L, name);
    lua_setfield(L, -2, "name");
    return 1;
}

/* mr.get_solar() -> { sfi=, kp=, r=, s=, g=, pm10=, pm25=, ok= }.
   Reads the cached solar/space-weather values only — never turns on Wi-Fi
   and never starts a fetch. ok = true when SFI or Kp is available. */
static int l_get_solar(lua_State *L)
{
    bool have_sfi = solar_have_sfi();
    bool have_kp = solar_have_kp();
    lua_newtable(L);
    lua_pushinteger(L, have_sfi ? (lua_Integer)solar_sfi() : 0);
    lua_setfield(L, -2, "sfi");
    lua_pushnumber(L, have_kp ? (lua_Number)solar_kp() : 0);
    lua_setfield(L, -2, "kp");
    lua_pushinteger(L, solar_have_r() ? (lua_Integer)solar_r() : 0);
    lua_setfield(L, -2, "r");
    lua_pushinteger(L, solar_have_s() ? (lua_Integer)solar_s() : 0);
    lua_setfield(L, -2, "s");
    lua_pushinteger(L, solar_have_g() ? (lua_Integer)solar_g() : 0);
    lua_setfield(L, -2, "g");
    bool have_pm = solar_have_pm();
    lua_pushnumber(L, have_pm ? (lua_Number)solar_pm10() : 0);
    lua_setfield(L, -2, "pm10");
    lua_pushnumber(L, have_pm ? (lua_Number)solar_pm25() : 0);
    lua_setfield(L, -2, "pm25");
    lua_pushboolean(L, have_sfi || have_kp);
    lua_setfield(L, -2, "ok");
    return 1;
}

/* mr.adc_sample(pin[, count, rate_hz]) -> { pin=, count=, rate_hz=,
                                               samples={ raw, ... } }
   Root only, EXPERIMENTAL / UNVERIFIED on hardware (theory test only).
   Reads raw 12-bit ADC2 samples on GPIO 11..14 (GPIO11 = ADC2_CH0). ADC2
   conflicts with Wi-Fi, so it refuses with nil, "wifi active (ADC2 conflict)"
   while s_wifi_mode != 0. count 16..1024, rate_hz 100..20000 (clamped), at
   most ~1 s of samples; buffer is PSRAM-bounded (<= 2 KiB). Hardware timing
   and accuracy have NOT been verified on a device yet. */
static int l_adc_sample(lua_State *L)
{
    if (!ctx(L)->root) {
        return deny_root(L, "adc_sample");
    }
    int pin = (int)luaL_checkinteger(L, 1);
    int count = lua_isnumber(L, 2) ? (int)lua_tointeger(L, 2) : 256;
    int rate = lua_isnumber(L, 3) ? (int)lua_tointeger(L, 3) : 8000;
    adc_sample_plan_t plan = adc_sample_plan(pin, count, rate,
                                              s_wifi_mode != 0);
    if (!plan.ok) {
        lua_pushnil(L);
        lua_pushstring(L, plan.err ? plan.err : "bad arguments");
        return 2;
    }
    adc_unit_t unit;
    adc_channel_t chan;
    if (adc_oneshot_io_to_channel(plan.pin, &unit, &chan) != ESP_OK ||
        unit != ADC_UNIT_2) {
        lua_pushnil(L);
        lua_pushstring(L, "not an ADC2 pin");
        return 2;
    }
    adc_oneshot_unit_handle_t h = NULL;
    adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = unit };
    if (adc_oneshot_new_unit(&ucfg, &h) != ESP_OK) {
        lua_pushnil(L);
        lua_pushstring(L, "adc busy");
        return 2;
    }
    adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    if (adc_oneshot_config_channel(h, chan, &ccfg) != ESP_OK) {
        adc_oneshot_del_unit(h);
        lua_pushnil(L);
        lua_pushstring(L, "adc config failed");
        return 2;
    }
    uint16_t *buf = heap_caps_malloc(plan.bytes,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        adc_oneshot_del_unit(h);
        lua_pushnil(L);
        lua_pushstring(L, "no memory");
        return 2;
    }
    int got = 0;
    bool exited = false;
    const int64_t step_us = 1000000 / plan.rate_hz;
    int64_t next = esp_timer_get_time();
    for (int i = 0; i < plan.count; ++i) {
        if (addons_exit_requested()) {
            exited = true;
            break;
        }
        int raw = 0;
        if (adc_oneshot_read(h, chan, &raw) != ESP_OK) {
            break;
        }
        buf[i] = (uint16_t)raw;
        got = i + 1;
        if ((i & 63) == 63) {
            taskYIELD();          /* let the main loop/service WDT run */
        }
        next += step_us;
        int64_t now = esp_timer_get_time();
        if (next > now) {
            esp_rom_delay_us((uint32_t)(next - now));
        } else {
            next = now;
        }
    }
    adc_oneshot_del_unit(h);
    if (exited) {
        heap_caps_free(buf);
        return luaL_error(L, "E_EXIT");
    }
    if (got == 0) {
        heap_caps_free(buf);
        lua_pushnil(L);
        lua_pushstring(L, "adc read failed");
        return 2;
    }
    lua_newtable(L);
    lua_pushinteger(L, plan.pin);
    lua_setfield(L, -2, "pin");
    lua_pushinteger(L, got);
    lua_setfield(L, -2, "count");
    lua_pushinteger(L, plan.rate_hz);
    lua_setfield(L, -2, "rate_hz");
    lua_createtable(L, got, 0);
    for (int i = 0; i < got; ++i) {
        lua_pushinteger(L, buf[i]);
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "samples");
    heap_caps_free(buf);
    return 1;
}

/* ------------------------------------------- 2.2.5 애드온별 격리 저장소 ----
 * mr.store_get(key[, default]) / mr.store_set(key, val) — Root 없이 동작.
 * 파일은 /flash/addons/.data/<스크립트 파일명 stem>.kv 하나이며, stem 은
 * as_stem_from_path() 가 [A-Za-z0-9_-] 만 남기므로 경로 이탈이나 다른
 * 애드온 파일 접근이 불가능하다. 내용은 PSRAM 버퍼에 들고 있다가 add-on
 * 종료(mr_lua_close) 때 한 번만 플래시에 쓴다. 바뀐 게 없으면 안 쓴다. */

static void store_kv_path(const mr_ctx_t *c, char *out, size_t n)
{
    char stem[ADDON_STORE_STEM_MAX + 1];
    as_stem_from_path(c ? c->file : "", stem, sizeof(stem));
    snprintf(out, n, "addons/.data/%s.kv", stem);
}

static bool store_ensure(mr_ctx_t *c)
{
    if (c->store) {
        return true;
    }
    c->store = (char *)heap_caps_malloc(ADDON_STORE_TOTAL_MAX + 1, LUA_MEM_CAPS);
    if (!c->store) {
        c->store = (char *)malloc(ADDON_STORE_TOTAL_MAX + 1);
    }
    if (!c->store) {
        return false;
    }
    c->store[0] = '\0';
    c->store_len = 0;
    c->store_dirty = false;
    if (flashfs_ready()) {
        char path[64];
        size_t len = 0;
        store_kv_path(c, path, sizeof(path));
        if (flashfs_read_file(path, c->store, ADDON_STORE_TOTAL_MAX + 1, &len) &&
            len > 0) {
            if (len > ADDON_STORE_TOTAL_MAX) {
                len = ADDON_STORE_TOTAL_MAX;
            }
            c->store_len = (uint16_t)len;
            c->store[c->store_len] = '\0';
        }
    }
    return true;
}

static void store_flush(mr_ctx_t *c)
{
    if (!c || !c->store || !c->store_dirty || !flashfs_ready()) {
        return;
    }
    char path[64];
    store_kv_path(c, path, sizeof(path));
    flashfs_mkdir("addons/.data");
    if (flashfs_write_file(path, c->store, c->store_len, false)) {
        c->store_dirty = false;
        ESP_LOGI("addon", "store saved %s (%u B)", path,
                 (unsigned)c->store_len);
    } else {
        ESP_LOGW("addon", "store write failed: %s", path);
    }
}

static int l_store_get(lua_State *L)
{
    const char *key = luaL_checkstring(L, 1);
    if (!as_key_ok(key)) {
        lua_pushnil(L);
        lua_pushstring(L, "invalid key");
        return 2;
    }
    mr_ctx_t *c = ctx(L);
    char type = 0;
    char val[ADDON_STORE_VAL_MAX + 1];
    bool found = false;
    if (store_ensure(c)) {
        found = as_get_raw(c->store, c->store_len, key, &type, val,
                           sizeof(val));
    }
    if (!found) {
        if (lua_gettop(L) >= 2 && !lua_isnil(L, 2)) {
            lua_pushvalue(L, 2);
            return 1;
        }
        lua_pushnil(L);
        return 1;
    }
    if (type == 's') {
        char dec[ADDON_STORE_VAL_MAX + 1];
        size_t dl = as_unescape(val, strlen(val), dec, sizeof(dec));
        lua_pushlstring(L, dec, dl);
    } else if (type == 'b') {
        lua_pushboolean(L, val[0] == '1');
    } else {
        /* 정수로 저장된 값은 정수로, 실수는 실수로 돌려준다. */
        char *end = NULL;
        long iv = strtol(val, &end, 10);
        if (end && *end == '\0' && end != val) {
            lua_pushinteger(L, (lua_Integer)iv);
        } else {
            lua_pushnumber(L, (lua_Number)strtod(val, NULL));
        }
    }
    return 1;
}

static int l_store_set(lua_State *L)
{
    const char *key = luaL_checkstring(L, 1);
    if (!as_key_ok(key)) {
        lua_pushnil(L);
        lua_pushstring(L, "invalid key");
        return 2;
    }
    mr_ctx_t *c = ctx(L);
    if (!store_ensure(c)) {
        lua_pushnil(L);
        lua_pushstring(L, "no memory");
        return 2;
    }
    if (lua_isnoneornil(L, 2)) {
        /* nil 값은 키 삭제 */
        uint16_t off = 0, ll = 0;
        if (as_find_line(c->store, c->store_len, key, &off, &ll)) {
            as_delete_line(c->store, &c->store_len, off, ll);
            c->store_dirty = true;
        }
        lua_pushboolean(L, 1);
        return 1;
    }
    char type = 0;
    char raw[ADDON_STORE_VAL_MAX + 1];
    size_t rl = 0;
    if (lua_isboolean(L, 2)) {
        type = 'b';
        rl = (size_t)snprintf(raw, sizeof(raw), "%d",
                              lua_toboolean(L, 2) ? 1 : 0);
    } else if (lua_isnumber(L, 2)) {
        type = 'n';
        if (lua_isinteger(L, 2)) {
            rl = (size_t)snprintf(raw, sizeof(raw), "%ld",
                                  (long)lua_tointeger(L, 2));
        } else {
            rl = (size_t)snprintf(raw, sizeof(raw), "%.7g",
                                  (double)lua_tonumber(L, 2));
        }
        if (rl >= sizeof(raw)) {
            rl = 0;
        }
    } else if (lua_isstring(L, 2)) {
        type = 's';
        size_t sl = 0;
        const char *sv = luaL_checklstring(L, 2, &sl);
        if (sl > ADDON_STORE_VAL_MAX) {
            lua_pushnil(L);
            lua_pushstring(L, "value too large");
            return 2;
        }
        rl = as_escape(sv, sl, raw, sizeof(raw));
        if (rl == 0 && sl > 0) {
            lua_pushnil(L);
            lua_pushstring(L, "value too large");
            return 2;
        }
    } else {
        lua_pushnil(L);
        lua_pushstring(L, "unsupported type");
        return 2;
    }
    if (!as_upsert_line(c->store, &c->store_len, key, type, raw, rl,
                        ADDON_STORE_TOTAL_MAX)) {
        lua_pushnil(L);
        lua_pushstring(L, "store full");
        return 2;
    }
    c->store_dirty = true;
    lua_pushboolean(L, 1);
    return 1;
}


/* ------------------------------------------------- 2.2.10 new APIs */

/* mr.get_palette() -> { bg=, panel=, cell=, hl=, hsel=, line=, track=, fg=,
   muted=, accent=, accent_hi=, gold=, ok=, warn=, red=, blue=, alt=,
   on_accent= } — active theme RGB565 colours. */
static int l_get_palette(lua_State *L)
{
    lua_newtable(L);
    lua_pushinteger(L, UI_BG);         lua_setfield(L, -2, "bg");
    lua_pushinteger(L, UI_PANEL);      lua_setfield(L, -2, "panel");
    lua_pushinteger(L, UI_CELL);       lua_setfield(L, -2, "cell");
    lua_pushinteger(L, UI_HL);         lua_setfield(L, -2, "hl");
    lua_pushinteger(L, UI_HSEL);       lua_setfield(L, -2, "hsel");
    lua_pushinteger(L, UI_LINE);       lua_setfield(L, -2, "line");
    lua_pushinteger(L, UI_TRACK);      lua_setfield(L, -2, "track");
    lua_pushinteger(L, UI_FG);         lua_setfield(L, -2, "fg");
    lua_pushinteger(L, UI_MUTED);      lua_setfield(L, -2, "muted");
    lua_pushinteger(L, UI_ACC);        lua_setfield(L, -2, "accent");
    lua_pushinteger(L, UI_ACC_HI);     lua_setfield(L, -2, "accent_hi");
    lua_pushinteger(L, UI_GOLD);       lua_setfield(L, -2, "gold");
    lua_pushinteger(L, UI_OK);         lua_setfield(L, -2, "ok");
    lua_pushinteger(L, UI_WARN);       lua_setfield(L, -2, "warn");
    lua_pushinteger(L, UI_RED);        lua_setfield(L, -2, "red");
    lua_pushinteger(L, UI_BLUE);       lua_setfield(L, -2, "blue");
    lua_pushinteger(L, UI_ACCENT_ALT); lua_setfield(L, -2, "alt");
    lua_pushinteger(L, UI_ON_ACC);     lua_setfield(L, -2, "on_accent");
    return 1;
}

/* mr.json_decode(str) -> value | nil, err.  Tiny recursive-descent parser:
   input capped at 16 KiB, nesting capped at 16 levels; every value is built
   directly in Lua memory (PSRAM pool, 2 MiB cap) and errors are returned as
   nil, "json: ..." so pcall never sees a C error. */
#define JSON_LITE_MAX_INPUT 16384
#define JSON_LITE_MAX_DEPTH 16

typedef struct {
    const char *p;
    const char *end;
    lua_State  *L;
    char        err[32];
} jlite_t;

static void jl_err(jlite_t *j, const char *why)
{
    snprintf(j->err, sizeof(j->err), "json: %s", why);
}

static void jl_skip(jlite_t *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' ||
                             *j->p == '\n' || *j->p == '\r')) {
        ++j->p;
    }
}

static int jl_hex4(const char *p, const char *end, unsigned *out)
{
    if (end - p < 4) {
        return 0;
    }
    unsigned v = 0;
    for (int i = 0; i < 4; ++i) {
        char c = p[i];
        unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else return 0;
        v = (v << 4) | d;
    }
    *out = v;
    return 1;
}

static void jl_utf8(luaL_Buffer *b, unsigned cp)
{
    if (cp < 0x80) {
        luaL_addchar(b, (char)cp);
    } else if (cp < 0x800) {
        luaL_addchar(b, (char)(0xC0 | (cp >> 6)));
        luaL_addchar(b, (char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        luaL_addchar(b, (char)(0xE0 | (cp >> 12)));
        luaL_addchar(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        luaL_addchar(b, (char)(0x80 | (cp & 0x3F)));
    } else {
        luaL_addchar(b, (char)(0xF0 | (cp >> 18)));
        luaL_addchar(b, (char)(0x80 | ((cp >> 12) & 0x3F)));
        luaL_addchar(b, (char)(0x80 | ((cp >> 6) & 0x3F)));
        luaL_addchar(b, (char)(0x80 | (cp & 0x3F)));
    }
}

static int jl_string(jlite_t *j)
{
    lua_State *L = j->L;
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    ++j->p;                         /* opening quote */
    while (j->p < j->end) {
        unsigned char c = (unsigned char)*j->p++;
        if (c == '"') {
            luaL_pushresult(&b);
            return 1;
        }
        if (c != '\\') {
            if (c < 0x20) {
                jl_err(j, "control char in string");
                return 0;
            }
            luaL_addchar(&b, (char)c);
            continue;
        }
        if (j->p >= j->end) {
            break;
        }
        char e = *j->p++;
        switch (e) {
        case '"': case '\\': case '/': luaL_addchar(&b, e); break;
        case 'b': luaL_addchar(&b, '\b'); break;
        case 'f': luaL_addchar(&b, '\f'); break;
        case 'n': luaL_addchar(&b, '\n'); break;
        case 'r': luaL_addchar(&b, '\r'); break;
        case 't': luaL_addchar(&b, '\t'); break;
        case 'u': {
            unsigned cp = 0;
            if (!jl_hex4(j->p, j->end, &cp)) {
                jl_err(j, "bad \\u escape");
                return 0;
            }
            j->p += 4;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                unsigned lo = 0;
                if (j->end - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u' &&
                    jl_hex4(j->p + 2, j->end, &lo) &&
                    lo >= 0xDC00 && lo <= 0xDFFF) {
                    j->p += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
            }
            jl_utf8(&b, cp);
            break;
        }
        default:
            jl_err(j, "bad escape");
            return 0;
        }
    }
    jl_err(j, "unterminated string");
    return 0;
}

static int jl_value(jlite_t *j, int depth);

static int jl_number(jlite_t *j)
{
    const char *s = j->p;
    char *end = NULL;
    double v = strtod(s, &end);
    if (end == s || end > j->end) {
        jl_err(j, "bad number");
        return 0;
    }
    j->p = end;
    lua_pushnumber(j->L, (lua_Number)v);
    return 1;
}

static int jl_array(jlite_t *j, int depth)
{
    lua_State *L = j->L;
    ++j->p;                         /* [ */
    lua_createtable(L, 8, 0);
    lua_Integer idx = 1;
    jl_skip(j);
    if (j->p < j->end && *j->p == ']') {
        ++j->p;
        return 1;
    }
    for (;;) {
        if (!jl_value(j, depth + 1)) {
            return 0;
        }
        lua_rawseti(L, -2, idx++);
        jl_skip(j);
        if (j->p >= j->end) {
            jl_err(j, "unterminated array");
            return 0;
        }
        if (*j->p == ',') {
            ++j->p;
            continue;
        }
        if (*j->p == ']') {
            ++j->p;
            return 1;
        }
        jl_err(j, "expected , or ]");
        return 0;
    }
}

static int jl_object(jlite_t *j, int depth)
{
    lua_State *L = j->L;
    ++j->p;                         /* { */
    lua_createtable(L, 0, 8);
    jl_skip(j);
    if (j->p < j->end && *j->p == '}') {
        ++j->p;
        return 1;
    }
    for (;;) {
        jl_skip(j);
        if (j->p >= j->end || *j->p != '"') {
            jl_err(j, "expected key");
            return 0;
        }
        if (!jl_string(j)) {
            return 0;
        }
        jl_skip(j);
        if (j->p >= j->end || *j->p != ':') {
            jl_err(j, "expected :");
            return 0;
        }
        ++j->p;
        if (!jl_value(j, depth + 1)) {
            return 0;
        }
        lua_settable(L, -3);        /* pops key + value, table remains */
        jl_skip(j);
        if (j->p >= j->end) {
            jl_err(j, "unterminated object");
            return 0;
        }
        if (*j->p == ',') {
            ++j->p;
            continue;
        }
        if (*j->p == '}') {
            ++j->p;
            return 1;
        }
        jl_err(j, "expected , or }");
        return 0;
    }
}

static int jl_value(jlite_t *j, int depth)
{
    if (depth > JSON_LITE_MAX_DEPTH) {
        jl_err(j, "depth limit");
        return 0;
    }
    jl_skip(j);
    if (j->p >= j->end) {
        jl_err(j, "unexpected end");
        return 0;
    }
    char c = *j->p;
    if (c == '{') {
        return jl_object(j, depth);
    }
    if (c == '[') {
        return jl_array(j, depth);
    }
    if (c == '"') {
        return jl_string(j);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        return jl_number(j);
    }
    if (j->end - j->p >= 4 && memcmp(j->p, "true", 4) == 0) {
        j->p += 4;
        lua_pushboolean(j->L, 1);
        return 1;
    }
    if (j->end - j->p >= 5 && memcmp(j->p, "false", 5) == 0) {
        j->p += 5;
        lua_pushboolean(j->L, 0);
        return 1;
    }
    if (j->end - j->p >= 4 && memcmp(j->p, "null", 4) == 0) {
        j->p += 4;
        lua_pushnil(j->L);
        return 1;
    }
    jl_err(j, "unexpected token");
    return 0;
}

static int l_json_decode(lua_State *L)
{
    size_t len = 0;
    const char *s = luaL_checklstring(L, 1, &len);
    if (len > JSON_LITE_MAX_INPUT) {
        lua_pushnil(L);
        lua_pushstring(L, "json: input too large");
        return 2;
    }
    jlite_t j = { s, s + len, L, "" };
    if (!jl_value(&j, 0)) {
        lua_pushnil(L);
        lua_pushstring(L, j.err[0] ? j.err : "json: parse error");
        return 2;
    }
    jl_skip(&j);
    if (j.p != j.end) {
        lua_pushnil(L);
        lua_pushstring(L, "json: trailing data");
        return 2;
    }
    return 1;
}

/* mr.http_post(url, body[, content_type]) -> body, status, err(nil on ok).
   Same guards as mr.http_get(): needs -- @wifi / STA; body capped at 8 KiB;
   10 s timeout; at most 3 redirects (307/308 keep POST, 301/302/303 switch
   to GET); aborts at once with E_EXIT when the user leaves the add-on. */
static int l_http_post(lua_State *L)
{
    const char *url = luaL_checkstring(L, 1);
    size_t blen = 0;
    const char *body = luaL_checklstring(L, 2, &blen);
    const char *ctype = lua_isstring(L, 3) ? lua_tostring(L, 3)
                                           : "application/json";
    if (blen > 8192) {
        lua_pushnil(L);
        lua_pushinteger(L, 0);
        lua_pushstring(L, "body too large (max 8192)");
        return 3;
    }
    if (s_wifi_mode == 0) {
        lua_pushnil(L);
        lua_pushinteger(L, 0);
        lua_pushstring(L, "Wi-Fi is off");
        return 3;
    }
    if (s_wifi_mode == 1 && !url_is_local_host(url)) {
        lua_pushnil(L);
        lua_pushinteger(L, 0);
        lua_pushstring(L, "AP only (no STA)");
        return 3;
    }
    int cap = 4096;
    char *buf = heap_caps_malloc((size_t)cap + 1, MALLOC_CAP_SPIRAM);
    if (!buf) {
        lua_pushnil(L);
        lua_pushinteger(L, 0);
        lua_pushstring(L, "no memory");
        return 3;
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 10000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 1024,
        .buffer_size_tx = 2048,   /* 2.2.11: long add-on URLs (IDF default 512) */
        .user_agent = "FoxClover/2.2",
    };
    esp_http_client_handle_t cl = esp_http_client_init(&cfg);
    if (!cl) {
        heap_caps_free(buf);
        lua_pushnil(L);
        lua_pushinteger(L, 0);
        lua_pushstring(L, "bad URL");
        return 3;
    }
    esp_http_client_set_method(cl, HTTP_METHOD_POST);
    esp_http_client_set_header(cl, "Content-Type", ctype);
    bool posting = true;
    int got = 0;
    int status = 0;
    char why[32] = "";
    bool exited = false;
    for (int hop = 0; hop <= 3; ++hop) {
        if (addons_exit_requested()) {
            exited = true;
            break;
        }
        got = 0;
        why[0] = '\0';
        esp_err_t err;
        if (posting) {
            esp_http_client_set_post_field(cl, body, (int)blen);
            err = esp_http_client_open(cl, (int)blen);
        } else {
            err = esp_http_client_open(cl, 0);
        }
        if (err != ESP_OK) {
            snprintf(why, sizeof(why), "open failed (%d)", (int)err);
            status = 0;
            break;
        }
        if (posting) {
            (void)esp_http_client_write(cl, body, (int)blen);
        }
        esp_http_client_fetch_headers(cl);
        int r;
        while (got < cap && (r = esp_http_client_read(cl, buf + got,
                                                      cap - got)) > 0) {
            got += r;
            if (addons_exit_requested()) {
                exited = true;
                break;
            }
        }
        esp_http_client_close(cl);
        status = esp_http_client_get_status_code(cl);
        if (exited) {
            break;
        }
        bool redirect = (status == 301 || status == 302 || status == 303 ||
                         status == 307 || status == 308);
        if (!redirect || hop == 3) {
            break;
        }
        if (esp_http_client_set_redirection(cl) != ESP_OK) {
            snprintf(why, sizeof(why), "bad redirect");
            break;
        }
        if (status == 301 || status == 302 || status == 303) {
            esp_http_client_set_method(cl, HTTP_METHOD_GET);
            posting = false;
        }
    }
    esp_http_client_cleanup(cl);
    if (exited) {
        heap_caps_free(buf);
        return luaL_error(L, "E_EXIT");
    }
    buf[got] = '\0';
    lua_pushlstring(L, buf, (size_t)got);
    lua_pushinteger(L, status);
    if (status >= 200 && status < 300 && got > 0) {
        lua_pushnil(L);
    } else if (why[0]) {
        lua_pushstring(L, why);
    } else if (status < 200 || status >= 300) {
        lua_pushfstring(L, "http %d", status);
    } else {
        lua_pushstring(L, "empty body");
    }
    heap_caps_free(buf);
    return 3;
}

/* mr.bitmap(x, y, w, h, data[, fg[, bg]]) — 1-bit sprite in ONE display
   command (MSB-first bits, rows padded to whole bytes). */
static int l_bitmap(lua_State *L)
{
    if (!ctx(L)->app) {
        return deny_app(L);
    }
    int x = (int)luaL_checkinteger(L, 1);
    int y = (int)luaL_checkinteger(L, 2);
    int w = (int)luaL_checkinteger(L, 3);
    int h = (int)luaL_checkinteger(L, 4);
    size_t len = 0;
    const char *data = luaL_checklstring(L, 5, &len);
    uint16_t fg = (uint16_t)color_arg(L, 6, UI_FG);
    uint16_t bg = (uint16_t)color_arg(L, 7, UI_BG);
    if (w <= 0 || h <= 0 || w > 320 || h > 170) {
        return luaL_error(L, "bitmap: size out of range");
    }
    size_t need = (((size_t)w + 7u) / 8u) * (size_t)h;
    if (len < need) {
        return luaL_error(L, "bitmap: data too short (%u < %u)",
                          (unsigned)len, (unsigned)need);
    }
    display_draw_bitmap_1bpp((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                             (const uint8_t *)data, fg, bg);
    return 0;
}

/* ------------------------------------------------------------- 등록 */

static const luaL_Reg s_radio_funcs[] = {
    {"get_freq", l_get_freq}, {"set_freq", l_set_freq},
    {"get_band", l_get_band}, {"get_band_name", l_get_band_name},
    {"set_band", l_set_band},
    {"get_mode", l_get_mode}, {"set_mode", l_set_mode},
    {"get_vol", l_get_vol}, {"set_vol", l_set_vol},
    {"get_rssi", l_get_rssi}, {"get_snr", l_get_snr},
    {"read_rsq", l_read_rsq},
    {"get_eibi", l_get_eibi}, {"get_time", l_get_time},
    {"seek", l_seek},
    {"get_step", l_get_step}, {"set_step", l_set_step},
    {"get_bw", l_get_bw}, {"set_bw", l_set_bw},
    {"get_bfo", l_get_bfo}, {"set_bfo", l_set_bfo},
    {"scan_ats", l_scan_ats},
    {"get_mute", l_get_mute}, {"set_mute", l_set_mute},
    {"get_agc", l_get_agc}, {"set_agc", l_set_agc},
    {"get_avc", l_get_avc}, {"set_avc", l_set_avc},
    {"get_softmute", l_get_softmute}, {"set_softmute", l_set_softmute},
    {"get_deemph", l_get_deemph}, {"set_deemph", l_set_deemph},
    {"get_stereo", l_get_stereo}, {"set_stereo", l_set_stereo},
    {"get_rds", l_get_rds}, {"get_batt", l_get_batt},
    {"preset_count", l_preset_count}, {"preset_get", l_preset_get},
    {"preset_save", l_preset_save}, {"preset_recall", l_preset_recall},
    {"si_get_prop", l_si_get_prop}, {"si_set_prop", l_si_set_prop},
    {"get_brightness", l_get_brightness}, {"set_brightness", l_set_brightness},
    {"get_theme", l_get_theme}, {"set_theme", l_set_theme},
    {"save_settings", l_save_settings}, {"power_off", l_power_off},
    {"gpio_mode", l_gpio_mode}, {"gpio_read", l_gpio_read},
    {"gpio_write", l_gpio_write},
    {"i2c_write", l_i2c_write}, {"i2c_read", l_i2c_read},
    {"fs_list", l_fs_list}, {"fs_read", l_fs_read}, {"fs_write", l_fs_write},
    {"fs_append", l_fs_write}, {"fs_size", l_fs_size},
    {"fs_remove", l_fs_remove}, {"fs_mkdir", l_fs_mkdir},
    {"store_get", l_store_get}, {"store_set", l_store_set},
    {"poll_input", l_poll_input}, {"input_text", l_input_text},
    {"millis", l_millis}, {"sleep", l_sleep}, {"exit", l_exit},
    {"log", l_log},
    {"i2s_setup", l_i2s_setup}, {"audio_play", l_audio_play},
    {"audio_stop", l_audio_stop}, {"audio_vol", l_audio_volume},
    {"audio_volume", l_audio_volume},
    {"audio_active", l_audio_active}, {"audio_state", l_audio_state},
    {"web_html", l_web_html}, {"web_json", l_web_json},
    {"web_url", l_web_url}, {"web_poll", l_web_poll},
    {"rf_tone", l_rf_tone}, {"rf_play", l_rf_play},
    {"rf_stop", l_rf_stop},
    {"mic_setup", l_mic_setup}, {"mic_level", l_mic_level},
    {"mic_stop", l_mic_stop},
    {"wifi_status", l_wifi_status}, {"http_get", l_http_get},
    {"http_post", l_http_post},
    {"wifi_on", l_wifi_on}, {"wifi_off", l_wifi_off},
    {"clear", l_clear}, {"rect", l_rect}, {"text", l_text},
    {"line", l_line}, {"pixel", l_pixel}, {"circle", l_circle},
    {"fill_circle", l_fill_circle}, {"toast", l_toast}, {"flush", l_flush},
    {"disp_dropped", l_disp_dropped},
    {"rgb", l_rgb},
    {"scroll_rect", l_scroll_rect}, {"text_w", l_text_w},
    {"get_lang", l_get_lang}, {"get_band_range", l_get_band_range},
    {"get_location", l_get_location}, {"get_solar", l_get_solar},
    {"get_palette", l_get_palette}, {"json_decode", l_json_decode},
    {"bitmap", l_bitmap},
    {"adc_sample", l_adc_sample},
    {NULL, NULL}
};

static void register_mr(lua_State *L)
{
    luaL_newlib(L, s_radio_funcs);

    lua_pushinteger(L, UI_BG);       lua_setfield(L, -2, "COLOR_BG");
    lua_pushinteger(L, UI_PANEL);    lua_setfield(L, -2, "COLOR_CARD");
    lua_pushinteger(L, UI_CELL);     lua_setfield(L, -2, "COLOR_CHIP");
    lua_pushinteger(L, UI_FG);       lua_setfield(L, -2, "COLOR_TEXT");
    lua_pushinteger(L, UI_MUTED);    lua_setfield(L, -2, "COLOR_TEXT2");
    lua_pushinteger(L, UI_LINE);     lua_setfield(L, -2, "COLOR_TEXT3");
    lua_pushinteger(L, UI_ACC);      lua_setfield(L, -2, "COLOR_ACCENT");
    lua_pushinteger(L, UI_LINE);     lua_setfield(L, -2, "COLOR_LINE");
    lua_pushinteger(L, UI_TRACK);    lua_setfield(L, -2, "COLOR_TRACK");
    lua_pushinteger(L, UI_OK);       lua_setfield(L, -2, "COLOR_GREEN");
    lua_pushinteger(L, UI_WARN);     lua_setfield(L, -2, "COLOR_ORANGE");
    lua_pushinteger(L, UI_RED);      lua_setfield(L, -2, "COLOR_RED");
    lua_pushinteger(L, 0xFFFF);      lua_setfield(L, -2, "COLOR_WHITE");
    lua_pushinteger(L, 0x0000);      lua_setfield(L, -2, "COLOR_BLACK");
    lua_pushinteger(L, UI_W);        lua_setfield(L, -2, "SCREEN_W");
    lua_pushinteger(L, UI_H);        lua_setfield(L, -2, "SCREEN_H");

    lua_setglobal(L, "mr");
}

lua_State *mr_lua_new(bool app, const char *file, bool root)
{
    s_lua_mem_used = 0;
    lua_State *L = lua_newstate(psram_alloc, NULL);
    if (!L) {
        snprintf(s_err, sizeof(s_err), "E_MEM: cannot create Lua state");
        return NULL;
    }
    mr_ctx_t *c = heap_caps_calloc(1, sizeof(mr_ctx_t), LUA_MEM_CAPS);
    if (!c) {
        lua_close(L);
        return NULL;
    }
    c->app = app;
    c->root = root;
    c->budget = LUA_MAX_INSTRUCTIONS;
    snprintf(c->file, sizeof(c->file), "%s", file ? file : "addon.lua");
    *(mr_ctx_t **)lua_getextraspace(L) = c;

    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);
    register_mr(L);
    lua_sethook(L, hook_count, LUA_MASKCOUNT, 20000);

    s_L = L;
    s_ctx = c;
    return L;
}

const char *mr_lua_exec(lua_State *L, const char *src, size_t len,
                        const char *chunk)
{
    s_err[0] = '\0';
    s_exec_exited = false;
    reset_budget(L);
    int rc = luaL_loadbufferx(L, src, len, chunk ? chunk : "=addon", "t");
    if (rc != LUA_OK) {
        snprintf(s_err, sizeof(s_err), "E_SYNTAX: %s",
                 lua_tostring(L, -1) ? lua_tostring(L, -1) : "load failed");
        lua_pop(L, 1);
        return s_err;
    }
    reset_budget(L);
    rc = lua_pcall(L, 0, 0, 0);
    if (rc != LUA_OK) {
        const char *e = lua_tostring(L, -1);
        if (e && strstr(e, "E_EXIT")) {
            lua_pop(L, 1);
            s_exec_exited = true;   /* top-level exit: do not call main() */
            return NULL;
        }
        snprintf(s_err, sizeof(s_err), "E_RUNTIME: %s", e ? e : "error");
        lua_pop(L, 1);
        return s_err;
    }
    return NULL;
}

bool mr_lua_exit_early(void)
{
    return s_exec_exited;
}

const char *mr_lua_call_main(lua_State *L)
{
    reset_budget(L);
    lua_getglobal(L, "main");
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return NULL;
    }
    int rc = lua_pcall(L, 0, 0, 0);
    if (rc != LUA_OK) {
        const char *e = lua_tostring(L, -1);
        if (e && strstr(e, "E_EXIT")) {
            lua_pop(L, 1);
            return NULL;
        }
        snprintf(s_err, sizeof(s_err), "E_RUNTIME: %s", e ? e : "error");
        lua_pop(L, 1);
        return s_err;
    }
    return NULL;
}

void mr_lua_close(lua_State *L)
{
    if (!L) {
        return;
    }
    mr_ctx_t *c = *(mr_ctx_t **)lua_getextraspace(L);
    /* 2.2.5: 저장소는 add-on 종료 때 딱 한 번, 바뀐 경우에만 플래시에 쓴다.
       app_task 스택은 내부 RAM 이라 LittleFS 쓰기가 안전하다. */
    if (c) {
        store_flush(c);
        if (c->store) {
            heap_caps_free(c->store);
            c->store = NULL;
        }
    }
    lua_close(L);
    s_lua_mem_used = 0;
    if (c) {
        heap_caps_free(c);
    }
    if (s_L == L) {
        s_L = NULL;
        s_ctx = NULL;
    }
}
