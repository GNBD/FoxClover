-- FoxClover Infinite Loop Band Scanner v2 (fox_loop_scan.lua)
-- Requires FoxClover 2.2.1+ (uses mr.read_rsq(), mr.get_eibi(), mr.text(..., bg)).
-- Sweeps EVERY channel on FM in exact 0.1 MHz steps (e.g. 87.5 -> 108.0 MHz),
-- grouping into 41 crisp peak bars while keeping each bar's BEST exact 0.1 MHz
-- frequency! When paused, dial steps cleanly by +/- 0.1 MHz (5/9 kHz on SW/AM).
-- Strictly under FoxClover's DISPLAY_CMD_MAX=192 queue (zero drops / zero tearing).
--
-- Controls:
--   Turn dial (while looping) : Move gold cursor across spectrum peaks
--   Turn dial (while stopped) : Fine-tune +/- 0.1 MHz (FM) live with audio!
--   Click                     : Stop & tune to exact channel / Resume loop
--   Long press                : Exit (restores freq & mute if still looping)

local W, H = 320, 170

-- High-contrast FoxClover dark palette
local BG     = mr.rgb(10, 16, 26)
local CARD   = mr.rgb(19, 31, 48)
local CARD2  = mr.rgb(13, 21, 33)
local LINE   = mr.rgb(42, 60, 84)
local GRID   = mr.rgb(26, 40, 60)
local FOX    = mr.rgb(192, 178, 248)
local CLOVER = mr.rgb(106, 216, 120)
local TEXT   = mr.rgb(242, 248, 255)
local MUTED  = mr.rgb(142, 164, 192)
local GOLD   = mr.rgb(255, 212, 82)

