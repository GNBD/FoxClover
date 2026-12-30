/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Add-on loader: /flash 어디에 있든 .lua 하나를 실행형 앱으로 실행한다.
 *
 *  - 실행형(app)만 지원한다. 백그라운드 상주 애드온은 없다.
 *  - 실행 중이 아닐 때 이 모듈이 점유하는 RAM 은 상태 변수 몇 바이트뿐이다
 *    (Lua VM/태스크 스택/스크립트 버퍼는 실행 시에만 할당하고 전부 해제).
 *  - 실행하는 동안에는 독점 모드로 들어간다: 디코더/BLE/Wi-Fi 를 멈추고
 *    (스크립트가 -- @wifi 를 선언했으면 Wi-Fi 만 허용) 애드온만 단독 실행.
 *  - 종료하면(짧게: 스크립트 종료, 길게: 강제 종료) 자원을 회수하고
 *    메인 라디오 화면으로 돌아간다.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "lauxlib.h"

#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "app.h"
#include "flashfs.h"
#include "lang.h"
#include "lua_mr.h"
#include "addons.h"
#include "ui_queue.h"
#include "audio_stream.h"
#include "ble.h"
#include "wifi.h"

static const char *TAG = "addons";

/* hmi.h 의 전역 입력 잠금 타임스탬프 (ms). hmi.h 는 TAG 도 extern 으로
   선언해 이 파일의 static TAG 와 충돌하므로 필요한 것만 직접 선언한다. */
extern uint32_t s_input_lock;

#define ADDON_DIR   "addons"
#define TRUST_FILE  "addons/.trust"
/* Lua 태스크 스택은 내부 RAM 에서 잡는다. PSRAM 스택은 SPI 플래시 캐시를
   내리는 호출(flashfs/LittleFS, NVS, Wi-Fi)과 같이 쓸 수 없다: 이 빌드는
   CONFIG_SPI_FLASH_AUTO_SUSPEND 가 꺼져 있어, 스택이 PSRAM 에 있는 태스크가
   플래시를 읽는 순간 캐시가 꺼진 채로 스택을 건드리게 되어 즉시 패닉한다.
   Lua VM·객체·바이트코드와 스크립트 버퍼는 그대로 PSRAM 을 쓴다.
   내부 RAM 이 빠듯할 때를 위해 12 KB → 10 KB 한 번만 폴백한다(6 KB 금지). */
#define ADDON_STACK_BYTES    (16 * 1024)
#define ADDON_STACK_FALLBACK (12 * 1024)
#define ADDON_STACK_MIN      (10 * 1024)
/* 2.2.2: the previous addon_app task frees its internal-RAM stack via
   vTaskDelete(NULL) asynchronously (IDLE task). Wait up to this long for the
   largest internal block to reach 16 KB before creating the next task. */
#define ADDON_RECLAIM_WAIT_MS 400u
static volatile bool s_task_live;
static bool s_task_ran;

static bool s_unknown;
static bool s_root;
static volatile bool s_app_active;
static volatile bool s_app_exit;
static volatile bool s_app_done;
static volatile bool s_app_error;
static char s_err[96];
static SemaphoreHandle_t s_q_lock;
static int s_input_q[16];
static int s_input_head;
static int s_input_tail;

/* 독점 모드에서 복원할 시스템 상태 (애드온 실행 중에만 의미가 있다) */
static uint8_t s_prev_wifi;
static bool    s_prev_ble;
static bool    s_prev_muted;   /* 2.2.1: 진입 직전의 실제 하드 뮤트 상태 */
/* 2.2.1: 애드온 종료 직후 입력 잠금(ms). 종료 버튼이 라디오 화면에서
   다시 발동(이중 실행)하지 않도록 잠깐 무시한다. */
#define ADDON_EXIT_COOLDOWN_MS 250u

/* ------------------------------------------------------------- 예제 */

