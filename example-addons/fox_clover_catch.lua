-- FoxClover Mini-Game: Four-Leaf Catch (fox_clover_catch.lua)
-- Radio keeps playing in the background!
-- Turn the dial to steer the little fox, catch clovers (+10) & DX stars (+30),
-- and dodge static sparks (-1 heart).
-- Controls: Turn dial = move | Click = start / restart | Long press = exit

local W, H = 320, 170
local BG     = mr.rgb(11, 18, 28)
local NIGHT  = mr.rgb(17, 27, 42)
local CARD   = mr.rgb(20, 32, 48)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local FOX_DK = mr.rgb(122, 106, 184)
local CLOVER = mr.rgb(102, 201, 115)
local LEAF_L = mr.rgb(154, 232, 162)
local STAR   = mr.rgb(255, 214, 102)
local SPARK  = mr.rgb(244, 102, 102)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local WHITE  = mr.rgb(255, 255, 255)

-- Deterministic tiny PRNG (no math.randomseed dependency)
local seed = (mr.millis() % 65521) + 17
local function rnd(n)
  seed = (seed * 25173 + 13849) % 65536
  return (seed % n)
end

-- Background stars
local stars = {}
for i = 1, 22 do
  stars[i] = {
    x = 6 + rnd(W - 12),
    y = 22 + rnd(112),
    tw = rnd(40),
  }
end

local GROUND_Y = 148
local state = "title"   -- "title" | "play" | "over"
local fox_x = 160
local fox_vx = 0
local score = 0
local best = 0
local lives = 3
local combo = 0
local frame = 0
local spawn_cd = 12
local flash_t = 0
local flash_col = CLOVER
local items = {}
local popups = {}

local function reset_game()
  state = "play"
  fox_x = 160
  fox_vx = 0
  score = 0
  lives = 3
  combo = 0
  frame = 0
  spawn_cd = 10
  flash_t = 0
  items = {}
  popups = {}
end

local function spawn_item()
  local r = rnd(100)
  local kind = "clover"
  if r >= 72 and r < 90 then
    kind = "spark"
  elseif r >= 90 then
    kind = "star"
  end
  local spd = 2.0 + math.min(2.6, score / 220.0) + (rnd(10) * 0.08)
  if kind == "star" then spd = spd + 0.5 end
  items[#items + 1] = {
    x = 18 + rnd(W - 36),
    y = 22,
    vy = spd,
    kind = kind,
  }
end

local function draw_clover(cx, cy)
  mr.fill_circle(cx - 3, cy - 3, 3, CLOVER)
  mr.fill_circle(cx + 3, cy - 3, 3, CLOVER)
  mr.fill_circle(cx - 3, cy + 3, 3, CLOVER)
  mr.fill_circle(cx + 3, cy + 3, 3, CLOVER)
  mr.pixel(cx, cy, LEAF_L)
  mr.line(cx, cy + 4, cx + 1, cy + 8, CLOVER)
end

local function draw_star(cx, cy)
  mr.line(cx - 5, cy, cx + 5, cy, STAR)
  mr.line(cx, cy - 5, cx, cy + 5, STAR)
  mr.fill_circle(cx, cy, 2, STAR)
  mr.pixel(cx, cy, WHITE)
end

local function draw_spark(cx, cy)
  mr.line(cx - 4, cy - 4, cx + 4, cy + 4, SPARK)
  mr.line(cx - 4, cy + 4, cx + 4, cy - 4, SPARK)
  mr.fill_circle(cx, cy, 2, SPARK)
  mr.pixel(cx, cy, WHITE)
end

