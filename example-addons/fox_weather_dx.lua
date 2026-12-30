-- @wifi
-- FoxClover Animated Weather & 7-Day Forecast + Space DX (fox_weather_dx.lua v2)
-- Uses FoxClover 2.2.1+ APIs (mr.http_get, mr.get_time, mr.text bg arg).
-- 3 animated pages:
--   1. NOW      - Live clock, animated sky scene, temp/feels/hum/wind/hPa, PM2.5/PM10
--   2. 7-DAY    - 7-day forecast with mini icons, rain %, global min->max range bars
--   3. SPACE DX - Live SFI, Kp, Solar Wind, NOAA R/S/G scales, Kp history bars
-- Controls: Turn dial = switch page | Click = refresh | Long = exit

local W, H = 320, 170
local BG     = mr.rgb(11, 18, 28)
local SKY_D  = mr.rgb(18, 36, 62)
local SKY_N  = mr.rgb(12, 20, 38)
local SKY_C  = mr.rgb(22, 30, 44)
local CARD   = mr.rgb(20, 32, 48)
local CHIP   = mr.rgb(28, 44, 66)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local GOLD   = mr.rgb(255, 214, 102)
local AMBER  = mr.rgb(240, 168, 72)
local CORAL  = mr.rgb(244, 102, 102)
local SKY_B  = mr.rgb(95, 178, 245)
local CLOUD  = mr.rgb(198, 214, 232)
local CLOUD_D= mr.rgb(122, 142, 168)
local WHITE  = mr.rgb(255, 255, 255)

-- Location from FoxClover's weather location (mr.get_location()).
-- Neutral Seoul default (37.5665, 126.9780) when unset or invalid.
local LAT = "37.5665"
local LON = "126.9780"
do
  local ok, loc = pcall(mr.get_location)
  if ok and type(loc) == "table" then
    local la, lo = tonumber(loc.lat), tonumber(loc.lon)
    if la and lo and la >= -90 and la <= 90 and lo >= -180 and lo <= 180
       and not (la == 0 and lo == 0) then
      LAT = string.format("%.4f", la)
      LON = string.format("%.4f", lo)
    end
  end
end
local URL_WX7 = "https://api.open-meteo.com/v1/forecast?latitude=" .. LAT ..
                "&longitude=" .. LON ..
                "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m,pressure_msl" ..
                "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max" ..
                "&timezone=Asia%2FSeoul&forecast_days=7"
local URL_AQ  = "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=" .. LAT ..
                "&longitude=" .. LON .. "&current=pm10,pm2_5,us_aqi"
local URL_SFI = "https://services.swpc.noaa.gov/products/summary/10cm-flux.json"
local URL_WND = "https://services.swpc.noaa.gov/products/summary/solar-wind-speed.json"
local URL_SC  = "https://services.swpc.noaa.gov/products/noaa-scales.json"
local URL_KP  = "https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json"

local state = {
  loaded = false,
  err = "",
  obs = "",
  temp = nil,
  feels = nil,
  hum = nil,
  wind = nil,
  pres = nil,
  is_day = 1,
  wmo = 0,
  pm25 = nil,
  pm10 = nil,
  aqi = nil,
  days = {},     -- { label, wmo, tmin, tmax, pop }
  sfi = nil,
  swind = nil,
  kp = nil,
  kp_hist = {},
  sc_r = 0, sc_s = 0, sc_g = 0,
}

local page = 1   -- 1=NOW, 2=7-DAY, 3=SPACE DX
local frame = 0

-- Animated particles (seeded deterministically)
local drops = {}
for i = 1, 14 do
  drops[i] = { x = 6 + ((i * 19) % 74), y = (i * 11) % 68, s = 2 + (i % 3) }
end
local stars = {}
for i = 1, 12 do
  stars[i] = { x = 6 + ((i * 23) % 74), y = 6 + ((i * 17) % 44), p = i * 5 }
end

-- Tiny JSON helpers (flat safe extraction)
local function grab_obj(s, key)
  local pat = '"' .. key .. '"%s*:%s*(%b{})'
  return s and s:match(pat) or nil
end

local function grab_num(s, key)
  if not s then return nil end
  local v = s:match('"' .. key .. '"%s*:%s*(-?%d+%.?%d*)')
  return v and tonumber(v) or nil
end

local function grab_str(s, key)
  if not s then return nil end
  return s:match('"' .. key .. '"%s*:%s*"([^"]*)"')