static const char EX_SIGNAL[] =
    "-- @type app\n"
    "-- @name Signal meter\n"
    "-- Turn: nothing. Click: next band. Long: close.\n"
    "function main()\n"
    "  while true do\n"
    "    mr.clear(mr.COLOR_BG)\n"
    "    mr.rect(6, 6, 308, 34, mr.COLOR_CARD, 12)\n"
    "    mr.text(18, 12, \"SIGNAL\", mr.COLOR_TEXT2, 8)\n"
    "    mr.text(18, 22, string.format(\"%d kHz  %s\", mr.get_freq() // 1000,\n"
    "             mr.get_mode()), mr.COLOR_TEXT, 15)\n"
    "    local rssi = mr.get_rssi()\n"
    "    local snr = mr.get_snr()\n"
    "    mr.text(18, 52, \"RSSI \" .. rssi .. \" dBuV\", mr.COLOR_TEXT2, 10)\n"
    "    local w = math.floor((rssi - 10) * 4)\n"
    "    if w < 0 then w = 0 end\n"
    "    if w > 260 then w = 260 end\n"
    "    mr.rect(18, 68, 260, 10, mr.COLOR_TRACK, 5)\n"
    "    mr.rect(18, 68, w, 10, mr.COLOR_GREEN, 5)\n"
    "    mr.text(18, 88, \"SNR \" .. snr .. \" dB\", mr.COLOR_TEXT2, 10)\n"
    "    local s = math.floor(snr * 5)\n"
    "    if s < 0 then s = 0 end\n"
    "    if s > 260 then s = 260 end\n"
    "    mr.rect(18, 104, 260, 10, mr.COLOR_TRACK, 5)\n"
    "    mr.rect(18, 104, s, 10, mr.COLOR_ACCENT, 5)\n"
    "    mr.text(18, 130, \"band \" .. mr.get_band_name(), mr.COLOR_TEXT3, 8)\n"
    "    mr.text(18, 146, \"turn/click: band   long: close\",\n"
    "            mr.COLOR_TEXT3, 8)\n"
    "    mr.flush()\n"
    "    local ev = mr.poll_input()\n"
    "    if ev == \"long\" then mr.exit() end\n"
    "    if ev == \"click\" then mr.set_band((mr.get_band() + 1) % 14) end\n"
    "    if ev == \"left\" or ev == \"right\" then\n"
    "      mr.set_freq(mr.get_freq() + (ev == \"right\" and 10000 or -10000))\n"
    "    end\n"
    "    mr.sleep(150)\n"
    "  end\n"
    "end\n";

static const char EX_MORSE[] =
    "-- @type app\n"
    "-- @name Morse beacon\n"
    "-- CQ CQ CQ in 15 WPM, drawn as light flashes.\n"
    "local msg = \"CQ DE FOXCLOVER\"\n"
    "local dot = 80\n"
    "local code = {\n"
    "  C=\"-.-.\", Q=\"--.-\", D=\"-..\", E=\".\", M=\"--\", I=\"..\",\n"
    "  N=\"-.\", R=\".-.\", A=\".-\", O=\"---\",\n"
    "}\n"
    "function main()\n"
    "  while true do\n"
    "    mr.clear(mr.COLOR_BLACK)\n"
    "    mr.text(160, 60, msg, mr.COLOR_TEXT3, 10)\n"
    "    mr.flush()\n"
    "    for i = 1, #msg do\n"
    "      local ch = msg:sub(i, i)\n"
    "      local c = code[ch]\n"
    "      if c then\n"
    "        for j = 1, #c do\n"
    "          local len = (c:sub(j, j) == \".\") and dot or dot * 3\n"
    "          mr.rect(150, 80, 20, 20, mr.COLOR_ACCENT, 10)\n"
    "          mr.flush()\n"
    "          mr.sleep(len)\n"
    "          mr.rect(150, 80, 20, 20, mr.COLOR_BLACK, 10)\n"
    "          mr.flush()\n"
    "          mr.sleep(dot)\n"
    "        end\n"
    "        mr.sleep(dot * 2)\n"
    "      else\n"
    "        mr.sleep(dot * 4)\n"
    "      end\n"
    "      if mr.poll_input() == \"long\" then mr.exit() end\n"
    "    end\n"
    "    mr.sleep(1200)\n"
    "  end\n"
    "end\n";