local function draw_fox(cx)
  local x = math.floor(cx)
  local y = GROUND_Y - 12
  -- Body glow
  mr.rect(x - 10, y + 4, 20, 8, FOX_DK, 3)
  -- Ears
  mr.rect(x - 9, y - 8, 5, 6, FOX, 1)
  mr.rect(x + 4, y - 8, 5, 6, FOX, 1)
  mr.pixel(x - 7, y - 5, BG)
  mr.pixel(x + 6, y - 5, BG)
  -- Head
  mr.rect(x - 10, y - 4, 20, 10, FOX, 4)
  -- Eyes & nose
  mr.pixel(x - 4, y + 0, BG)
  mr.pixel(x + 4, y + 0, BG)
  mr.pixel(x, y + 3, BG)
  -- Little clover scarf
  mr.line(x - 7, y + 6, x + 7, y + 6, CLOVER)
  -- Tail flick
  local sway = ((frame // 8) % 2 == 0) and 0 or 1
  mr.fill_circle(x + 12, y + 8 - sway, 3, FOX)
  mr.pixel(x + 14, y + 7 - sway, WHITE)
end

local function draw_hearts()
  for i = 1, 3 do
    local hx = 280 + (i - 1) * 12
    local col = (i <= lives) and SPARK or LINE
    mr.fill_circle(hx, 9, 3, col)
  end
end

local function draw_bg()
  mr.clear(BG)
  mr.rect(0, 118, W, 32, NIGHT, 0)
  for i = 1, #stars do
    local s = stars[i]
    local bright = ((frame + s.tw) % 36) < 26
    mr.pixel(s.x, s.y, bright and MUTED or LINE)
  end
  -- Soft ground horizon
  mr.line(0, GROUND_Y, W - 1, GROUND_Y, CLOVER)
  mr.line(0, GROUND_Y + 1, W - 1, GROUND_Y + 1, LINE)
  -- Top subtle divider
  mr.line(0, 18, W - 1, 18, LINE)
end

local function draw_hud()
  mr.text(8, 5, "SCORE " .. score, TEXT, 8, BG)
  mr.text(106, 5, "BEST " .. best, FOX, 8, BG)
  if combo >= 2 then
    mr.text(196, 5, "x" .. combo, STAR, 8, BG)
  end
  draw_hearts()
end

local function draw_title()
  draw_bg()
  draw_clover(74, 60)
  draw_star(246, 58)
  draw_fox(160)
  mr.text(98, 42, "Fox", FOX, 15, BG)
  mr.text(136, 42, "Clover", CLOVER, 15, BG)
  mr.text(112, 66, "FOUR-LEAF CATCH", TEXT, 8, BG)
  mr.rect(68, 86, 184, 34, CARD, 6)
  mr.text(86, 94, "turn dial: move fox", MUTED, 8, CARD)
  mr.text(92, 106, "click: start   hold: exit", CLOVER, 8, CARD)
  mr.flush()
end

local function draw_over()
  draw_bg()
  draw_hud()
  draw_fox(fox_x)
  mr.rect(62, 42, 196, 76, CARD, 8)
  mr.text(116, 52, "GAME OVER", SPARK, 15, CARD)
  mr.text(96, 76, "SCORE " .. score .. "   BEST " .. best, TEXT, 8, CARD)
  mr.text(86, 96, "click: play again   hold: exit", CLOVER, 8, CARD)
  mr.flush()
end

local function update()
  frame = frame + 1

  -- Gentle inertia steering
  fox_x = fox_x + fox_vx
  fox_vx = fox_vx * 0.72
  if fox_x < 18 then fox_x = 18; fox_vx = 0 end
  if fox_x > W - 22 then fox_x = W - 22; fox_vx = 0 end

  -- Spawn falling items
  spawn_cd = spawn_cd - 1
  if spawn_cd <= 0 then
    spawn_item()
    spawn_cd = math.max(9, 26 - math.floor(score / 45)) + rnd(10)
  end

  -- Move & check catches
  local i = 1
  while i <= #items do
    local it = items[i]
    it.y = it.y + it.vy
    local dx = math.abs(it.x - fox_x)
    local dy = math.abs(it.y - (GROUND_Y - 8))
    if dx <= 16 and dy <= 11 then
      if it.kind == "spark" then
        lives = lives - 1
        combo = 0
        flash_t = 6
        flash_col = SPARK
        popups[#popups + 1] = { x = math.floor(it.x), y = GROUND_Y - 22, txt = "-1", col = SPARK, t = 14 }
        if lives <= 0 then
          if score > best then best = score end
          state = "over"
        end
      else
        combo = combo + 1
        local pts = (it.kind == "star") and 30 or 10
        if combo >= 3 then pts = pts + 5 end
        score = score + pts
        if score > best then best = score end
        flash_t = 4
        flash_col = (it.kind == "star") and STAR or CLOVER
        popups[#popups + 1] = {
          x = math.floor(it.x), y = GROUND_Y - 22,
          txt = "+" .. pts, col = flash_col, t = 14
        }
      end
      table.remove(items, i)
    elseif it.y > GROUND_Y + 4 then
      if it.kind == "clover" then
        combo = 0
      end
      table.remove(items, i)
    else
      i = i + 1
    end
  end

  -- Update floating score popups
  local j = 1
  while j <= #popups do
    local p = popups[j]
    p.y = p.y - 1
    p.t = p.t - 1
    if p.t <= 0 then
      table.remove(popups, j)
    else
      j = j + 1
    end
  end

  if flash_t > 0 then flash_t = flash_t - 1 end
end

local function draw_play()
  draw_bg()
  draw_hud()

  -- Subtle catch rim glow
  if flash_t > 0 then
    mr.line(math.floor(fox_x) - 16, GROUND_Y, math.floor(fox_x) + 16, GROUND_Y, flash_col)
  end

  for i = 1, #items do
    local it = items[i]
    local ix, iy = math.floor(it.x), math.floor(it.y)
    if it.kind == "clover" then
      draw_clover(ix, iy)
    elseif it.kind == "star" then
      draw_star(ix, iy)
    else
      draw_spark(ix, iy)
    end
  end

  draw_fox(fox_x)

  for i = 1, #popups do
    local p = popups[i]
    mr.text(p.x - 6, p.y, p.txt, p.col, 8, BG)
  end

  mr.flush()
end

draw_title()

while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      return
    elseif ev == "left" then
      if state == "play" then fox_vx = fox_vx - 6.5 end
    elseif ev == "right" then
      if state == "play" then fox_vx = fox_vx + 6.5 end
    elseif ev == "click" then
      if state == "title" or state == "over" then
        reset_game()
      end
    end
  end

  if state == "play" then
    update()
    if state == "over" then
      draw_over()
    else
      draw_play()
    end
    mr.sleep(33)
  elseif state == "title" then
    frame = frame + 1
    if frame % 12 == 0 then draw_title() end
    mr.sleep(40)
  else
    mr.sleep(40)
  end
end
