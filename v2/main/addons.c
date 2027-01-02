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
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "mbedtls/sha256.h"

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
#include "addon_web.h"
#include "addon_store.h"
#include "rf_tone.h"
#include "mic_input.h"
#include "wifi_restore_plan.h"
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
/* FoxClover 2.2.12: -- @hold opt-in. False (default) = a long press exits the
   add-on immediately (100% legacy behaviour). True = the long press no longer
   exits; "long" is only pushed to the add-on's mr.poll_input() queue, and
   the script must provide its own exit (mr.exit() / return). */
static volatile bool s_app_hold;
static volatile bool s_app_done;
static volatile bool s_app_error;
/* FoxClover 2.2.5: error text up to 160 B in a lazily allocated PSRAM block
   (was a 96 B internal .bss buffer that clipped long Lua error messages).
   The full string is passed to the HMI_ERROR screen so nothing is cut to the
   39-character toast. */
#define ADDON_ERR_MAX 160
static char *s_err;

static char *err_buf(void)
{
    if (!s_err) {
        s_err = (char *)heap_caps_malloc(ADDON_ERR_MAX,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_err) {
            s_err = (char *)malloc(ADDON_ERR_MAX);
        }
    }
    return s_err;
}
static SemaphoreHandle_t s_q_lock;
static int s_input_q[16];
static int s_input_head;
static int s_input_tail;

/* 독점 모드에서 복원할 시스템 상태 (애드온 실행 중에만 의미가 있다) */
static uint8_t s_prev_wifi;
static bool    s_prev_ble;
static bool    s_prev_muted;   /* 2.2.1: 진입 직전의 실제 하드 뮤트 상태 */
/* 2.2.12 hotfix: 애드온이 -- @wifi 로 다른 네트워크를 고르더라도 종료 때
   원래 선택해 둔 STA 네트워크로 되돌릴 수 있게 함께 기억한다. */
static char    s_prev_wifi_ssid[33];
static char    s_prev_wifi_pass[65];
/* 2.2.1: 애드온 종료 직후 입력 잠금(ms). 종료 버튼이 라디오 화면에서
   다시 발동(이중 실행)하지 않도록 잠깐 무시한다. */
#define ADDON_EXIT_COOLDOWN_MS 250u

/* FoxClover 2.2.3: the 6 built-in Fox add-ons are embedded as const RODATA
   (flash only, 0 B internal RAM). Each source is byte-identical to the file
   of the same name in example-addons/ (index.json lists their SHA-256). */
static const char FOX_MORSE_LUA[] =
    "-- FoxClover Morse (CW) Paddle Translator (fox_morse.lua)\n"
    "-- Requires FoxClover 2.2.0+ (uses mr.text(..., bg)).\n"
    "-- Strictly under FoxClover's DISPLAY_CMD_MAX=192 queue (~45 cmds/frame!).\n"
    "--\n"
    "-- Controls:\n"
    "--   Turn Left  : Dot  (.)\n"
    "--   Turn Right : Dash (-)\n"
    "--   Click      : Commit letter  (or insert Space if pattern buffer is empty)\n"
    "--   Auto       : Commits current letter after 1.2s pause (with progress bar)\n"
    "--   Long press : Exit\n"
    "\n"
    "local W, H = 320, 170\n"
    "\n"
    "-- FoxClover dark palette\n"
    "local BG     = mr.rgb(10, 16, 26)\n"
    "local CARD   = mr.rgb(19, 31, 48)\n"
    "local CARD2  = mr.rgb(13, 21, 33)\n"
    "local LINE   = mr.rgb(42, 60, 84)\n"
    "local FOX    = mr.rgb(192, 178, 248)\n"
    "local CLOVER = mr.rgb(106, 216, 120)\n"
    "local TEXT   = mr.rgb(242, 248, 255)\n"
    "local MUTED  = mr.rgb(142, 164, 192)\n"
    "local GOLD   = mr.rgb(255, 212, 82)\n"
    "local CORAL  = mr.rgb(240, 102, 102)\n"
    "local DIM    = mr.rgb(30, 44, 64)\n"
    "\n"
    "-- Complete ITU International Morse table (A-Z, 0-9, common punctuation & SOS)\n"
    "local MORSE = {\n"
    "  [\".-\"]    = \"A\", [\"-..\"]   = \"D\", [\"..-.\"]  = \"F\", [\"--.\"]   = \"G\",\n"
    "  [\"....\"]  = \"H\", [\"..\"]    = \"I\", [\".---\"]  = \"J\", [\"-.-\"]   = \"K\",\n"
    "  [\".-..\"]  = \"L\", [\"--\"]    = \"M\", [\"-.\"]    = \"N\", [\"---\"]   = \"O\",\n"
    "  [\".--.\"]  = \"P\", [\"--.-\"]  = \"Q\", [\".-.\"]   = \"R\", [\"...\"]   = \"S\",\n"
    "  [\"-\"]     = \"T\", [\"..-\"]   = \"U\", [\"...-\"]  = \"V\", [\".--\"]   = \"W\",\n"
    "  [\"-..-\"]  = \"X\", [\"-.--\"]  = \"Y\", [\"--..\"]  = \"Z\", [\"-...\"]  = \"B\",\n"
    "  [\"-.-.\"]  = \"C\", [\".\"]     = \"E\",\n"
    "  [\"-----\"] = \"0\", [\".----\"] = \"1\", [\"..---\"] = \"2\", [\"...--\"] = \"3\",\n"
    "  [\"....-\"] = \"4\", [\".....\"] = \"5\", [\"-....\"] = \"6\", [\"--...\"] = \"7\",\n"
    "  [\"---..\"] = \"8\", [\"----.\"] = \"9\",\n"
    "  [\".-.-.-\"] = \".\", [\"--..--\"] = \",\", [\"..--..\"] = \"\?\", [\"-..-.\"] = \"/\",\n"
    "  [\"-...-\"]  = \"=\", [\".-.-.\"]  = \"+\",\n"
    "  [\"...---...\"] = \"SOS\",\n"
    "}\n"
    "\n"
    "local AUTO_MS = 1250\n"
    "local MAX_BUF = 9\n"
    "local MAX_TEXT = 40\n"
    "\n"
    "local pattern = \"\"\n"
    "local out_text = \"\"\n"
    "local last_input_ms = 0\n"
    "local last_bar_w = -1\n"
    "local need_bg = true\n"
    "local ui_dirty = true\n"
    "\n"
    "local function decode(p)\n"
    "  if p == \"\" then return \"\" end\n"
    "  return MORSE[p] or \"\?\"\n"
    "end\n"
    "\n"
    "local function next_branch_hint(p)\n"
    "  if p == \"\" then\n"
    "    return \"L: DOT (.) = E    R: DASH (-) = T\", \"TRY: ... --- ... (SOS)\"\n"
    "  end\n"
    "  local dot_c = MORSE[p .. \".\"] or \"\"\n"
    "  local dsh_c = MORSE[p .. \"-\"] or \"\"\n"
    "  local l1\n"
    "  if dot_c ~= \"\" and dsh_c ~= \"\" then\n"
    "    l1 = \"NEXT  L(.): \" .. dot_c .. \"    R(-): \" .. dsh_c\n"
    "  elseif dot_c ~= \"\" then\n"
    "    l1 = \"NEXT  L(.): \" .. dot_c .. \"    R(-): --\"\n"
    "  elseif dsh_c ~= \"\" then\n"
    "    l1 = \"NEXT  L(.): --    R(-): \" .. dsh_c\n"
    "  else\n"
    "    -- Check if any longer valid code starts with p\n"
    "    local has_dot, has_dsh = false, false\n"
    "    local lp = #p\n"
    "    for code, _ in pairs(MORSE) do\n"
    "      if #code > lp and string.sub(code, 1, lp) == p then\n"
    "        local nxt = string.sub(code, lp + 1, lp + 1)\n"
    "        if nxt == \".\" then has_dot = true else has_dsh = true end\n"
    "      end\n"
    "    end\n"
    "    if has_dot or has_dsh then\n"
    "      l1 = \"KEEP GOING:  \" .. (has_dot and \"L(.) \" or \"\") .. (has_dsh and \"R(-)\" or \"\")\n"
    "    else\n"
    "      l1 = \"CLICK TO COMMIT  (AUTO 1.2s)\"\n"
    "    end\n"
    "  end\n"
    "  local cur_ch = decode(p)\n"
    "  local l2 = (cur_ch ~= \"\?\") and (\"NOW: \" .. p .. \" = \" .. cur_ch .. \"   CLICK: OK\") or (\"UNKNOWN: \" .. p .. \"   CLICK: CLEAR\")\n"
    "  return l1, l2\n"
    "end\n"
    "\n"
    "local function commit_pattern(from_click)\n"
    "  if pattern == \"\" then\n"
    "    if from_click then\n"
    "      if #out_text > 0 and string.sub(out_text, -1) ~= \" \" then\n"
    "        out_text = out_text .. \" \"\n"
    "        if #out_text > MAX_TEXT then out_text = string.sub(out_text, -MAX_TEXT) end\n"
    "      end\n"
    "      ui_dirty = true\n"
    "    end\n"
    "    return\n"
    "  end\n"
    "  local ch = MORSE[pattern]\n"
    "  if ch then\n"
    "    out_text = out_text .. ch\n"
    "    if #out_text > MAX_TEXT then\n"
    "      out_text = string.sub(out_text, -MAX_TEXT)\n"
    "    end\n"
    "  else\n"
    "    mr.toast(\"UNKNOWN \" .. pattern)\n"
    "  end\n"
    "  pattern = \"\"\n"
    "  last_bar_w = -1\n"
    "  ui_dirty = true\n"
    "end\n"
    "\n"
    "local function draw_header()\n"
    "  mr.rect(0, 0, W, 19, BG, 0)\n"
    "  mr.text(8, 5, \"FOX\", FOX, 8, BG)\n"
    "  mr.text(34, 5, \"CW\", CLOVER, 8, BG)\n"
    "  mr.text(62, 5, \"MORSE PADDLE\", MUTED, 8, BG)\n"
    "  mr.rect(246, 2, 66, 14, CARD, 4)\n"
    "  mr.text(255, 5, \"LEN \" .. #out_text, FOX, 8, CARD)\n"
    "  mr.line(0, 19, W - 1, 19, LINE)\n"
    "end\n"
    "\n"
    "-- Draw bold geometric dots & dashes inside card (y 71..106)\n"
    "local function draw_symbols()\n"
    "  mr.rect(14, 78, 206, 24, CARD, 0)\n"
    "  if pattern == \"\" then\n"
    "    mr.text(16, 86, \"TURN LEFT (.)  OR  RIGHT (-)\", MUTED, 8, CARD)\n"
    "    return\n"
    "  end\n"
    "  local x = 16\n"
    "  for i = 1, #pattern do\n"
    "    local s = string.sub(pattern, i, i)\n"
    "    if s == \".\" then\n"
    "      mr.fill_circle(x + 6, 90, 5, CLOVER)\n"
    "      x = x + 18\n"
    "    else\n"
    "      mr.rect(x, 85, 22, 10, GOLD, 4)\n"
    "      x = x + 28\n"
    "    end\n"
    "    if x > 210 then break end\n"
    "  end\n"
    "end\n"
    "\n"
    "local function draw_progress(now)\n"
    "  local bar_x, bar_y, bar_w_max = 12, 109, W - 24\n"
    "  local w = 0\n"
    "  if pattern ~= \"\" then\n"
    "    local elapsed = now - last_input_ms\n"
    "    local rem = 1.0 - (elapsed / AUTO_MS)\n"
    "    if rem < 0 then rem = 0 end\n"
    "    if rem > 1 then rem = 1 end\n"
    "    w = math.floor(rem * bar_w_max)\n"
    "  end\n"
    "  if w == last_bar_w and not ui_dirty and not need_bg then return false end\n"
    "  last_bar_w = w\n"
    "  mr.rect(bar_x, bar_y, bar_w_max, 3, DIM, 0)\n"
    "  if w > 0 then\n"
    "    mr.rect(bar_x, bar_y, w, 3, FOX, 0)\n"
    "  end\n"
    "  return true\n"
    "end\n"
    "\n"
    "local function draw_all(now)\n"
    "  if need_bg then\n"
    "    mr.clear(BG)\n"
    "    draw_header()\n"
    "    -- Output text box\n"
    "    mr.rect(6, 24, W - 12, 42, CARD2, 5)\n"
    "    -- Current symbol / preview card\n"
    "    mr.rect(6, 71, W - 12, 44, CARD, 5)\n"
    "    -- Hint box\n"
    "    mr.rect(6, 120, W - 12, 30, CARD2, 4)\n"
    "    -- Bottom controls\n"
    "    mr.text(8, 155, \"L:DOT  R:DASH  CLICK:OK/SPACE  HOLD:EXIT\", MUTED, 8, BG)\n"
    "    need_bg = false\n"
    "    ui_dirty = true\n"
    "  end\n"
    "\n"
    "  if ui_dirty then\n"
    "    ui_dirty = false\n"
    "    draw_header()\n"
    "\n"
    "    -- Decoded output (2 crisp lines, up to 20 chars/line)\n"
    "    mr.rect(10, 27, W - 20, 36, CARD2, 0)\n"
    "    if out_text == \"\" then\n"
    "      mr.text(14, 38, \"READY...\", MUTED, 15, CARD2)\n"
    "    else\n"
    "      local l1 = out_text\n"
    "      local l2 = \"\"\n"
    "      if #out_text > 20 then\n"
    "        l1 = string.sub(out_text, 1, 20)\n"
    "        l2 = string.sub(out_text, 21)\n"
    "      end\n"
    "      mr.text(14, 29, l1, TEXT, 15, CARD2)\n"
    "      if l2 ~= \"\" then\n"
    "        mr.text(14, 46, l2, TEXT, 15, CARD2)\n"
    "      end\n"
    "    end\n"
    "\n"
    "    -- Symbol dots & dashes\n"
    "    draw_symbols()\n"
    "\n"
    "    -- Big live decoded preview character on the right\n"
    "    mr.rect(228, 74, 80, 32, CARD, 0)\n"
    "    mr.line(224, 77, 224, 105, LINE)\n"
    "    local ch = decode(pattern)\n"
    "    if ch == \"\" then\n"
    "      mr.text(258, 86, \"-\", MUTED, 15, CARD)\n"
    "    elseif #ch > 1 then\n"
    "      -- e.g. SOS\n"
    "      mr.text(242, 83, ch, CLOVER, 15, CARD)\n"
    "    else\n"
    "      mr.text(256, 76, ch, (ch == \"\?\") and CORAL or GOLD, 26, CARD)\n"
    "    end\n"
    "\n"
    "    -- Binary-tree hints\n"
    "    mr.rect(10, 123, W - 20, 24, CARD2, 0)\n"
    "    local h1, h2 = next_branch_hint(pattern)\n"
    "    mr.text(14, 125, h1, CLOVER, 8, CARD2)\n"
    "    mr.text(14, 136, h2, MUTED, 8, CARD2)\n"
    "\n"
    "    draw_progress(now)\n"
    "    mr.flush()\n"
    "    return\n"
    "  end\n"
    "\n"
    "  if draw_progress(now) then\n"
    "    mr.flush()\n"
    "  end\n"
    "end\n"
    "\n"
    "-- Initial draw\n"
    "draw_all(mr.millis())\n"
    "\n"
    "-- Main loop\n"
    "while true do\n"
    "  while true do\n"
    "    local ev = mr.poll_input()\n"
    "    if not ev then break end\n"
    "    if ev == \"long\" then\n"
    "      return\n"
    "    elseif ev == \"left\" then\n"
    "      if #pattern < MAX_BUF then\n"
    "        pattern = pattern .. \".\"\n"
    "        last_input_ms = mr.millis()\n"
    "        ui_dirty = true\n"
    "      end\n"
    "    elseif ev == \"right\" then\n"
    "      if #pattern < MAX_BUF then\n"
    "        pattern = pattern .. \"-\"\n"
    "        last_input_ms = mr.millis()\n"
    "        ui_dirty = true\n"
    "      end\n"
    "    elseif ev == \"click\" then\n"
    "      commit_pattern(true)\n"
    "    end\n"
    "  end\n"
    "\n"
    "  local now = mr.millis()\n"
    "  if pattern ~= \"\" and (now - last_input_ms >= AUTO_MS) then\n"
    "    commit_pattern(false)\n"
    "  end\n"
    "\n"
    "  draw_all(now)\n"
    "  mr.sleep(30)\n"
    "end\n"