static const char EX_WATERFALL[] =
    "-- @type app\n"
    "-- @name Waterfall\n"
    "-- RSSI 기반 신호 히스토리 워터폴 (오른쪽으로 한 열씩)\n"
    "local W = mr.SCREEN_W\n"
    "local H = mr.SCREEN_H\n"
    "local TOP, BOT = 30, 148\n"
    "local function bcol(n)\n"
    "  if n > 75 then return mr.COLOR_RED end\n"
    "  if n > 55 then return mr.COLOR_ORANGE end\n"
    "  if n > 30 then return mr.COLOR_GREEN end\n"
    "  return mr.COLOR_ACCENT\n"
    "end\n"
    "local function header()\n"
    "  mr.rect(0, 0, W, 27, mr.COLOR_BG, 0)\n"
    "  mr.text(6, 4, string.format('%.3f MHz', mr.get_freq() / 1000000),\n"
    "          mr.COLOR_ACCENT, 15)\n"
    "  mr.text(6, 18, mr.get_mode() .. '  ' .. mr.get_band_name(),\n"
    "          mr.COLOR_TEXT2, 8)\n"
    "end\n"
    "function main()\n"
    "  mr.clear(mr.COLOR_BLACK)\n"
    "  header()\n"
    "  local x = 0\n"
    "  while true do\n"
    "    local rssi = mr.get_rssi()\n"
    "    local snr = mr.get_snr()\n"
    "    local d = rssi - 10\n"
    "    if d < 0 then d = 0 end\n"
    "    if d > 60 then d = 60 end\n"
    "    local h = math.floor(d * (BOT - TOP) / 60)\n"
    "    mr.rect(x, TOP, 1, BOT - TOP, mr.COLOR_BLACK, 0)\n"
    "    if h > 0 then\n"
    "      mr.rect(x, BOT - h, 1, h, bcol(math.floor(d * 100 / 60)), 0)\n"
    "    end\n"
    "    if x % 8 == 0 then\n"
    "      header()\n"
    "      mr.text(150, 18, string.format('RSSI %d  SNR %d', rssi, snr),\n"
    "              mr.COLOR_TEXT, 8)\n"
    "    end\n"
    "    mr.flush()\n"
    "    x = (x + 1) % W\n"
    "    if mr.poll_input() == 'long' then mr.exit() end\n"
    "    mr.sleep(70)\n"
    "  end\n"
    "end\n";

/* 예제 이름 → 본문. 실행형(app) 세 개만 둔다. */
static const struct {
    const char *name;
    const char *src;
} s_examples[] = {
    { "signal.lua",    EX_SIGNAL    },
    { "morse.lua",     EX_MORSE     },
    { "waterfall.lua", EX_WATERFALL },
};
#define EXAMPLE_COUNT ((int)(sizeof(s_examples) / sizeof(s_examples[0])))

/* ------------------------------------------------------------- NVS */
static void pref_load(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("addons", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, "unknown", &v) == ESP_OK) {
            s_unknown = v != 0;
        }
        if (nvs_get_u8(h, "root", &v) == ESP_OK) {
            s_root = v != 0;
        }
        nvs_close(h);
    }
}

static void pref_save(const char *key, bool on)
{
    nvs_handle_t h;
    if (nvs_open("addons", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, key, on ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}

bool addons_unknown_sources(void)
{
    return s_unknown;
}

void addons_set_unknown_sources(bool on)
{
    s_unknown = on;
    pref_save("unknown", on);
}

bool addons_root(void)
{
    return s_root;
}

void addons_set_root(bool on)
{
    s_root = on;
    pref_save("root", on);
}

/* ------------------------------------------------------------- trust */

static uint32_t crc_of_file(const char *file)
{
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", ADDON_DIR, file);
    char *buf = heap_caps_malloc(ADDON_SCRIPT_MAX, MALLOC_CAP_SPIRAM);
    if (!buf) {
        return 0;
    }
    size_t len = 0;
    uint32_t crc = 0;
    if (flashfs_read_file(path, buf, ADDON_SCRIPT_MAX, &len)) {
        crc = flashfs_crc(buf, len);
    }
    heap_caps_free(buf);
    return crc;
}

static void write_trust(void)
{
    char buf[320];
    size_t o = 0;
    for (int i = 0; i < EXAMPLE_COUNT; ++i) {
        o += (size_t)snprintf(buf + o, sizeof(buf) - o, "%08x %s\n",
                              (unsigned)crc_of_file(s_examples[i].name),
                              s_examples[i].name);
    }
    flashfs_write_file(TRUST_FILE, buf, o, false);
}

static bool trust_has(const char *file, uint32_t crc)
{
    const char *base = strrchr(file, '/');
    base = base ? base + 1 : file;
    char buf[512];
    size_t len = 0;
    if (!flashfs_read_file(TRUST_FILE, buf, sizeof(buf) - 1, &len)) {
        return false;
    }
    char line[64];
    const char *p = buf;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n < sizeof(line)) {
            memcpy(line, p, n);
            line[n] = '\0';
            unsigned c = 0;
            char name[40];
            if (sscanf(line, "%x %39s", &c, name) == 2 &&
                strcmp(name, base) == 0 && c == crc) {
                return true;
            }
        }
        if (!e) {
            break;
        }
        p = e + 1;
    }
    return false;
}

