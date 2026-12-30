-- FoxClover Spectrum & VU Suite v2 (fox_spectrum.lua)
-- Requires FoxClover 2.2.1+ (uses mr.read_rsq(), mr.get_eibi(), mr.text(..., bg)).
-- Note: pure SI4732 RF readings (RSSI/SNR), not audio FFT.
--
-- v2 architecture: STRICTLY <= 140 draw commands per flush (safe under
-- FoxClover 2.2.1's DISPLAY_CMD_MAX = 192 queue -> zero drops, zero tearing!).
--
-- Pages:
--   1. LIVE  : LED VU bars + scrolling RSSI/SNR trace + heat strip (audio ON)
--   2. RF    : Live +/- span RF spectrum sweep + SDR scan-bar waterfall (mutes during sweep)
--   3. METER : Dual analog-style needle gauges with zero overlap (audio ON)
--
-- Controls:
--   Turn dial : Switch page (LIVE <-> RF <-> METER)
--   Click     : Reset peaks (LIVE / METER)  |  Cycle span (RF)
--   Long      : Exit cleanly (restores original frequency & mute)

local W, H = 320, 170

-- FoxClover dark palette
local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(19, 30, 45)
local CARD2  = mr.rgb(14, 22, 34)
local LINE   = mr.rgb(36, 51, 71)
local GRID   = mr.rgb(25, 38, 56)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(126, 147, 174)
local GOLD   = mr.rgb(255, 206, 86)
local CORAL  = mr.rgb(240, 102, 102)
local DIM    = mr.rgb(32, 46, 66)

-- Precomputed 32-level heat palette (navy -> teal -> clover -> gold -> white-hot)
local HEAT = {}
do
  local stops = {
    { 0.00,  11,  18,  34 },
    { 0.22,  18,  58,  92 },
    { 0.45,  38, 140, 138 },
    { 0.68, 102, 201, 115 },
    { 0.86, 255, 206,  86 },
    { 1.00, 255, 248, 225 },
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

local function fmt_hz(hz)
  local _, m = mr.get_mode()
  if m == "FM" then
    return string.format("%d.%02dM", hz // 1000000, (hz // 10000) % 100)
  end
  return string.format("%dk", hz // 1000)
end

local function fmt_span(hz)
  if hz >= 1000000 then
    if hz % 1000000 == 0 then return string.format("+/-%dM", hz // 1000000) end
    return string.format("+/-%.1fM", hz / 1000000.0)
  end
  return string.format("+/-%dk", hz // 1000)
end

-- Radio state
local orig_freq = mr.get_freq()
local orig_mute = mr.get_mute()
local band_name = mr.get_band_name()
local _, mode_s = mr.get_mode()
local rf_muted = false

local page = 1 -- 1=LIVE, 2=RF, 3=METER
local PAGE_NAMES = { "LIVE", "RF", "METER" }
local need_bg = true

-- LIVE page history (28 samples -> super crisp & strictly under cmd queue limit!)
local HIST_N = 28
local hist_rssi = {}
local hist_snr  = {}
local cur_rssi, cur_snr = 0, 0
local cur_freq = orig_freq
local peak_rssi, peak_snr = 0, 0
local last_live_ms = 0
local last_hdr_key = ""
local last_eibi = ""
local last_eibi_ms = -2000

-- Smoothed analog needles
local disp_rssi, disp_snr = 0.0, 0.0
local prev_n_rssi, prev_n_snr = -1, -1

-- RF sweep state (30 bins x 12 scan-line waterfall rows)
local BINS = 30
local WF_ROWS = 12
local WF_ROW_H = 4
local FM_SPANS = { 500000, 1000000, 3000000 }
local AM_SPANS = { 50000, 150000, 250000 }
local span_idx = 2
local sweep_center = orig_freq
local sweep_vals = {}
local sweep_hold = {}
local sweep_idx = 1
local prev_sweep_idx = 0
local wf_row = 1
local rf_peak_hz = orig_freq
local rf_peak_rssi = 0
local rf_peak_snr = 0
local rf_row_ready = false
local rf_footer_dirty = true

local function get_spans()
  return (mode_s == "FM") and FM_SPANS or AM_SPANS
end

local function cur_span()
  local sp = get_spans()
  return sp[clamp(span_idx, 1, #sp)]
end

local function clear_rf_data()
  sweep_vals = {}
  sweep_hold = {}
  for i = 1, BINS do
    sweep_vals[i] = 0
    sweep_hold[i] = 0
  end
  sweep_idx = 1
  prev_sweep_idx = 0
  wf_row = 1
  rf_peak_rssi = 0
  rf_peak_snr = 0
  rf_peak_hz = sweep_center
  rf_row_ready = false
  rf_footer_dirty = true
  need_bg = true
end

local function restore_audio()
  if rf_muted then
    mr.set_freq(orig_freq)
    mr.set_mute(orig_mute)
    rf_muted = false
    cur_freq = orig_freq
  end
end

local function enter_page(p)
  if p == page then return end
  if page == 2 then
    restore_audio()
  end
  page = p
  need_bg = true
  last_hdr_key = ""
  if page == 2 then
    orig_freq = mr.get_freq()
    orig_mute = mr.get_mute()
    sweep_center = orig_freq
    band_name = mr.get_band_name()
    _, mode_s = mr.get_mode()
    clear_rf_data()
    mr.set_mute(true)
    rf_muted = true
  end
end

local function update_eibi(now)
  if now - last_eibi_ms < 1500 then return end
  last_eibi_ms = now
  if mode_s == "FM" then
    last_eibi = ""
    return
  end
  local e = mr.get_eibi()
  if e and e.name and #e.name > 0 then
    local s = e.name
    if #s > 18 then s = string.sub(s, 1, 18) end
    last_eibi = s
  else
    last_eibi = ""
  end
end

local function sample_live(now)
  if now - last_live_ms < 110 then return false end
  last_live_ms = now
  local r = mr.read_rsq()
  if r then
    cur_rssi = clamp(r.rssi or 0, 0, 75)
    cur_snr  = clamp(r.snr or 0, 0, 50)
    cur_freq = r.freq_hz or mr.get_freq()
  end
  if cur_rssi > peak_rssi then peak_rssi = cur_rssi end
  if cur_snr > peak_snr then peak_snr = cur_snr end

  table.insert(hist_rssi, cur_rssi)
  table.insert(hist_snr, cur_snr)
  if #hist_rssi > HIST_N then table.remove(hist_rssi, 1) end
  if #hist_snr > HIST_N then table.remove(hist_snr, 1) end

  disp_rssi = disp_rssi + (cur_rssi - disp_rssi) * 0.40
  disp_snr  = disp_snr  + (cur_snr  - disp_snr)  * 0.40

  update_eibi(now)
  return true
end

local function step_rf_sweep()
  local sp = cur_span()
  local lo = sweep_center - sp
  local hi = sweep_center + sp
  if lo < 0 then lo = 0 end
  local hz = lo + math.floor(((hi - lo) * (sweep_idx - 1)) / (BINS - 1))
  local actual = mr.set_freq(hz) or hz
  mr.sleep(28)
  local r = mr.read_rsq()
  local rssi = clamp(r and r.rssi or 0, 0, 75)
  local snr  = clamp(r and r.snr  or 0, 0, 50)

  prev_sweep_idx = sweep_idx
  sweep_vals[sweep_idx] = rssi
  if rssi > sweep_hold[sweep_idx] then
    sweep_hold[sweep_idx] = rssi
  else
    sweep_hold[sweep_idx] = math.max(rssi, sweep_hold[sweep_idx] - 1.5)
  end

  if rssi > rf_peak_rssi or (rssi == rf_peak_rssi and snr > rf_peak_snr) then
    rf_peak_rssi = rssi
    rf_peak_snr = snr
    rf_peak_hz = actual
    rf_footer_dirty = true
  end

  sweep_idx = sweep_idx + 1
  if sweep_idx > BINS then
    sweep_idx = 1
    rf_row_ready = true
    rf_peak_rssi = math.max(0, rf_peak_rssi - 1)
    rf_footer_dirty = true
  end
end

-- Header bar (~14 cmds, only drawn on bg or freq/badge change)
local function draw_header()
  local fstr = fmt_hz((page == 2) and sweep_center or cur_freq)
  local badge = mode_s
  local bcol = MUTED
  if page == 2 then
    badge = "MUTE"; bcol = GOLD
  elseif mode_s == "FM" and mr.get_stereo() then
    badge = "ST"; bcol = FOX
  end
  local key = tostring(page) .. "|" .. fstr .. "|" .. badge
  if not need_bg and key == last_hdr_key then return end
  last_hdr_key = key

  mr.rect(0, 0, W, 20, BG, 0)
  mr.text(8, 6, "FOX", FOX, 8, BG)
  mr.text(34, 6, "SPEC", CLOVER, 8, BG)

  local px = 74
  for i = 1, 3 do
    local name = PAGE_NAMES[i]
    local pw = (i == 3) and 40 or ((i == 1) and 34 or 24)
    local active = (i == page)
    mr.rect(px, 3, pw, 14, active and CLOVER or CARD, 4)
    mr.text(px + 5, 6, name, active and BG or MUTED, 8, active and CLOVER or CARD)
    px = px + pw + 4
  end

  mr.text(218, 6, fstr, TEXT, 8, BG)
  mr.rect(282, 3, 30, 14, CARD, 4)
  mr.text(badge == "ST" and 291 or 286, 6, badge, bcol, 8, CARD)
  mr.line(0, 20, W - 1, 20, LINE)
end

-- Compact 16-segment LED VU bar (18 cmds per row!)
local function draw_vu_row(x, y, label, val, maxv, peak_v, unit)
  mr.text(x, y + 1, label, MUTED, 8, CARD)
  local bx = x + 36
  local segs = 16
  local sw, gap = 10, 3
  local lit = math.floor(clamp(val / maxv, 0, 1) * segs + 0.5)
  local pk  = math.floor(clamp(peak_v / maxv, 0, 1) * segs + 0.5)
  for i = 1, segs do
    local sx = bx + (i - 1) * (sw + gap)
    local col = DIM
    if i <= lit then
      if i <= 10 then col = CLOVER
      elseif i <= 13 then col = GOLD
      else col = CORAL end
    elseif i == pk and peak_v > 0 then
      col = TEXT
    end
    mr.rect(sx, y, sw, 8, col, 1)
  end
  local txt = string.format("%2d%s", math.floor(val + 0.5), unit)
  mr.rect(bx + segs * (sw + gap) + 4, y, 42, 10, CARD, 0)
  mr.text(bx + segs * (sw + gap) + 4, y + 1, txt, TEXT, 8, CARD)
end

-- Page 1: LIVE SCOPE (max ~128 cmds/frame -> well under 192!)
local function draw_live()
  if need_bg then
    mr.clear(BG)
    draw_header()
    mr.rect(6, 25, W - 12, 32, CARD, 5)
    mr.rect(6, 62, W - 12, 62, CARD2, 5)
    mr.rect(6, 129, W - 12, 20, CARD2, 4)
    mr.text(8, 155, "TURN: PAGE  CLICK: RESET  HOLD: EXIT", MUTED, 8, BG)
    need_bg = false
  else
    draw_header()
  end

  -- 2 VU bars (~40 cmds)
  draw_vu_row(12, 30, "RSSI", cur_rssi, 70, peak_rssi, "dB")
  draw_vu_row(12, 43, "SNR",  cur_snr,  45, peak_snr,  "dB")

  -- Scope trace (1 wipe + 3 grid + 27*2 lines + 2 labels = ~60 cmds)
  local gx, gy, gw, gh = 10, 65, W - 20, 56
  mr.rect(gx, gy, gw, gh, CARD2, 0)
  for i = 1, 2 do
    local ly = gy + math.floor((gh * i) / 3)
    mr.line(gx, ly, gx + gw - 1, ly, GRID)
  end
  local n = #hist_rssi
  local step_x = 10
  local base_x = gx + 14
  if n >= 2 then
    for i = 2, n do
      local x1 = base_x + (HIST_N - n + i - 2) * step_x
      local x2 = x1 + step_x
      local yr1 = gy + gh - 5 - math.floor(clamp(hist_rssi[i - 1] / 70, 0, 1) * (gh - 12))
      local yr2 = gy + gh - 5 - math.floor(clamp(hist_rssi[i]     / 70, 0, 1) * (gh - 12))
      local ys1 = gy + gh - 5 - math.floor(clamp(hist_snr[i - 1]  / 45, 0, 1) * (gh - 12))
      local ys2 = gy + gh - 5 - math.floor(clamp(hist_snr[i]      / 45, 0, 1) * (gh - 12))
      mr.line(x1, ys1, x2, ys2, FOX)
      mr.line(x1, yr1, x2, yr2, CLOVER)
    end
  end
  mr.text(gx + 2, gy + 1, "RSSI", CLOVER, 8, CARD2)
  mr.text(gx + 34, gy + 1, "SNR", FOX, 8, CARD2)
  if last_eibi ~= "" then
    mr.text(gx + 70, gy + 1, last_eibi, GOLD, 8, CARD2)
  end

  -- Bold single-strip heat waterfall (28 cmds max!)
  local wx, wy = 16, 132
  for i = 1, n do
    local sx = wx + (HIST_N - n + i - 1) * step_x
    mr.rect(sx, wy, step_x - 2, 14, heat_col(hist_rssi[i] / 65.0), 0)
  end

  mr.flush()
end

-- Page 2: RF SPECTRUM + SDR SCAN-BAR WATERFALL (~38 cmds/frame!)
local RF_X0 = 10
local RF_BW = 10
local RF_TOP = 26
local RF_H = 60
local RF_BOT = RF_TOP + RF_H
local WF_TOP = 94

local function draw_rf_bar(i, is_cursor)
  if i < 1 or i > BINS then return end
  local x = RF_X0 + (i - 1) * RF_BW
  -- Erase column cleanly
  mr.rect(x, RF_TOP, RF_BW, RF_H, CARD2, 0)
  -- Center line hint if middle bin
  if i == (BINS // 2) then
    mr.line(x + RF_BW - 1, RF_TOP, x + RF_BW - 1, RF_BOT - 1, GRID)
  end
  local v = sweep_vals[i] or 0
  local hv = sweep_hold[i] or 0
  local bh = math.floor(clamp(v / 65.0, 0, 1) * (RF_H - 4))
  local hh = math.floor(clamp(hv / 65.0, 0, 1) * (RF_H - 4))
  if bh < 2 then bh = 2 end
  local col = is_cursor and TEXT or heat_col(clamp(v / 65.0, 0, 1))
  mr.rect(x + 1, RF_BOT - bh, RF_BW - 2, bh, col, 0)
  if hh > bh + 1 then
    mr.rect(x + 1, RF_BOT - hh, RF_BW - 2, 2, GOLD, 0)
  end
end

local function draw_rf()
  if need_bg then
    mr.clear(BG)
    draw_header()
    mr.rect(6, 23, W - 12, 66, CARD2, 5)
    mr.rect(6, WF_TOP - 2, W - 12, WF_ROWS * WF_ROW_H + 4, CARD2, 4)
    mr.text(196, 155, "CLICK:SPAN HOLD:EXIT", MUTED, 8, BG)
    rf_footer_dirty = true
    need_bg = false
    -- Draw initial empty baseline in one safe batch (30 bars)
    for i = 1, BINS do
      draw_rf_bar(i, false)
    end
    mr.flush()
    return
  end

  draw_header()

  -- Only update the bar just measured + cursor marker (~8 cmds!)
  if prev_sweep_idx >= 1 then
    draw_rf_bar(prev_sweep_idx, false)
  end
  draw_rf_bar(sweep_idx, true)

  -- When a full sweep completes, paint ONLY the newest waterfall row (31 cmds!)
  if rf_row_ready then
    rf_row_ready = false
    local ry = WF_TOP + (wf_row - 1) * WF_ROW_H
    for i = 1, BINS do
      mr.rect(RF_X0 + (i - 1) * RF_BW, ry, RF_BW, WF_ROW_H, heat_col(sweep_vals[i] / 65.0), 0)
    end
    -- Next row indicator line (classic SDR scan-bar!)
    local nxt = (wf_row % WF_ROWS) + 1
    local ny = WF_TOP + (nxt - 1) * WF_ROW_H
    mr.rect(RF_X0, ny, BINS * RF_BW, 1, FOX, 0)
    if WF_ROW_H > 1 then
      mr.rect(RF_X0, ny + 1, BINS * RF_BW, WF_ROW_H - 1, CARD2, 0)
    end
    wf_row = nxt
  end

  if rf_footer_dirty then
    rf_footer_dirty = false
    mr.rect(6, 152, 188, 16, BG, 0)
    local info = fmt_span(cur_span()) .. " PK " .. fmt_hz(rf_peak_hz) ..
                 " " .. math.floor(rf_peak_rssi) .. "dB"
    mr.text(8, 155, info, GOLD, 8, BG)
  end

  mr.flush()
end

-- Page 3: DUAL ANALOG METER (static dial drawn once -> ~22 cmds/frame!)
local function draw_gauge_bg(gx, gy, gw, gh, title, unit)
  mr.rect(gx, gy, gw, gh, CARD, 6)
  mr.text(gx + 10, gy + 8, title, MUTED, 8, CARD)

  local cx = gx + gw // 2
  local cy = gy + 74
  local rad = 46

  for i = 0, 20 do
    local t = i / 20
    local ang = math.rad(180 + t * 180)
    local r_in = (i % 5 == 0) and (rad - 9) or (rad - 5)
    local x1 = math.floor(cx + math.cos(ang) * r_in + 0.5)
    local y1 = math.floor(cy + math.sin(ang) * r_in + 0.5)
    local x2 = math.floor(cx + math.cos(ang) * rad + 0.5)
    local y2 = math.floor(cy + math.sin(ang) * rad + 0.5)
    local tc = (t >= 0.8) and CORAL or ((t >= 0.6) and GOLD or LINE)
    if i % 5 == 0 and t < 0.8 then tc = TEXT end
    mr.line(x1, y1, x2, y2, tc)
  end
  mr.text(cx + 12, gy + 98, unit, MUTED, 8, CARD)
end

local function draw_gauge_dyn(gx, gy, gw, gh, needle_v, val, maxv, peak_v, accent)
  local cx = gx + gw // 2
  local cy = gy + 74
  local rad = 35 -- stays cleanly inside tick marks!

  -- Wipe inner needle disc (radius 36 stops safely inside outer ticks!)
  mr.fill_circle(cx, cy, rad + 1, CARD)

  local nt = clamp(needle_v / maxv, 0, 1)
  local na = math.rad(180 + nt * 180)
  local nx = math.floor(cx + math.cos(na) * (rad - 1) + 0.5)
  local ny = math.floor(cy + math.sin(na) * (rad - 1) + 0.5)
  mr.line(cx, cy, nx, ny, accent)
  mr.line(cx - 1, cy, nx, ny, accent)
  mr.fill_circle(cx, cy, 4, TEXT)
  mr.fill_circle(cx, cy, 2, CARD)

  -- Digital value + unit strictly BELOW pivot
  local big = string.format("%2d", math.floor(val + 0.5))
  mr.text(cx - 26, gy + 86, big, TEXT, 26, CARD)
  mr.text(cx + 12, gy + 98, (maxv == 70) and "dBuV" or "dB", MUTED, 8, CARD)

  -- Peak readout top-right
  mr.rect(gx + gw - 46, gy + 6, 40, 12, CARD, 0)
  mr.text(gx + gw - 44, gy + 8, "PK " .. math.floor(peak_v + 0.5), GOLD, 8, CARD)
end

local function draw_meter()
  if need_bg then
    mr.clear(BG)
    draw_header()
    draw_gauge_bg(8,   28, 148, 118, "RSSI", "dBuV")
    draw_gauge_bg(164, 28, 148, 118, "SNR",  "dB")
    mr.text(8, 155, band_name .. " " .. mode_s, CLOVER, 8, BG)
    mr.text(142, 155, "TURN:PAGE CLICK:RST HOLD:EXIT", MUTED, 8, BG)
    need_bg = false
    prev_n_rssi = -1
    prev_n_snr = -1
    mr.flush()
    -- Immediately draw needles on next line (~18 cmds)
  end

  draw_header()
  draw_gauge_dyn(8,   28, 148, 118, disp_rssi, cur_rssi, 70, peak_rssi, CLOVER)
  draw_gauge_dyn(164, 28, 148, 118, disp_snr,  cur_snr,  45, peak_snr,  FOX)
  mr.flush()
end

-- Initial live frame
sample_live(mr.millis())
draw_live()

-- Main loop
while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      restore_audio()
      return
    elseif ev == "right" then
      enter_page((page % 3) + 1)
    elseif ev == "left" then
      enter_page(((page + 1) % 3) + 1)
    elseif ev == "click" then
      if page == 2 then
        local sp = get_spans()
        span_idx = (span_idx % #sp) + 1
        clear_rf_data()
        mr.toast("SPAN " .. fmt_span(cur_span()))
      else
        peak_rssi = cur_rssi
        peak_snr = cur_snr
        mr.toast("PEAK RESET")
      end
    end
  end

  local now = mr.millis()
  if page == 1 then
    if sample_live(now) or need_bg then
      draw_live()
    end
    mr.sleep(30)
  elseif page == 2 then
    step_rf_sweep()
    draw_rf()
  else
    if sample_live(now) or need_bg then
      draw_meter()
    end
    mr.sleep(30)
  end
end