;
static const char FOX_CLOVER_CATCH_LUA[] =
    "-- FoxClover Mini-Game: Four-Leaf Catch (fox_clover_catch.lua)\n"
    "-- Radio keeps playing in the background!\n"
    "-- Turn the dial to steer the little fox, catch clovers (+10) & DX stars (+30),\n"
    "-- and dodge static sparks (-1 heart).\n"
    "-- Controls: Turn dial = move | Click = start / restart | Long press = exit\n"
    "\n"
    "local W, H = 320, 170\n"
    "local BG     = mr.rgb(11, 18, 28)\n"
    "local NIGHT  = mr.rgb(17, 27, 42)\n"
    "local CARD   = mr.rgb(20, 32, 48)\n"
    "local LINE   = mr.rgb(36, 51, 71)\n"
    "local FOX    = mr.rgb(186, 172, 240)\n"
    "local FOX_DK = mr.rgb(122, 106, 184)\n"
    "local CLOVER = mr.rgb(102, 201, 115)\n"
    "local LEAF_L = mr.rgb(154, 232, 162)\n"
    "local STAR   = mr.rgb(255, 214, 102)\n"
    "local SPARK  = mr.rgb(244, 102, 102)\n"
    "local TEXT   = mr.rgb(234, 242, 250)\n"
    "local MUTED  = mr.rgb(132, 152, 178)\n"
    "local WHITE  = mr.rgb(255, 255, 255)\n"
    "\n"
    "-- Deterministic tiny PRNG (no math.randomseed dependency)\n"
    "local seed = (mr.millis() % 65521) + 17\n"
    "local function rnd(n)\n"
    "  seed = (seed * 25173 + 13849) % 65536\n"
    "  return (seed % n)\n"
    "end\n"
    "\n"
    "-- Background stars\n"
    "local stars = {}\n"
    "for i = 1, 22 do\n"
    "  stars[i] = {\n"
    "    x = 6 + rnd(W - 12),\n"
    "    y = 22 + rnd(112),\n"
    "    tw = rnd(40),\n"
    "  }\n"
    "end\n"
    "\n"
    "local GROUND_Y = 148\n"
    "local state = \"title\"   -- \"title\" | \"play\" | \"over\"\n"
    "local fox_x = 160\n"
    "local fox_vx = 0\n"
    "local score = 0\n"
    "local best = 0\n"
    "local lives = 3\n"
    "local combo = 0\n"
    "local frame = 0\n"
    "local spawn_cd = 12\n"
    "local flash_t = 0\n"
    "local flash_col = CLOVER\n"
    "local items = {}\n"
    "local popups = {}\n"
    "\n"
    "local function reset_game()\n"
    "  state = \"play\"\n"
    "  fox_x = 160\n"
    "  fox_vx = 0\n"
    "  score = 0\n"
    "  lives = 3\n"
    "  combo = 0\n"
    "  frame = 0\n"
    "  spawn_cd = 10\n"
    "  flash_t = 0\n"
    "  items = {}\n"
    "  popups = {}\n"
    "end\n"
    "\n"
    "local function spawn_item()\n"
    "  local r = rnd(100)\n"
    "  local kind = \"clover\"\n"
    "  if r >= 72 and r < 90 then\n"
    "    kind = \"spark\"\n"
    "  elseif r >= 90 then\n"
    "    kind = \"star\"\n"
    "  end\n"
    "  local spd = 2.0 + math.min(2.6, score / 220.0) + (rnd(10) * 0.08)\n"
    "  if kind == \"star\" then spd = spd + 0.5 end\n"
    "  items[#items + 1] = {\n"
    "    x = 18 + rnd(W - 36),\n"
    "    y = 22,\n"
    "    vy = spd,\n"
    "    kind = kind,\n"
    "  }\n"
    "end\n"
    "\n"
    "local function draw_clover(cx, cy)\n"
    "  mr.fill_circle(cx - 3, cy - 3, 3, CLOVER)\n"
    "  mr.fill_circle(cx + 3, cy - 3, 3, CLOVER)\n"
    "  mr.fill_circle(cx - 3, cy + 3, 3, CLOVER)\n"
    "  mr.fill_circle(cx + 3, cy + 3, 3, CLOVER)\n"
    "  mr.pixel(cx, cy, LEAF_L)\n"
    "  mr.line(cx, cy + 4, cx + 1, cy + 8, CLOVER)\n"
    "end\n"
    "\n"
    "local function draw_star(cx, cy)\n"
    "  mr.line(cx - 5, cy, cx + 5, cy, STAR)\n"
    "  mr.line(cx, cy - 5, cx, cy + 5, STAR)\n"
    "  mr.fill_circle(cx, cy, 2, STAR)\n"
    "  mr.pixel(cx, cy, WHITE)\n"
    "end\n"
    "\n"
    "local function draw_spark(cx, cy)\n"
    "  mr.line(cx - 4, cy - 4, cx + 4, cy + 4, SPARK)\n"
    "  mr.line(cx - 4, cy + 4, cx + 4, cy - 4, SPARK)\n"
    "  mr.fill_circle(cx, cy, 2, SPARK)\n"
    "  mr.pixel(cx, cy, WHITE)\n"
    "end\n"
    "\n"
    "local function draw_fox(cx)\n"
    "  local x = math.floor(cx)\n"
    "  local y = GROUND_Y - 12\n"
    "  -- Body glow\n"
    "  mr.rect(x - 10, y + 4, 20, 8, FOX_DK, 3)\n"
    "  -- Ears\n"
    "  mr.rect(x - 9, y - 8, 5, 6, FOX, 1)\n"
    "  mr.rect(x + 4, y - 8, 5, 6, FOX, 1)\n"
    "  mr.pixel(x - 7, y - 5, BG)\n"
    "  mr.pixel(x + 6, y - 5, BG)\n"
    "  -- Head\n"
    "  mr.rect(x - 10, y - 4, 20, 10, FOX, 4)\n"
    "  -- Eyes & nose\n"
    "  mr.pixel(x - 4, y + 0, BG)\n"
    "  mr.pixel(x + 4, y + 0, BG)\n"
    "  mr.pixel(x, y + 3, BG)\n"
    "  -- Little clover scarf\n"
    "  mr.line(x - 7, y + 6, x + 7, y + 6, CLOVER)\n"
    "  -- Tail flick\n"
    "  local sway = ((frame // 8) % 2 == 0) and 0 or 1\n"
    "  mr.fill_circle(x + 12, y + 8 - sway, 3, FOX)\n"
    "  mr.pixel(x + 14, y + 7 - sway, WHITE)\n"
    "end\n"
    "\n"
    "local function draw_hearts()\n"
    "  for i = 1, 3 do\n"
    "    local hx = 280 + (i - 1) * 12\n"
    "    local col = (i <= lives) and SPARK or LINE\n"
    "    mr.fill_circle(hx, 9, 3, col)\n"
    "  end\n"
    "end\n"
    "\n"
    "local function draw_bg()\n"
    "  mr.clear(BG)\n"
    "  mr.rect(0, 118, W, 32, NIGHT, 0)\n"
    "  for i = 1, #stars do\n"
    "    local s = stars[i]\n"
    "    local bright = ((frame + s.tw) % 36) < 26\n"
    "    mr.pixel(s.x, s.y, bright and MUTED or LINE)\n"
    "  end\n"
    "  -- Soft ground horizon\n"
    "  mr.line(0, GROUND_Y, W - 1, GROUND_Y, CLOVER)\n"
    "  mr.line(0, GROUND_Y + 1, W - 1, GROUND_Y + 1, LINE)\n"
    "  -- Top subtle divider\n"
    "  mr.line(0, 18, W - 1, 18, LINE)\n"
    "end\n"
    "\n"
    "local function draw_hud()\n"
    "  mr.text(8, 5, \"SCORE \" .. score, TEXT, 8, BG)\n"
    "  mr.text(106, 5, \"BEST \" .. best, FOX, 8, BG)\n"
    "  if combo >= 2 then\n"
    "    mr.text(196, 5, \"x\" .. combo, STAR, 8, BG)\n"
    "  end\n"
    "  draw_hearts()\n"
    "end\n"
    "\n"
    "local function draw_title()\n"
    "  draw_bg()\n"
    "  draw_clover(74, 60)\n"
    "  draw_star(246, 58)\n"
    "  draw_fox(160)\n"
    "  mr.text(98, 42, \"Fox\", FOX, 15, BG)\n"
    "  mr.text(136, 42, \"Clover\", CLOVER, 15, BG)\n"
    "  mr.text(112, 66, \"FOUR-LEAF CATCH\", TEXT, 8, BG)\n"
    "  mr.rect(68, 86, 184, 34, CARD, 6)\n"
    "  mr.text(86, 94, \"turn dial: move fox\", MUTED, 8, CARD)\n"
    "  mr.text(92, 106, \"click: start   hold: exit\", CLOVER, 8, CARD)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function draw_over()\n"
    "  draw_bg()\n"
    "  draw_hud()\n"
    "  draw_fox(fox_x)\n"
    "  mr.rect(62, 42, 196, 76, CARD, 8)\n"
    "  mr.text(116, 52, \"GAME OVER\", SPARK, 15, CARD)\n"
    "  mr.text(96, 76, \"SCORE \" .. score .. \"   BEST \" .. best, TEXT, 8, CARD)\n"
    "  mr.text(86, 96, \"click: play again   hold: exit\", CLOVER, 8, CARD)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function update()\n"
    "  frame = frame + 1\n"
    "\n"
    "  -- Gentle inertia steering\n"
    "  fox_x = fox_x + fox_vx\n"
    "  fox_vx = fox_vx * 0.72\n"
    "  if fox_x < 18 then fox_x = 18; fox_vx = 0 end\n"
    "  if fox_x > W - 22 then fox_x = W - 22; fox_vx = 0 end\n"
    "\n"
    "  -- Spawn falling items\n"
    "  spawn_cd = spawn_cd - 1\n"
    "  if spawn_cd <= 0 then\n"
    "    spawn_item()\n"
    "    spawn_cd = math.max(9, 26 - math.floor(score / 45)) + rnd(10)\n"
    "  end\n"
    "\n"
    "  -- Move & check catches\n"
    "  local i = 1\n"
    "  while i <= #items do\n"
    "    local it = items[i]\n"
    "    it.y = it.y + it.vy\n"
    "    local dx = math.abs(it.x - fox_x)\n"
    "    local dy = math.abs(it.y - (GROUND_Y - 8))\n"
    "    if dx <= 16 and dy <= 11 then\n"
    "      if it.kind == \"spark\" then\n"
    "        lives = lives - 1\n"
    "        combo = 0\n"
    "        flash_t = 6\n"
    "        flash_col = SPARK\n"
    "        popups[#popups + 1] = { x = math.floor(it.x), y = GROUND_Y - 22, txt = \"-1\", col = SPARK, t = 14 }\n"
    "        if lives <= 0 then\n"
    "          if score > best then best = score end\n"
    "          state = \"over\"\n"
    "        end\n"
    "      else\n"
    "        combo = combo + 1\n"
    "        local pts = (it.kind == \"star\") and 30 or 10\n"
    "        if combo >= 3 then pts = pts + 5 end\n"
    "        score = score + pts\n"
    "        if score > best then best = score end\n"
    "        flash_t = 4\n"
    "        flash_col = (it.kind == \"star\") and STAR or CLOVER\n"
    "        popups[#popups + 1] = {\n"
    "          x = math.floor(it.x), y = GROUND_Y - 22,\n"
    "          txt = \"+\" .. pts, col = flash_col, t = 14\n"
    "        }\n"
    "      end\n"
    "      table.remove(items, i)\n"
    "    elseif it.y > GROUND_Y + 4 then\n"
    "      if it.kind == \"clover\" then\n"
    "        combo = 0\n"
    "      end\n"
    "      table.remove(items, i)\n"
    "    else\n"
    "      i = i + 1\n"
    "    end\n"
    "  end\n"
    "\n"
    "  -- Update floating score popups\n"
    "  local j = 1\n"
    "  while j <= #popups do\n"
    "    local p = popups[j]\n"
    "    p.y = p.y - 1\n"
    "    p.t = p.t - 1\n"
    "    if p.t <= 0 then\n"
    "      table.remove(popups, j)\n"
    "    else\n"
    "      j = j + 1\n"
    "    end\n"
    "  end\n"
    "\n"
    "  if flash_t > 0 then flash_t = flash_t - 1 end\n"
    "end\n"
    "\n"
    "local function draw_play()\n"
    "  draw_bg()\n"
    "  draw_hud()\n"
    "\n"
    "  -- Subtle catch rim glow\n"
    "  if flash_t > 0 then\n"
    "    mr.line(math.floor(fox_x) - 16, GROUND_Y, math.floor(fox_x) + 16, GROUND_Y, flash_col)\n"
    "  end\n"
    "\n"
    "  for i = 1, #items do\n"
    "    local it = items[i]\n"
    "    local ix, iy = math.floor(it.x), math.floor(it.y)\n"
    "    if it.kind == \"clover\" then\n"
    "      draw_clover(ix, iy)\n"
    "    elseif it.kind == \"star\" then\n"
    "      draw_star(ix, iy)\n"
    "    else\n"
    "      draw_spark(ix, iy)\n"
    "    end\n"
    "  end\n"
    "\n"
    "  draw_fox(fox_x)\n"
    "\n"
    "  for i = 1, #popups do\n"
    "    local p = popups[i]\n"
    "    mr.text(p.x - 6, p.y, p.txt, p.col, 8, BG)\n"
    "  end\n"
    "\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "draw_title()\n"
    "\n"
    "while true do\n"
    "  while true do\n"
    "    local ev = mr.poll_input()\n"
    "    if not ev then break end\n"
    "    if ev == \"long\" then\n"
    "      return\n"
    "    elseif ev == \"left\" then\n"
    "      if state == \"play\" then fox_vx = fox_vx - 6.5 end\n"
    "    elseif ev == \"right\" then\n"
    "      if state == \"play\" then fox_vx = fox_vx + 6.5 end\n"
    "    elseif ev == \"click\" then\n"
    "      if state == \"title\" or state == \"over\" then\n"
    "        reset_game()\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "\n"
    "  if state == \"play\" then\n"
    "    update()\n"
    "    if state == \"over\" then\n"
    "      draw_over()\n"
    "    else\n"
    "      draw_play()\n"
    "    end\n"
    "    mr.sleep(33)\n"
    "  elseif state == \"title\" then\n"
    "    frame = frame + 1\n"
    "    if frame % 12 == 0 then draw_title() end\n"
    "    mr.sleep(40)\n"
    "  else\n"
    "    mr.sleep(40)\n"
    "  end\n"
    "end\n"
;
static const char FOX_BREAKER_LUA[] =
    "-- FoxClover Mini-Game: Fox Breaker (fox_breaker.lua)\n"
    "-- Classic breakout with a FoxClover neon dark theme & clover brick pattern!\n"
    "-- Radio keeps playing in the background.\n"
    "-- Controls: Turn dial = move paddle | Click = launch / restart | Long = exit\n"
    "\n"
    "local W, H = 320, 170\n"
    "local BG     = mr.rgb(11, 18, 28)\n"
    "local CARD   = mr.rgb(20, 32, 48)\n"
    "local LINE   = mr.rgb(36, 51, 71)\n"
    "local FOX    = mr.rgb(186, 172, 240)\n"
    "local CLOVER = mr.rgb(102, 201, 115)\n"
    "local BLUE   = mr.rgb(95, 168, 232)\n"
    "local GOLD   = mr.rgb(255, 214, 102)\n"
    "local SPARK  = mr.rgb(244, 102, 102)\n"
    "local TEXT   = mr.rgb(234, 242, 250)\n"
    "local MUTED  = mr.rgb(132, 152, 178)\n"
    "local WHITE  = mr.rgb(255, 255, 255)\n"
    "\n"
    "local COLS, ROWS = 10, 4\n"
    "local BW, BH, GAP = 28, 10, 2\n"
    "local OX = (W - (COLS * BW + (COLS - 1) * GAP)) // 2\n"
    "local OY = 26\n"
    "\n"
    "local ROW_COL = { FOX, BLUE, CLOVER, GOLD }\n"
    "local ROW_PTS = { 40, 30, 20, 10 }\n"
    "\n"
    "local state = \"title\" -- \"title\" | \"serve\" | \"play\" | \"win\" | \"over\"\n"
    "local pad_x = 160\n"
    "local pad_vx = 0\n"
    "local pad_w = 50\n"
    "local pad_y = 152\n"
    "local bx, by = 160, 144\n"
    "local bvx, bvy = 2.2, -2.5\n"
    "local score, best, lives, level = 0, 0, 3, 1\n"
    "local bricks = {}\n"
    "local bricks_left = 0\n"
    "\n"
    "local function build_level()\n"
    "  bricks = {}\n"
    "  bricks_left = 0\n"
    "  for r = 1, ROWS do\n"
    "    bricks[r] = {}\n"
    "    for c = 1, COLS do\n"
    "      local alive = true\n"
    "      if level % 2 == 0 and (r + c) % 4 == 0 then\n"
    "        alive = false\n"
    "      end\n"
    "      bricks[r][c] = alive\n"
    "      if alive then bricks_left = bricks_left + 1 end\n"
    "    end\n"
    "  end\n"
    "end\n"
    "\n"
    "local function reset_ball()\n"
    "  bx = pad_x\n"
    "  by = pad_y - 7\n"
    "  local dir = (score % 2 == 0) and 1 or -1\n"
    "  local spd = 2.2 + math.min(1.6, (level - 1) * 0.35)\n"
    "  bvx = dir * spd\n"
    "  bvy = -(spd + 0.3)\n"
    "end\n"
    "\n"
    "local function start_game(keep_level)\n"
    "  if not keep_level then\n"
    "    score = 0\n"
    "    lives = 3\n"
    "    level = 1\n"
    "  end\n"
    "  pad_x = 160\n"
    "  pad_vx = 0\n"
    "  build_level()\n"
    "  reset_ball()\n"
    "  state = \"serve\"\n"
    "end\n"
    "\n"
    "local function draw_hud()\n"
    "  mr.text(8, 5, \"SCORE \" .. score, TEXT, 8, BG)\n"
    "  mr.text(98, 5, \"BEST \" .. best, FOX, 8, BG)\n"
    "  mr.text(182, 5, \"LV \" .. level, CLOVER, 8, BG)\n"
    "  for i = 1, 3 do\n"
    "    mr.fill_circle(280 + (i - 1) * 12, 9, 3, i <= lives and SPARK or LINE)\n"
    "  end\n"
    "  mr.line(0, 18, W - 1, 18, LINE)\n"
    "end\n"
    "\n"
    "local function draw_world()\n"
    "  mr.clear(BG)\n"
    "  draw_hud()\n"
    "  for r = 1, ROWS do\n"
    "    for c = 1, COLS do\n"
    "      if bricks[r][c] then\n"
    "        local x = OX + (c - 1) * (BW + GAP)\n"
    "        local y = OY + (r - 1) * (BH + GAP)\n"
    "        mr.rect(x, y, BW, BH, ROW_COL[r], 2)\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "  -- Paddle\n"
    "  local px = math.floor(pad_x - pad_w / 2)\n"
    "  mr.rect(px, pad_y, pad_w, 7, CLOVER, 3)\n"
    "  mr.line(px + 6, pad_y + 1, px + pad_w - 6, pad_y + 1, WHITE)\n"
    "  -- Ball\n"
    "  mr.fill_circle(math.floor(bx), math.floor(by), 3, WHITE)\n"
    "end\n"
    "\n"
    "local function draw_title()\n"
    "  mr.clear(BG)\n"
    "  mr.line(0, 18, W - 1, 18, LINE)\n"
    "  for r = 1, 3 do\n"
    "    for c = 1, COLS do\n"
    "      local x = OX + (c - 1) * (BW + GAP)\n"
    "      local y = 26 + (r - 1) * 10\n"
    "      mr.rect(x, y, BW, 8, ROW_COL[r], 2)\n"
    "    end\n"
    "  end\n"
    "  mr.text(82, 66, \"Fox\", FOX, 15, BG)\n"
    "  mr.text(120, 66, \"Breaker\", CLOVER, 15, BG)\n"
    "  mr.rect(62, 92, 196, 36, CARD, 6)\n"
    "  mr.text(80, 100, \"turn dial: move paddle\", MUTED, 8, CARD)\n"
    "  mr.text(84, 113, \"click: launch   hold: exit\", CLOVER, 8, CARD)\n"
    "  mr.rect(135, 148, 50, 7, CLOVER, 3)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function draw_overlay(title, col, sub)\n"
    "  draw_world()\n"
    "  mr.rect(58, 52, 204, 68, CARD, 8)\n"
    "  mr.text(112, 62, title, col, 15, CARD)\n"
    "  mr.text(92, 84, \"SCORE \" .. score .. \"  BEST \" .. best, TEXT, 8, CARD)\n"
    "  mr.text(82, 102, sub, CLOVER, 8, CARD)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function update()\n"
    "  -- Paddle inertia\n"
    "  pad_x = pad_x + pad_vx\n"
    "  pad_vx = pad_vx * 0.70\n"
    "  local half = pad_w / 2\n"
    "  if pad_x < half + 4 then pad_x = half + 4; pad_vx = 0 end\n"
    "  if pad_x > W - half - 4 then pad_x = W - half - 4; pad_vx = 0 end\n"
    "\n"
    "  if state == \"serve\" then\n"
    "    bx = pad_x\n"
    "    by = pad_y - 7\n"
    "    return\n"
    "  end\n"
    "\n"
    "  if state ~= \"play\" then return end\n"
    "\n"
    "  bx = bx + bvx\n"
    "  by = by + bvy\n"
    "\n"
    "  -- Walls\n"
    "  if bx <= 4 then bx = 4; bvx = math.abs(bvx) end\n"
    "  if bx >= W - 5 then bx = W - 5; bvx = -math.abs(bvx) end\n"
    "  if by <= 22 then by = 22; bvy = math.abs(bvy) end\n"
    "\n"
    "  -- Paddle bounce\n"
    "  if bvy > 0 and by >= pad_y - 4 and by <= pad_y + 6 and\n"
    "     math.abs(bx - pad_x) <= half + 4 then\n"
    "    local hit = (bx - pad_x) / half\n"
    "    bvx = hit * 3.4\n"
    "    if math.abs(bvx) < 0.7 then\n"
    "      bvx = (hit >= 0) and 0.9 or -0.9\n"
    "    end\n"
    "    bvy = -math.abs(bvy)\n"
    "    by = pad_y - 4\n"
    "  end\n"
    "\n"
    "  -- Bricks\n"
    "  for r = 1, ROWS do\n"
    "    for c = 1, COLS do\n"
    "      if bricks[r][c] then\n"
    "        local x = OX + (c - 1) * (BW + GAP)\n"
    "        local y = OY + (r - 1) * (BH + GAP)\n"
    "        if bx + 3 >= x and bx - 3 <= x + BW and\n"
    "           by + 3 >= y and by - 3 <= y + BH then\n"
    "          bricks[r][c] = false\n"
    "          bricks_left = bricks_left - 1\n"
    "          score = score + ROW_PTS[r]\n"
    "          if score > best then best = score end\n"
    "          -- Reflect on shallow axis\n"
    "          local overlap_x = math.min((bx + 3) - x, (x + BW) - (bx - 3))\n"
    "          local overlap_y = math.min((by + 3) - y, (y + BH) - (by - 3))\n"
    "          if overlap_x < overlap_y then\n"
    "            bvx = -bvx\n"
    "          else\n"
    "            bvy = -bvy\n"
    "          end\n"
    "          if bricks_left <= 0 then\n"
    "            state = \"win\"\n"
    "          end\n"
    "          return\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "\n"
    "  -- Bottom out\n"
    "  if by > H + 4 then\n"
    "    lives = lives - 1\n"
    "    if lives <= 0 then\n"
    "      state = \"over\"\n"
    "    else\n"
    "      reset_ball()\n"
    "      state = \"serve\"\n"
    "    end\n"
    "  end\n"
    "end\n"
    "\n"
    "draw_title()\n"
    "\n"
    "while true do\n"
    "  while true do\n"
    "    local ev = mr.poll_input()\n"
    "    if not ev then break end\n"
    "    if ev == \"long\" then\n"
    "      return\n"
    "    elseif ev == \"left\" then\n"
    "      pad_vx = pad_vx - 8.0\n"
    "    elseif ev == \"right\" then\n"
    "      pad_vx = pad_vx + 8.0\n"
    "    elseif ev == \"click\" then\n"
    "      if state == \"title\" or state == \"over\" then\n"
    "        start_game(false)\n"
    "      elseif state == \"win\" then\n"
    "        level = level + 1\n"
    "        start_game(true)\n"
    "      elseif state == \"serve\" then\n"
    "        state = \"play\"\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "\n"
    "  if state == \"play\" or state == \"serve\" then\n"
    "    update()\n"
    "    if state == \"win\" then\n"
    "      draw_overlay(\"CLEAR!\", GOLD, \"click: next level   hold: exit\")\n"
    "    elseif state == \"over\" then\n"
    "      draw_overlay(\"GAME OVER\", SPARK, \"click: play again   hold: exit\")\n"
    "    else\n"
    "      draw_world()\n"
    "      if state == \"serve\" then\n"
    "        mr.text(112, 118, \"click to launch\", GOLD, 8, BG)\n"
    "      end\n"
    "      mr.flush()\n"
    "    end\n"
    "    mr.sleep(28)\n"
    "  else\n"
    "    mr.sleep(40)\n"
    "  end\n"
    "end\n"
