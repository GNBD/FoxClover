-- @wifi
-- FoxClover Add-on FULL API Test (fox_api_test.lua)
-- Actually CALLS every safe/round-trippable mr.* function and restores radio state!
-- Auto-runs ~72 live calls (getters, setters w/ restore, RO/Root denials, draw, fs).
-- Click: runs live http_get + seek(up)+restore + toast check.
-- Only destructive/blocking/exit APIs stay SKIP (power_off, exit, save_settings,
-- preset_save, wifi_off, audio_play, i2s_setup, scan_ats, input_text).
-- Controls: Turn dial = scroll pages | Click = net + seek test | Long = exit

local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(20, 32, 48)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local WARN   = mr.rgb(232, 176, 76)
local BAD    = mr.rgb(240, 106, 106)
local BLUE   = mr.rgb(95, 168, 232)

local results = {}
local counts = { PASS = 0, DENY = 0, SKIP = 0, FAIL = 0 }
local active_ran = false
local page = 0
local PER_PAGE = 7

local function clip(s, n)
  s = tostring(s or "")
  if #s > n then return s:sub(1, n - 2) .. ".." end
  return s
end

local function add(name, status, detail)
  results[#results + 1] = {
    name = name,
    status = status,
    detail = clip(detail, 22),
  }
  counts[status] = (counts[status] or 0) + 1
end

local function check_fn(name, fn)
  local ok, st, det = pcall(fn)
  if not ok then
    add(name, "FAIL", tostring(st))
  else
    add(name, st or "PASS", det or "ok")
  end
end

local function check_denied(name, call_fn)
  local ok, a, b = pcall(call_fn)
  if not ok then
    add(name, "FAIL", tostring(a))
    return
  end
  local msg = tostring(b or a or "")
  if a == nil then
    add(name, "DENY", msg ~= "" and msg or "nil")
  else
    add(name, "PASS", "val=" .. tostring(a))
  end
end

local function check_skip(name, reason)
  if type(mr[name]) ~= "function" then
    add(name, "FAIL", "missing fn")
  else
    add(name, "SKIP", reason)
  end
end

local function draw_busy(msg)
  mr.clear(BG)
  mr.rect(10, 56, 300, 54, CARD, 8)
  mr.line(10, 56, 310, 56, LINE)
  mr.text(22, 68, "FULL API TEST", FOX, 8, CARD)
  mr.text(22, 84, msg, TEXT, 15, CARD)
  mr.flush()
end