static void install_examples(void)
{
    flashfs_mkdir(ADDON_DIR);
    bool added = false;
    for (int i = 0; i < EXAMPLE_COUNT; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "%s/%s", ADDON_DIR, s_examples[i].name);
        if (flashfs_size(path) < 0) {
            flashfs_write_file(path, s_examples[i].src,
                               strlen(s_examples[i].src), false);
            added = true;
        }
    }
    if (added || flashfs_size(TRUST_FILE) < 0) {
        write_trust();
    }
}

/* ------------------------------------------------------------- 입력 */

static void input_push(int code)
{
    if (!s_q_lock) {
        return;
    }
    xSemaphoreTake(s_q_lock, portMAX_DELAY);
    int next = (s_input_tail + 1) % 16;
    if (next != s_input_head) {
        s_input_q[s_input_tail] = code;
        s_input_tail = next;
    }
    xSemaphoreGive(s_q_lock);
}

bool addons_take_input(int *code)
{
    bool got = false;
    if (s_q_lock) {
        xSemaphoreTake(s_q_lock, portMAX_DELAY);
        if (s_input_head != s_input_tail) {
            *code = s_input_q[s_input_head];
            s_input_head = (s_input_head + 1) % 16;
            got = true;
        }
        xSemaphoreGive(s_q_lock);
    }
    return got;
}

/* 애드온을 올리기 직전에 남아 있던 입력(메뉴에서 누른 클릭/릴리즈)을 비운다.
   비우지 않으면 애드온이 시작하자마자 그 입력을 받아 바로 종료/동작한다. */
static void input_reset(void)
{
    if (!s_q_lock) {
        s_input_head = 0;
        s_input_tail = 0;
        return;
    }
    xSemaphoreTake(s_q_lock, portMAX_DELAY);
    s_input_head = 0;
    s_input_tail = 0;
    xSemaphoreGive(s_q_lock);
}

bool addons_wait_input(int *code, uint32_t timeout_ms)
{
    uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
    while ((uint32_t)(esp_timer_get_time() / 1000) - t0 < timeout_ms) {
        if (addons_take_input(code)) {
            return true;
        }
        if (s_app_exit) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}

bool addons_capture_input(void)
{
    return s_app_active;
}

void addons_input(int code)
{
    s_last_input_ms = now_ms();
    if (code == ADDON_IN_LONG) {
        s_app_exit = true;
    }
    input_push(code);
}

void addons_request_exit(void)
{
    s_app_exit = true;
}

bool addons_exit_requested(void)
{
    return s_app_exit;
}

bool addons_take_done(void)
{
    bool done = s_app_done;
    s_app_done = false;
    return done;
}

bool addons_app_active(void)
{
    return s_app_active;
}

/* 애드온이 오류로 끝났으면 한 번만 메시지를 복사해 준다 (라디오 복귀 후 표시용). */
bool addons_take_error(char *out, size_t n)
{
    bool e = s_app_error;
    s_app_error = false;
    if (e && out && n) {
        snprintf(out, n, "%s", s_err);
    } else if (out && n) {
        out[0] = '\0';
    }
    return e;
}

const char *addons_last_error(void)
{
    return s_err;
}

/* ------------------------------------------------------------- 토스트 */

void addons_toast(const char *msg)
{
    if (!msg || !*msg) {
        return;
    }
    /* 애드온 태스크에서는 display API 가 자동으로 지연 큐에 들어가고, 화면
       소유 태스크(메인 루프)가 drain 하며 그린다. (메인 루프는 애드온 중
       toast_redraw/라디오 그리기를 건너뛰므로 여기서 직접 그려야 보인다) */
    int tw = display_text_width(msg, DISPLAY_FONT_TINY);
    int w = tw + 24;
    if (w > UI_W - 12) {
        w = UI_W - 12;
    }
    int x = (UI_W - w) / 2;
    int y = UI_H - 26;
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w, 18, 9,
                            UI_PANEL);
    char fit[48];
    fit_text(fit, sizeof(fit), msg, DISPLAY_FONT_TINY, w - 12);
    display_draw_text((int16_t)(x + w / 2), (int16_t)(y + 3), fit,
                      DISPLAY_FONT_TINY, UI_FG, UI_PANEL, DISPLAY_DATUM_TC);
    display_flush();
}