;
static const char FOX_SNAKE_LUA[] =
    "-- FoxClover Mini-Game: Clover Snake (fox_snake.lua)\n"
    "-- Classic Snake tuned for a single rotary dial!\n"
    "-- Turn dial LEFT = turn counter-clockwise (90 deg)\n"
    "-- Turn dial RIGHT = turn clockwise (90 deg)\n"
    "-- Radio keeps playing in the background.\n"
    "-- Controls: Turn dial = steer 90 deg | Click = start/restart | Long = exit\n"
    "\n"
    "local W, H = 320, 170\n"
    "local BG     = mr.rgb(11, 18, 28)\n"
    "local CARD   = mr.rgb(20, 32, 48)\n"
    "local LINE   = mr.rgb(36, 51, 71)\n"
    "local FOX    = mr.rgb(186, 172, 240)\n"
    "local CLOVER = mr.rgb(102, 201, 115)\n"
    "local LEAF_L = mr.rgb(154, 232, 162)\n"
    "local GOLD   = mr.rgb(255, 214, 102)\n"
    "local SPARK  = mr.rgb(244, 102, 102)\n"
    "local TEXT   = mr.rgb(234, 242, 250)\n"
    "local MUTED  = mr.rgb(132, 152, 178)\n"
    "\n"
    "local CELL = 10\n"
    "local GX, GY = 10, 22\n"
    "local GW, GH = 30, 14\n"
    "\n"
    "local seed = (mr.millis() % 65521) + 31\n"
    "local function rnd(n)\n"
    "  seed = (seed * 25173 + 13849) % 65536\n"
    "  return (seed % n)\n"
    "end\n"
    "\n"
    "-- Directions: 0=Right, 1=Down, 2=Left, 3=Up\n"
    "local DX = { [0] = 1, [1] = 0, [2] = -1, [3] = 0 }\n"
    "local DY = { [0] = 0, [1] = 1, [2] = 0, [3] = -1 }\n"
    "\n"
    "local state = \"title\"  -- \"title\" | \"play\" | \"over\"\n"
    "local snake = {}\n"
    "local dir = 0\n"
    "local turn_queue = 0\n"
    "local food = { x = 20, y = 7, gold = false }\n"
    "local score, best = 0, 0\n"
    "local last_step = 0\n"
    "\n"
    "local function on_snake(x, y)\n"
    "  for i = 1, #snake do\n"
    "    if snake[i].x == x and snake[i].y == y then\n"
    "      return true\n"
    "    end\n"
    "  end\n"
    "  return false\n"
    "end\n"
    "\n"
    "local function spawn_food()\n"
    "  for _ = 1, 200 do\n"
    "    local x = rnd(GW)\n"
    "    local y = rnd(GH)\n"
    "    if not on_snake(x, y) then\n"
    "      food = { x = x, y = y, gold = (rnd(10) == 0) }\n"
    "      return\n"
    "    end\n"
    "  end\n"
    "end\n"
    "\n"
    "local function start_game()\n"
    "  snake = {\n"
    "    { x = 10, y = 7 },\n"
    "    { x = 9,  y = 7 },\n"
    "    { x = 8,  y = 7 },\n"
    "    { x = 7,  y = 7 },\n"
    "  }\n"
    "  dir = 0\n"
    "  turn_queue = 0\n"
    "  score = 0\n"
    "  spawn_food()\n"
    "  state = \"play\"\n"
    "  last_step = mr.millis()\n"
    "end\n"
    "\n"
    "local function draw_cell(cx, cy, col, r)\n"
    "  local px = GX + cx * CELL + 1\n"
    "  local py = GY + cy * CELL + 1\n"
    "  mr.rect(px, py, CELL - 2, CELL - 2, col, r or 2)\n"
    "end\n"
    "\n"
    "local function draw_food()\n"
    "  local px = GX + food.x * CELL + 5\n"
    "  local py = GY + food.y * CELL + 5\n"
    "  if food.gold then\n"
    "    mr.fill_circle(px, py, 3, GOLD)\n"
    "    mr.pixel(px, py, TEXT)\n"
    "  else\n"
    "    mr.fill_circle(px - 2, py - 2, 2, CLOVER)\n"
    "    mr.fill_circle(px + 2, py - 2, 2, CLOVER)\n"
    "    mr.fill_circle(px - 2, py + 2, 2, CLOVER)\n"
    "    mr.fill_circle(px + 2, py + 2, 2, CLOVER)\n"
    "    mr.pixel(px, py, LEAF_L)\n"
    "  end\n"
    "end\n"
    "\n"
    "local function draw_hud()\n"
    "  mr.text(8, 5, \"SCORE \" .. score, TEXT, 8, BG)\n"
    "  mr.text(106, 5, \"BEST \" .. best, FOX, 8, BG)\n"
    "  mr.text(204, 5, \"LEN \" .. #snake, CLOVER, 8, BG)\n"
    "  local arrows = { [0] = \"DIR:R\", [1] = \"DIR:D\", [2] = \"DIR:L\", [3] = \"DIR:U\" }\n"
    "  mr.text(274, 5, arrows[dir], MUTED, 8, BG)\n"
    "  mr.line(0, 18, W - 1, 18, LINE)\n"
    "end\n"
    "\n"
    "local function draw_play()\n"
    "  mr.clear(BG)\n"
    "  draw_hud()\n"
    "  mr.rect(GX - 2, GY - 2, GW * CELL + 4, GH * CELL + 4, CARD, 4)\n"
    "  draw_food()\n"
    "  for i = #snake, 1, -1 do\n"
    "    local s = snake[i]\n"
    "    local col = (i == 1) and FOX or ((i % 2 == 0) and CLOVER or LEAF_L)\n"
    "    draw_cell(s.x, s.y, col, i == 1 and 3 or 2)\n"
    "  end\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function draw_title()\n"
    "  mr.clear(BG)\n"
    "  mr.line(0, 18, W - 1, 18, LINE)\n"
    "  mr.text(86, 36, \"Clover\", CLOVER, 15, BG)\n"
    "  mr.text(154, 36, \"Snake\", FOX, 15, BG)\n"
    "  -- Cute preview snake\n"
    "  for i = 0, 5 do\n"
    "    mr.rect(108 + i * 16, 62, 12, 10, i == 5 and FOX or CLOVER, 3)\n"
    "  end\n"
    "  mr.rect(58, 86, 204, 48, CARD, 6)\n"
    "  mr.text(72, 94, \"turn LEFT  : turn counter-CW\", MUTED, 8, CARD)\n"
    "  mr.text(72, 106, \"turn RIGHT : turn clockwise\", MUTED, 8, CARD)\n"
    "  mr.text(86, 120, \"click: start   hold: exit\", CLOVER, 8, CARD)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function draw_over()\n"
    "  draw_play()\n"
    "  mr.rect(60, 50, 200, 70, CARD, 8)\n"
    "  mr.text(114, 60, \"GAME OVER\", SPARK, 15, CARD)\n"
    "  mr.text(88, 84, \"SCORE \" .. score .. \"   BEST \" .. best, TEXT, 8, CARD)\n"
    "  mr.text(84, 102, \"click: play again   hold: exit\", CLOVER, 8, CARD)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function step()\n"
    "  if turn_queue ~= 0 then\n"
    "    dir = (dir + turn_queue) % 4\n"
    "    turn_queue = 0\n"
    "  end\n"
    "  local head = snake[1]\n"
    "  local nx = (head.x + DX[dir]) % GW\n"
    "  local ny = (head.y + DY[dir]) % GH\n"
    "\n"
    "  -- Self collision (tail leaves unless eating)\n"
    "  local eating = (nx == food.x and ny == food.y)\n"
    "  local check_n = eating and #snake or (#snake - 1)\n"
    "  for i = 1, check_n do\n"
    "    if snake[i].x == nx and snake[i].y == ny then\n"
    "      state = \"over\"\n"
    "      draw_over()\n"
    "      return\n"
    "    end\n"
    "  end\n"
    "\n"
    "  table.insert(snake, 1, { x = nx, y = ny })\n"
    "  if eating then\n"
    "    score = score + (food.gold and 30 or 10)\n"
    "    if score > best then best = score end\n"
    "    spawn_food()\n"
    "  else\n"
    "    table.remove(snake)\n"
    "  end\n"
    "  draw_play()\n"
    "end\n"
    "\n"
    "draw_title()\n"
    "\n"
    "while true do\n"
    "  while true do\n"
    "    local ev = mr.poll_input()\n"
    "    if not ev then break end\n"
    "    if ev == \"long\" then\n"
    "      return\n"
    "    elseif ev == \"left\" and state == \"play\" then\n"
    "      turn_queue = -1\n"
    "    elseif ev == \"right\" and state == \"play\" then\n"
    "      turn_queue = 1\n"
    "    elseif ev == \"click\" then\n"
    "      if state == \"title\" or state == \"over\" then\n"
    "        start_game()\n"
    "        draw_play()\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "\n"
    "  if state == \"play\" then\n"
    "    local now = mr.millis()\n"
    "    local interval = math.max(95, 190 - math.floor(score / 40) * 12)\n"
    "    if now - last_step >= interval then\n"
    "      last_step = now\n"
    "      step()\n"
    "    end\n"
    "  end\n"
    "  mr.sleep(20)\n"
    "end\n"
