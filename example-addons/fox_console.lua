-- @type app
-- @name Fox Console
-- Renewed FoxClover multi-screen radio console (upgraded from cusedo.lua).
-- Fixes:
--   1. Safe pcall() band cycling (prevents E_ARG crash on mr.set_band)
--   2. String-based mr.set_mode("FM"|"AM"|"LSB"|"USB") (avoids index mismatch)
--   3. Background-matched mr.text(..., bg) everywhere (zero black boxes)
--   4. Proper TINY(8px) / SMALL(15px) layout spacing + real-time mr.read_rsq()
--   5. Live clock from mr.get_time() + FoxClover dark theme palette
-- Controls: Turn dial = move/adjust | Click = select/toggle/back | Long = exit

local W, H = 320, 170
local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(20, 32, 48)
local CHIP   = mr.rgb(28, 44, 66)
local LINE   = mr.rgb(36, 51, 71)
local TRACK  = mr.rgb(14, 22, 34)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local SKY    = mr.rgb(95, 178, 245)
local GOLD   = mr.rgb(255, 214, 102)
local CORAL  = mr.rgb(244, 102, 102)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local WHITE  = mr.rgb(255, 255, 255)

local PAD, HDR_H, FTR_H = 8, 22, 16
local MODES = { "FM", "AM", "LSB", "USB" }

local function clamp(v, lo, hi)
  if v < lo then return lo end
  if v > hi then return hi end
  return v
end

local function fmt_hz_short(hz)
  hz = hz or 0
  if hz >= 1e6 then return string.format("%.2f", hz / 1e6)
  elseif hz >= 1e3 then return string.format("%.0f", hz / 1e3) end
  return tostring(hz)
end

local function unit_for(hz)
  return ((hz or 0) >= 1e6) and "MHz" or "kHz"
end

local function fmt_hz(hz)
  return fmt_hz_short(hz) .. " " .. unit_for(hz)
end