/* 애드온 오류 화면: 크래시/긴 무응답 대신 읽기 쉬운 메시지를 띄우고
   2.2.2: 자동으로 사라지지 않는다 — 사용자가 버튼을 눌러야(클릭/길게) 라디오로
   돌아간다. 오류 문구를 읽을 시간을 충분히 주기 위해서다. */
static void addons_error_screen(const char *msg)
{
    if (!msg || !*msg) {
        return;
    }
    display_fill_screen(UI_BG);
    display_fill_round_rect(12, 24, UI_W - 24, 112, 14, UI_PANEL);
    display_draw_round_rect(12, 24, UI_W - 24, 112, 14, UI_WARN);
    display_draw_text(UI_W / 2, 32, "ADD-ON ERROR", DISPLAY_FONT_SMALL,
                      UI_WARN, UI_PANEL, DISPLAY_DATUM_TC);
    display_fill_rect(28, 50, UI_W - 56, 1, UI_LINE);
    /* 오류 문자열을 42 자씩 잘라 최대 4 줄로 */
    char line[44];
    int n = (int)strlen(msg);
    for (int i = 0; i < 4 && i * 42 < n; ++i) {
        int len = n - i * 42;
        if (len > 42) {
            len = 42;
        }
        memcpy(line, msg + i * 42, (size_t)len);
        line[len] = '\0';
        display_draw_text(UI_W / 2, (int16_t)(58 + i * 13), line,
                          DISPLAY_FONT_TINY, UI_FG, UI_PANEL, DISPLAY_DATUM_TC);
    }
    display_draw_text(UI_W / 2, 118, "press button: return to radio",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL,
                      DISPLAY_DATUM_TC);
    display_flush();
    for (;;) {
        if (s_app_exit) {
            break;                  /* 강제 종료(길게 누르기 포함) */
        }
        int code;
        if (addons_take_input(&code) &&
            (code == ADDON_IN_CLICK || code == ADDON_IN_LONG)) {
            break;                  /* 버튼 클릭/길게 누르기로 닫기 */
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* --------------------------------------------------------- 헤더 판독 */

/* 파일 맨 위 주석 블록에서 -- @wifi 를 찾는다. */
static bool header_wants_wifi(const char *src, size_t len)
{
    size_t i = 0;
    while (i < len) {
        size_t j = i;
        while (j < len && src[j] != '\n') {
            ++j;
        }
        size_t n = j - i;
        if (n >= 6 && strncmp(src + i, "-- @wifi", 8) == 0) {
            return true;
        }
        /* 헤더는 맨 위 주석 블록만: 첫 코드 줄에서 멈춘다 */
        if (n > 0 && !(src[i] == '-' && i + 1 < len && src[i + 1] == '-') &&
            src[i] != '\r' && src[i] != ' ' && src[i] != '\t') {
            break;
        }
        if (j >= len) {
            break;
        }
        i = j + 1;
    }
    return false;
}

bool addons_wants_wifi(const char *path)
{
    if (!path) {
        return false;
    }
    char *buf = heap_caps_malloc(1024, MALLOC_CAP_SPIRAM);
    if (!buf) {
        return false;
    }
    size_t len = 0;
    bool wifi = false;
    if (flashfs_read_file(path, buf, 1024, &len)) {
        wifi = header_wants_wifi(buf, len);
    }
    heap_caps_free(buf);
    return wifi;
}

/* 펌웨어에 들어 있는 예제인지( .trust CRC 목록 ) 검사. */
bool addons_is_trusted(const char *path)
{
    if (!path) {
        return false;
    }
    char *buf = heap_caps_malloc(ADDON_SCRIPT_MAX, MALLOC_CAP_SPIRAM);
    if (!buf) {
        return false;
    }
    size_t len = 0;
    bool ok = flashfs_read_file(path, buf, ADDON_SCRIPT_MAX, &len);
    bool trusted = ok && trust_has(path, flashfs_crc(buf, len));
    heap_caps_free(buf);
    return trusted;
}

/* ------------------------------------------------------- 독점 모드 */

/* 애드온이 화면/입력을 독점한다. 진행 중이던 스캔/탐색과 다른
   백그라운드 작업은 모두 멈춘다. */
static void addons_enter_exclusive(bool allow_wifi)
{
    s_prev_wifi = s_wifi_mode;
    s_prev_ble = s_ble_on;
    /* 2.2.1: 뮤트는 종료 때 이 값으로만 되돌린다 (주파수/볼륨은 유지) */
    s_prev_muted = radio_mute_is_muted();

    seek_stop();
    ats_cancel();
    spectrum_scan_cancel();
    if (s_prev_ble) {
        ble_set_enabled(false);
    }
    if (s_prev_wifi) {
        wifi_off();
    }
    if (allow_wifi) {
        /* -- @wifi: 저장된 AP(또는 선택된 SSID)로 STA 를 올린다.
           wifi_off() 직후에는 s_wifi_mode == 0 이라 스캔 결과도 없고
           wifi_saved_auto_connect() 는 즉시 리턴한다 — 대신
           wifi_saved_connect_first() 로 STA 모드를 직접 시작한다.
           저장된 AP 가 없으면 AP 모드로 연다. */
        esp_err_t we = ESP_ERR_NOT_FOUND;
        if (wifi_saved_count() > 0 || s_wifi_ssid[0]) {
            we = wifi_saved_connect_first();
        }
        if (we != ESP_OK) {
            we = wifi_start_ap();
        }
        if (we == ESP_OK && s_wifi_mode == 2) {
            /* mr.http_get() 이 곧바로 동작하도록 IP 를 잠깐 기다린다(최대 6 s). */
            uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
            while (!s_wifi_got_ip && !s_app_exit &&
                   (uint32_t)(esp_timer_get_time() / 1000) - t0 < 6000u) {
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        }
        ESP_LOGI(TAG, "add-on wifi: mode=%u sta=%d ip=%s",
                 (unsigned)s_wifi_mode, (int)s_sta_connected,
                 s_sta_ip[0] ? s_sta_ip : "-");
    }
    /* Wi-Fi/BLE 를 내린 직후에는 드라이버 태스크/버퍼가 아직 정리 중이라
       내부 RAM 이 곧바로 돌아오지 않는다. 애드온 태스크 스택은 내부 RAM
       에서 잡으므로, 회수·단편화 정리가 끝난 뒤 올리도록 잠깐 쉰다. */
    vTaskDelay(pdMS_TO_TICKS(50));
    /* 메인 태스크에서만 호출된다(웹/콘솔 실행은 UI 큐로 위임). 그래서
       여기서 Wi-Fi 를 꺼도 httpd 자기정지 데드락이 없다. */
}

void addons_restore_system(void)
{
    if (s_prev_ble) {
        ble_set_enabled(true);
    }
    if (s_prev_wifi == 3) {
        wifi_start_apsta();     /* AP+STA 로 깨끗이 복원 (AP-only 로 남기지 않음) */
    } else if (s_prev_wifi == 1) {
        wifi_start_ap();
    } else if (s_prev_wifi == 2) {
        wifi_sta_connect();
    }
    /* 2.2.1: 복원은 뮤트만. 애드온이 바꾼 주파수/볼륨은 그대로 둔다. */
    radio_restore_mute(s_prev_muted);
    /* 종료 입력 쿨다운 + 남은 입력 비우기 (종료 직후 이중 발동 방지) */
    addons_clear_input();
    s_input_lock = now_ms() + ADDON_EXIT_COOLDOWN_MS;
}

/* 애드온 입력 링 비우기 (2.2.1 공개 헬퍼) */
void addons_clear_input(void)
{
    input_reset();
}

/* 전환 중 최소 로딩 화면 */
void addons_loading_screen(const char *msg)
{
    if (!display_owner_is_current()) {
        return;
    }
    display_fill_screen(UI_BG);
    display_draw_text((int16_t)(UI_W / 2), (int16_t)(UI_H / 2 - 16),
                      "FoxClover", DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TC);
    display_draw_text((int16_t)(UI_W / 2), (int16_t)(UI_H / 2),
                      msg ? msg : "LOADING...", DISPLAY_FONT_SMALL, UI_FG,
                      UI_BG, DISPLAY_DATUM_TC);
    display_flush();
}

/* ------------------------------------------------------------- 실행 */

typedef struct {
    char file[64];
    bool root;
    char *src;      /* addons_run_path() 가 이미 읽어 둔 스크립트(PSRAM) */
    size_t len;
} app_job_t;

static void app_task(void *arg)
{
    app_job_t *job = (app_job_t *)arg;
    /* 스크립트는 여기서 다시 읽지 않는다: 플래시를 읽는 호출은 실행 경로
       (addons_run_path)에서 끝냈고, 이 태스크는 넘겨받은 버퍼만 쓴다. */
    char *src = job->src;
    size_t len = job->len;
    job->src = NULL;
    lua_State *L = NULL;

    if (!src) {
        snprintf(s_err, sizeof(s_err), "%s: read failed", job->file);
        s_app_error = true;
        addons_error_screen(s_err);
        goto done;
    }

    L = mr_lua_new(true, job->file, job->root);
    if (!L) {
        snprintf(s_err, sizeof(s_err), "LOW MEM: Lua state");
        s_app_error = true;
        addons_error_screen(s_err);
        goto done;
    }
    const char *err = mr_lua_exec(L, src, len, job->file);
    if (err) {
        snprintf(s_err, sizeof(s_err), "%s", err);
        ESP_LOGW(TAG, "%s", s_err);
        s_app_error = true;
        mr_lua_close(L);
        L = NULL;
        addons_error_screen(s_err);
        goto done;
    }
    err = mr_lua_call_main(L);
    if (err) {
        snprintf(s_err, sizeof(s_err), "%s", err);
        ESP_LOGW(TAG, "%s", s_err);
        s_app_error = true;
        mr_lua_close(L);
        L = NULL;
        addons_error_screen(s_err);
        goto done;
    }
    mr_lua_close(L);
    L = NULL;

done:
    if (L) {
        mr_lua_close(L);          /* 어떤 경로에서도 VM 은 반드시 해제 */
    }
    ESP_LOGI(TAG, "add-on stack high-water %u B",
             (unsigned)(uxTaskGetStackHighWaterMark(NULL)));
    if (src) {
        heap_caps_free(src);
    }
    audio_stream_release();   /* 애드온이 연 웹 라디오/I2S 도 함께 끈다 */
    heap_caps_free(job);
    s_app_done = true;
    s_app_active = false;
    s_task_live = false;
    ESP_LOGI(TAG, "add-on finished (heap %u, psram %u)",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    vTaskDelete(NULL);
}

/* /flash 기준 상대 경로의 .lua 를 실행형 애드온으로 실행한다. */
bool addons_run_path(const char *path)
{
    if (s_app_active) {
        return false;
    }
    size_t plen = path ? strlen(path) : 0;
    if (plen < 5 || strcasecmp(path + plen - 4, ".lua") != 0) {
        snprintf(s_err, sizeof(s_err), "not a .lua file");
        return false;
    }

    char *buf = heap_caps_malloc(ADDON_SCRIPT_MAX, MALLOC_CAP_SPIRAM);
    if (!buf) {
        snprintf(s_err, sizeof(s_err), "E_MEM: script");
        return false;
    }
    size_t len = 0;
    if (!flashfs_read_file(path, buf, ADDON_SCRIPT_MAX, &len)) {
        heap_caps_free(buf);
        snprintf(s_err, sizeof(s_err), "%s: read failed", path);
        return false;
    }
    uint32_t crc = flashfs_crc(buf, len);
    bool wifi = header_wants_wifi(buf, len);

    if (!trust_has(path, crc) && !s_unknown) {
        heap_caps_free(buf);
        addons_toast(tr("Unknown sources is off"));
        snprintf(s_err, sizeof(s_err), "%s", tr("Unknown sources is off"));
        return false;
    }

    app_job_t *job = heap_caps_calloc(1, sizeof(app_job_t), MALLOC_CAP_SPIRAM);
    if (!job) {
        heap_caps_free(buf);
        snprintf(s_err, sizeof(s_err), "E_MEM: job");
        return false;
    }
    snprintf(job->file, sizeof(job->file), "%s", path);
    job->root = s_root;
    job->src = buf;     /* 검사에 쓴 버퍼를 그대로 넘긴다(다시 읽지 않음) */
    job->len = len;

    s_app_exit = false;
    s_app_done = false;
    s_app_error = false;
    input_reset();      /* 실행 전에 눌린 클릭/릴리즈가 애드온 안에서 발동하지 않게 */
    addons_loading_screen("ADD-ON LOADING...");
    addons_enter_exclusive(wifi);
    ESP_LOGI(TAG, "enter add-on %s (wifi %d, heap %u, psram %u)", path,
             (int)wifi, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    /* 2.2.2: wait for the previous addon_app task's stack/TCB to be reclaimed
       by vTaskDelete(NULL) (IDLE task) and for a >=16 KB internal block.
       Waits at most 400 ms; if still tight, the 16 -> 12 -> 10 KB ladder runs
       and the failure message reports the honest free/largest block sizes. */
    if (s_task_ran) {
        uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
        for (;;) {
            if (!s_task_live &&
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                                 MALLOC_CAP_8BIT) >=
                    ADDON_STACK_BYTES) {
                break;
            }
            if ((uint32_t)(esp_timer_get_time() / 1000) - t0 >=
                ADDON_RECLAIM_WAIT_MS) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |
                                             MALLOC_CAP_8BIT) < ADDON_STACK_BYTES) {
            ESP_LOGW(TAG, "internal block %u B after %u ms reclaim wait",
                     (unsigned)heap_caps_get_largest_free_block(
                         MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                     (unsigned)ADDON_RECLAIM_WAIT_MS);
        }
    }

    /* 스택(16 KB)과 TCB 는 내부 RAM 에서 잡는다(xTaskCreate 의 기본 캡).
       실패하면 12 KB -> 10 KB 순서로 줄여 보고, 그래도 안 되면 실행하지
       않는다. 우선순위는 UI 메인 루프(1)와 같게 둔다: 높이면 화면/입력
       처리가 밀린다. */
    s_app_active = true;
    s_task_live = true;
    TaskHandle_t th = NULL;
    BaseType_t rc = xTaskCreate(app_task, "addon_app", ADDON_STACK_BYTES,
                                job, 1, &th);
    if (rc != pdPASS) {
        ESP_LOGW(TAG, "16 KB stack failed, retry with 12 KB (heap %u)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        rc = xTaskCreate(app_task, "addon_app", ADDON_STACK_FALLBACK,
                         job, 1, &th);
    }
    if (rc != pdPASS) {
        ESP_LOGW(TAG, "12 KB stack failed, retry with 10 KB (heap %u)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        rc = xTaskCreate(app_task, "addon_app", ADDON_STACK_MIN,
                         job, 1, &th);
    }
    if (rc != pdPASS) {
        s_app_active = false;
        s_task_live = false;
        heap_caps_free(job->src);
        heap_caps_free(job);
        addons_restore_system();
        snprintf(s_err, sizeof(s_err), "LOW MEM: task (16K need, free %u, blk %u)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(
                     MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        addons_toast(s_err);
        return false;
    }
    s_task_ran = true;
    ESP_LOGI(TAG, "add-on start %s (heap %u, blk %u, psram %u)", path,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(
                 MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    /* 웹/콘솔에서도 실행되므로 애드온이 화면을 소유하도록 상태를 바꾼다. */
    s_hmi = HMI_LUA;
    return true;
}

void addons_stop_all(void)
{
    s_app_exit = true;
    audio_stream_release();
}

/* ------------------------------------------------------------- 초기화 */

void addons_init(void)
{
    if (!s_q_lock) {
        s_q_lock = xSemaphoreCreateMutex();
    }
    pref_load();
    if (!flashfs_ready()) {
        return;
    }
    install_examples();
    lang_install_examples();
    ESP_LOGI(TAG, "add-ons ready (unknown=%d root=%d)", s_unknown, s_root);
}