;
static const char FOX_WEATHER_DX_LUA[] =
    "-- @wifi\n"
    "-- FoxClover Animated Weather & 7-Day Forecast + Space DX (fox_weather_dx.lua v2)\n"
    "-- Uses FoxClover 2.2.1+ APIs (mr.http_get, mr.get_time, mr.text bg arg).\n"
    "-- 3 animated pages:\n"
    "--   1. NOW      - Live clock, animated sky scene, temp/feels/hum/wind/hPa, PM2.5/PM10\n"
    "--   2. 7-DAY    - 7-day forecast with mini icons, rain %, global min->max range bars\n"
    "--   3. SPACE DX - Live SFI, Kp, Solar Wind, NOAA R/S/G scales, Kp history bars\n"
    "-- Controls: Turn dial = switch page | Click = refresh | Long = exit\n"
    "\n"
    "local W, H = 320, 170\n"
    "local BG     = mr.rgb(11, 18, 28)\n"
    "local SKY_D  = mr.rgb(18, 36, 62)\n"
    "local SKY_N  = mr.rgb(12, 20, 38)\n"
    "local SKY_C  = mr.rgb(22, 30, 44)\n"
    "local CARD   = mr.rgb(20, 32, 48)\n"
    "local CHIP   = mr.rgb(28, 44, 66)\n"
    "local LINE   = mr.rgb(36, 51, 71)\n"
    "local FOX    = mr.rgb(186, 172, 240)\n"
    "local CLOVER = mr.rgb(102, 201, 115)\n"
    "local TEXT   = mr.rgb(234, 242, 250)\n"
    "local MUTED  = mr.rgb(132, 152, 178)\n"
    "local GOLD   = mr.rgb(255, 214, 102)\n"
    "local AMBER  = mr.rgb(240, 168, 72)\n"
    "local CORAL  = mr.rgb(244, 102, 102)\n"
    "local SKY_B  = mr.rgb(95, 178, 245)\n"
    "local CLOUD  = mr.rgb(198, 214, 232)\n"
    "local CLOUD_D= mr.rgb(122, 142, 168)\n"
    "local WHITE  = mr.rgb(255, 255, 255)\n"
    "\n"
    "-- Location from FoxClover's weather location (mr.get_location()).\n"
    "-- Neutral Seoul default (37.5665, 126.9780) when unset or invalid.\n"
    "local LAT = \"37.5665\"\n"
    "local LON = \"126.9780\"\n"
    "do\n"
    "  local ok, loc = pcall(mr.get_location)\n"
    "  if ok and type(loc) == \"table\" then\n"
    "    local la, lo = tonumber(loc.lat), tonumber(loc.lon)\n"
    "    if la and lo and la >= -90 and la <= 90 and lo >= -180 and lo <= 180\n"
    "       and not (la == 0 and lo == 0) then\n"
    "      LAT = string.format(\"%.4f\", la)\n"
    "      LON = string.format(\"%.4f\", lo)\n"
    "    end\n"
    "  end\n"
    "end\n"
    "local URL_WX7 = \"https://api.open-meteo.com/v1/forecast\?latitude=\" .. LAT ..\n"
    "                \"&longitude=\" .. LON ..\n"
    "                \"&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m,pressure_msl\" ..\n"
    "                \"&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max\" ..\n"
    "                \"&timezone=Asia%2FSeoul&forecast_days=7\"\n"
    "local URL_AQ  = \"https://air-quality-api.open-meteo.com/v1/air-quality\?latitude=\" .. LAT ..\n"
    "                \"&longitude=\" .. LON .. \"&current=pm10,pm2_5,us_aqi\"\n"
    "local URL_SFI = \"https://services.swpc.noaa.gov/products/summary/10cm-flux.json\"\n"
    "local URL_WND = \"https://services.swpc.noaa.gov/products/summary/solar-wind-speed.json\"\n"
    "local URL_SC  = \"https://services.swpc.noaa.gov/products/noaa-scales.json\"\n"
    "local URL_KP  = \"https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json\"\n"
    "\n"
    "local state = {\n"
    "  loaded = false,\n"
    "  err = \"\",\n"
    "  obs = \"\",\n"
    "  temp = nil,\n"
    "  feels = nil,\n"
    "  hum = nil,\n"
    "  wind = nil,\n"
    "  pres = nil,\n"
    "  is_day = 1,\n"
    "  wmo = 0,\n"
    "  pm25 = nil,\n"
    "  pm10 = nil,\n"
    "  aqi = nil,\n"
    "  days = {},     -- { label, wmo, tmin, tmax, pop }\n"
    "  sfi = nil,\n"
    "  swind = nil,\n"
    "  kp = nil,\n"
    "  kp_hist = {},\n"
    "  sc_r = 0, sc_s = 0, sc_g = 0,\n"
    "}\n"
    "\n"
    "local page = 1   -- 1=NOW, 2=7-DAY, 3=SPACE DX\n"
    "local frame = 0\n"
    "\n"
    "-- Animated particles (seeded deterministically)\n"
    "local drops = {}\n"
    "for i = 1, 14 do\n"
    "  drops[i] = { x = 6 + ((i * 19) % 74), y = (i * 11) % 68, s = 2 + (i % 3) }\n"
    "end\n"
    "local stars = {}\n"
    "for i = 1, 12 do\n"
    "  stars[i] = { x = 6 + ((i * 23) % 74), y = 6 + ((i * 17) % 44), p = i * 5 }\n"
    "end\n"
    "\n"
    "-- Tiny JSON helpers (flat safe extraction)\n"
    "local function grab_obj(s, key)\n"
    "  local pat = '\"' .. key .. '\"%s*:%s*(%b{})'\n"
    "  return s and s:match(pat) or nil\n"
    "end\n"
    "\n"
    "local function grab_num(s, key)\n"
    "  if not s then return nil end\n"
    "  local v = s:match('\"' .. key .. '\"%s*:%s*(-\?%d+%.\?%d*)')\n"
    "  return v and tonumber(v) or nil\n"
    "end\n"
    "\n"
    "local function grab_str(s, key)\n"
    "  if not s then return nil end\n"
    "  return s:match('\"' .. key .. '\"%s*:%s*\"([^\"]*)\"')\n"
    "end\n"
    "\n"
    "local function grab_arr_nums(s, key)\n"
    "  local out = {}\n"
    "  if not s then return out end\n"
    "  local arr = s:match('\"' .. key .. '\"%s*:%s*(%b[])')\n"
    "  if not arr then return out end\n"
    "  for tok in arr:gmatch(\"(-\?%d+%.\?%d*)\") do\n"
    "    out[#out + 1] = tonumber(tok)\n"
    "  end\n"
    "  return out\n"
    "end\n"
    "\n"
    "local function grab_arr_strs(s, key)\n"
    "  local out = {}\n"
    "  if not s then return out end\n"
    "  local arr = s:match('\"' .. key .. '\"%s*:%s*(%b[])')\n"
    "  if not arr then return out end\n"
    "  for tok in arr:gmatch('\"([^\"]*)\"') do\n"
    "    out[#out + 1] = tok\n"
    "  end\n"
    "  return out\n"
    "end\n"
    "\n"
    "-- Day-of-week label from \"YYYY-MM-DD\" (Sakamoto's algorithm)\n"
    "local WDAYS = { \"SUN\", \"MON\", \"TUE\", \"WED\", \"THU\", \"FRI\", \"SAT\" }\n"
    "local OFF   = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }\n"
    "local function date_wday(iso)\n"
    "  local y, m, d = iso:match(\"^(%d+)%-(%d+)%-(%d+)\")\n"
    "  if not y then return \"---\" end\n"
    "  y, m, d = tonumber(y), tonumber(m), tonumber(d)\n"
    "  if m < 3 then y = y - 1 end\n"
    "  local w = (y + math.floor(y / 4) - math.floor(y / 100) + math.floor(y / 400) + OFF[m] + d) % 7\n"
    "  return WDAYS[w + 1] or \"---\"\n"
    "end\n"
    "\n"
    "-- WMO code -> kind + short text\n"
    "local function wmo_info(code)\n"
    "  code = code or 0\n"
    "  if code == 0 then return \"clear\", \"CLEAR\" end\n"
    "  if code <= 2 then return \"partly\", \"P.CLOUDY\" end\n"
    "  if code == 3 then return \"cloud\", \"CLOUDY\" end\n"
    "  if code == 45 or code == 48 then return \"fog\", \"FOGGY\" end\n"
    "  if code >= 51 and code <= 57 then return \"rain\", \"DRIZZLE\" end\n"
    "  if code >= 61 and code <= 67 then return \"rain\", \"RAIN\" end\n"
    "  if code >= 71 and code <= 77 then return \"snow\", \"SNOW\" end\n"
    "  if code >= 80 and code <= 82 then return \"rain\", \"SHOWERS\" end\n"
    "  if code >= 85 and code <= 86 then return \"snow\", \"SNOW SHW\" end\n"
    "  if code >= 95 then return \"storm\", \"STORM\" end\n"
    "  return \"cloud\", \"MIXED\"\n"
    "end\n"
    "\n"
    "local function temp_color(t)\n"
    "  if not t then return TEXT end\n"
    "  if t <= 0 then return SKY_B end\n"
    "  if t <= 12 then return CLOUD end\n"
    "  if t <= 22 then return CLOVER end\n"
    "  if t <= 28 then return GOLD end\n"
    "  return CORAL\n"
    "end\n"
    "\n"
    "local function pm_color(v, bad_lim, mod_lim)\n"
    "  if not v then return MUTED end\n"
    "  if v <= mod_lim then return CLOVER end\n"
    "  if v <= bad_lim then return GOLD end\n"
    "  return CORAL\n"
    "end\n"
    "\n"
    "local function pm_label(v, bad_lim, mod_lim)\n"
    "  if not v then return \"--\" end\n"
    "  if v <= mod_lim then return \"GOOD\" end\n"
    "  if v <= bad_lim then return \"MOD\" end\n"
    "  return \"BAD\"\n"
    "end\n"
    "\n"
    "local function scale_color(v)\n"
    "  v = v or 0\n"
    "  if v <= 0 then return CLOVER end\n"
    "  if v <= 2 then return GOLD end\n"
    "  return CORAL\n"
    "end\n"
    "\n"
    "local function draw_busy(msg)\n"
    "  mr.clear(BG)\n"
    "  mr.rect(18, 56, 284, 58, CARD, 8)\n"
    "  mr.line(18, 56, 302, 56, FOX)\n"
    "  mr.text(32, 68, \"WEATHER & SPACE DX\", FOX, 8, CARD)\n"
    "  mr.text(32, 86, msg, TEXT, 15, CARD)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "local function fetch_all()\n"
    "  draw_busy(\"Fetching 7-day forecast...\")\n"
    "  state.err = \"\"\n"
    "\n"
    "  local b1, c1 = mr.http_get(URL_WX7, 4096)\n"
    "  if b1 and c1 == 200 then\n"
    "    local cur = grab_obj(b1, \"current\")\n"
    "    if cur then\n"
    "      state.temp   = grab_num(cur, \"temperature_2m\")\n"
    "      state.feels  = grab_num(cur, \"apparent_temperature\")\n"
    "      state.hum    = grab_num(cur, \"relative_humidity_2m\")\n"
    "      state.wind   = grab_num(cur, \"wind_speed_10m\")\n"
    "      state.pres   = grab_num(cur, \"pressure_msl\")\n"
    "      state.is_day = grab_num(cur, \"is_day\") or 1\n"
    "      state.wmo    = grab_num(cur, \"weather_code\") or 0\n"
    "      local ts = grab_str(cur, \"time\")\n"
    "      if ts and #ts >= 16 then state.obs = ts:sub(12, 16) end\n"
    "    end\n"
    "    local dly = grab_obj(b1, \"daily\")\n"
    "    if dly then\n"
    "      local dt = grab_arr_strs(dly, \"time\")\n"
    "      local dw = grab_arr_nums(dly, \"weather_code\")\n"
    "      local mx = grab_arr_nums(dly, \"temperature_2m_max\")\n"
    "      local mn = grab_arr_nums(dly, \"temperature_2m_min\")\n"
    "      local pp = grab_arr_nums(dly, \"precipitation_probability_max\")\n"
    "      state.days = {}\n"
    "      for i = 1, math.min(7, #dt) do\n"
    "        state.days[i] = {\n"
    "          label = (i == 1) and \"TODAY\" or date_wday(dt[i]),\n"
    "          wmo   = dw[i] or 0,\n"
    "          tmax  = mx[i] or 0,\n"
    "          tmin  = mn[i] or 0,\n"
    "          pop   = pp[i] or 0,\n"
    "        }\n"
    "      end\n"
    "    end\n"
    "    state.loaded = true\n"
    "  else\n"
    "    state.err = \"wx \" .. tostring(c1 or \"err\")\n"
    "  end\n"
    "\n"
    "  draw_busy(\"Fetching air quality...\")\n"
    "  local b2, c2 = mr.http_get(URL_AQ, 2048)\n"
    "  if b2 and c2 == 200 then\n"
    "    local cur = grab_obj(b2, \"current\")\n"
    "    if cur then\n"
    "      state.pm25 = grab_num(cur, \"pm2_5\")\n"
    "      state.pm10 = grab_num(cur, \"pm10\")\n"
    "      state.aqi  = grab_num(cur, \"us_aqi\")\n"
    "    end\n"
    "  end\n"
    "\n"
    "  draw_busy(\"Fetching NOAA space DX...\")\n"
    "  local bs, cs = mr.http_get(URL_SFI, 1024)\n"
    "  if bs and cs == 200 then\n"
    "    state.sfi = grab_num(bs, \"Flux\") or grab_num(bs, \"flux\")\n"
    "  end\n"
    "\n"
    "  local bw, cw = mr.http_get(URL_WND, 1024)\n"
    "  if bw and cw == 200 then\n"
    "    state.swind = grab_num(bw, \"WindSpeed\") or grab_num(bw, \"proton_speed\")\n"
    "  end\n"
    "\n"
    "  local bsc, csc = mr.http_get(URL_SC, 2048)\n"
    "  if bsc and csc == 200 then\n"
    "    local z = grab_obj(bsc, \"0\")\n"
    "    if z then\n"
    "      local r0 = grab_obj(z, \"R\")\n"
    "      local s0 = grab_obj(z, \"S\")\n"
    "      local g0 = grab_obj(z, \"G\")\n"
    "      state.sc_r = tonumber(grab_str(r0, \"Scale\") or \"0\") or 0\n"
    "      state.sc_s = tonumber(grab_str(s0, \"Scale\") or \"0\") or 0\n"
    "      state.sc_g = tonumber(grab_str(g0, \"Scale\") or \"0\") or 0\n"
    "    end\n"
    "  end\n"
    "\n"
    "  local bkp, ckp = mr.http_get(URL_KP, 8192)\n"
    "  if bkp and ckp == 200 then\n"
    "    local hist = {}\n"
    "    for val in bkp:gmatch('\"Kp\"%s*:%s*(%d+%.\?%d*)') do\n"
    "      hist[#hist + 1] = tonumber(val)\n"
    "    end\n"
    "    if #hist > 0 then\n"
    "      state.kp = hist[#hist]\n"
    "      state.kp_hist = {}\n"
    "      local st = math.max(1, #hist - 11)\n"
    "      for i = st, #hist do\n"
    "        state.kp_hist[#state.kp_hist + 1] = hist[i]\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "end\n"
    "\n"
    "-- === TOP BAR ===\n"
    "local PAGE_NAMES = { \"NOW\", \"7-DAY\", \"SPACE DX\" }\n"
    "local function draw_topbar()\n"
    "  mr.text(8, 5, PAGE_NAMES[page], FOX, 15, BG)\n"
    "\n"
    "  -- Animated dot page indicator\n"
    "  for i = 1, 3 do\n"
    "    local dx = 118 + (i - 1) * 12\n"
    "    if i == page then\n"
    "      mr.rect(dx - 3, 8, 8, 4, CLOVER, 2)\n"
    "    else\n"
    "      mr.fill_circle(dx, 10, 2, LINE)\n"
    "    end\n"
    "  end\n"
    "\n"
    "  -- Live ticking clock from mr.get_time() (2.2.1+)\n"
    "  local clk = \"\"\n"
    "  if type(mr.get_time) == \"function\" then\n"
    "    local t = mr.get_time()\n"
    "    if t and t.set then\n"
    "      local sep = (frame % 20 < 10) and \":\" or \" \"\n"
    "      clk = string.format(\"%02d%s%02d\", t.hour, sep, t.min)\n"
    "    end\n"
    "  end\n"
    "  if clk ~= \"\" then\n"
    "    mr.text(274, 7, clk, TEXT, 8, BG)\n"
    "  elseif state.obs ~= \"\" then\n"
    "    mr.text(274, 7, state.obs, MUTED, 8, BG)\n"
    "  end\n"
    "  mr.line(0, 20, W - 1, 20, LINE)\n"
    "end\n"
    "\n"
    "-- === ANIMATED SKY SCENE (88x86 viewport) ===\n"
    "local function draw_cloud_puff(cx, cy, col)\n"
    "  mr.fill_circle(cx - 10, cy + 2, 7, col)\n"
    "  mr.fill_circle(cx, cy - 3, 9, col)\n"
    "  mr.fill_circle(cx + 11, cy + 2, 7, col)\n"
    "  mr.rect(cx - 10, cy + 1, 22, 8, col, 2)\n"
    "end\n"
    "\n"
    "local function draw_sky_anim(sx, sy, sw, sh)\n"
    "  local kind = wmo_info(state.wmo)\n"
    "  local sky = (kind == \"storm\" or kind == \"rain\" or kind == \"cloud\") and SKY_C\n"
    "              or (state.is_day == 1 and SKY_D or SKY_N)\n"
    "  mr.rect(sx, sy, sw, sh, sky, 8)\n"
    "\n"
    "  local cx = sx + sw // 2\n"
    "  local cy = sy + 36\n"
    "  local bob = math.floor(math.sin(frame * 0.14) * 3)\n"
    "  local drift = math.floor(math.sin(frame * 0.08) * 6)\n"
    "\n"
    "  if kind == \"clear\" or kind == \"partly\" then\n"
    "    if state.is_day == 1 then\n"
    "      -- Rotating sun rays\n"
    "      local sunx = cx + (kind == \"partly\" and -8 or 0)\n"
    "      local suny = cy + (kind == \"partly\" and -6 or 0)\n"
    "      local pulse = 15 + ((frame % 24 < 12) and 1 or 0)\n"
    "      for i = 0, 7 do\n"
    "        local a = (frame * 0.04) + i * (math.pi / 4)\n"
    "        local x1 = sunx + math.floor(math.cos(a) * (pulse - 1))\n"
    "        local y1 = suny + math.floor(math.sin(a) * (pulse - 1))\n"
    "        local x2 = sunx + math.floor(math.cos(a) * (pulse + 6))\n"
    "        local y2 = suny + math.floor(math.sin(a) * (pulse + 6))\n"
    "        mr.line(x1, y1, x2, y2, GOLD)\n"
    "      end\n"
    "      mr.fill_circle(sunx, suny, 12, GOLD)\n"
    "      mr.fill_circle(sunx - 2, suny - 2, 8, WHITE)\n"
    "      if kind == \"partly\" then\n"
    "        draw_cloud_puff(cx + 8 + drift // 2, cy + 12, CLOUD)\n"
    "      end\n"
    "    else\n"
    "      -- Night sky: twinkling stars + crescent moon + shooting star\n"
    "      for i = 1, #stars do\n"
    "        local st = stars[i]\n"
    "        local on = ((frame + st.p) % 28) < 20\n"
    "        mr.pixel(sx + st.x, sy + st.y, on and WHITE or MUTED)\n"
    "      end\n"
    "      mr.fill_circle(cx + 2, cy + bob // 2, 13, GOLD)\n"
    "      mr.fill_circle(cx + 8, cy - 3 + bob // 2, 12, sky)\n"
    "      if kind == \"partly\" then\n"
    "        draw_cloud_puff(cx - 4 + drift // 2, cy + 18, CLOUD_D)\n"
    "      end\n"
    "      -- Shooting star every ~90 frames\n"
    "      local shf = frame % 90\n"
    "      if shf < 10 then\n"
    "        local tx = sx + 14 + shf * 6\n"
    "        local ty = sy + 10 + shf * 2\n"
    "        mr.line(tx, ty, tx - 8, ty - 3, FOX)\n"
    "        mr.pixel(tx, ty, WHITE)\n"
    "      end\n"
    "    end\n"
    "  elseif kind == \"cloud\" then\n"
    "    draw_cloud_puff(cx - 10 - drift // 2, cy - 4, CLOUD_D)\n"
    "    draw_cloud_puff(cx + 4 + drift, cy + 6, CLOUD)\n"
    "  elseif kind == \"fog\" then\n"
    "    for i = 0, 3 do\n"
    "      local fy = sy + 20 + i * 11\n"
    "      local fx = sx + 12 + math.floor(math.sin(frame * 0.08 + i) * 7)\n"
    "      mr.rect(fx, fy, 52 - (i % 2) * 8, 4, CLOUD_D, 2)\n"
    "    end\n"
    "  elseif kind == \"rain\" or kind == \"storm\" then\n"
    "    -- Falling raindrops\n"
    "    for i = 1, #drops do\n"
    "      local d = drops[i]\n"
    "      local ry = (d.y + frame * d.s) % 34\n"
    "      local rx = sx + 10 + ((d.x + (i % 3) * 2) % 66)\n"
    "      local dy = sy + 38 + ry\n"
    "      if dy < sy + sh - 18 then\n"
    "        mr.line(rx, dy, rx - 2, dy + 5, SKY_B)\n"
    "      end\n"
    "    end\n"
    "    draw_cloud_puff(cx + drift // 2, cy - 6, kind == \"storm\" and CLOUD_D or CLOUD)\n"
    "    if kind == \"storm\" and (frame % 42 < 3) then\n"
    "      mr.line(cx, cy + 6, cx - 6, cy + 18, GOLD)\n"
    "      mr.line(cx - 6, cy + 18, cx + 2, cy + 18, GOLD)\n"
    "      mr.line(cx + 2, cy + 18, cx - 4, cy + 32, WHITE)\n"
    "    end\n"
    "  elseif kind == \"snow\" then\n"
    "    for i = 1, #drops do\n"
    "      local d = drops[i]\n"
    "      local ry = (d.y + frame * 1) % 36\n"
    "      local sway = math.floor(math.sin(frame * 0.1 + i) * 4)\n"
    "      local rx = sx + 10 + ((d.x + sway) % 66)\n"
    "      local dy = sy + 36 + ry\n"
    "      if dy < sy + sh - 16 then\n"
    "        mr.fill_circle(rx, dy, 1, WHITE)\n"
    "      end\n"
    "    end\n"
    "    draw_cloud_puff(cx + drift // 2, cy - 8, CLOUD)\n"
    "  end\n"
    "\n"
    "  local _, label = wmo_info(state.wmo)\n"
    "  mr.text(sx + 8, sy + sh - 13, label, TEXT, 8, sky)\n"
    "end\n"
    "\n"
    "-- === PAGE 1: NOW ===\n"
    "local function draw_page_now()\n"
    "  draw_sky_anim(6, 26, 88, 86)\n"
    "\n"
    "  -- Right hero card\n"
    "  mr.rect(100, 26, 214, 86, CARD, 8)\n"
    "  local ts = state.temp and string.format(\"%.1fC\", state.temp) or \"--.-C\"\n"
    "  mr.text(112, 34, ts, temp_color(state.temp), 26, CARD)\n"
    "\n"
    "  local fs = state.feels and string.format(\"FEELS %.1fC\", state.feels) or \"FEELS --\"\n"
    "  mr.text(114, 66, fs, MUTED, 8, CARD)\n"
    "\n"
    "  local hs = state.hum and (math.floor(state.hum) .. \"%\") or \"--\"\n"
    "  local ws = state.wind and string.format(\"%.1fm/s\", state.wind / 3.6) or \"--\"\n"
    "  local ps = state.pres and (math.floor(state.pres) .. \"hPa\") or \"--\"\n"
    "  mr.line(112, 82, 302, 82, LINE)\n"
    "  mr.text(114, 89, \"HUM \" .. hs, TEXT, 8, CARD)\n"
    "  mr.text(176, 89, \"WND \" .. ws, SKY_B, 8, CARD)\n"
    "  mr.text(248, 89, ps, MUTED, 8, CARD)\n"
    "\n"
    "  -- Air quality + mini summary bottom card\n"
    "  mr.rect(6, 118, 308, 34, CARD, 6)\n"
    "  local c25 = pm_color(state.pm25, 35, 15)\n"
    "  local c10 = pm_color(state.pm10, 80, 30)\n"
    "  mr.text(14, 126, \"PM2.5\", MUTED, 8, CARD)\n"
    "  mr.text(14, 138, (state.pm25 and string.format(\"%.1f\", state.pm25) or \"--\") ..\n"
    "          \" \" .. pm_label(state.pm25, 35, 15), c25, 8, CARD)\n"
    "  mr.line(112, 124, 112, 146, LINE)\n"
    "  mr.text(122, 126, \"PM10\", MUTED, 8, CARD)\n"
    "  mr.text(122, 138, (state.pm10 and string.format(\"%.0f\", state.pm10) or \"--\") ..\n"
    "          \" \" .. pm_label(state.pm10, 80, 30), c10, 8, CARD)\n"
    "  mr.line(214, 124, 214, 146, LINE)\n"
    "  mr.text(224, 126, \"DX INDEX\", MUTED, 8, CARD)\n"
    "  local sfi_s = state.sfi and (\"SFI \" .. math.floor(state.sfi)) or \"SFI --\"\n"
    "  local kp_s  = state.kp and string.format(\"Kp%.1f\", state.kp) or \"Kp --\"\n"
    "  mr.text(224, 138, sfi_s .. \"  \" .. kp_s, CLOVER, 8, CARD)\n"
    "end\n"
    "\n"
    "-- === MINI 10x10 ICON FOR 7-DAY ===\n"
    "local function draw_mini_icon(cx, cy, wmo)\n"
    "  local kind = wmo_info(wmo)\n"
    "  if kind == \"clear\" then\n"
    "    mr.fill_circle(cx, cy, 3, GOLD)\n"
    "  elseif kind == \"partly\" then\n"
    "    mr.fill_circle(cx - 2, cy - 1, 2, GOLD)\n"
    "    mr.rect(cx - 2, cy, 7, 4, CLOUD, 1)\n"
    "  elseif kind == \"cloud\" or kind == \"fog\" then\n"
    "    mr.rect(cx - 4, cy - 1, 9, 4, CLOUD_D, 1)\n"
    "  elseif kind == \"rain\" or kind == \"storm\" then\n"
    "    mr.rect(cx - 4, cy - 2, 9, 4, kind == \"storm\" and GOLD or CLOUD_D, 1)\n"
    "    mr.pixel(cx - 2, cy + 3, SKY_B)\n"
    "    mr.pixel(cx + 2, cy + 3, SKY_B)\n"
    "  else\n"
    "    mr.rect(cx - 4, cy - 2, 9, 3, CLOUD, 1)\n"
    "    mr.pixel(cx - 2, cy + 3, WHITE)\n"
    "    mr.pixel(cx + 2, cy + 3, WHITE)\n"
    "  end\n"
    "end\n"
    "\n"
    "-- === PAGE 2: 7-DAY FORECAST ===\n"
    "local function draw_page_7day()\n"
    "  if #state.days == 0 then\n"
    "    mr.rect(12, 46, 296, 78, CARD, 8)\n"
    "    mr.text(88, 78, \"No forecast data yet\", MUTED, 8, CARD)\n"
    "    return\n"
    "  end\n"
    "\n"
    "  local gmin, gmax = 999, -999\n"
    "  for i = 1, #state.days do\n"
    "    local d = state.days[i]\n"
    "    if d.tmin < gmin then gmin = d.tmin end\n"
    "    if d.tmax > gmax then gmax = d.tmax end\n"
    "  end\n"
    "  local span = math.max(1, gmax - gmin)\n"
    "\n"
    "  local bar_x = 158\n"
    "  local bar_w = 104\n"
    "\n"
    "  for i = 1, math.min(7, #state.days) do\n"
    "    local d = state.days[i]\n"
    "    local y = 24 + (i - 1) * 18\n"
    "    local bg = (i == 1) and CHIP or CARD\n"
    "    mr.rect(6, y, 308, 16, bg, 3)\n"
    "\n"
    "    -- Subtle pulse dot on TODAY\n"
    "    if i == 1 then\n"
    "      local pc = (frame % 24 < 12) and CLOVER or FOX\n"
    "      mr.fill_circle(11, y + 8, 2, pc)\n"
    "    end\n"
    "    mr.text(17, y + 4, d.label, i == 1 and CLOVER or TEXT, 8, bg)\n"
    "\n"
    "    draw_mini_icon(68, y + 8, d.wmo)\n"
    "\n"
    "    if d.pop >= 10 then\n"
    "      mr.text(82, y + 4, math.floor(d.pop) .. \"%\", SKY_B, 8, bg)\n"
    "    end\n"
    "\n"
    "    mr.text(122, y + 4, string.format(\"%3.0f\", d.tmin), SKY_B, 8, bg)\n"
    "\n"
    "    -- Global temperature range bar\n"
    "    mr.rect(bar_x, y + 6, bar_w, 4, BG, 2)\n"
    "    local x1 = bar_x + math.floor(((d.tmin - gmin) / span) * bar_w)\n"
    "    local x2 = bar_x + math.floor(((d.tmax - gmin) / span) * bar_w)\n"
    "    local rw = math.max(5, x2 - x1)\n"
    "    local col = (d.tmax >= 24) and CORAL or (d.tmax >= 14 and GOLD or (d.tmax >= 4 and CLOVER or SKY_B))\n"
    "    mr.rect(x1, y + 6, rw, 4, col, 2)\n"
    "\n"
    "    mr.text(274, y + 4, string.format(\"%3.0f\", d.tmax), temp_color(d.tmax), 8, bg)\n"
    "  end\n"
    "end\n"
    "\n"
    "-- === PAGE 3: SPACE DX ===\n"
    "local function draw_page_space()\n"
    "  -- 3 metric cards\n"
    "  local cards = {\n"
    "    { \"SFI\", state.sfi and tostring(math.floor(state.sfi)) or \"--\", \"flux\",\n"
    "      (state.sfi and state.sfi >= 120) and CLOVER or GOLD },\n"
    "    { \"Kp\", state.kp and string.format(\"%.1f\", state.kp) or \"--\", \"geomag\",\n"
    "      (state.kp and state.kp >= 5) and CORAL or ((state.kp and state.kp >= 4) and GOLD or CLOVER) },\n"
    "    { \"WIND\", state.swind and tostring(math.floor(state.swind)) or \"--\", \"km/s\", SKY_B },\n"
    "  }\n"
    "  for i = 1, 3 do\n"
    "    local x = 6 + (i - 1) * 104\n"
    "    local c = cards[i]\n"
    "    mr.rect(x, 26, 98, 52, CARD, 6)\n"
    "    mr.text(x + 10, 32, c[1], MUTED, 8, CARD)\n"
    "    mr.text(x + 10, 44, c[2], c[4], 15, CARD)\n"
    "    mr.text(x + 10, 64, c[3], MUTED, 8, CARD)\n"
    "  end\n"
    "\n"
    "  -- Pulsing live dot on Kp card\n"
    "  local kcol = (frame % 20 < 10) and CLOVER or FOX\n"
    "  mr.fill_circle(196, 36, 2, kcol)\n"
    "\n"
    "  -- R / S / G scale pills\n"
    "  mr.rect(6, 84, 308, 22, CARD, 5)\n"
    "  mr.text(14, 91, \"NOAA\", MUTED, 8, CARD)\n"
    "  local scs = { { \"R\", state.sc_r }, { \"S\", state.sc_s }, { \"G\", state.sc_g } }\n"
    "  for i = 1, 3 do\n"
    "    local sx = 72 + (i - 1) * 76\n"
    "    local col = scale_color(scs[i][2])\n"
    "    mr.rect(sx, 87, 56, 16, BG, 4)\n"
    "    mr.text(sx + 14, 91, scs[i][1] .. scs[i][2], col, 8, BG)\n"
    "  end\n"
    "\n"
    "  -- Kp history sparkline (last 12 samples)\n"
    "  mr.rect(6, 112, 308, 40, CARD, 6)\n"
    "  mr.text(14, 117, \"KP HISTORY\", MUTED, 8, CARD)\n"
    "  local n = #state.kp_hist\n"
    "  if n > 0 then\n"
    "    local bx0 = 104\n"
    "    local bw = 12\n"
    "    local gap = 5\n"
    "    for i = 1, n do\n"
    "      local v = state.kp_hist[i]\n"
    "      local h = math.max(3, math.floor((math.min(9, v) / 9) * 26))\n"
    "      local bc = (v >= 5) and CORAL or (v >= 4 and GOLD or CLOVER)\n"
    "      mr.rect(bx0 + (i - 1) * (bw + gap), 146 - h, bw, h, bc, 2)\n"
    "    end\n"
    "  else\n"
    "    mr.text(112, 128, \"No Kp history\", MUTED, 8, CARD)\n"
    "  end\n"
    "end\n"
    "\n"
    "local function draw()\n"
    "  mr.clear(BG)\n"
    "  draw_topbar()\n"
    "  if page == 1 then\n"
    "    draw_page_now()\n"
    "  elseif page == 2 then\n"
    "    draw_page_7day()\n"
    "  else\n"
    "    draw_page_space()\n"
    "  end\n"
    "  mr.line(0, 155, W - 1, 155, LINE)\n"
    "  local hint = (state.err ~= \"\") and (\"err: \" .. state.err .. \"  click: retry  hold: exit\")\n"
    "               or \"turn: page   click: refresh   hold: exit\"\n"
    "  mr.text(10, 159, hint, state.err ~= \"\" and AMBER or MUTED, 8, BG)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "fetch_all()\n"
    "draw()\n"
    "\n"
    "while true do\n"
    "  while true do\n"
    "    local ev = mr.poll_input()\n"
    "    if not ev then break end\n"
    "    if ev == \"long\" then\n"
    "      return\n"
    "    elseif ev == \"left\" then\n"
    "      page = page - 1\n"
    "      if page < 1 then page = 3 end\n"
    "      draw()\n"
    "    elseif ev == \"right\" then\n"
    "      page = page + 1\n"
    "      if page > 3 then page = 1 end\n"
    "      draw()\n"
    "    elseif ev == \"click\" then\n"
    "      fetch_all()\n"
    "      draw()\n"
    "    end\n"
    "  end\n"
    "  frame = frame + 1\n"
    "  draw()\n"
    "  mr.sleep(60)\n"
    "end\n"