end

local function grab_arr_nums(s, key)
  local out = {}
  if not s then return out end
  local arr = s:match('"' .. key .. '"%s*:%s*(%b[])')
  if not arr then return out end
  for tok in arr:gmatch("(-?%d+%.?%d*)") do
    out[#out + 1] = tonumber(tok)
  end
  return out
end

local function grab_arr_strs(s, key)
  local out = {}
  if not s then return out end
  local arr = s:match('"' .. key .. '"%s*:%s*(%b[])')
  if not arr then return out end
  for tok in arr:gmatch('"([^"]*)"') do
    out[#out + 1] = tok
  end
  return out
end

-- Day-of-week label from "YYYY-MM-DD" (Sakamoto's algorithm)
local WDAYS = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" }
local OFF   = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 }
local function date_wday(iso)
  local y, m, d = iso:match("^(%d+)%-(%d+)%-(%d+)")
  if not y then return "---" end
  y, m, d = tonumber(y), tonumber(m), tonumber(d)
  if m < 3 then y = y - 1 end
  local w = (y + math.floor(y / 4) - math.floor(y / 100) + math.floor(y / 400) + OFF[m] + d) % 7
  return WDAYS[w + 1] or "---"
end

-- WMO code -> kind + short text
local function wmo_info(code)
  code = code or 0
  if code == 0 then return "clear", "CLEAR" end
  if code <= 2 then return "partly", "P.CLOUDY" end
  if code == 3 then return "cloud", "CLOUDY" end
  if code == 45 or code == 48 then return "fog", "FOGGY" end
  if code >= 51 and code <= 57 then return "rain", "DRIZZLE" end
  if code >= 61 and code <= 67 then return "rain", "RAIN" end
  if code >= 71 and code <= 77 then return "snow", "SNOW" end
  if code >= 80 and code <= 82 then return "rain", "SHOWERS" end
  if code >= 85 and code <= 86 then return "snow", "SNOW SHW" end
  if code >= 95 then return "storm", "STORM" end
  return "cloud", "MIXED"
end

local function temp_color(t)
  if not t then return TEXT end
  if t <= 0 then return SKY_B end
  if t <= 12 then return CLOUD end
  if t <= 22 then return CLOVER end
  if t <= 28 then return GOLD end
  return CORAL
end

local function pm_color(v, bad_lim, mod_lim)
  if not v then return MUTED end
  if v <= mod_lim then return CLOVER end
  if v <= bad_lim then return GOLD end
  return CORAL
end

local function pm_label(v, bad_lim, mod_lim)
  if not v then return "--" end
  if v <= mod_lim then return "GOOD" end
  if v <= bad_lim then return "MOD" end
  return "BAD"
end

local function scale_color(v)
  v = v or 0
  if v <= 0 then return CLOVER end
  if v <= 2 then return GOLD end
  return CORAL
end

local function draw_busy(msg)
  mr.clear(BG)
  mr.rect(18, 56, 284, 58, CARD, 8)
  mr.line(18, 56, 302, 56, FOX)
  mr.text(32, 68, "WEATHER & SPACE DX", FOX, 8, CARD)
  mr.text(32, 86, msg, TEXT, 15, CARD)
  mr.flush()
end

local function fetch_all()
  draw_busy("Fetching 7-day forecast...")
  state.err = ""

  local b1, c1 = mr.http_get(URL_WX7, 4096)
  if b1 and c1 == 200 then
    local cur = grab_obj(b1, "current")
    if cur then
      state.temp   = grab_num(cur, "temperature_2m")
      state.feels  = grab_num(cur, "apparent_temperature")
      state.hum    = grab_num(cur, "relative_humidity_2m")
      state.wind   = grab_num(cur, "wind_speed_10m")
      state.pres   = grab_num(cur, "pressure_msl")
      state.is_day = grab_num(cur, "is_day") or 1
      state.wmo    = grab_num(cur, "weather_code") or 0
      local ts = grab_str(cur, "time")
      if ts and #ts >= 16 then state.obs = ts:sub(12, 16) end
    end
    local dly = grab_obj(b1, "daily")
    if dly then
      local dt = grab_arr_strs(dly, "time")
      local dw = grab_arr_nums(dly, "weather_code")
      local mx = grab_arr_nums(dly, "temperature_2m_max")
      local mn = grab_arr_nums(dly, "temperature_2m_min")
      local pp = grab_arr_nums(dly, "precipitation_probability_max")
      state.days = {}
      for i = 1, math.min(7, #dt) do
        state.days[i] = {
          label = (i == 1) and "TODAY" or date_wday(dt[i]),
          wmo   = dw[i] or 0,
          tmax  = mx[i] or 0,
          tmin  = mn[i] or 0,
          pop   = pp[i] or 0,
        }
      end
    end
    state.loaded = true
  else
    state.err = "wx " .. tostring(c1 or "err")
  end

  draw_busy("Fetching air quality...")
  local b2, c2 = mr.http_get(URL_AQ, 2048)
  if b2 and c2 == 200 then
    local cur = grab_obj(b2, "current")
    if cur then
      state.pm25 = grab_num(cur, "pm2_5")
      state.pm10 = grab_num(cur, "pm10")
      state.aqi  = grab_num(cur, "us_aqi")
    end
  end

  draw_busy("Fetching NOAA space DX...")
  local bs, cs = mr.http_get(URL_SFI, 1024)
  if bs and cs == 200 then
    state.sfi = grab_num(bs, "Flux") or grab_num(bs, "flux")
  end

  local bw, cw = mr.http_get(URL_WND, 1024)
  if bw and cw == 200 then
    state.swind = grab_num(bw, "WindSpeed") or grab_num(bw, "proton_speed")
  end

  local bsc, csc = mr.http_get(URL_SC, 2048)
  if bsc and csc == 200 then
    local z = grab_obj(bsc, "0")
    if z then
      local r0 = grab_obj(z, "R")
      local s0 = grab_obj(z, "S")
      local g0 = grab_obj(z, "G")
      state.sc_r = tonumber(grab_str(r0, "Scale") or "0") or 0
      state.sc_s = tonumber(grab_str(s0, "Scale") or "0") or 0
      state.sc_g = tonumber(grab_str(g0, "Scale") or "0") or 0
    end
  end

  local bkp, ckp = mr.http_get(URL_KP, 8192)
  if bkp and ckp == 200 then
    local hist = {}
    for val in bkp:gmatch('"Kp"%s*:%s*(%d+%.?%d*)') do
      hist[#hist + 1] = tonumber(val)
    end
    if #hist > 0 then
      state.kp = hist[#hist]
      state.kp_hist = {}
      local st = math.max(1, #hist - 11)
      for i = st, #hist do
        state.kp_hist[#state.kp_hist + 1] = hist[i]
      end
    end
  end
end

-- === TOP BAR ===
local PAGE_NAMES = { "NOW", "7-DAY", "SPACE DX" }
local function draw_topbar()
  mr.text(8, 5, PAGE_NAMES[page], FOX, 15, BG)

  -- Animated dot page indicator
  for i = 1, 3 do
    local dx = 118 + (i - 1) * 12
    if i == page then
      mr.rect(dx - 3, 8, 8, 4, CLOVER, 2)
    else
      mr.fill_circle(dx, 10, 2, LINE)
    end
  end

  -- Live ticking clock from mr.get_time() (2.2.1+)
  local clk = ""
  if type(mr.get_time) == "function" then
    local t = mr.get_time()
    if t and t.set then
      local sep = (frame % 20 < 10) and ":" or " "
      clk = string.format("%02d%s%02d", t.hour, sep, t.min)
    end
  end
  if clk ~= "" then
    mr.text(274, 7, clk, TEXT, 8, BG)
  elseif state.obs ~= "" then
    mr.text(274, 7, state.obs, MUTED, 8, BG)
  end
  mr.line(0, 20, W - 1, 20, LINE)
end

-- === ANIMATED SKY SCENE (88x86 viewport) ===
local function draw_cloud_puff(cx, cy, col)
  mr.fill_circle(cx - 10, cy + 2, 7, col)
  mr.fill_circle(cx, cy - 3, 9, col)
  mr.fill_circle(cx + 11, cy + 2, 7, col)
  mr.rect(cx - 10, cy + 1, 22, 8, col, 2)
end

local function draw_sky_anim(sx, sy, sw, sh)
  local kind = wmo_info(state.wmo)
  local sky = (kind == "storm" or kind == "rain" or kind == "cloud") and SKY_C
              or (state.is_day == 1 and SKY_D or SKY_N)
  mr.rect(sx, sy, sw, sh, sky, 8)

  local cx = sx + sw // 2
  local cy = sy + 36
  local bob = math.floor(math.sin(frame * 0.14) * 3)
  local drift = math.floor(math.sin(frame * 0.08) * 6)

  if kind == "clear" or kind == "partly" then
    if state.is_day == 1 then
      -- Rotating sun rays
      local sunx = cx + (kind == "partly" and -8 or 0)
      local suny = cy + (kind == "partly" and -6 or 0)
      local pulse = 15 + ((frame % 24 < 12) and 1 or 0)
      for i = 0, 7 do
        local a = (frame * 0.04) + i * (math.pi / 4)
        local x1 = sunx + math.floor(math.cos(a) * (pulse - 1))
        local y1 = suny + math.floor(math.sin(a) * (pulse - 1))
        local x2 = sunx + math.floor(math.cos(a) * (pulse + 6))
        local y2 = suny + math.floor(math.sin(a) * (pulse + 6))
        mr.line(x1, y1, x2, y2, GOLD)
      end
      mr.fill_circle(sunx, suny, 12, GOLD)
      mr.fill_circle(sunx - 2, suny - 2, 8, WHITE)
      if kind == "partly" then
        draw_cloud_puff(cx + 8 + drift // 2, cy + 12, CLOUD)
      end
    else
      -- Night sky: twinkling stars + crescent moon + shooting star
      for i = 1, #stars do
        local st = stars[i]
        local on = ((frame + st.p) % 28) < 20
        mr.pixel(sx + st.x, sy + st.y, on and WHITE or MUTED)
      end
      mr.fill_circle(cx + 2, cy + bob // 2, 13, GOLD)
      mr.fill_circle(cx + 8, cy - 3 + bob // 2, 12, sky)
      if kind == "partly" then
        draw_cloud_puff(cx - 4 + drift // 2, cy + 18, CLOUD_D)
      end
      -- Shooting star every ~90 frames
      local shf = frame % 90
      if shf < 10 then
        local tx = sx + 14 + shf * 6
        local ty = sy + 10 + shf * 2
        mr.line(tx, ty, tx - 8, ty - 3, FOX)
        mr.pixel(tx, ty, WHITE)
      end
    end
  elseif kind == "cloud" then
    draw_cloud_puff(cx - 10 - drift // 2, cy - 4, CLOUD_D)
    draw_cloud_puff(cx + 4 + drift, cy + 6, CLOUD)
  elseif kind == "fog" then
    for i = 0, 3 do
      local fy = sy + 20 + i * 11
      local fx = sx + 12 + math.floor(math.sin(frame * 0.08 + i) * 7)
      mr.rect(fx, fy, 52 - (i % 2) * 8, 4, CLOUD_D, 2)
    end
  elseif kind == "rain" or kind == "storm" then
    -- Falling raindrops
    for i = 1, #drops do
      local d = drops[i]
      local ry = (d.y + frame * d.s) % 34
      local rx = sx + 10 + ((d.x + (i % 3) * 2) % 66)
      local dy = sy + 38 + ry
      if dy < sy + sh - 18 then
        mr.line(rx, dy, rx - 2, dy + 5, SKY_B)
      end
    end
    draw_cloud_puff(cx + drift // 2, cy - 6, kind == "storm" and CLOUD_D or CLOUD)
    if kind == "storm" and (frame % 42 < 3) then
      mr.line(cx, cy + 6, cx - 6, cy + 18, GOLD)
      mr.line(cx - 6, cy + 18, cx + 2, cy + 18, GOLD)
      mr.line(cx + 2, cy + 18, cx - 4, cy + 32, WHITE)
    end
  elseif kind == "snow" then
    for i = 1, #drops do
      local d = drops[i]
      local ry = (d.y + frame * 1) % 36
      local sway = math.floor(math.sin(frame * 0.1 + i) * 4)
      local rx = sx + 10 + ((d.x + sway) % 66)
      local dy = sy + 36 + ry
      if dy < sy + sh - 16 then
        mr.fill_circle(rx, dy, 1, WHITE)
      end
    end
    draw_cloud_puff(cx + drift // 2, cy - 8, CLOUD)
  end

  local _, label = wmo_info(state.wmo)
  mr.text(sx + 8, sy + sh - 13, label, TEXT, 8, sky)
end

-- === PAGE 1: NOW ===
local function draw_page_now()
  draw_sky_anim(6, 26, 88, 86)

  -- Right hero card
  mr.rect(100, 26, 214, 86, CARD, 8)
  local ts = state.temp and string.format("%.1fC", state.temp) or "--.-C"
  mr.text(112, 34, ts, temp_color(state.temp), 26, CARD)

  local fs = state.feels and string.format("FEELS %.1fC", state.feels) or "FEELS --"
  mr.text(114, 66, fs, MUTED, 8, CARD)

  local hs = state.hum and (math.floor(state.hum) .. "%") or "--"
  local ws = state.wind and string.format("%.1fm/s", state.wind / 3.6) or "--"
  local ps = state.pres and (math.floor(state.pres) .. "hPa") or "--"
  mr.line(112, 82, 302, 82, LINE)
  mr.text(114, 89, "HUM " .. hs, TEXT, 8, CARD)
  mr.text(176, 89, "WND " .. ws, SKY_B, 8, CARD)
  mr.text(248, 89, ps, MUTED, 8, CARD)

  -- Air quality + mini summary bottom card
  mr.rect(6, 118, 308, 34, CARD, 6)
  local c25 = pm_color(state.pm25, 35, 15)
  local c10 = pm_color(state.pm10, 80, 30)
  mr.text(14, 126, "PM2.5", MUTED, 8, CARD)
  mr.text(14, 138, (state.pm25 and string.format("%.1f", state.pm25) or "--") ..
          " " .. pm_label(state.pm25, 35, 15), c25, 8, CARD)
  mr.line(112, 124, 112, 146, LINE)
  mr.text(122, 126, "PM10", MUTED, 8, CARD)
  mr.text(122, 138, (state.pm10 and string.format("%.0f", state.pm10) or "--") ..
          " " .. pm_label(state.pm10, 80, 30), c10, 8, CARD)
  mr.line(214, 124, 214, 146, LINE)
  mr.text(224, 126, "DX INDEX", MUTED, 8, CARD)
  local sfi_s = state.sfi and ("SFI " .. math.floor(state.sfi)) or "SFI --"
  local kp_s  = state.kp and string.format("Kp%.1f", state.kp) or "Kp --"
  mr.text(224, 138, sfi_s .. "  " .. kp_s, CLOVER, 8, CARD)
end

-- === MINI 10x10 ICON FOR 7-DAY ===
local function draw_mini_icon(cx, cy, wmo)
  local kind = wmo_info(wmo)
  if kind == "clear" then
    mr.fill_circle(cx, cy, 3, GOLD)
  elseif kind == "partly" then
    mr.fill_circle(cx - 2, cy - 1, 2, GOLD)
    mr.rect(cx - 2, cy, 7, 4, CLOUD, 1)
  elseif kind == "cloud" or kind == "fog" then
    mr.rect(cx - 4, cy - 1, 9, 4, CLOUD_D, 1)
  elseif kind == "rain" or kind == "storm" then
    mr.rect(cx - 4, cy - 2, 9, 4, kind == "storm" and GOLD or CLOUD_D, 1)
    mr.pixel(cx - 2, cy + 3, SKY_B)
    mr.pixel(cx + 2, cy + 3, SKY_B)
  else
    mr.rect(cx - 4, cy - 2, 9, 3, CLOUD, 1)
    mr.pixel(cx - 2, cy + 3, WHITE)
    mr.pixel(cx + 2, cy + 3, WHITE)
  end
end

-- === PAGE 2: 7-DAY FORECAST ===
local function draw_page_7day()
  if #state.days == 0 then
    mr.rect(12, 46, 296, 78, CARD, 8)
    mr.text(88, 78, "No forecast data yet", MUTED, 8, CARD)
    return
  end

  local gmin, gmax = 999, -999
  for i = 1, #state.days do
    local d = state.days[i]
    if d.tmin < gmin then gmin = d.tmin end
    if d.tmax > gmax then gmax = d.tmax end
  end
  local span = math.max(1, gmax - gmin)

  local bar_x = 158
  local bar_w = 104

  for i = 1, math.min(7, #state.days) do
    local d = state.days[i]
    local y = 24 + (i - 1) * 18
    local bg = (i == 1) and CHIP or CARD
    mr.rect(6, y, 308, 16, bg, 3)

    -- Subtle pulse dot on TODAY
    if i == 1 then
      local pc = (frame % 24 < 12) and CLOVER or FOX
      mr.fill_circle(11, y + 8, 2, pc)
    end
    mr.text(17, y + 4, d.label, i == 1 and CLOVER or TEXT, 8, bg)

    draw_mini_icon(68, y + 8, d.wmo)

    if d.pop >= 10 then
      mr.text(82, y + 4, math.floor(d.pop) .. "%", SKY_B, 8, bg)
    end

    mr.text(122, y + 4, string.format("%3.0f", d.tmin), SKY_B, 8, bg)

    -- Global temperature range bar
    mr.rect(bar_x, y + 6, bar_w, 4, BG, 2)
    local x1 = bar_x + math.floor(((d.tmin - gmin) / span) * bar_w)
    local x2 = bar_x + math.floor(((d.tmax - gmin) / span) * bar_w)
    local rw = math.max(5, x2 - x1)
    local col = (d.tmax >= 24) and CORAL or (d.tmax >= 14 and GOLD or (d.tmax >= 4 and CLOVER or SKY_B))
    mr.rect(x1, y + 6, rw, 4, col, 2)

    mr.text(274, y + 4, string.format("%3.0f", d.tmax), temp_color(d.tmax), 8, bg)
  end
end

-- === PAGE 3: SPACE DX ===
local function draw_page_space()
  -- 3 metric cards
  local cards = {
    { "SFI", state.sfi and tostring(math.floor(state.sfi)) or "--", "flux",
      (state.sfi and state.sfi >= 120) and CLOVER or GOLD },
    { "Kp", state.kp and string.format("%.1f", state.kp) or "--", "geomag",
      (state.kp and state.kp >= 5) and CORAL or ((state.kp and state.kp >= 4) and GOLD or CLOVER) },
    { "WIND", state.swind and tostring(math.floor(state.swind)) or "--", "km/s", SKY_B },
  }
  for i = 1, 3 do
    local x = 6 + (i - 1) * 104
    local c = cards[i]
    mr.rect(x, 26, 98, 52, CARD, 6)
    mr.text(x + 10, 32, c[1], MUTED, 8, CARD)
    mr.text(x + 10, 44, c[2], c[4], 15, CARD)
    mr.text(x + 10, 64, c[3], MUTED, 8, CARD)
  end

  -- Pulsing live dot on Kp card
  local kcol = (frame % 20 < 10) and CLOVER or FOX
  mr.fill_circle(196, 36, 2, kcol)

  -- R / S / G scale pills
  mr.rect(6, 84, 308, 22, CARD, 5)
  mr.text(14, 91, "NOAA", MUTED, 8, CARD)
  local scs = { { "R", state.sc_r }, { "S", state.sc_s }, { "G", state.sc_g } }
  for i = 1, 3 do
    local sx = 72 + (i - 1) * 76
    local col = scale_color(scs[i][2])
    mr.rect(sx, 87, 56, 16, BG, 4)
    mr.text(sx + 14, 91, scs[i][1] .. scs[i][2], col, 8, BG)
  end

  -- Kp history sparkline (last 12 samples)
  mr.rect(6, 112, 308, 40, CARD, 6)
  mr.text(14, 117, "KP HISTORY", MUTED, 8, CARD)
  local n = #state.kp_hist
  if n > 0 then
    local bx0 = 104
    local bw = 12
    local gap = 5
    for i = 1, n do
      local v = state.kp_hist[i]
      local h = math.max(3, math.floor((math.min(9, v) / 9) * 26))
      local bc = (v >= 5) and CORAL or (v >= 4 and GOLD or CLOVER)
      mr.rect(bx0 + (i - 1) * (bw + gap), 146 - h, bw, h, bc, 2)
    end
  else
    mr.text(112, 128, "No Kp history", MUTED, 8, CARD)
  end
end

local function draw()
  mr.clear(BG)
  draw_topbar()
  if page == 1 then
    draw_page_now()
  elseif page == 2 then
    draw_page_7day()
  else
    draw_page_space()
  end
  mr.line(0, 155, W - 1, 155, LINE)
  local hint = (state.err ~= "") and ("err: " .. state.err .. "  click: retry  hold: exit")
               or "turn: page   click: refresh   hold: exit"
  mr.text(10, 159, hint, state.err ~= "" and AMBER or MUTED, 8, BG)
  mr.flush()
end

fetch_all()
draw()

while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      return
    elseif ev == "left" then
      page = page - 1
      if page < 1 then page = 3 end
      draw()
    elseif ev == "right" then
      page = page + 1
      if page > 3 then page = 1 end
      draw()
    elseif ev == "click" then
      fetch_all()
      draw()
    end
  end
  frame = frame + 1
  draw()
  mr.sleep(60)
end