local function run_all_tests()
  results = {}
  counts = { PASS = 0, DENY = 0, SKIP = 0, FAIL = 0 }
  draw_busy("Running live API calls...")

  -- Snapshot original state for clean restore
  local orig_band     = mr.get_band()
  local orig_freq     = mr.get_freq()
  local orig_mode_i, orig_mode_s = mr.get_mode()
  local orig_vol      = mr.get_vol()
  local orig_step     = mr.get_step()
  local orig_bw       = mr.get_bw()
  local orig_bfo      = mr.get_bfo()
  local orig_mute     = mr.get_mute()
  local orig_agc      = mr.get_agc()
  local orig_avc      = mr.get_avc()
  local orig_softmute = mr.get_softmute()
  local orig_deemph   = mr.get_deemph()
  local orig_stereo   = mr.get_stereo()
  local orig_bright   = mr.get_brightness()
  local orig_theme    = mr.get_theme()

  -- 16 constants
  local consts = {
    "COLOR_BG", "COLOR_CARD", "COLOR_CHIP", "COLOR_TEXT", "COLOR_TEXT2",
    "COLOR_TEXT3", "COLOR_ACCENT", "COLOR_LINE", "COLOR_TRACK", "COLOR_GREEN",
    "COLOR_ORANGE", "COLOR_RED", "COLOR_WHITE", "COLOR_BLACK",
    "SCREEN_W", "SCREEN_H",
  }
  local c_ok = 0
  for i = 1, #consts do
    if type(mr[consts[i]]) == "number" then c_ok = c_ok + 1 end
  end
  add("constants x16", c_ok == #consts and "PASS" or "FAIL",
      c_ok .. "/" .. #consts .. " " .. mr.SCREEN_W .. "x" .. mr.SCREEN_H)

  -- === GETTERS ===
  check_fn("get_freq",       function() return "PASS", mr.get_freq() .. " Hz" end)
  check_fn("get_band",       function() local i, nm = mr.get_band(); return "PASS", i .. " " .. tostring(nm) end)
  check_fn("get_band_name",  function() return "PASS", mr.get_band_name() end)
  check_fn("get_mode",       function() local i, nm = mr.get_mode(); return "PASS", i .. " " .. tostring(nm) end)
  check_fn("get_vol",        function() return "PASS", mr.get_vol() .. "/63" end)
  check_fn("get_rssi",       function() return "PASS", mr.get_rssi() .. " dBuV" end)
  check_fn("get_snr",        function() return "PASS", mr.get_snr() .. " dB" end)
  check_fn("get_step",       function() return "PASS", mr.get_step() .. " Hz" end)
  check_fn("get_bw",         function() return "PASS", "idx=" .. tostring(mr.get_bw()) end)
  check_fn("get_bfo",        function() return "PASS", mr.get_bfo() .. " Hz" end)
  check_fn("get_mute",       function() return "PASS", tostring(mr.get_mute()) end)
  check_fn("get_agc",        function() return "PASS", "idx=" .. tostring(mr.get_agc()) end)
  check_fn("get_avc",        function() return "PASS", tostring(mr.get_avc()) end)
  check_fn("get_softmute",   function() return "PASS", tostring(mr.get_softmute()) end)
  check_fn("get_deemph",     function() return "PASS", tostring(mr.get_deemph()) end)
  check_fn("get_stereo",     function() return "PASS", tostring(mr.get_stereo()) end)
  check_fn("get_rds", function()
    local ps, rt = mr.get_rds()
    if ps == nil then return "PASS", "none" end
    return "PASS", tostring(ps) .. " " .. tostring(rt or "")
  end)
  check_fn("get_batt", function()
    local mv, pct = mr.get_batt()
    if mv == nil then return "PASS", "no batt" end
    return "PASS", mv .. "mV " .. tostring(pct) .. "%"
  end)
  check_fn("preset_count", function()
    local tot, used = mr.preset_count()
    return "PASS", tostring(used) .. "/" .. tostring(tot)
  end)
  check_fn("preset_get(1)", function()
    local p = mr.preset_get(1)
    if p == nil then return "PASS", "empty #1" end
    return "PASS", tostring(p.hz) .. " " .. tostring(p.name or "")
  end)
  check_fn("get_brightness", function() return "PASS", orig_bright .. "%" end)
  check_fn("get_theme",      function() return "PASS", "idx=" .. tostring(orig_theme) end)
  check_fn("wifi_status", function()
    local ws = mr.wifi_status()
    return "PASS", tostring(ws.mode) .. " " .. tostring(ws.ip or "")
  end)
  check_fn("audio_active",   function() return "PASS", tostring(mr.audio_active()) end)
  check_fn("millis+sleep", function()
    local t1 = mr.millis(); mr.sleep(10); local t2 = mr.millis()
    return (t2 >= t1) and "PASS" or "FAIL", "dt=" .. (t2 - t1) .. "ms"
  end)
  check_fn("rgb", function()
    local c = mr.rgb(255, 255, 255)
    return (c == 65535) and "PASS" or "FAIL", tostring(c)
  end)
  check_fn("log", function() mr.log("fox_api_test full run"); return "PASS", "ok" end)
  check_fn("toast", function() mr.toast("API Test OK"); return "PASS", "shown" end)

  -- === LIVE SETTERS (WITH RESTORE!) ===
  check_fn("set_freq", function()
    local r = mr.set_freq(orig_freq)
    return (r == orig_freq) and "PASS" or "FAIL", tostring(r) .. " Hz"
  end)
  check_fn("set_band", function()
    local i, nm = mr.set_band(orig_band)
    mr.set_freq(orig_freq)
    return (i == orig_band) and "PASS" or "FAIL", i .. " " .. tostring(nm)
  end)
  check_fn("set_mode", function()
    local i, nm = mr.set_mode(orig_mode_s)
    mr.set_freq(orig_freq)
    return "PASS", i .. " " .. tostring(nm)
  end)
  check_fn("set_vol", function()
    local r = mr.set_vol(orig_vol)
    return (r == orig_vol) and "PASS" or "FAIL", tostring(r) .. "/63"
  end)
  check_fn("set_step", function()
    local r = mr.set_step(orig_step)
    return "PASS", tostring(r) .. " Hz"
  end)
  check_fn("set_bw", function()
    local r = mr.set_bw(orig_bw)
    return (r == orig_bw) and "PASS" or "FAIL", "idx=" .. tostring(r)
  end)
  check_fn("set_bfo", function()
    local r = mr.set_bfo(orig_bfo)
    return (r == orig_bfo) and "PASS" or "FAIL", tostring(r) .. " Hz"
  end)
  check_fn("set_mute", function()
    mr.set_mute(not orig_mute)
    mr.sleep(25)
    local r = mr.set_mute(orig_mute)
    return "PASS", "rt->" .. tostring(r)
  end)
  check_fn("set_agc", function()
    local r = mr.set_agc(orig_agc)
    return "PASS", "idx=" .. tostring(r)
  end)
  check_fn("set_avc", function()
    local r = mr.set_avc(orig_avc)
    return "PASS", tostring(r)
  end)
  check_fn("set_softmute", function()
    local r = mr.set_softmute(orig_softmute)
    return "PASS", tostring(r)
  end)
  check_fn("set_deemph", function()
    local r = mr.set_deemph(orig_deemph)
    return "PASS", tostring(r)
  end)
  check_fn("set_stereo", function()
    local r = mr.set_stereo(orig_stereo)
    return "PASS", tostring(r)
  end)
  check_fn("set_theme", function()
    local r = mr.set_theme(orig_theme)
    return "PASS", "idx=" .. tostring(r)
  end)
  check_fn("preset_recall", function()
    local p = mr.preset_get(1)
    if p == nil then return "SKIP", "slot #1 empty" end
    local hz = mr.preset_recall(1)
    mr.set_band(orig_band)
    mr.set_mode(orig_mode_s)
    mr.set_freq(orig_freq)
    return (hz ~= nil) and "PASS" or "FAIL", tostring(hz) .. "->restored"
  end)
  check_fn("audio_stop", function()
    mr.audio_stop()
    return "PASS", "stopped"
  end)
  check_fn("audio_volume", function()
    local r = mr.audio_volume(50)
    return "PASS", "ret=" .. tostring(r)
  end)
  check_fn("wifi_on", function()
    local ok, err = mr.wifi_on()
    if ok == nil then return "DENY", tostring(err) end
    return "PASS", tostring(ok)
  end)

  -- === DRAW PRIMITIVES (all called live) ===
  check_fn("clear/rect/text", function()
    mr.clear(BG); mr.rect(0, 0, 12, 12, CARD, 3); mr.text(2, 2, "A", TEXT, 8, CARD)
    return "PASS", "ok + bg arg"
  end)
  check_fn("line/pixel", function()
    mr.line(0, 0, 10, 10, LINE); mr.pixel(5, 5, FOX)
    return "PASS", "ok"
  end)
  check_fn("circle/fill_c", function()
    mr.circle(16, 16, 4, BLUE); mr.fill_circle(28, 16, 3, CLOVER)
    return "PASS", "ok"
  end)
  check_fn("flush", function() mr.flush(); return "PASS", "ok" end)

  -- === FLASH FS (read + expected read-only denials) ===
  check_fn("fs_list", function()
    local lst = mr.fs_list("/flash/addons")
    return (type(lst) == "table") and "PASS" or "FAIL",
           (type(lst) == "table") and (#lst .. " items") or tostring(lst)
  end)
  check_fn("fs_size", function()
    local lst = mr.fs_list("/flash/addons")
    if type(lst) == "table" and #lst > 0 then
      return "PASS", lst[1].name .. "=" .. tostring(mr.fs_size("/flash/addons/" .. lst[1].name))
    end
    return "PASS", "dir empty"
  end)
  check_fn("fs_read", function()
    local lst = mr.fs_list("/flash/addons")
    if type(lst) == "table" and #lst > 0 and not lst[1].dir then
      local body = mr.fs_read("/flash/addons/" .. lst[1].name)
      return (type(body) == "string") and "PASS" or "FAIL",
             (type(body) == "string") and (#body .. " B") or "nil"
    end
    return "PASS", "no file"
  end)
  check_denied("fs_write",   function() return mr.fs_write("/flash/addons/_t", "1") end)
  check_denied("fs_append",  function() return mr.fs_append("/flash/addons/_t", "1") end)
  check_denied("fs_remove",  function() return mr.fs_remove("/flash/addons/_t") end)
  check_denied("fs_mkdir",   function() return mr.fs_mkdir("/flash/addons/_d") end)

  -- === ROOT-GATED CHECKS (called live, expect DENY unless Root) ===
  check_denied("set_brightness", function() return mr.set_brightness(orig_bright) end)
  check_denied("si_get_prop",    function() return mr.si_get_prop(0x0001) end)
  check_denied("si_set_prop",    function() return mr.si_set_prop(0x0001, 0) end)
  check_denied("gpio_mode",      function() return mr.gpio_mode(1, "in") end)
  check_denied("gpio_read",      function() return mr.gpio_read(1) end)
  check_denied("gpio_write",     function() return mr.gpio_write(1, 0) end)
  check_denied("i2c_read",       function() return mr.i2c_read(0x11, 1) end)
  check_denied("i2c_write",      function() return mr.i2c_write(0x11, 0) end)

  -- === CLICK-TRIGGERED LIVE TESTS ===
  if not active_ran then
    add("http_get live", "SKIP", "click to run")
    add("seek live",     "SKIP", "click to run")
  end

  -- === GENUINELY UNSAFE / BLOCKING / EXIT ===
  check_skip("power_off",     "shuts down")
  check_skip("exit",          "ends script")
  check_skip("save_settings", "writes NVS")
  check_skip("preset_save",   "overwrites #")
  check_skip("wifi_off",      "drops Wi-Fi")
  check_skip("scan_ats",      "FM full scan")
  check_skip("i2s_setup",     "needs pins")
  check_skip("audio_play",    "needs file")
  check_skip("input_text",    "blocks kbd")
  add("poll_input", "PASS", "active loop")
end

local function run_active_tests()
  active_ran = true
  draw_busy("Running http_get & seek...")

  -- Save original freq to restore after seek
  local orig_band = mr.get_band()
  local _, orig_mode_s = mr.get_mode()
  local orig_freq = mr.get_freq()

  -- Live HTTP GET
  local ws = mr.wifi_status()
  local body, code, err = mr.http_get(
    "https://services.swpc.noaa.gov/products/noaa-scales.json", 2048)
  if body and code == 200 then
    add("http_get live", "PASS", code .. " " .. #body .. "B " .. tostring(ws.mode))
  else
    add("http_get live", "FAIL", tostring(code) .. " " .. tostring(err))
  end

  -- Live seek(true) + restore back
  local ok_s, s_res, s_err = pcall(function() return mr.seek(true) end)
  mr.sleep(150)
  mr.set_band(orig_band)
  mr.set_mode(orig_mode_s)
  mr.set_freq(orig_freq)
  if not ok_s then
    add("seek live", "FAIL", tostring(s_res))
  elseif s_res == nil then
    add("seek live", "DENY", tostring(s_err))
  else
    add("seek live", "PASS", tostring(s_res) .. "->back")
  end

  local total_pages = math.max(1, math.ceil(#results / PER_PAGE))
  page = total_pages - 1
end

local function badge_color(st)
  if st == "PASS" then return CLOVER end
  if st == "DENY" then return WARN end
  if st == "FAIL" then return BAD end
  return MUTED
end

local function draw()
  local total_pages = math.max(1, math.ceil(#results / PER_PAGE))
  if page < 0 then page = 0 end
  if page >= total_pages then page = total_pages - 1 end

  mr.clear(BG)

  mr.text(8, 5, "FULL TEST", FOX, 15, BG)
  local sum = "P:" .. counts.PASS .. " D:" .. counts.DENY
           .. " F:" .. counts.FAIL .. " S:" .. counts.SKIP
  mr.text(98, 8, sum, counts.FAIL > 0 and BAD or CLOVER, 8, BG)
  mr.text(274, 8, (page + 1) .. "/" .. total_pages, MUTED, 8, BG)
  mr.line(0, 22, 319, 22, LINE)

  local start_i = page * PER_PAGE + 1
  for row = 0, PER_PAGE - 1 do
    local item = results[start_i + row]
    if not item then break end
    local y = 26 + row * 18
    mr.rect(6, y, 308, 16, CARD, 3)
    mr.text(12, y + 4, clip(item.name, 14), TEXT, 8, CARD)
    local bc = badge_color(item.status)
    mr.rect(108, y + 2, 32, 12, BG, 2)
    mr.text(112, y + 4, item.status, bc, 8, BG)
    mr.text(146, y + 4, item.detail, MUTED, 8, CARD)
  end

  mr.line(0, 154, 319, 154, LINE)
  local hint = active_ran and "turn: page  click: re-run net+seek  hold: exit"
                          or  "turn: page  click: net+seek test  hold: exit"
  mr.text(10, 158, hint, MUTED, 8, BG)
  mr.flush()
end

run_all_tests()
draw()

while true do
  local ev = mr.poll_input()
  if ev == "left" then
    page = page - 1
    draw()
  elseif ev == "right" then
    page = page + 1
    draw()
  elseif ev == "click" then
    run_active_tests()
    draw()
  elseif ev == "long" then
    break
  end
  mr.sleep(25)
end