;
static const char FOX_SPECTRUM_LUA[] =
    "-- FoxClover Spectrum & VU Suite v2 (fox_spectrum.lua)\n"
    "-- Requires FoxClover 2.2.1+ (uses mr.read_rsq(), mr.get_eibi(), mr.text(..., bg)).\n"
    "-- Note: pure SI4732 RF readings (RSSI/SNR), not audio FFT.\n"
    "--\n"
    "-- v2 architecture: STRICTLY <= 140 draw commands per flush (safe under\n"
    "-- FoxClover 2.2.1's DISPLAY_CMD_MAX = 192 queue -> zero drops, zero tearing!).\n"
    "--\n"
    "-- Pages:\n"
    "--   1. LIVE  : LED VU bars + scrolling RSSI/SNR trace + heat strip (audio ON)\n"
    "--   2. RF    : Live +/- span RF spectrum sweep + SDR scan-bar waterfall (mutes during sweep)\n"
    "--   3. METER : Dual analog-style needle gauges with zero overlap (audio ON)\n"
    "--\n"
    "-- Controls:\n"
    "--   Turn dial : Switch page (LIVE <-> RF <-> METER)\n"
    "--   Click     : Reset peaks (LIVE / METER)  |  Cycle span (RF)\n"
    "--   Long      : Exit cleanly (restores original frequency & mute)\n"
    "\n"
    "local W, H = 320, 170\n"
    "\n"
    "-- FoxClover dark palette\n"
    "local BG     = mr.rgb(11, 18, 28)\n"
    "local CARD   = mr.rgb(19, 30, 45)\n"
    "local CARD2  = mr.rgb(14, 22, 34)\n"
    "local LINE   = mr.rgb(36, 51, 71)\n"
    "local GRID   = mr.rgb(25, 38, 56)\n"
    "local FOX    = mr.rgb(186, 172, 240)\n"
    "local CLOVER = mr.rgb(102, 201, 115)\n"
    "local TEXT   = mr.rgb(234, 242, 250)\n"
    "local MUTED  = mr.rgb(126, 147, 174)\n"
    "local GOLD   = mr.rgb(255, 206, 86)\n"
    "local CORAL  = mr.rgb(240, 102, 102)\n"
    "local DIM    = mr.rgb(32, 46, 66)\n"
    "\n"
    "-- Precomputed 32-level heat palette (navy -> teal -> clover -> gold -> white-hot)\n"
    "local HEAT = {}\n"
    "do\n"
    "  local stops = {\n"
    "    { 0.00,  11,  18,  34 },\n"
    "    { 0.22,  18,  58,  92 },\n"
    "    { 0.45,  38, 140, 138 },\n"
    "    { 0.68, 102, 201, 115 },\n"
    "    { 0.86, 255, 206,  86 },\n"
    "    { 1.00, 255, 248, 225 },\n"
    "  }\n"
    "  for i = 0, 31 do\n"
    "    local t = i / 31\n"
    "    local a, b = stops[1], stops[#stops]\n"
    "    for s = 1, #stops - 1 do\n"
    "      if t >= stops[s][1] and t <= stops[s + 1][1] then\n"
    "        a, b = stops[s], stops[s + 1]\n"
    "        break\n"
    "      end\n"
    "    end\n"
    "    local f = (b[1] > a[1]) and ((t - a[1]) / (b[1] - a[1])) or 0\n"
    "    HEAT[i + 1] = mr.rgb(\n"
    "      math.floor(a[2] + (b[2] - a[2]) * f),\n"
    "      math.floor(a[3] + (b[3] - a[3]) * f),\n"
    "      math.floor(a[4] + (b[4] - a[4]) * f)\n"
    "    )\n"
    "  end\n"
    "end\n"
    "\n"
    "local function clamp(v, lo, hi)\n"
    "  if v < lo then return lo end\n"
    "  if v > hi then return hi end\n"
    "  return v\n"
    "end\n"
    "\n"
    "local function heat_col(norm)\n"
    "  return HEAT[math.floor(clamp(norm, 0, 1) * 31) + 1]\n"
    "end\n"
    "\n"
    "local function fmt_hz(hz)\n"
    "  local _, m = mr.get_mode()\n"
    "  if m == \"FM\" then\n"
    "    return string.format(\"%d.%02dM\", hz // 1000000, (hz // 10000) % 100)\n"
    "  end\n"
    "  return string.format(\"%dk\", hz // 1000)\n"
    "end\n"
    "\n"
    "local function fmt_span(hz)\n"
    "  if hz >= 1000000 then\n"
    "    if hz % 1000000 == 0 then return string.format(\"+/-%dM\", hz // 1000000) end\n"
    "    return string.format(\"+/-%.1fM\", hz / 1000000.0)\n"
    "  end\n"
    "  return string.format(\"+/-%dk\", hz // 1000)\n"
    "end\n"
    "\n"
    "-- Radio state\n"
    "local orig_freq = mr.get_freq()\n"
    "local orig_mute = mr.get_mute()\n"
    "local band_name = mr.get_band_name()\n"
    "local _, mode_s = mr.get_mode()\n"
    "local rf_muted = false\n"
    "\n"
    "local page = 1 -- 1=LIVE, 2=RF, 3=METER\n"
    "local PAGE_NAMES = { \"LIVE\", \"RF\", \"METER\" }\n"
    "local need_bg = true\n"
    "\n"
    "-- LIVE page history (28 samples -> super crisp & strictly under cmd queue limit!)\n"
    "local HIST_N = 28\n"
    "local hist_rssi = {}\n"
    "local hist_snr  = {}\n"
    "local cur_rssi, cur_snr = 0, 0\n"
    "local cur_freq = orig_freq\n"
    "local peak_rssi, peak_snr = 0, 0\n"
    "local last_live_ms = 0\n"
    "local last_hdr_key = \"\"\n"
    "local last_eibi = \"\"\n"
    "local last_eibi_ms = -2000\n"
    "\n"
    "-- Smoothed analog needles\n"
    "local disp_rssi, disp_snr = 0.0, 0.0\n"
    "local prev_n_rssi, prev_n_snr = -1, -1\n"
    "\n"
    "-- RF sweep state (30 bins x 12 scan-line waterfall rows)\n"
    "local BINS = 30\n"
    "local WF_ROWS = 12\n"
    "local WF_ROW_H = 4\n"
    "local FM_SPANS = { 500000, 1000000, 3000000 }\n"
    "local AM_SPANS = { 50000, 150000, 250000 }\n"
    "local span_idx = 2\n"
    "local sweep_center = orig_freq\n"
    "local sweep_vals = {}\n"
    "local sweep_hold = {}\n"
    "local sweep_idx = 1\n"
    "local prev_sweep_idx = 0\n"
    "local wf_row = 1\n"
    "local rf_peak_hz = orig_freq\n"
    "local rf_peak_rssi = 0\n"
    "local rf_peak_snr = 0\n"
    "local rf_row_ready = false\n"
    "local rf_footer_dirty = true\n"
    "\n"
    "local function get_spans()\n"
    "  return (mode_s == \"FM\") and FM_SPANS or AM_SPANS\n"
    "end\n"
    "\n"
    "local function cur_span()\n"
    "  local sp = get_spans()\n"
    "  return sp[clamp(span_idx, 1, #sp)]\n"
    "end\n"
    "\n"
    "local function clear_rf_data()\n"
    "  sweep_vals = {}\n"
    "  sweep_hold = {}\n"
    "  for i = 1, BINS do\n"
    "    sweep_vals[i] = 0\n"
    "    sweep_hold[i] = 0\n"
    "  end\n"
    "  sweep_idx = 1\n"
    "  prev_sweep_idx = 0\n"
    "  wf_row = 1\n"
    "  rf_peak_rssi = 0\n"
    "  rf_peak_snr = 0\n"
    "  rf_peak_hz = sweep_center\n"
    "  rf_row_ready = false\n"
    "  rf_footer_dirty = true\n"
    "  need_bg = true\n"
    "end\n"
    "\n"
    "local function restore_audio()\n"
    "  if rf_muted then\n"
    "    mr.set_freq(orig_freq)\n"
    "    mr.set_mute(orig_mute)\n"
    "    rf_muted = false\n"
    "    cur_freq = orig_freq\n"
    "  end\n"
    "end\n"
    "\n"
    "local function enter_page(p)\n"
    "  if p == page then return end\n"
    "  if page == 2 then\n"
    "    restore_audio()\n"
    "  end\n"
    "  page = p\n"
    "  need_bg = true\n"
    "  last_hdr_key = \"\"\n"
    "  if page == 2 then\n"
    "    orig_freq = mr.get_freq()\n"
    "    orig_mute = mr.get_mute()\n"
    "    sweep_center = orig_freq\n"
    "    band_name = mr.get_band_name()\n"
    "    _, mode_s = mr.get_mode()\n"
    "    clear_rf_data()\n"
    "    mr.set_mute(true)\n"
    "    rf_muted = true\n"
    "  end\n"
    "end\n"
    "\n"
    "local function update_eibi(now)\n"
    "  if now - last_eibi_ms < 1500 then return end\n"
    "  last_eibi_ms = now\n"
    "  if mode_s == \"FM\" then\n"
    "    last_eibi = \"\"\n"
    "    return\n"
    "  end\n"
    "  local e = mr.get_eibi()\n"
    "  if e and e.name and #e.name > 0 then\n"
    "    local s = e.name\n"
    "    if #s > 18 then s = string.sub(s, 1, 18) end\n"
    "    last_eibi = s\n"
    "  else\n"
    "    last_eibi = \"\"\n"
    "  end\n"
    "end\n"
    "\n"
    "local function sample_live(now)\n"
    "  if now - last_live_ms < 110 then return false end\n"
    "  last_live_ms = now\n"
    "  local r = mr.read_rsq()\n"
    "  if r then\n"
    "    cur_rssi = clamp(r.rssi or 0, 0, 75)\n"
    "    cur_snr  = clamp(r.snr or 0, 0, 50)\n"
    "    cur_freq = r.freq_hz or mr.get_freq()\n"
    "  end\n"
    "  if cur_rssi > peak_rssi then peak_rssi = cur_rssi end\n"
    "  if cur_snr > peak_snr then peak_snr = cur_snr end\n"
    "\n"
    "  table.insert(hist_rssi, cur_rssi)\n"
    "  table.insert(hist_snr, cur_snr)\n"
    "  if #hist_rssi > HIST_N then table.remove(hist_rssi, 1) end\n"
    "  if #hist_snr > HIST_N then table.remove(hist_snr, 1) end\n"
    "\n"
    "  disp_rssi = disp_rssi + (cur_rssi - disp_rssi) * 0.40\n"
    "  disp_snr  = disp_snr  + (cur_snr  - disp_snr)  * 0.40\n"
    "\n"
    "  update_eibi(now)\n"
    "  return true\n"
    "end\n"
    "\n"
    "local function step_rf_sweep()\n"
    "  local sp = cur_span()\n"
    "  local lo = sweep_center - sp\n"
    "  local hi = sweep_center + sp\n"
    "  if lo < 0 then lo = 0 end\n"
    "  local hz = lo + math.floor(((hi - lo) * (sweep_idx - 1)) / (BINS - 1))\n"
    "  local actual = mr.set_freq(hz) or hz\n"
    "  mr.sleep(28)\n"
    "  local r = mr.read_rsq()\n"
    "  local rssi = clamp(r and r.rssi or 0, 0, 75)\n"
    "  local snr  = clamp(r and r.snr  or 0, 0, 50)\n"
    "\n"
    "  prev_sweep_idx = sweep_idx\n"
    "  sweep_vals[sweep_idx] = rssi\n"
    "  if rssi > sweep_hold[sweep_idx] then\n"
    "    sweep_hold[sweep_idx] = rssi\n"
    "  else\n"
    "    sweep_hold[sweep_idx] = math.max(rssi, sweep_hold[sweep_idx] - 1.5)\n"
    "  end\n"
    "\n"
    "  if rssi > rf_peak_rssi or (rssi == rf_peak_rssi and snr > rf_peak_snr) then\n"
    "    rf_peak_rssi = rssi\n"
    "    rf_peak_snr = snr\n"
    "    rf_peak_hz = actual\n"
    "    rf_footer_dirty = true\n"
    "  end\n"
    "\n"
    "  sweep_idx = sweep_idx + 1\n"
    "  if sweep_idx > BINS then\n"
    "    sweep_idx = 1\n"
    "    rf_row_ready = true\n"
    "    rf_peak_rssi = math.max(0, rf_peak_rssi - 1)\n"
    "    rf_footer_dirty = true\n"
    "  end\n"
    "end\n"
    "\n"
    "-- Header bar (~14 cmds, only drawn on bg or freq/badge change)\n"
    "local function draw_header()\n"
    "  local fstr = fmt_hz((page == 2) and sweep_center or cur_freq)\n"
    "  local badge = mode_s\n"
    "  local bcol = MUTED\n"
    "  if page == 2 then\n"
    "    badge = \"MUTE\"; bcol = GOLD\n"
    "  elseif mode_s == \"FM\" and mr.get_stereo() then\n"
    "    badge = \"ST\"; bcol = FOX\n"
    "  end\n"
    "  local key = tostring(page) .. \"|\" .. fstr .. \"|\" .. badge\n"
    "  if not need_bg and key == last_hdr_key then return end\n"
    "  last_hdr_key = key\n"
    "\n"
    "  mr.rect(0, 0, W, 20, BG, 0)\n"
    "  mr.text(8, 6, \"FOX\", FOX, 8, BG)\n"
    "  mr.text(34, 6, \"SPEC\", CLOVER, 8, BG)\n"
    "\n"
    "  local px = 74\n"
    "  for i = 1, 3 do\n"
    "    local name = PAGE_NAMES[i]\n"
    "    local pw = (i == 3) and 40 or ((i == 1) and 34 or 24)\n"
    "    local active = (i == page)\n"
    "    mr.rect(px, 3, pw, 14, active and CLOVER or CARD, 4)\n"
    "    mr.text(px + 5, 6, name, active and BG or MUTED, 8, active and CLOVER or CARD)\n"
    "    px = px + pw + 4\n"
    "  end\n"
    "\n"
    "  mr.text(218, 6, fstr, TEXT, 8, BG)\n"
    "  mr.rect(282, 3, 30, 14, CARD, 4)\n"
    "  mr.text(badge == \"ST\" and 291 or 286, 6, badge, bcol, 8, CARD)\n"
    "  mr.line(0, 20, W - 1, 20, LINE)\n"
    "end\n"
    "\n"
    "-- Compact 16-segment LED VU bar (18 cmds per row!)\n"
    "local function draw_vu_row(x, y, label, val, maxv, peak_v, unit)\n"
    "  mr.text(x, y + 1, label, MUTED, 8, CARD)\n"
    "  local bx = x + 36\n"
    "  local segs = 16\n"
    "  local sw, gap = 10, 3\n"
    "  local lit = math.floor(clamp(val / maxv, 0, 1) * segs + 0.5)\n"
    "  local pk  = math.floor(clamp(peak_v / maxv, 0, 1) * segs + 0.5)\n"
    "  for i = 1, segs do\n"
    "    local sx = bx + (i - 1) * (sw + gap)\n"
    "    local col = DIM\n"
    "    if i <= lit then\n"
    "      if i <= 10 then col = CLOVER\n"
    "      elseif i <= 13 then col = GOLD\n"
    "      else col = CORAL end\n"
    "    elseif i == pk and peak_v > 0 then\n"
    "      col = TEXT\n"
    "    end\n"
    "    mr.rect(sx, y, sw, 8, col, 1)\n"
    "  end\n"
    "  local txt = string.format(\"%2d%s\", math.floor(val + 0.5), unit)\n"
    "  mr.rect(bx + segs * (sw + gap) + 4, y, 42, 10, CARD, 0)\n"
    "  mr.text(bx + segs * (sw + gap) + 4, y + 1, txt, TEXT, 8, CARD)\n"
    "end\n"
    "\n"
    "-- Page 1: LIVE SCOPE (max ~128 cmds/frame -> well under 192!)\n"
    "local function draw_live()\n"
    "  if need_bg then\n"
    "    mr.clear(BG)\n"
    "    draw_header()\n"
    "    mr.rect(6, 25, W - 12, 32, CARD, 5)\n"
    "    mr.rect(6, 62, W - 12, 62, CARD2, 5)\n"
    "    mr.rect(6, 129, W - 12, 20, CARD2, 4)\n"
    "    mr.text(8, 155, \"TURN: PAGE  CLICK: RESET  HOLD: EXIT\", MUTED, 8, BG)\n"
    "    need_bg = false\n"
    "  else\n"
    "    draw_header()\n"
    "  end\n"
    "\n"
    "  -- 2 VU bars (~40 cmds)\n"
    "  draw_vu_row(12, 30, \"RSSI\", cur_rssi, 70, peak_rssi, \"dB\")\n"
    "  draw_vu_row(12, 43, \"SNR\",  cur_snr,  45, peak_snr,  \"dB\")\n"
    "\n"
    "  -- Scope trace (1 wipe + 3 grid + 27*2 lines + 2 labels = ~60 cmds)\n"
    "  local gx, gy, gw, gh = 10, 65, W - 20, 56\n"
    "  mr.rect(gx, gy, gw, gh, CARD2, 0)\n"
    "  for i = 1, 2 do\n"
    "    local ly = gy + math.floor((gh * i) / 3)\n"
    "    mr.line(gx, ly, gx + gw - 1, ly, GRID)\n"
    "  end\n"
    "  local n = #hist_rssi\n"
    "  local step_x = 10\n"
    "  local base_x = gx + 14\n"
    "  if n >= 2 then\n"
    "    for i = 2, n do\n"
    "      local x1 = base_x + (HIST_N - n + i - 2) * step_x\n"
    "      local x2 = x1 + step_x\n"
    "      local yr1 = gy + gh - 5 - math.floor(clamp(hist_rssi[i - 1] / 70, 0, 1) * (gh - 12))\n"
    "      local yr2 = gy + gh - 5 - math.floor(clamp(hist_rssi[i]     / 70, 0, 1) * (gh - 12))\n"
    "      local ys1 = gy + gh - 5 - math.floor(clamp(hist_snr[i - 1]  / 45, 0, 1) * (gh - 12))\n"
    "      local ys2 = gy + gh - 5 - math.floor(clamp(hist_snr[i]      / 45, 0, 1) * (gh - 12))\n"
    "      mr.line(x1, ys1, x2, ys2, FOX)\n"
    "      mr.line(x1, yr1, x2, yr2, CLOVER)\n"
    "    end\n"
    "  end\n"
    "  mr.text(gx + 2, gy + 1, \"RSSI\", CLOVER, 8, CARD2)\n"
    "  mr.text(gx + 34, gy + 1, \"SNR\", FOX, 8, CARD2)\n"
    "  if last_eibi ~= \"\" then\n"
    "    mr.text(gx + 70, gy + 1, last_eibi, GOLD, 8, CARD2)\n"
    "  end\n"
    "\n"
    "  -- Bold single-strip heat waterfall (28 cmds max!)\n"
    "  local wx, wy = 16, 132\n"
    "  for i = 1, n do\n"
    "    local sx = wx + (HIST_N - n + i - 1) * step_x\n"
    "    mr.rect(sx, wy, step_x - 2, 14, heat_col(hist_rssi[i] / 65.0), 0)\n"
    "  end\n"
    "\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "-- Page 2: RF SPECTRUM + SDR SCAN-BAR WATERFALL (~38 cmds/frame!)\n"
    "local RF_X0 = 10\n"
    "local RF_BW = 10\n"
    "local RF_TOP = 26\n"
    "local RF_H = 60\n"
    "local RF_BOT = RF_TOP + RF_H\n"
    "local WF_TOP = 94\n"
    "\n"
    "local function draw_rf_bar(i, is_cursor)\n"
    "  if i < 1 or i > BINS then return end\n"
    "  local x = RF_X0 + (i - 1) * RF_BW\n"
    "  -- Erase column cleanly\n"
    "  mr.rect(x, RF_TOP, RF_BW, RF_H, CARD2, 0)\n"
    "  -- Center line hint if middle bin\n"
    "  if i == (BINS // 2) then\n"
    "    mr.line(x + RF_BW - 1, RF_TOP, x + RF_BW - 1, RF_BOT - 1, GRID)\n"
    "  end\n"
    "  local v = sweep_vals[i] or 0\n"
    "  local hv = sweep_hold[i] or 0\n"
    "  local bh = math.floor(clamp(v / 65.0, 0, 1) * (RF_H - 4))\n"
    "  local hh = math.floor(clamp(hv / 65.0, 0, 1) * (RF_H - 4))\n"
    "  if bh < 2 then bh = 2 end\n"
    "  local col = is_cursor and TEXT or heat_col(clamp(v / 65.0, 0, 1))\n"
    "  mr.rect(x + 1, RF_BOT - bh, RF_BW - 2, bh, col, 0)\n"
    "  if hh > bh + 1 then\n"
    "    mr.rect(x + 1, RF_BOT - hh, RF_BW - 2, 2, GOLD, 0)\n"
    "  end\n"
    "end\n"
    "\n"
    "local function draw_rf()\n"
    "  if need_bg then\n"
    "    mr.clear(BG)\n"
    "    draw_header()\n"
    "    mr.rect(6, 23, W - 12, 66, CARD2, 5)\n"
    "    mr.rect(6, WF_TOP - 2, W - 12, WF_ROWS * WF_ROW_H + 4, CARD2, 4)\n"
    "    mr.text(196, 155, \"CLICK:SPAN HOLD:EXIT\", MUTED, 8, BG)\n"
    "    rf_footer_dirty = true\n"
    "    need_bg = false\n"
    "    -- Draw initial empty baseline in one safe batch (30 bars)\n"
    "    for i = 1, BINS do\n"
    "      draw_rf_bar(i, false)\n"
    "    end\n"
    "    mr.flush()\n"
    "    return\n"
    "  end\n"
    "\n"
    "  draw_header()\n"
    "\n"
    "  -- Only update the bar just measured + cursor marker (~8 cmds!)\n"
    "  if prev_sweep_idx >= 1 then\n"
    "    draw_rf_bar(prev_sweep_idx, false)\n"
    "  end\n"
    "  draw_rf_bar(sweep_idx, true)\n"
    "\n"
    "  -- When a full sweep completes, paint ONLY the newest waterfall row (31 cmds!)\n"
    "  if rf_row_ready then\n"
    "    rf_row_ready = false\n"
    "    local ry = WF_TOP + (wf_row - 1) * WF_ROW_H\n"
    "    for i = 1, BINS do\n"
    "      mr.rect(RF_X0 + (i - 1) * RF_BW, ry, RF_BW, WF_ROW_H, heat_col(sweep_vals[i] / 65.0), 0)\n"
    "    end\n"
    "    -- Next row indicator line (classic SDR scan-bar!)\n"
    "    local nxt = (wf_row % WF_ROWS) + 1\n"
    "    local ny = WF_TOP + (nxt - 1) * WF_ROW_H\n"
    "    mr.rect(RF_X0, ny, BINS * RF_BW, 1, FOX, 0)\n"
    "    if WF_ROW_H > 1 then\n"
    "      mr.rect(RF_X0, ny + 1, BINS * RF_BW, WF_ROW_H - 1, CARD2, 0)\n"
    "    end\n"
    "    wf_row = nxt\n"
    "  end\n"
    "\n"
    "  if rf_footer_dirty then\n"
    "    rf_footer_dirty = false\n"
    "    mr.rect(6, 152, 188, 16, BG, 0)\n"
    "    local info = fmt_span(cur_span()) .. \" PK \" .. fmt_hz(rf_peak_hz) ..\n"
    "                 \" \" .. math.floor(rf_peak_rssi) .. \"dB\"\n"
    "    mr.text(8, 155, info, GOLD, 8, BG)\n"
    "  end\n"
    "\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "-- Page 3: DUAL ANALOG METER (static dial drawn once -> ~22 cmds/frame!)\n"
    "local function draw_gauge_bg(gx, gy, gw, gh, title, unit)\n"
    "  mr.rect(gx, gy, gw, gh, CARD, 6)\n"
    "  mr.text(gx + 10, gy + 8, title, MUTED, 8, CARD)\n"
    "\n"
    "  local cx = gx + gw // 2\n"
    "  local cy = gy + 74\n"
    "  local rad = 46\n"
    "\n"
    "  for i = 0, 20 do\n"
    "    local t = i / 20\n"
    "    local ang = math.rad(180 + t * 180)\n"
    "    local r_in = (i % 5 == 0) and (rad - 9) or (rad - 5)\n"
    "    local x1 = math.floor(cx + math.cos(ang) * r_in + 0.5)\n"
    "    local y1 = math.floor(cy + math.sin(ang) * r_in + 0.5)\n"
    "    local x2 = math.floor(cx + math.cos(ang) * rad + 0.5)\n"
    "    local y2 = math.floor(cy + math.sin(ang) * rad + 0.5)\n"
    "    local tc = (t >= 0.8) and CORAL or ((t >= 0.6) and GOLD or LINE)\n"
    "    if i % 5 == 0 and t < 0.8 then tc = TEXT end\n"
    "    mr.line(x1, y1, x2, y2, tc)\n"
    "  end\n"
    "  mr.text(cx + 12, gy + 98, unit, MUTED, 8, CARD)\n"
    "end\n"
    "\n"
    "local function draw_gauge_dyn(gx, gy, gw, gh, needle_v, val, maxv, peak_v, accent)\n"
    "  local cx = gx + gw // 2\n"
    "  local cy = gy + 74\n"
    "  local rad = 35 -- stays cleanly inside tick marks!\n"
    "\n"
    "  -- Wipe inner needle disc (radius 36 stops safely inside outer ticks!)\n"
    "  mr.fill_circle(cx, cy, rad + 1, CARD)\n"
    "\n"
    "  local nt = clamp(needle_v / maxv, 0, 1)\n"
    "  local na = math.rad(180 + nt * 180)\n"
    "  local nx = math.floor(cx + math.cos(na) * (rad - 1) + 0.5)\n"
    "  local ny = math.floor(cy + math.sin(na) * (rad - 1) + 0.5)\n"
    "  mr.line(cx, cy, nx, ny, accent)\n"
    "  mr.line(cx - 1, cy, nx, ny, accent)\n"
    "  mr.fill_circle(cx, cy, 4, TEXT)\n"
    "  mr.fill_circle(cx, cy, 2, CARD)\n"
    "\n"
    "  -- Digital value + unit strictly BELOW pivot\n"
    "  local big = string.format(\"%2d\", math.floor(val + 0.5))\n"
    "  mr.text(cx - 26, gy + 86, big, TEXT, 26, CARD)\n"
    "  mr.text(cx + 12, gy + 98, (maxv == 70) and \"dBuV\" or \"dB\", MUTED, 8, CARD)\n"
    "\n"
    "  -- Peak readout top-right\n"
    "  mr.rect(gx + gw - 46, gy + 6, 40, 12, CARD, 0)\n"
    "  mr.text(gx + gw - 44, gy + 8, \"PK \" .. math.floor(peak_v + 0.5), GOLD, 8, CARD)\n"
    "end\n"
    "\n"
    "local function draw_meter()\n"
    "  if need_bg then\n"
    "    mr.clear(BG)\n"
    "    draw_header()\n"
    "    draw_gauge_bg(8,   28, 148, 118, \"RSSI\", \"dBuV\")\n"
    "    draw_gauge_bg(164, 28, 148, 118, \"SNR\",  \"dB\")\n"
    "    mr.text(8, 155, band_name .. \" \" .. mode_s, CLOVER, 8, BG)\n"
    "    mr.text(142, 155, \"TURN:PAGE CLICK:RST HOLD:EXIT\", MUTED, 8, BG)\n"
    "    need_bg = false\n"
    "    prev_n_rssi = -1\n"
    "    prev_n_snr = -1\n"
    "    mr.flush()\n"
    "    -- Immediately draw needles on next line (~18 cmds)\n"
    "  end\n"
    "\n"
    "  draw_header()\n"
    "  draw_gauge_dyn(8,   28, 148, 118, disp_rssi, cur_rssi, 70, peak_rssi, CLOVER)\n"
    "  draw_gauge_dyn(164, 28, 148, 118, disp_snr,  cur_snr,  45, peak_snr,  FOX)\n"
    "  mr.flush()\n"
    "end\n"
    "\n"
    "-- Initial live frame\n"
    "sample_live(mr.millis())\n"
    "draw_live()\n"
    "\n"
    "-- Main loop\n"
    "while true do\n"
    "  while true do\n"
    "    local ev = mr.poll_input()\n"
    "    if not ev then break end\n"
    "    if ev == \"long\" then\n"
    "      restore_audio()\n"
    "      return\n"
    "    elseif ev == \"right\" then\n"
    "      enter_page((page % 3) + 1)\n"
    "    elseif ev == \"left\" then\n"
    "      enter_page(((page + 1) % 3) + 1)\n"
    "    elseif ev == \"click\" then\n"
    "      if page == 2 then\n"
    "        local sp = get_spans()\n"
    "        span_idx = (span_idx % #sp) + 1\n"
    "        clear_rf_data()\n"
    "        mr.toast(\"SPAN \" .. fmt_span(cur_span()))\n"
    "      else\n"
    "        peak_rssi = cur_rssi\n"
    "        peak_snr = cur_snr\n"
    "        mr.toast(\"PEAK RESET\")\n"
    "      end\n"
    "    end\n"
    "  end\n"
    "\n"
    "  local now = mr.millis()\n"
    "  if page == 1 then\n"
    "    if sample_live(now) or need_bg then\n"
    "      draw_live()\n"
    "    end\n"
    "    mr.sleep(30)\n"
    "  elseif page == 2 then\n"
    "    step_rf_sweep()\n"
    "    draw_rf()\n"
    "  else\n"
    "    if sample_live(now) or need_bg then\n"
    "      draw_meter()\n"
    "    end\n"
    "    mr.sleep(30)\n"
    "  end\n"
    "end\n"
