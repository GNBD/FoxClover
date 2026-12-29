-- FoxClover Live Band Scanner (fox_band_scan.lua)
-- Requires FoxClover 2.2.1+ (uses mr.read_rsq() & mr.get_eibi()).
-- Auto-detects the current band's exact [min, max] range, sweeps with mute,
-- draws a live RSSI/SNR bar graph + TOP 3 stations (with EiBi names on AM/SW).
-- Controls: Turn dial = move cursor & listen | Click = re-scan | Long = exit

local W, H = 320, 170
local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(20, 32, 48)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local GOLD   = mr.rgb(255, 214, 102)
local BLUE   = mr.rgb(95, 168, 232)

local BARS = 38
local CHART_X = 8
local CHART_Y = 26
local CHART_H = 68
local BAR_W = 6
local BAR_GAP = 2

local band_name = mr.get_band_name()
local _, mode_s = mr.get_mode()
local lo_hz, hi_hz = 87500000, 108000000
local samples = {}
local top3 = {}
local cursor = 1
local scanning = false
local scan_idx = 0
local orig_freq = mr.get_freq()
local orig_mute = mr.get_mute()

local function fmt_hz(hz)
  if mode_s == "FM" then
    local mhz = hz // 1000000
    local dec = (hz // 10000) % 100
    return string.format("%d.%02dM", mhz, dec)
  end
  return string.format("%dk", hz // 1000)
end

local function lerp_col(t)
  if t < 0 then t = 0 end
  if t > 1 then t = 1 end
  local r = math.floor(186 + (102 - 186) * t)
  local g = math.floor(172 + (201 - 172) * t)
  local b = math.floor(240 + (115 - 240) * t)
  return mr.rgb(r, g, b)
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
  else
    lo_hz, hi_hz = cur, cur
  end
end

local function compute_top3()
  local ranked = {}
  for i = 1, #samples do
    ranked[#ranked + 1] = samples[i]
  end
  table.sort(ranked, function(a, b)
    if a.score ~= b.score then return a.score > b.score end
    return a.rssi > b.rssi
  end)
  top3 = {}
  for i = 1, #ranked do
    local cand = ranked[i]
    local dup = false
    for j = 1, #top3 do
      if math.abs(cand.idx - top3[j].idx) <= 1 then
        dup = true
        break
      end
    end
    if not dup then
      top3[#top3 + 1] = cand
      if #top3 >= 3 then break end
    end
  end
end

local function draw()
  mr.clear(BG)

  -- Top bar
  mr.text(8, 5, "SCAN", FOX, 15, BG)
  mr.text(58, 8, band_name .. " " .. mode_s, CLOVER, 8, BG)
  if scanning then
    local pct = math.floor((scan_idx * 100) / BARS)
    mr.text(244, 8, pct .. "% ...", GOLD, 8, BG)
  else
    local cur = samples[cursor]
    if cur then
      mr.text(192, 8, fmt_hz(cur.hz) .. "  " .. cur.rssi .. "dB/" .. cur.snr, TEXT, 8, BG)
    end
  end
  mr.line(0, 20, W - 1, 20, LINE)

  -- Chart background
  mr.rect(4, CHART_Y - 2, W - 8, CHART_H + 14, CARD, 4)
  local base_y = CHART_Y + CHART_H
  mr.line(CHART_X, base_y, W - CHART_X, base_y, LINE)

  -- Bars
  for i = 1, BARS do
    local s = samples[i]
    local x = CHART_X + (i - 1) * (BAR_W + BAR_GAP)
    if s then
      local norm = s.rssi / 65.0
      if norm > 1 then norm = 1 end
      if norm < 0.04 then norm = 0.04 end
      local bh = math.floor(norm * (CHART_H - 4))
      local col = (i == cursor and not scanning) and GOLD or lerp_col(i / BARS)
      mr.rect(x, base_y - bh, BAR_W, bh, col, 1)
      if s.snr >= 12 then
        mr.pixel(x + 2, base_y - bh - 2, GOLD)
        mr.pixel(x + 3, base_y - bh - 2, GOLD)
      end
    else
      mr.rect(x, base_y - 2, BAR_W, 2, LINE, 0)
    end
  end

  -- Axis labels
  mr.text(8, base_y + 3, fmt_hz(lo_hz), MUTED, 8, CARD)
  mr.text(142, base_y + 3, fmt_hz((lo_hz + hi_hz) // 2), MUTED, 8, CARD)
  mr.text(274, base_y + 3, fmt_hz(hi_hz), MUTED, 8, CARD)

  -- TOP 3 card
  local ty = 110
  mr.rect(4, ty, W - 8, 42, CARD, 4)
  if #top3 == 0 then
    mr.text(12, ty + 15, scanning and "Scanning band..." or "No peaks yet", MUTED, 8, CARD)
  else
    for i = 1, #top3 do
      local t = top3[i]
      local ry = ty + 4 + (i - 1) * 12
      local label = "#" .. i .. " " .. fmt_hz(t.hz) .. "  R:" .. t.rssi .. " S:" .. t.snr
      if t.name and t.name ~= "" then
        local nm = t.name
        if #nm > 14 then nm = nm:sub(1, 13) .. "." end
        label = label .. "  " .. nm
      end
      local tc = (t.idx == cursor and not scanning) and GOLD
                 or (i == 1 and CLOVER or TEXT)
      mr.text(12, ry, label, tc, 8, CARD)
    end
  end

  -- Hint bar
  mr.line(0, 155, W - 1, 155, LINE)
  mr.text(10, 159, "turn: tune peak   click: rescan   hold: exit", MUTED, 8, BG)
  mr.flush()
end

local function tune_cursor()
  local s = samples[cursor]
  if not s then return end
  mr.set_freq(s.hz)
  mr.set_mute(orig_mute)
end

local function start_scan()
  detect_range()
  samples = {}
  top3 = {}
  scanning = true
  scan_idx = 0
  mr.set_mute(true)
  draw()
end

local function step_scan()
  scan_idx = scan_idx + 1
  if scan_idx > BARS then
    scanning = false
    compute_top3()
    if #top3 > 0 then
      cursor = top3[1].idx
      tune_cursor()
    else
      mr.set_freq(orig_freq)
      mr.set_mute(orig_mute)
    end
    draw()
    return
  end

  local span = hi_hz - lo_hz
  local hz = lo_hz + math.floor((span * (scan_idx - 1)) / math.max(1, BARS - 1))
  local actual = mr.set_freq(hz) or hz
  mr.sleep(28)
  local rsq = mr.read_rsq()
  local rssi = rsq and rsq.rssi or 0
  local snr  = rsq and rsq.snr or 0
  local name = ""
  if mode_s ~= "FM" and (rssi >= 15 or snr >= 3) then
    local e = mr.get_eibi()
    if e and e.name then name = e.name end
  end
  samples[scan_idx] = {
    idx = scan_idx,
    hz = actual,
    rssi = rssi,
    snr = snr,
    score = rssi + snr * 2,
    name = name,
  }
  if scan_idx % 2 == 0 or scan_idx == BARS then
    draw()
  end
end

start_scan()

while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      return
    elseif ev == "click" then
      start_scan()
    elseif ev == "left" and not scanning and #samples > 0 then
      cursor = cursor - 1
      if cursor < 1 then cursor = #samples end
      tune_cursor()
      draw()
    elseif ev == "right" and not scanning and #samples > 0 then
      cursor = cursor + 1
      if cursor > #samples then cursor = 1 end
      tune_cursor()
      draw()
    end
  end

  if scanning then
    step_scan()
  else
    mr.sleep(30)
  end
end