-- Precomputed 32-level heat palette
local HEAT = {}
do
  local stops = {
    { 0.00,  14,  24,  40 },
    { 0.25,  24,  76, 118 },
    { 0.50,  42, 158, 146 },
    { 0.72, 106, 216, 120 },
    { 0.88, 255, 212,  82 },
    { 1.00, 255, 250, 232 },
  }
  for i = 0, 31 do
    local t = i / 31
    local a, b = stops[1], stops[#stops]
    for s = 1, #stops - 1 do
      if t >= stops[s][1] and t <= stops[s + 1][1] then
        a, b = stops[s], stops[s + 1]
        break
      end
    end
    local f = (b[1] > a[1]) and ((t - a[1]) / (b[1] - a[1])) or 0
    HEAT[i + 1] = mr.rgb(
      math.floor(a[2] + (b[2] - a[2]) * f),
      math.floor(a[3] + (b[3] - a[3]) * f),
      math.floor(a[4] + (b[4] - a[4]) * f)
    )
  end
end

local function clamp(v, lo, hi)
  if v < lo then return lo end
  if v > hi then return hi end
  return v
end

local function heat_col(norm)
  return HEAT[math.floor(clamp(norm, 0, 1) * 31) + 1]
end

-- Chart geometry (41 crisp bars * 7px = 287px centered in 320px)
local BINS   = 41
local X0     = 16
local BW     = 7
local TOP    = 58
local CH     = 62
local BOT    = TOP + CH
local HEAT_Y = 136
local HEAT_H = 12

local orig_freq = mr.get_freq()
local orig_mute = mr.get_mute()
local band_name = mr.get_band_name()
local _, mode_s = mr.get_mode()
local lo_hz, hi_hz = orig_freq, orig_freq
local step_hz = 100000

local function snap_hz(hz)
  local s = math.floor((hz + step_hz // 2) / step_hz) * step_hz
  return clamp(s, lo_hz, hi_hz)
end

local function fmt_hz_big(hz)
  if mode_s == "FM" then
    local tenth = (hz + 50000) // 100000
    return string.format("%d.%d", tenth // 10, tenth % 10), "MHz"
  end
  return string.format("%d", (hz + 500) // 1000), "kHz"
end

local function fmt_hz_short(hz)
  if mode_s == "FM" then
    local tenth = (hz + 50000) // 100000
    return string.format("%d.%d", tenth // 10, tenth % 10)
  end
  return string.format("%dk", (hz + 500) // 1000)
end

local function detect_range()
  band_name = mr.get_band_name()
  local _, m = mr.get_mode()
  mode_s = m
  local cur = mr.get_freq()
  local saved_m = mr.get_mute()
  mr.set_mute(true)
  local lo = mr.set_freq(0)
  local hi = mr.set_freq(200000000)
  mr.set_freq(cur)
  mr.set_mute(saved_m)
  if lo and hi and hi > lo then
    lo_hz, hi_hz = lo, hi
  end
  if mode_s == "FM" then
    step_hz = 100000 -- exact 0.1 MHz!
    -- Align range cleanly to 0.1 MHz grid
    lo_hz = ((lo_hz + 99999) // 100000) * 100000
    hi_hz = (hi_hz // 100000) * 100000
  elseif band_name == "MW" or band_name == "AM" then
    step_hz = 9000
  elseif band_name == "LW" then
    step_hz = 9000
  else
    step_hz = 5000
  end
  if hi_hz < lo_hz then hi_hz = lo_hz end
end

detect_range()

-- Channel sweep list (FM: exact every 0.1 MHz; wide SW: capped to <= 206 clean steps)
local total_ch = math.floor((hi_hz - lo_hz) / step_hz) + 1
local sweep_step = step_hz
if total_ch > 206 then
  local mult = math.ceil(total_ch / 206)
  sweep_step = step_hz * mult
  total_ch = math.floor((hi_hz - lo_hz) / sweep_step) + 1
end

local function ch_to_hz(idx)
  return clamp(lo_hz + (idx - 1) * sweep_step, lo_hz, hi_hz)
end

local function hz_to_bin(hz)
  if hi_hz <= lo_hz then return 1 end
  local b = math.floor(((hz - lo_hz) * (BINS - 1)) / (hi_hz - lo_hz) + 0.5) + 1
  return clamp(b, 1, BINS)
end

-- Per-bin display state (each bin tracks the STRONGEST exact freq inside it!)
local bin_val   = {}
local bin_hold  = {}
local bin_snr   = {}
local bin_hz    = {}
local bin_cur_loop = {} -- peak seen in CURRENT pass
for i = 1, BINS do
  bin_val[i] = 0
  bin_hold[i] = 0
  bin_snr[i] = 0
  bin_hz[i] = snap_hz(lo_hz + math.floor(((hi_hz - lo_hz) * (i - 1)) / (BINS - 1)))
  bin_cur_loop[i] = 0
end

local looping = true
local ch_idx = 1
local cur_hz = snap_hz(lo_hz)
local cur_rssi, cur_snr = 0, 0
local cur_bin, prev_bin = 1, 1
local cursor_bin, prev_cursor_bin = 1, 1
local tuned_hz = snap_hz(orig_freq)
local loop_cnt = 1
local user_aimed = false
local cur_eibi = ""
local need_bg = true
local hdr_dirty = true
local info_dirty = true
local last_live_ms = 0

mr.set_mute(true)

local function draw_header()
  if not hdr_dirty and not need_bg then return end
  hdr_dirty = false
  mr.rect(0, 0, W, 19, BG, 0)
  mr.text(8, 5, "FOX", FOX, 8, BG)
  mr.text(34, 5, "LOOP", CLOVER, 8, BG)
  mr.text(72, 5, band_name .. " " .. mode_s, MUTED, 8, BG)

  if looping then
    local lbl = "LOOP #" .. loop_cnt
    mr.rect(240, 2, 72, 14, CLOVER, 4)
    mr.text(248, 5, lbl, BG, 8, CLOVER)
  else
    mr.rect(240, 2, 72, 14, GOLD, 4)
    mr.text(254, 5, "TUNED", BG, 8, GOLD)
  end
  mr.line(0, 19, W - 1, 19, LINE)
end

-- Big high-visibility frequency banner (y 22..50)
local function draw_banner()
  if not info_dirty and not need_bg then return end
  info_dirty = false
  mr.rect(6, 22, W - 12, 28, CARD, 5)

  local show_hz = looping and (user_aimed and bin_hz[cursor_bin] or cur_hz) or tuned_hz
  local show_r  = looping and (user_aimed and bin_val[cursor_bin] or cur_rssi) or cur_rssi
  local show_s  = looping and (user_aimed and bin_snr[cursor_bin] or cur_snr) or cur_snr
  local num, unit = fmt_hz_big(show_hz)

  -- HUGE 26px crisp readout!
  mr.text(14, 24, num, looping and (user_aimed and GOLD or TEXT) or GOLD, 26, CARD)
  local nx = (#num >= 5) and 112 or 94
  if mode_s ~= "FM" then nx = (#num >= 5) and 118 or ((#num >= 4) and 98 or 78) end
  mr.text(nx, 36, unit, MUTED, 8, CARD)

  -- Right side: big clear dB / SNR + status/EiBi
  local sig = string.format("%2ddB  SNR %2d", math.floor(show_r), math.floor(show_s))
  mr.text(196, 27, sig, CLOVER, 8, CARD)
  if not looping and cur_eibi ~= "" then
    mr.text(196, 38, cur_eibi, FOX, 8, CARD)
  elseif looping then
    local pct = math.floor((ch_idx * 100) / math.max(1, total_ch))
    local step_lbl = (mode_s == "FM") and "0.1M" or ((sweep_step // 1000) .. "k")
    mr.text(196, 38, step_lbl .. "  " .. pct .. "%", MUTED, 8, CARD)
  else
    mr.text(196, 38, "LIVE AUDIO", GOLD, 8, CARD)
  end
end

-- Draws ONE bar + its bottom heat cell (~6 cmds!)
local function draw_bin(i)
  if i < 1 or i > BINS then return end
  local x = X0 + (i - 1) * BW
  local is_scan = looping and (i == cur_bin)
  local is_cur  = (i == cursor_bin)

  mr.rect(x, TOP - 4, BW, CH + 4, CARD2, 0)
  mr.pixel(x + 3, TOP + CH // 2, GRID)

  if is_cur then
    mr.rect(x + 1, TOP - 4, BW - 2, 3, GOLD, 0)
  elseif is_scan then
    mr.rect(x + 1, TOP - 3, BW - 2, 2, TEXT, 0)
  end

  local v = bin_val[i] or 0
  local hv = bin_hold[i] or 0
  local bh = math.floor(clamp(v / 65.0, 0, 1) * (CH - 2))
  local hh = math.floor(clamp(hv / 65.0, 0, 1) * (CH - 2))
  if bh < 2 then bh = 2 end

  local col = heat_col(clamp(v / 65.0, 0, 1))
  if is_scan then col = TEXT
  elseif is_cur and not looping then col = GOLD end

  mr.rect(x + 1, BOT - bh, BW - 2, bh, col, 0)
  if hh > bh + 1 then
    mr.rect(x + 1, BOT - hh, BW - 2, 2, GOLD, 0)
  end

  mr.rect(x, HEAT_Y, BW - 1, HEAT_H, heat_col(clamp(hv / 65.0, 0, 1)), 0)
  if is_cur then
    mr.rect(x, HEAT_Y + HEAT_H - 2, BW - 1, 2, GOLD, 0)
  end
end

local function draw_static()
  mr.clear(BG)
  draw_header()
  draw_banner()
  mr.rect(6, 53, W - 12, 79, CARD2, 5)
  mr.text(14, 122, fmt_hz_short(lo_hz), MUTED, 8, CARD2)
  mr.text(146, 122, fmt_hz_short(snap_hz((lo_hz + hi_hz) // 2)), MUTED, 8, CARD2)
  mr.text(274, 122, fmt_hz_short(hi_hz), MUTED, 8, CARD2)
  mr.rect(6, HEAT_Y - 2, W - 12, HEAT_H + 4, CARD2, 4)
  mr.text(8, 154, "TURN:0.1M/CURSOR CLICK:STOP/LOOP HOLD:EXIT", MUTED, 8, BG)
  need_bg = false
  mr.flush()
end

local function tune_exact(hz)
  hz = snap_hz(hz)
  local actual = mr.set_freq(hz) or hz
  tuned_hz = snap_hz(actual)
  mr.sleep(24)
  local r = mr.read_rsq()
  if r then
    cur_rssi = clamp(r.rssi or 0, 0, 75)
    cur_snr  = clamp(r.snr or 0, 0, 50)
    local b = hz_to_bin(tuned_hz)
    if cur_rssi >= bin_val[b] then
      bin_val[b] = cur_rssi
      bin_snr[b] = cur_snr
      bin_hz[b] = tuned_hz
    end
    if cur_rssi > bin_hold[b] then bin_hold[b] = cur_rssi end
  end
  cur_eibi = ""
  if mode_s ~= "FM" then
    local e = mr.get_eibi()
    if e and e.name and #e.name > 0 then
      cur_eibi = (#e.name > 18) and string.sub(e.name, 1, 18) or e.name
    end
  end
  prev_cursor_bin = cursor_bin
  cursor_bin = hz_to_bin(tuned_hz)
  info_dirty = true
end

local function stop_at_selection()
  local target_hz = user_aimed and bin_hz[cursor_bin] or cur_hz
  looping = false
  hdr_dirty = true
  info_dirty = true
  tune_exact(target_hz)
  mr.set_mute(false)
end

local function resume_loop()
  looping = true
  user_aimed = false
  hdr_dirty = true
  info_dirty = true
  mr.set_mute(true)
end

local function step_scan()
  prev_bin = cur_bin
  local hz = ch_to_hz(ch_idx)
  local actual = mr.set_freq(hz) or hz
  cur_hz = snap_hz(actual)
  mr.sleep(22)
  local r = mr.read_rsq()
  cur_rssi = clamp(r and r.rssi or 0, 0, 75)
  cur_snr  = clamp(r and r.snr or 0, 0, 50)

  local b = hz_to_bin(cur_hz)
  cur_bin = b
  if b ~= prev_bin then
    bin_cur_loop[b] = cur_rssi
  elseif cur_rssi > bin_cur_loop[b] then
    bin_cur_loop[b] = cur_rssi
  end
  -- Keep the strongest exact 0.1 MHz channel inside this bar bucket!
  if cur_rssi >= bin_cur_loop[b] or bin_val[b] == 0 then
    bin_val[b] = cur_rssi
    bin_snr[b] = cur_snr
    bin_hz[b] = cur_hz
  end
  if cur_rssi > bin_hold[b] then
    bin_hold[b] = cur_rssi
  end

  if not user_aimed then
    prev_cursor_bin = cursor_bin
    cursor_bin = b
  end

  ch_idx = ch_idx + 1
  if ch_idx > total_ch then
    ch_idx = 1
    loop_cnt = loop_cnt + 1
    hdr_dirty = true
    for i = 1, BINS do
      bin_cur_loop[i] = 0
      bin_hold[i] = math.max(bin_val[i], bin_hold[i] - 0.8)
    end
  end
  info_dirty = true
end

-- Initial static frame + baseline sweep strip (safe batches << 192!)
draw_static()
for i = 1, BINS do
  draw_bin(i)
  if i == 21 then mr.flush() end
end
mr.flush()

-- Main loop
while true do
  local ui_dirty = false
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      if looping then
        mr.set_freq(orig_freq)
        mr.set_mute(orig_mute)
      end
      return
    elseif ev == "click" then
      if looping then
        stop_at_selection()
      else
        resume_loop()
      end
      ui_dirty = true
    elseif ev == "right" or ev == "left" then
      local dir = (ev == "right") and 1 or -1
      if looping then
        prev_cursor_bin = cursor_bin
        cursor_bin = cursor_bin + dir
        if cursor_bin > BINS then cursor_bin = 1 end
        if cursor_bin < 1 then cursor_bin = BINS end
        user_aimed = true
      else
        -- Live exact +/- 0.1 MHz (FM) tuning!
        local next_hz = tuned_hz + dir * step_hz
        if next_hz > hi_hz then next_hz = lo_hz end
        if next_hz < lo_hz then next_hz = hi_hz end
        tune_exact(next_hz)
      end
      ui_dirty = true
    end
  end

  if looping then
    step_scan()
    draw_header()
    draw_bin(prev_bin)
    if ui_dirty then draw_bin(prev_cursor_bin) end
    draw_bin(cursor_bin)
    draw_bin(cur_bin)
    draw_banner()
    mr.flush()
  else
    local now = mr.millis()
    if ui_dirty or (now - last_live_ms >= 180) then
      last_live_ms = now
      local r = mr.read_rsq()
      if r then
        cur_rssi = clamp(r.rssi or 0, 0, 75)
        cur_snr  = clamp(r.snr or 0, 0, 50)
        if cur_rssi > bin_hold[cursor_bin] then bin_hold[cursor_bin] = cur_rssi end
        info_dirty = true
      end
      draw_header()
      if ui_dirty then draw_bin(prev_cursor_bin) end
      draw_bin(cursor_bin)
      draw_banner()
      mr.flush()
    end
    mr.sleep(25)
  end
end