;
/* 예제 이름 → 본문. 내장 Fox 애드온 6개만 둔다. */
static const struct {
    const char *name;
    const char *src;
} s_examples[] = {
    { "fox_morse.lua",        FOX_MORSE_LUA        },
    { "fox_clover_catch.lua", FOX_CLOVER_CATCH_LUA },
    { "fox_breaker.lua",      FOX_BREAKER_LUA      },
    { "fox_snake.lua",        FOX_SNAKE_LUA        },
    { "fox_weather_dx.lua",   FOX_WEATHER_DX_LUA   },
    { "fox_spectrum.lua",     FOX_SPECTRUM_LUA     },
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
    /* 2.2.10: allocate only the real file size (+1) from PSRAM. */
    int fsz = flashfs_size(path);
    if (fsz < 0 || fsz > ADDON_SCRIPT_MAX) {
        return 0;
    }
    char *buf = heap_caps_malloc((size_t)fsz + 1, MALLOC_CAP_SPIRAM);
    if (!buf) {
        return 0;
    }
    size_t len = 0;
    uint32_t crc = 0;
    if (flashfs_read_file(path, buf, (size_t)fsz + 1, &len)) {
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
        uint32_t expected = flashfs_crc(s_examples[i].src,
                                        strlen(s_examples[i].src));
        uint32_t crc = crc_of_file(s_examples[i].name);
        /* Only a file that still byte-matches the embedded built-in is
           trusted automatically; a user-edited file must stay untrusted. */
        if (!crc || crc != expected) {
            continue;
        }
        o += (size_t)snprintf(buf + o, sizeof(buf) - o, "%08x %s\n",
                              (unsigned)crc, s_examples[i].name);
    }
    flashfs_write_file(TRUST_FILE, buf, o, false);
}