local function bar(x, y, w, h, pct, col)
  pct = clamp(pct or 0, 0, 1)
  mr.rect(x, y, w, h, TRACK, h // 2)
  local fw = math.floor(w * pct + 0.5)
  if fw >= 3 then mr.rect(x, y, fw, h, col, h // 2) end
end

local function get_clock_str()
  if type(mr.get_time) == "function" then
    local t = mr.get_time()
    if t and t.set then
      return string.format("%02d:%02d", t.hour, t.min)
    end
  end
  return ""
end

local function read_signal()
  if type(mr.read_rsq) == "function" then
    local ok, r = pcall(mr.read_rsq)
    if ok and r then
      return r.rssi or 0, r.snr or 0
    end
  end
  return mr.get_rssi() or 0, mr.get_snr() or 0
end

local function mode_index_by_name(name)
  for i, m in ipairs(MODES) do
    if m == name then return i end
  end
  return 1
end

local function safe_set_band(idx)
  return pcall(mr.set_band, idx)
end

-- === Icons ===
local function ic_radio(cx, cy, col, bg)
  mr.rect(cx - 14, cy - 7, 28, 14, col, 3)
  mr.rect(cx - 12, cy - 5, 24, 10, bg, 2)
  mr.fill_circle(cx - 5, cy, 3, col)
  mr.line(cx + 3, cy - 2, cx + 9, cy - 2, col)
  mr.line(cx + 3, cy + 2, cx + 9, cy + 2, col)
end

local function ic_audio(cx, cy, col)
  mr.rect(cx - 10, cy - 4, 4, 8, col, 1)
  mr.rect(cx - 6, cy - 7, 4, 14, col, 1)
  mr.circle(cx + 3, cy, 3, col)
  mr.circle(cx + 3, cy, 6, col)
end

local function ic_signal(cx, cy, col)
  local hs = { 6, 11, 16 }
  for i = 1, 3 do
    mr.rect(cx - 10 + (i - 1) * 7, cy + 8 - hs[i], 5, hs[i], col, 1)
  end
end

local function ic_star(cx, cy, col)
  local p = {{0,-8},{2,-3},{8,-3},{3,1},{5,7},{0,4},{-5,7},{-3,1},{-8,-3},{-2,-3}}
  for i = 1, #p do
    local n = (i % #p) + 1
    mr.line(cx + p[i][1], cy + p[i][2], cx + p[n][1], cy + p[n][2], col)
  end
end

local function ic_sys(cx, cy, col)
  mr.rect(cx - 9, cy - 7, 18, 14, col, 2)
  mr.line(cx - 5, cy - 2, cx + 5, cy - 2, CARD)
  mr.line(cx - 5, cy + 2, cx + 2, cy + 2, CARD)
end

local function ic_about(cx, cy, col)
  mr.circle(cx, cy, 8, col)
  mr.fill_circle(cx, cy - 4, 1, col)
  mr.line(cx, cy - 1, cx, cy + 4, col)
end

local ICONS = {
  tuner   = ic_radio,
  audio   = ic_audio,
  signal  = ic_signal,
  presets = ic_star,
  info    = ic_sys,
  about   = ic_about,
}

local TILES = {
  { id = "tuner",   name = "TUNER",   col = FOX    },
  { id = "audio",   name = "AUDIO",   col = CLOVER },
  { id = "signal",  name = "SIGNAL",  col = SKY    },
  { id = "presets", name = "PRESETS", col = GOLD   },
  { id = "info",    name = "SYSTEM",  col = CLOVER },
  { id = "about",   name = "ABOUT",   col = FOX    },
}

local state = {
  screen     = "home",
  tile       = 1,
  band_count = 1,
  tuner      = { sel = 1, adjust = false },
  audio      = { sel = 1, adjust = false },
  presets    = { sel = 1, adjust = false },
  signal     = { peak_r = 0, peak_s = 0 },
}

-- === Header / Footer (exact TINY 8px alignment) ===
local function draw_header(title, right)
  mr.rect(0, 0, W, HDR_H, CARD, 0)
  mr.text(PAD, 6, title, FOX, 8, CARD)
  local rtxt = right or get_clock_str()
  if rtxt ~= "" then
    local rx = W - PAD - (#rtxt * 6)
    mr.text(math.max(150, rx), 6, rtxt, CLOVER, 8, CARD)
  end
  mr.line(0, HDR_H, W - 1, HDR_H, LINE)
end

local function draw_footer(hint)
  local y = H - FTR_H
  mr.rect(0, y, W, FTR_H, CARD, 0)
  mr.line(0, y, W - 1, y, LINE)
  mr.text(PAD, y + 4, hint, MUTED, 8, CARD)
end

-- === Home Grid ===
local function draw_home()
  local hz = mr.get_freq() or 0
  mr.clear(BG)
  draw_header("FOX CONSOLE", fmt_hz(hz))

  local cols, rows = 3, 2
  local gy = HDR_H + 8
  local gw = W - PAD * 2
  local gh = H - HDR_H - FTR_H - 16
  local tw = (gw - (cols - 1) * 6) // cols
  local th = (gh - (rows - 1) * 6) // rows

  for i, t in ipairs(TILES) do
    local col = (i - 1) % cols
    local row = (i - 1) // cols
    local x = PAD + col * (tw + 6)
    local y = gy + row * (th + 6)
    local sel = (i == state.tile)
    local cbg = sel and CHIP or CARD

    if sel then
      mr.rect(x - 2, y - 2, tw + 4, th + 4, CLOVER, 8)
    end
    mr.rect(x, y, tw, th, cbg, 6)
    ICONS[t.id](x + tw // 2, y + th // 2 - 7, sel and t.col or MUTED, cbg)
    local lx = x + (tw - (#t.name * 6)) // 2
    mr.text(lx, y + th - 14, t.name, sel and TEXT or MUTED, 8, cbg)
  end

  draw_footer("turn: select   click: open   hold: exit")
end

-- === Shared List Screen ===
local function draw_list(title, rows, st)
  mr.clear(BG)
  local hz = mr.get_freq() or 0
  draw_header(title, fmt_hz(hz))

  local top = HDR_H + 5
  local row_h = 20
  local max_vis = (H - HDR_H - FTR_H - 10) // row_h
  local scroll = 0
  if st.sel > max_vis then scroll = st.sel - max_vis end
  local blink = ((mr.millis() // 380) % 2) == 0

  for i = 1, max_vis do
    local ri = i + scroll
    if ri > #rows then break end
    local r = rows[ri]
    local y = top + (i - 1) * row_h
    local sel = (ri == st.sel)
    local bg = sel and (st.adjust and CHIP or CARD) or BG

    if sel then
      mr.rect(PAD, y, W - PAD * 2, row_h - 2, bg, 4)
      if (not st.adjust) or blink then
        mr.rect(PAD, y, 3, row_h - 2, CLOVER, 1)
      end
    end

    mr.text(PAD + 9, y + 5, r.label, sel and TEXT or MUTED, 8, bg)

    if r.value and r.value ~= "" then
      local v = tostring(r.value)
      local vw = #v * 6
      local vx = W - PAD - 8 - vw
      local vc = sel and (st.adjust and GOLD or CLOVER) or MUTED
      mr.text(math.max(120, vx), y + 5, v, vc, 8, bg)
      if sel and st.adjust and r.type ~= "action" and r.type ~= "toggle" then
        mr.text(math.max(106, vx - 10), y + 5, "<", FOX, 8, bg)
        mr.text(W - PAD - 4, y + 5, ">", FOX, 8, bg)
      end
    end
  end

  if st.adjust then
    draw_footer("turn: change   click: done   hold: exit")
  else
    draw_footer("turn: move   click: edit/run   hold: exit")
  end
end

local function list_input(ev, rows, st)
  if not ev or not rows then return end
  local dir = (ev == "left") and -1 or ((ev == "right") and 1 or 0)
  if dir ~= 0 then
    if st.adjust then
      local r = rows[st.sel]
      if r and r.on_change then r.on_change(dir) end
    else
      st.sel = clamp(st.sel + dir, 1, #rows)
    end
  elseif ev == "click" then
    local r = rows[st.sel]
    if not r then return end
    if r.type == "action" then
      st.adjust = false
      if r.on_action then r.on_action() end
    elseif r.type == "toggle" then
      if r.on_toggle then r.on_toggle() end
    else
      st.adjust = not st.adjust
    end
  end
end

local function back_row()
  return {
    label = "< BACK",
    value = "",
    type = "action",
    on_action = function() state.screen = "home" end,
  }
end

local function tuner_rows()
  local hz = mr.get_freq() or 0
  local bi, bn = mr.get_band()
  local _, mb = mr.get_mode()
  return {
    {
      label = "FREQ",
      value = fmt_hz(hz),
      type = "value",
      on_change = function(dir)
        local step = mr.get_step()
        if not step or step <= 0 then step = 1000 end
        pcall(mr.set_freq, (mr.get_freq() or 0) + dir * step)
      end,
    },
    {
      label = "BAND",
      value = bn or ("#" .. tostring(bi or 0)),
      type = "cycle",
      on_change = function(dir)
        local cur = mr.get_band() or 0
        if not safe_set_band(cur + dir) then
          if dir > 0 then
            safe_set_band(0)
          else
            local i = 0
            while i < 40 and safe_set_band(i + 1) do i = i + 1 end
          end
        end
      end,
    },
    {
      label = "MODE",
      value = mb or "FM",
      type = "cycle",
      on_change = function(dir)
        local _, cur_name = mr.get_mode()
        local idx = ((mode_index_by_name(cur_name) - 1 + dir) % #MODES) + 1
        pcall(mr.set_mode, MODES[idx])
      end,
    },
    {
      label = "SEEK UP",
      value = "RUN",
      type = "action",
      on_action = function()
        local h = mr.seek(true)
        if h then mr.toast("seek: " .. fmt_hz(h)) end
      end,
    },
    {
      label = "SEEK DOWN",
      value = "RUN",
      type = "action",
      on_action = function()
        local h = mr.seek(false)
        if h then mr.toast("seek: " .. fmt_hz(h)) end
      end,
    },
    back_row(),
  }
end

local function audio_rows()
  local agc = mr.get_agc() or -1
  return {
    {
      label = "VOLUME",
      value = tostring(mr.get_vol() or 0),
      type = "value",
      on_change = function(dir)
        pcall(mr.set_vol, clamp((mr.get_vol() or 0) + dir, 0, 63))
      end,
    },
    {
      label = "MUTE",
      value = mr.get_mute() and "ON" or "OFF",
      type = "toggle",
      on_toggle = function() pcall(mr.set_mute, not mr.get_mute()) end,
    },
    {
      label = "STEREO",
      value = mr.get_stereo() and "STEREO" or "MONO",
      type = "toggle",
      on_toggle = function() pcall(mr.set_stereo, not mr.get_stereo()) end,
    },
    {
      label = "AGC",
      value = (agc == -1) and "AUTO" or tostring(agc),
      type = "cycle",
      on_change = function(dir)
        local cur = mr.get_agc() or -1
        if cur == -1 then
          cur = (dir > 0) and 0 or 26
        else
          cur = cur + dir
          if cur > 26 or cur < 0 then cur = -1 end
        end
        pcall(mr.set_agc, cur)
      end,
    },
    back_row(),
  }
end

local function presets_rows()
  local total = mr.preset_count() or 0
  local rows = {}
  for i = 1, total do
    local idx = i
    local p = mr.preset_get(i)
    if p then
      rows[#rows + 1] = {
        label = string.format("P%02d", idx),
        value = fmt_hz_short(p.hz) .. " " .. (p.name or ""),
        type = "action",
        on_action = function()
          mr.preset_recall(idx)
          mr.toast("P" .. idx .. " recalled")
          state.screen = "home"
        end,
      }
    else
      rows[#rows + 1] = {
        label = string.format("P%02d", idx),
        value = "EMPTY (save)",
        type = "action",
        on_action = function()
          mr.preset_save(idx, "P" .. idx)
          mr.toast("P" .. idx .. " saved")
        end,
      }
    end
  end
  rows[#rows + 1] = back_row()
  return rows
end

-- === Live Signal Meter ===
local function draw_signal()
  mr.clear(BG)
  local hz = mr.get_freq() or 0
  draw_header("LIVE SIGNAL", fmt_hz(hz))

  local rssi, snr = read_signal()
  state.signal.peak_r = math.max(rssi, state.signal.peak_r - 0.6)
  state.signal.peak_s = math.max(snr, state.signal.peak_s - 0.4)

  local rp = clamp(rssi / 60, 0, 1)
  local sp = clamp(snr / 30, 0, 1)
  local rcol = (rp < 0.33) and CORAL or ((rp < 0.66) and GOLD or CLOVER)

  mr.rect(PAD, 30, W - PAD * 2, 42, CARD, 6)
  mr.text(16, 36, "RSSI", MUTED, 8, CARD)
  mr.text(242, 36, string.format("%2d dBuV", rssi), rcol, 8, CARD)
  bar(16, 50, W - 32, 12, rp, rcol)
  local px = 16 + math.floor((W - 32) * clamp(state.signal.peak_r / 60, 0, 1))
  mr.rect(px - 1, 50, 2, 12, WHITE, 0)

  mr.rect(PAD, 78, W - PAD * 2, 42, CARD, 6)
  mr.text(16, 84, "SNR", MUTED, 8, CARD)
  mr.text(254, 84, string.format("%2d dB", snr), FOX, 8, CARD)
  bar(16, 98, W - 32, 12, sp, FOX)
  local sx = 16 + math.floor((W - 32) * clamp(state.signal.peak_s / 30, 0, 1))
  mr.rect(sx - 1, 98, 2, 12, WHITE, 0)

  local st_on = mr.get_stereo()
  mr.text(PAD + 2, 130, st_on and "STEREO" or "MONO", st_on and CLOVER or MUTED, 8, BG)
  local ps = mr.get_rds()
  if ps and ps ~= "" then
    mr.text(80, 130, "RDS: " .. ps, SKY, 8, BG)
  end

  draw_footer("click: back   hold: exit")
end

-- === System Info ===
local function draw_info()
  mr.clear(BG)
  draw_header("SYSTEM")

  local mv, pct = mr.get_batt()
  local _, bn = mr.get_band()
  local _, mb = mr.get_mode()
  local items = {
    { "BATTERY", mv and string.format("%d mV (%d%%)", mv, pct or 0) or "--" },
    { "BAND",    bn or "--" },
    { "MODE",    mb or "--" },
    { "VOLUME",  tostring(mr.get_vol() or 0) },
    { "BRIGHT",  tostring(mr.get_brightness() or 0) .. "%" },
    { "THEME",   tostring(mr.get_theme() or 0) },
  }

  local y = HDR_H + 8
  for _, it in ipairs(items) do
    mr.rect(PAD, y, W - PAD * 2, 18, CARD, 4)
    mr.text(16, y + 5, it[1], MUTED, 8, CARD)
    local vw = #it[2] * 6
    mr.text(W - PAD - 8 - vw, y + 5, it[2], TEXT, 8, CARD)
    y = y + 20
  end

  draw_footer("click: back   hold: exit")
end

-- === About ===
local function draw_about()
  mr.clear(BG)
  draw_header("ABOUT")

  local cx = W // 2
  mr.fill_circle(cx, 54, 18, FOX)
  ic_radio(cx, 54, BG, FOX)
  mr.text(114, 80, "Fox", FOX, 15, BG)
  mr.text(150, 80, "Console", CLOVER, 15, BG)
  mr.rect(44, 104, 232, 34, CARD, 6)
  mr.text(72, 112, "Upgraded from cusedo.lua", TEXT, 8, CARD)
  mr.text(64, 124, "Safe band / mode / live RSQ", CLOVER, 8, CARD)

  draw_footer("click: back   hold: exit")
end

-- === Splash ===
local function splash()
  mr.clear(BG)
  local cx = W // 2
  mr.fill_circle(cx, 66, 24, FOX)
  ic_radio(cx, 66, BG, FOX)
  mr.text(106, 102, "Fox", FOX, 15, BG)
  mr.text(142, 102, "Console", CLOVER, 15, BG)
  mr.flush()
  mr.sleep(450)
end

local function home_input(ev)
  if ev == "left" then
    state.tile = ((state.tile - 2) % #TILES) + 1
  elseif ev == "right" then
    state.tile = (state.tile % #TILES) + 1
  elseif ev == "click" then
    local id = TILES[state.tile].id
    state.screen = id
    local s = state[id]
    if s then
      if s.sel then s.sel = 1 end
      if s.adjust ~= nil then s.adjust = false end
    end
  end
end

-- Run directly (works whether loader calls main() or executes top-level)
function main()
  splash()

  while true do
    local s = state.screen
    local rows = nil

    if s == "home" then
      draw_home()
    elseif s == "tuner" then
      rows = tuner_rows(); draw_list("TUNER", rows, state.tuner)
    elseif s == "audio" then
      rows = audio_rows(); draw_list("AUDIO", rows, state.audio)
    elseif s == "presets" then
      rows = presets_rows(); draw_list("PRESETS", rows, state.presets)
    elseif s == "signal" then
      draw_signal()
    elseif s == "info" then
      draw_info()
    elseif s == "about" then
      draw_about()
    end
    mr.flush()

    local ev = mr.poll_input()
    if ev == "long" then
      return
    elseif s == "home" then
      home_input(ev)
    elseif s == "tuner" then
      list_input(ev, rows, state.tuner)
    elseif s == "audio" then
      list_input(ev, rows, state.audio)
    elseif s == "presets" then
      list_input(ev, rows, state.presets)
    elseif s == "signal" or s == "info" or s == "about" then
      if ev == "click" then state.screen = "home" end
    end

    mr.sleep(70)
  end
end