static bool trust_has(const char *file, uint32_t crc)
{
    const char *base = strrchr(file, '/');
    base = base ? base + 1 : file;
    /* PSRAM buffer: the list can hold 6 built-ins plus catalog downloads
       and may outgrow a small stack array. */
    char *buf = heap_caps_malloc(1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        return false;
    }
    size_t len = 0;
    bool found = false;
    if (flashfs_read_file(TRUST_FILE, buf, 1024, &len)) {
        buf[len] = '\0';
        char line[64];
        const char *p = buf;
        while (*p) {
            const char *e = strchr(p, '\n');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            if (n < sizeof(line)) {
                memcpy(line, p, n);
                line[n] = '\0';
                unsigned c = 0;
                char name[48];
                if (sscanf(line, "%x %47s", &c, name) == 2 &&
                    strcmp(name, base) == 0 && c == crc) {
                    found = true;
                    break;
                }
            }
            if (!e) {
                break;
            }
            p = e + 1;
        }
    }
    heap_caps_free(buf);
    return found;
}

/* Rewrite the trust list so it holds exactly one entry for `file` with the
   given CRC (other entries are kept in order). Called after a verified
   catalog download and when a built-in is missing from the list. */
static void trust_register(const char *file, uint32_t crc)
{
    if (!file || !file[0]) {
        return;
    }
    /* PSRAM buffer: the list can hold 6 built-ins plus catalog downloads
       and must not sit on the small add-on/main stack. */
    char *buf = heap_caps_malloc(1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        return;
    }
    size_t len = 0;
    size_t o = 0;
    if (flashfs_read_file(TRUST_FILE, buf, 1024, &len)) {
        buf[len] = '\0';
        size_t pos = 0;
        while (pos < len) {
            const char *e = memchr(buf + pos, '\n', len - pos);
            size_t n = e ? (size_t)(e - (buf + pos) + 1) : (len - pos);
            char line[64];
            size_t cn = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
            memcpy(line, buf + pos, cn);
            line[cn] = '\0';
            unsigned c = 0;
            char name[48];
            bool same = (sscanf(line, "%x %47s", &c, name) == 2 &&
                         strcmp(name, file) == 0);
            if (!same) {
                memmove(buf + o, buf + pos, n);
                o += n;
            }
            pos += n;
        }
    }
    if (o > 0 && o < 1024 && buf[o - 1] != '\n') {
        buf[o++] = '\n';
    }
    int ln = (o < 1024) ? snprintf(buf + o, 1024 - o, "%08x %s\n",
                                   (unsigned)crc, file) : -1;
    if (ln > 0 && o + (size_t)ln < 1024) {
        o += (size_t)ln;
    }
    flashfs_write_file(TRUST_FILE, buf, o, false);
    heap_caps_free(buf);
}

static void install_examples(void)
{
    flashfs_mkdir(ADDON_DIR);
    bool trust_missing = flashfs_size(TRUST_FILE) < 0;
    for (int i = 0; i < EXAMPLE_COUNT; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "%s/%s", ADDON_DIR, s_examples[i].name);
        if (flashfs_size(path) < 0) {
            flashfs_write_file(path, s_examples[i].src,
                               strlen(s_examples[i].src), false);
        }
    }
    if (trust_missing) {
        write_trust();
        return;
    }
    /* Upgrade path (e.g. 2.2.3 -> 2.2.4): re-register a built-in only when
       the file on /flash/addons still byte-matches the embedded built-in
       source (CRC equal). A user-modified file is left alone and stays
       untrusted so the add-on confirmation flow handles it. Existing user
       files in /flash/addons are never touched. */
    for (int i = 0; i < EXAMPLE_COUNT; ++i) {
        uint32_t expected = flashfs_crc(s_examples[i].src,
                                        strlen(s_examples[i].src));
        uint32_t crc = crc_of_file(s_examples[i].name);
        if (crc && crc == expected && !trust_has(s_examples[i].name, crc)) {
            trust_register(s_examples[i].name, crc);
        }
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
    /* -- @hold (2.2.12): opt-in scripts receive "long" instead of exiting.
       Default (header omitted) keeps the legacy immediate exit. */
    if (code == ADDON_IN_LONG && !s_app_hold) {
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
    const char *src = s_err ? s_err : "";
    if (e && out && n) {
        snprintf(out, n, "%s", src);
    } else if (out && n) {
        out[0] = '\0';
    }
    return e;
}

const char *addons_last_error(void)
{
    return s_err ? s_err : "";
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

/* FoxClover 2.2.5: the error card that used to block the add-on task was
   removed. The old loop broke on s_app_exit (a long press sets it in
   addons_input()), so the error screen vanished in 0 ms and only a 39-char
   toast remained. Now app_task just records s_app_error and finishes; the
   main loop takes over with the non-fatal HMI_ERROR screen
   (ui_error_show in ui/ui_error.c), which keeps the radio audio playing and
   waits for a fresh button press (no auto-dismiss). */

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

/* 파일 맨 위 주석 블록에서 -- @hold 를 찾는다 (2.2.12). -- @wifi 와 같은 규칙:
   파일 맨 위 주석 블록 안에서 줄 맨 앞에 있어야 인식된다. */
static bool header_wants_hold(const char *src, size_t len)
{
    size_t i = 0;
    while (i < len) {
        size_t j = i;
        while (j < len && src[j] != '\n') {
            ++j;
        }
        size_t n = j - i;
        if (n >= 6 && strncmp(src + i, "-- @hold", 8) == 0) {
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

bool addons_wants_hold(const char *path)
{
    if (!path) {
        return false;
    }
    char *buf = heap_caps_malloc(1024, MALLOC_CAP_SPIRAM);
    if (!buf) {
        return false;
    }
    size_t len = 0;
    bool hold = false;
    if (flashfs_read_file(path, buf, 1024, &len)) {
        hold = header_wants_hold(buf, len);
    }
    heap_caps_free(buf);
    return hold;
}

/* 펌웨어에 들어 있는 예제인지( .trust CRC 목록 ) 검사. */
bool addons_is_trusted(const char *path)
{
    if (!path) {
        return false;
    }
    int fsz = flashfs_size(path);
    if (fsz < 0 || fsz > ADDON_SCRIPT_MAX) {
        return false;
    }
    char *buf = heap_caps_malloc((size_t)fsz + 1, MALLOC_CAP_SPIRAM);
    if (!buf) {
        return false;
    }
    size_t len = 0;
    bool ok = flashfs_read_file(path, buf, (size_t)fsz + 1, &len);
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
    snprintf(s_prev_wifi_ssid, sizeof(s_prev_wifi_ssid), "%s", s_wifi_ssid);
    snprintf(s_prev_wifi_pass, sizeof(s_prev_wifi_pass), "%s", s_wifi_pass);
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
            /* mr.http_get() 이 곧바로 동작하도록 IP 를 잠깐 기다린다(최대 6 s).
               got-ip 플래그는 메인 루프의 일회성 토스트용이라 곧 지워지므로
               연결 상태를 뜻하는 s_sta_connected 를 본다. */
            uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
            while (!s_sta_connected && !s_app_exit &&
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

/* 애드온 종료 뒤 Wi-Fi 를 들어가기 전 상태로 되돌린다 (2.2.12 hotfix).
 * 판단은 wifi_restore_plan.h 의 순수 규칙에 맡긴다:
 *   - -- @wifi 애드온이 이미 STA 에 붙어 있으면 아무것도 하지 않는다
 *     (예전에는 살아 있는 연결 위에 wifi_sta_connect() 를 또 걸어
 *      esp_wifi_stop → http_stop → set_config → connect 를 다시 태워
 *      브라우저/웹 세션을 끊고 재연결을 반복했다).
 *   - 모드가 다르거나 SSID 가 바뀌었을 때만 깨끗하게 다시 올린다.
 *   - 들어가기 전 Wi-Fi 가 꺼져 있었다면 애드온이 올린 Wi-Fi 도 끈다. */
static void wifi_restore_after_addon(void)
{
    bool same_ssid = (strcmp(s_wifi_ssid, s_prev_wifi_ssid) == 0);
    wifi_restore_op_t op = wifi_restore_plan(s_prev_wifi, s_wifi_mode,
                                             s_wifi_started, s_sta_connected,
                                             same_ssid);
    if (op == WIFI_RESTORE_NOOP) {
        return;
    }
    if (!same_ssid) {
        /* 애드온이 골라 둔 SSID/비밀번호를 원래 선택으로 되돌린다. */
        snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", s_prev_wifi_ssid);
        snprintf(s_wifi_pass, sizeof(s_wifi_pass), "%s", s_prev_wifi_pass);
    }
    switch (op) {
    case WIFI_RESTORE_OFF:
        wifi_off();
        break;
    case WIFI_RESTORE_AP:
        wifi_start_ap();
        break;
    case WIFI_RESTORE_STA:
        wifi_sta_connect();
        break;
    case WIFI_RESTORE_APSTA:
        wifi_start_apsta();     /* AP+STA 로 깨끗이 복원 (AP-only 로 남기지 않음) */
        break;
    case WIFI_RESTORE_NOOP:
    default:
        break;
    }
}

void addons_restore_system(void)
{
    /* 2.2.13: 실험 하드웨어(외부 I2S 마이크 RX, RF/EMI 반송파) 정리 */
    mic_input_stop();
    rf_tone_cleanup();
    if (s_prev_ble) {
        ble_set_enabled(true);
    }
    wifi_restore_after_addon();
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
        snprintf(err_buf(), ADDON_ERR_MAX, "%s: read failed", job->file);
        s_app_error = true;
        goto done;
    }

    L = mr_lua_new(true, job->file, job->root);
    if (!L) {
        snprintf(err_buf(), ADDON_ERR_MAX, "LOW MEM: Lua state");
        s_app_error = true;
        goto done;
    }
    const char *err = mr_lua_exec(L, src, len, job->file);
    if (err) {
        snprintf(err_buf(), ADDON_ERR_MAX, "%s", err);
        ESP_LOGW(TAG, "%s", s_err);
        s_app_error = true;
        mr_lua_close(L);
        L = NULL;
        goto done;
    }
    /* 2.2.3: mr.exit() at top level (E_EXIT) must not fall through to main() */
    if (mr_lua_exit_early()) {
        mr_lua_close(L);
        L = NULL;
        goto done;
    }
    err = mr_lua_call_main(L);
    if (err) {
        snprintf(err_buf(), ADDON_ERR_MAX, "%s", err);
        ESP_LOGW(TAG, "%s", s_err);
        s_app_error = true;
        mr_lua_close(L);
        L = NULL;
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
    mic_input_stop();         /* 2.2.13: 실험 I2S 마이크 RX 해제 */
    rf_tone_cleanup();        /* 2.2.13: 실험 RF/EMI 반송파 정지 + 핀 복원 */
    addon_web_clear();        /* 2.2.12: /addon · /addon/data 페이지 + /addon/cmd 큐 해제 */
    s_app_hold = false;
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
        snprintf(err_buf(), ADDON_ERR_MAX, "not a .lua file");
        return false;
    }

    /* 2.2.10: read the actual file size (+1 NUL) from PSRAM instead of
       always reserving the 512 KiB cap. Clean errors on OOM / oversized. */
    int fsz = flashfs_size(path);
    if (fsz < 0) {
        snprintf(err_buf(), ADDON_ERR_MAX, "%s: read failed", path);
        return false;
    }
    if (fsz > ADDON_SCRIPT_MAX) {
        snprintf(err_buf(), ADDON_ERR_MAX, "E_BIG: script (%d > %d B)",
                 fsz, ADDON_SCRIPT_MAX);
        return false;
    }
    char *buf = heap_caps_malloc((size_t)fsz + 1, MALLOC_CAP_SPIRAM);
    if (!buf) {
        snprintf(err_buf(), ADDON_ERR_MAX, "E_NOMEM: script (%d B)", fsz);
        return false;
    }
    size_t len = 0;
    if (!flashfs_read_file(path, buf, (size_t)fsz + 1, &len)) {
        heap_caps_free(buf);
        snprintf(err_buf(), ADDON_ERR_MAX, "%s: read failed", path);
        return false;
    }
    uint32_t crc = flashfs_crc(buf, len);
    bool wifi = header_wants_wifi(buf, len);
    bool hold = header_wants_hold(buf, len);

    if (!trust_has(path, crc) && !s_unknown) {
        heap_caps_free(buf);
        addons_toast(tr("Unknown sources is off"));
        snprintf(err_buf(), ADDON_ERR_MAX, "%s", tr("Unknown sources is off"));
        return false;
    }

    app_job_t *job = heap_caps_calloc(1, sizeof(app_job_t), MALLOC_CAP_SPIRAM);
    if (!job) {
        heap_caps_free(buf);
        snprintf(err_buf(), ADDON_ERR_MAX, "E_MEM: job");
        return false;
    }
    snprintf(job->file, sizeof(job->file), "%s", path);
    job->root = s_root;
    job->src = buf;     /* 검사에 쓴 버퍼를 그대로 넘긴다(다시 읽지 않음) */
    job->len = len;

    s_app_exit = false;
    s_app_done = false;
    s_app_error = false;
    s_app_hold = hold;  /* 2.2.12: -- @hold keeps long press as an input event */
    addon_web_clear();  /* 2.2.12: never serve a stale page from a prior add-on */
    input_reset();      /* 실행 전에 눌린 클릭/릴리즈가 애드온 안에서 발동하지 않게 */
    addons_loading_screen("ADD-ON LOADING...");
    addons_enter_exclusive(wifi);
    ESP_LOGI(TAG, "enter add-on %s (wifi %d, hold %d, heap %u, psram %u)", path,
             (int)wifi, (int)hold, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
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
        s_app_hold = false;
        addon_web_clear();
        heap_caps_free(job->src);
        heap_caps_free(job);
        addons_restore_system();
        snprintf(err_buf(), ADDON_ERR_MAX, "LOW MEM: task (16K need, free %u, blk %u)",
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

/* ------------------------------------------------ Get Add-ons (2.2.3) ----
 *
 * Native C only: Lua never writes /flash. The catalog is fetched from the
 * single whitelisted URL (addon_catalog.h), parsed strictly, and each item
 * is downloaded only from <ADDON_RAW_BASE><validated file>. TLS uses the
 * ESP-IDF certificate bundle (crt_bundle_attach). Every response is bounded
 * (catalog <= 32 KiB, script <= 128 KiB) in PSRAM and freed on every exit
 * path; the SHA-256 from index.json must match before /flash is touched.
 * A downloaded script is never executed automatically. */

#define ADDON_CATALOG_TIMEOUT_MS 12000
#define ADDON_SCRIPT_TIMEOUT_MS  15000

static bool s_dl_wifi_up;   /* STA that this downloader brought up itself */

static void addon_dl_net_release(void);

/* Wi-Fi STA readiness. The got-ip flag is a one-shot toast trigger cleared
   in the main loop ~20 ms after connect, so it cannot be used as a state
   check; s_sta_connected stays true until disconnect / wifi_off() (same
   check as eibi.c). When we raise STA ourselves (Wi-Fi was off) the
   downloader owns it and keeps it up until addons_catalog_end() (leaving
   the screen); a failed wait releases it so nothing dangles. */
static bool addon_dl_net_ready(char *err, size_t n)
{
    if (s_wifi_mode == 2 || s_wifi_mode == 3) {
        if (s_sta_connected) {
            return true;
        }
        uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
        while (!s_sta_connected &&
               (uint32_t)(esp_timer_get_time() / 1000) - t0 < 4000u) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (s_sta_connected) {
            return true;
        }
        addon_dl_net_release();
        snprintf(err, n, "%s", tr("Wi-Fi not connected"));
        return false;
    }
    if (s_wifi_mode == 1) {
        snprintf(err, n, "%s", tr("Wi-Fi AP mode: no internet"));
        return false;
    }
    /* Wi-Fi off: wifi_saved_connect_first() loads the saved list and falls
       back to the standalone s_wifi_ssid[0]; ESP_ERR_NOT_FOUND only when
       nothing at all is configured. */
    if (wifi_saved_connect_first() != ESP_OK) {
        snprintf(err, n, "%s", tr("Wi-Fi is off"));
        return false;
    }
    s_dl_wifi_up = true;
    uint32_t t0 = (uint32_t)(esp_timer_get_time() / 1000);
    while (!s_sta_connected &&
           (uint32_t)(esp_timer_get_time() / 1000) - t0 < 8000u) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (s_sta_connected) {
        return true;
    }
    addon_dl_net_release();
    snprintf(err, n, "%s", tr("Wi-Fi not connected"));
    return false;
}

static void addon_dl_net_release(void)
{
    if (s_dl_wifi_up) {
        s_dl_wifi_up = false;
        wifi_off();
    }
}

void addons_catalog_end(void)
{
    addon_dl_net_release();
}

typedef struct {
    char *buf;
    int   cap;
    int   len;
    char  loc[192];
} dl_acc_t;

static esp_err_t dl_event(esp_http_client_event_t *evt)
{
    dl_acc_t *d = (dl_acc_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key &&
        evt->header_value && strcasecmp(evt->header_key, "Location") == 0) {
        snprintf(d->loc, sizeof(d->loc), "%s", evt->header_value);
    }
    return ESP_OK;
}

/* Whitelisted HTTPS GET into a bounded buffer (cap includes the NUL).
 * Returns bytes read (>= 0) with *status_out set, or -1/-2 on failure with
 * `why` filled. Redirects are followed at most twice and only when the
 * Location stays inside the whitelisted repository directory. */
static int addon_https_get(const char *url0, char *buf, int cap, int timeout_ms,
                           int *status_out, char *why, size_t wn)
{
    if (status_out) {
        *status_out = 0;
    }
    if (!ac_url_allowed(url0)) {
        snprintf(why, wn, "%s", tr("URL not allowed"));
        return -1;
    }
    char url[256];
    if (strlen(url0) >= sizeof(url)) {
        snprintf(why, wn, "%s", tr("Bad URL"));
        return -1;
    }
    snprintf(url, sizeof(url), "%s", url0);
    for (int hop = 0; hop <= 2; ++hop) {
        if (!ac_url_allowed(url)) {
            snprintf(why, wn, "%s", tr("Redirect blocked"));
            return -1;
        }
        dl_acc_t acc = { buf, cap - 1, 0, "" };
        esp_http_client_config_t cfg = {
            .url = url,
            .timeout_ms = timeout_ms,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .buffer_size = 1024,
            .buffer_size_tx = 1024,   /* 2.2.11: IDF default TX buffer is 512 B */
            .event_handler = dl_event,
            .user_data = &acc,
            .disable_auto_redirect = true,
            .user_agent = "FoxClover/2.2",
        };
        esp_http_client_handle_t cl = esp_http_client_init(&cfg);
        if (!cl) {
            snprintf(why, wn, "%s", tr("Bad URL"));
            return -1;
        }
        esp_err_t err = esp_http_client_open(cl, 0);
        if (err != ESP_OK) {
            esp_http_client_cleanup(cl);
            snprintf(why, wn, "%s %d", tr("Connect failed"), (int)err);
            return -1;
        }
        esp_http_client_fetch_headers(cl);
        int status = esp_http_client_get_status_code(cl);
        int64_t clen = esp_http_client_get_content_length(cl);
        bool redirect = (status == 301 || status == 302 || status == 303 ||
                         status == 307 || status == 308);
        if (redirect) {
            esp_http_client_close(cl);
            esp_http_client_cleanup(cl);
            if (hop == 2 || !acc.loc[0] || !ac_redirect_allowed(acc.loc) ||
                strlen(acc.loc) >= sizeof(url)) {
                snprintf(why, wn, "%s", tr("Redirect blocked"));
                return -1;
            }
            snprintf(url, sizeof(url), "%s", acc.loc);
            continue;
        }
        if (status != 200) {
            esp_http_client_close(cl);
            esp_http_client_cleanup(cl);
            if (status_out) {
                *status_out = status;
            }
            snprintf(why, wn, "HTTP %d", status);
            return -1;
        }
        if (clen > (int64_t)acc.cap) {
            esp_http_client_close(cl);
            esp_http_client_cleanup(cl);
            snprintf(why, wn, "%s", tr("Response too large"));
            return -2;
        }
        int r;
        bool too_big = false;
        while ((r = esp_http_client_read(cl, buf + acc.len,
                                         acc.cap - acc.len)) > 0) {
            acc.len += r;
            if (acc.len >= acc.cap) {
                char probe;
                if (esp_http_client_read(cl, &probe, 1) > 0) {
                    too_big = true;
                }
                break;
            }
        }
        esp_http_client_close(cl);
        esp_http_client_cleanup(cl);
        if (too_big) {
            snprintf(why, wn, "%s", tr("Response too large"));
            return -2;
        }
        if (acc.len == 0) {
            snprintf(why, wn, "%s", tr("Empty response"));
            return -1;
        }
        buf[acc.len] = '\0';
        if (status_out) {
            *status_out = status;
        }
        return acc.len;
    }
    snprintf(why, wn, "%s", tr("Redirect blocked"));
    return -1;
}

addon_catalog_t *addons_catalog_alloc(void)
{
    return (addon_catalog_t *)heap_caps_calloc(1, sizeof(addon_catalog_t),
                                                MALLOC_CAP_SPIRAM |
                                                MALLOC_CAP_8BIT);
}

void addons_catalog_free(addon_catalog_t *c)
{
    if (c) {
        heap_caps_free(c);
    }
}

int addons_catalog_refresh(addon_catalog_t *c)
{
    if (!c) {
        return -1;
    }
    c->count = 0;
    c->err[0] = '\0';
    char why[48] = "";
    if (!addon_dl_net_ready(why, sizeof(why))) {
        snprintf(c->err, sizeof(c->err), "%s", why[0] ? why : "Wi-Fi");
        return -1;
    }
    char *buf = heap_caps_malloc(ADDON_CATALOG_MAX + 1,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        snprintf(c->err, sizeof(c->err), "%s", tr("LOW MEM"));
        return -1;
    }
    int status = 0;
    int got = addon_https_get(ADDON_CATALOG_URL, buf,
                              (int)ADDON_CATALOG_MAX + 1,
                              ADDON_CATALOG_TIMEOUT_MS, &status, why,
                              sizeof(why));
    if (got <= 0) {
        heap_caps_free(buf);
        snprintf(c->err, sizeof(c->err), "%s",
                 why[0] ? why : tr("Download failed"));
        return -1;
    }
    int n = ac_parse_catalog(buf, (size_t)got, c);
    heap_caps_free(buf);
    if (n < 1) {
        c->count = 0;
        if (!c->err[0]) {
            snprintf(c->err, sizeof(c->err), "%s", tr("Bad catalog"));
        }
        return -1;
    }
    ESP_LOGI(TAG, "catalog ok: %d add-ons", n);
    return n;
}

bool addons_catalog_installed(const char *file)
{
    if (!file || !ac_filename_ok(file)) {
        return false;
    }
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", ADDON_DIR, file);
    return flashfs_size(path) >= 0;
}

int addons_catalog_install(const addon_remote_item_t *it, char *err, size_t n)
{
    if (err && n) {
        err[0] = '\0';
    }
    if (!it || !ac_filename_ok(it->file) || !ac_hex_lower64(it->sha256) ||
        it->bytes == 0 || it->bytes > ADDON_SCRIPT_BYTES_MAX) {
        if (err) {
            snprintf(err, n, "%s", tr("Bad catalog entry"));
        }
        return -1;
    }
    if (!flashfs_ready()) {
        if (err) {
            snprintf(err, n, "%s", tr("No filesystem"));
        }
        return -1;
    }
    char why[48] = "";
    if (!addon_dl_net_ready(why, sizeof(why))) {
        if (err) {
            snprintf(err, n, "%s", why[0] ? why : "Wi-Fi");
        }
        return -1;
    }
    /* 2.2.10: the catalog declares the exact byte size — allocate just
       it->bytes + 1 instead of the 512 KiB cap. */
    char *buf = heap_caps_malloc((size_t)it->bytes + 1,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        if (err) {
            snprintf(err, n, "%s", tr("LOW MEM"));
        }
        return -1;
    }
    char url[192];
    int un = snprintf(url, sizeof(url), "%s%s", ADDON_RAW_BASE, it->file);
    if (un < 0 || un >= (int)sizeof(url)) {
        heap_caps_free(buf);
        if (err && n) {
            snprintf(err, n, "%s", tr("Bad catalog entry"));
        }
        return -1;
    }
    int status = 0;
    int got = addon_https_get(url, buf, (int)it->bytes + 1,
                              ADDON_SCRIPT_TIMEOUT_MS, &status, why,
                              sizeof(why));
    if (got <= 0) {
        heap_caps_free(buf);
        if (err) {
            snprintf(err, n, "%s",
                     why[0] ? why : tr("Download failed"));
        }
        return -1;
    }
    if ((uint32_t)got != it->bytes) {
        heap_caps_free(buf);
        if (err) {
            snprintf(err, n, "%s %d/%u", tr("Size mismatch"), got,
                     (unsigned)it->bytes);
        }
        return -1;
    }
    uint8_t digest[32];
    if (mbedtls_sha256((const unsigned char *)buf, (size_t)got, digest, 0) !=
        0) {
        heap_caps_free(buf);
        if (err) {
            snprintf(err, n, "%s", tr("SHA-256 error"));
        }
        return -1;
    }
    if (!ac_sha256_hex_eq(it->sha256, digest)) {
        /* Mismatch: discard the bytes and leave /flash untouched. */
        heap_caps_free(buf);
        ESP_LOGW(TAG, "%s: sha256 mismatch, discarded", it->file);
        if (err) {
            snprintf(err, n, "%s", tr("SHA-256 mismatch"));
        }
        return -1;
    }
    uint32_t crc = flashfs_crc(buf, (size_t)got);
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", ADDON_DIR, it->file);
    bool written = flashfs_write_file(path, buf, (size_t)got, false);
    heap_caps_free(buf);
    if (!written) {
        if (err) {
            snprintf(err, n, "%s", tr("Write failed"));
        }
        return -1;
    }
    trust_register(it->file, crc);
    ESP_LOGI(TAG, "installed %s (%d B, crc %08x)", it->file, got,
             (unsigned)crc);
    return 0;
}

/* ------------------------------------- 2.2.13: .autorun / .pins ---- */

#define AUTORUN_FILE "addons/.autorun"
#define PINS_FILE    "addons/.pins"
#define PINS_BUF_CAP (ADDONS_PINS_MAX * (ADDONS_PREFS_NAME_MAX + 1) + 1)

static addons_pins_t *s_pins;
static bool s_pins_loaded;

static addons_pins_t *pins_ensure(void)
{
    if (!s_pins) {
        s_pins = (addons_pins_t *)heap_caps_calloc(
            1, sizeof(addons_pins_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_pins_loaded = false;
    }
    if (!s_pins) {
        return NULL;
    }
    if (!s_pins_loaded) {
        addons_pins_init(s_pins);
        if (flashfs_ready()) {
            char *buf = heap_caps_malloc(PINS_BUF_CAP,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (buf) {
                size_t len = 0;
                if (flashfs_read_file(PINS_FILE, buf, PINS_BUF_CAP, &len)) {
                    addons_pins_parse(s_pins, buf, len);
                }
                heap_caps_free(buf);
            }
        }
        s_pins_loaded = true;
    }
    return s_pins;
}

static bool pins_save(const addons_pins_t *p)
{
    if (!p || !flashfs_ready()) {
        return false;
    }
    flashfs_mkdir(ADDON_DIR);
    char *buf = heap_caps_malloc(PINS_BUF_CAP,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        return false;
    }
    int n = addons_pins_serialize(p, buf, PINS_BUF_CAP);
    bool ok = (n >= 0) && flashfs_write_file(PINS_FILE, buf, (size_t)n, false);
    heap_caps_free(buf);
    return ok;
}

const addons_pins_t *addons_pins_get(void)
{
    return pins_ensure();
}

bool addons_pin_is(const char *name)
{
    const addons_pins_t *p = pins_ensure();
    return p && addons_pins_contains(p, name);
}

bool addons_pin_toggle(const char *name)
{
    addons_pins_t *p = pins_ensure();
    if (!p || !addons_name_valid(name)) {
        return false;
    }
    bool now;
    if (addons_pins_contains(p, name)) {
        addons_pins_remove(p, name);
        now = false;
    } else {
        if (!addons_pins_add(p, name)) {
            return false;
        }
        now = true;
    }
    pins_save(p);
    return now;
}

bool addons_pins_rename_entry(const char *old_name, const char *new_name)
{
    addons_pins_t *p = pins_ensure();
    if (!p || !addons_name_valid(new_name)) {
        return false;
    }
    if (!addons_pins_rename(p, old_name, new_name)) {
        return true;                /* not pinned: nothing to change */
    }
    return pins_save(p);
}

bool addons_pins_remove_entry(const char *name)
{
    addons_pins_t *p = pins_ensure();
    if (!p) {
        return false;
    }
    if (!addons_pins_remove(p, name)) {
        return true;                /* not pinned: nothing to change */
    }
    return pins_save(p);
}

bool addons_autorun_get(char *out, size_t n)
{
    if (out && n) {
        out[0] = '\0';
    }
    if (!flashfs_ready() || !out || n < 6) {
        return false;
    }
    char buf[128];
    size_t len = 0;
    if (!flashfs_read_file(AUTORUN_FILE, buf, sizeof(buf), &len)) {
        return false;
    }
    return addons_autorun_parse(buf, len, out, n);
}

bool addons_autorun_set(const char *name)
{
    if (!flashfs_ready()) {
        return false;
    }
    flashfs_mkdir(ADDON_DIR);
    if (!name || !name[0]) {
        return flashfs_write_file(AUTORUN_FILE, "", 0, false);
    }
    if (!addons_name_valid(name)) {
        return false;
    }
    char line[ADDONS_PREFS_NAME_MAX + 2];
    int ln = snprintf(line, sizeof(line), "%s\n", name);
    if (ln <= 0 || ln >= (int)sizeof(line)) {
        return false;
    }
    return flashfs_write_file(AUTORUN_FILE, line, (size_t)ln, false);
}

void addons_autorun_clear(void)
{
    (void)addons_autorun_set(NULL);
}

bool addons_boot_autorun(bool abnormal_reset, bool recovery_continue)
{
    char name[ADDONS_PREFS_NAME_MAX];
    bool have = addons_autorun_get(name, sizeof(name));
    char path[80];
    path[0] = '\0';
    bool exists = false;
    if (have) {
        snprintf(path, sizeof(path), "addons/%s", name);
        exists = flashfs_ready() && flashfs_size(path) > 0;
    }
    addons_boot_decision_t d = addons_autorun_decide(
        have, exists, abnormal_reset, recovery_continue);
    if (d != ADDONS_BOOT_RUN) {
        if (have) {
            ESP_LOGI(TAG, "autorun %s skipped this boot (reason %d)",
                     name, (int)d);
        }
        return false;
    }
    ESP_LOGI(TAG, "autorun %s", path);
    if (!addons_run_path(path)) {
        ESP_LOGW(TAG, "autorun failed: %s", addons_last_error());
        return false;
    }
    return true;
}

/* ---- /flash/addons/.trust name sync on Rename / Delete ---- */

/* Rewrites the trust list: rename_op=true replaces old_name with new_name,
   otherwise removes the entry for old_name. CRC values are preserved. */
static bool trust_edit(bool rename_op, const char *old_name,
                       const char *new_name)
{
    if (!old_name || !old_name[0] || !flashfs_ready()) {
        return false;
    }
    if (flashfs_size(TRUST_FILE) < 0) {
        return true;                /* no trust list: nothing to update */
    }
    const size_t cap = 4096;
    char *in = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    char *out = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!in || !out) {
        if (in) {
            heap_caps_free(in);
        }
        if (out) {
            heap_caps_free(out);
        }
        return false;
    }
    size_t len = 0;
    size_t o = 0;
    bool changed = false;
    if (flashfs_read_file(TRUST_FILE, in, cap, &len)) {
        size_t pos = 0;
        while (pos < len && o + 80 < cap) {
            const char *nl = memchr(in + pos, '\n', len - pos);
            size_t n = nl ? (size_t)(nl - (in + pos) + 1) : (len - pos);
            char line[96];
            size_t cn = n < sizeof(line) ? n : sizeof(line) - 1;
            memcpy(line, in + pos, cn);
            line[cn] = '\0';
            unsigned c = 0;
            char nm[48];
            if (sscanf(line, "%x %47s", &c, nm) == 2 &&
                strcmp(nm, old_name) == 0) {
                changed = true;
                if (rename_op && new_name && new_name[0]) {
                    int w = snprintf(out + o, cap - o, "%08x %s\n", c,
                                     new_name);
                    if (w > 0 && o + (size_t)w < cap) {
                        o += (size_t)w;
                    }
                }
            } else if (o + n < cap) {
                memcpy(out + o, in + pos, n);
                o += n;
            }
            pos += n;
        }
    }
    bool ok = true;
    if (changed) {
        ok = flashfs_write_file(TRUST_FILE, out, o, false);
    }
    heap_caps_free(in);
    heap_caps_free(out);
    return ok;
}

bool addons_trust_rename(const char *old_name, const char *new_name)
{
    return trust_edit(true, old_name, new_name);
}

bool addons_trust_remove(const char *name)
{
    return trust_edit(false, name, NULL);
}

/* ---- per-add-on store file (addons/.data/<stem>.kv) sync ---- */

static void store_kv_of(const char *name, char *out, size_t n)
{
    char stem[ADDON_STORE_STEM_MAX + 1];
    as_stem_from_path(name ? name : "", stem, sizeof(stem));
    snprintf(out, n, "addons/.data/%s.kv", stem);
}

void addons_store_rename(const char *old_name, const char *new_name)
{
    if (!old_name || !new_name || !flashfs_ready()) {
        return;
    }
    char a[64], b[64];
    store_kv_of(old_name, a, sizeof(a));
    store_kv_of(new_name, b, sizeof(b));
    if (strcmp(a, b) == 0 || flashfs_size(a) < 0) {
        return;
    }
    (void)flashfs_rename(a, b);
}

void addons_store_remove(const char *name)
{
    if (!name || !flashfs_ready()) {
        return;
    }
    char a[64];
    store_kv_of(name, a, sizeof(a));
    if (flashfs_size(a) >= 0) {
        (void)flashfs_remove(a);
    }
}

/* ------------------------------------------------------------- 초기화 */

void addons_init(void)
{
    if (!s_q_lock) {
        s_q_lock = xSemaphoreCreateMutex();
    }
    addon_web_init();   /* 2.2.12: /addon page buffer mutex */
    pref_load();
    if (!flashfs_ready()) {
        return;
    }
    install_examples();
    lang_install_examples();
    ESP_LOGI(TAG, "add-ons ready (unknown=%d root=%d)", s_unknown, s_root);
}
