-- FoxClover Mini-Game: Fox Breaker (fox_breaker.lua)
-- Classic breakout with a FoxClover neon dark theme & clover brick pattern!
-- Radio keeps playing in the background.
-- Controls: Turn dial = move paddle | Click = launch / restart | Long = exit

local W, H = 320, 170
local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(20, 32, 48)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local BLUE   = mr.rgb(95, 168, 232)
local GOLD   = mr.rgb(255, 214, 102)
local SPARK  = mr.rgb(244, 102, 102)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local WHITE  = mr.rgb(255, 255, 255)

local COLS, ROWS = 10, 4
local BW, BH, GAP = 28, 10, 2
local OX = (W - (COLS * BW + (COLS - 1) * GAP)) // 2
local OY = 26

local ROW_COL = { FOX, BLUE, CLOVER, GOLD }
local ROW_PTS = { 40, 30, 20, 10 }

local state = "title" -- "title" | "serve" | "play" | "win" | "over"
local pad_x = 160
local pad_vx = 0
local pad_w = 50
local pad_y = 152
local bx, by = 160, 144
local bvx, bvy = 2.2, -2.5
local score, best, lives, level = 0, 0, 3, 1
local bricks = {}
local bricks_left = 0

local function build_level()
  bricks = {}
  bricks_left = 0
  for r = 1, ROWS do
    bricks[r] = {}
    for c = 1, COLS do
      local alive = true
      if level % 2 == 0 and (r + c) % 4 == 0 then
        alive = false
      end
      bricks[r][c] = alive
      if alive then bricks_left = bricks_left + 1 end
    end
  end
end

local function reset_ball()
  bx = pad_x
  by = pad_y - 7
  local dir = (score % 2 == 0) and 1 or -1
  local spd = 2.2 + math.min(1.6, (level - 1) * 0.35)
  bvx = dir * spd
  bvy = -(spd + 0.3)
end

local function start_game(keep_level)
  if not keep_level then
    score = 0
    lives = 3
    level = 1
  end
  pad_x = 160
  pad_vx = 0
  build_level()
  reset_ball()
  state = "serve"
end

local function draw_hud()
  mr.text(8, 5, "SCORE " .. score, TEXT, 8, BG)
  mr.text(98, 5, "BEST " .. best, FOX, 8, BG)
  mr.text(182, 5, "LV " .. level, CLOVER, 8, BG)
  for i = 1, 3 do
    mr.fill_circle(280 + (i - 1) * 12, 9, 3, i <= lives and SPARK or LINE)
  end
  mr.line(0, 18, W - 1, 18, LINE)
end

local function draw_world()
  mr.clear(BG)
  draw_hud()
  for r = 1, ROWS do
    for c = 1, COLS do
      if bricks[r][c] then
        local x = OX + (c - 1) * (BW + GAP)
        local y = OY + (r - 1) * (BH + GAP)
        mr.rect(x, y, BW, BH, ROW_COL[r], 2)
      end
    end
  end
  -- Paddle
  local px = math.floor(pad_x - pad_w / 2)
  mr.rect(px, pad_y, pad_w, 7, CLOVER, 3)
  mr.line(px + 6, pad_y + 1, px + pad_w - 6, pad_y + 1, WHITE)
  -- Ball
  mr.fill_circle(math.floor(bx), math.floor(by), 3, WHITE)
end

local function draw_title()
  mr.clear(BG)
  mr.line(0, 18, W - 1, 18, LINE)
  for r = 1, 3 do
    for c = 1, COLS do
      local x = OX + (c - 1) * (BW + GAP)
      local y = 26 + (r - 1) * 10
      mr.rect(x, y, BW, 8, ROW_COL[r], 2)
    end
  end
  mr.text(82, 66, "Fox", FOX, 15, BG)
  mr.text(120, 66, "Breaker", CLOVER, 15, BG)
  mr.rect(62, 92, 196, 36, CARD, 6)
  mr.text(80, 100, "turn dial: move paddle", MUTED, 8, CARD)
  mr.text(84, 113, "click: launch   hold: exit", CLOVER, 8, CARD)
  mr.rect(135, 148, 50, 7, CLOVER, 3)
  mr.flush()
end

local function draw_overlay(title, col, sub)
  draw_world()
  mr.rect(58, 52, 204, 68, CARD, 8)
  mr.text(112, 62, title, col, 15, CARD)
  mr.text(92, 84, "SCORE " .. score .. "  BEST " .. best, TEXT, 8, CARD)
  mr.text(82, 102, sub, CLOVER, 8, CARD)
  mr.flush()
end

local function update()
  -- Paddle inertia
  pad_x = pad_x + pad_vx
  pad_vx = pad_vx * 0.70
  local half = pad_w / 2
  if pad_x < half + 4 then pad_x = half + 4; pad_vx = 0 end
  if pad_x > W - half - 4 then pad_x = W - half - 4; pad_vx = 0 end

  if state == "serve" then
    bx = pad_x
    by = pad_y - 7
    return
  end

  if state ~= "play" then return end

  bx = bx + bvx
  by = by + bvy

  -- Walls
  if bx <= 4 then bx = 4; bvx = math.abs(bvx) end
  if bx >= W - 5 then bx = W - 5; bvx = -math.abs(bvx) end
  if by <= 22 then by = 22; bvy = math.abs(bvy) end

  -- Paddle bounce
  if bvy > 0 and by >= pad_y - 4 and by <= pad_y + 6 and
     math.abs(bx - pad_x) <= half + 4 then
    local hit = (bx - pad_x) / half
    bvx = hit * 3.4
    if math.abs(bvx) < 0.7 then
      bvx = (hit >= 0) and 0.9 or -0.9
    end
    bvy = -math.abs(bvy)
    by = pad_y - 4
  end

  -- Bricks
  for r = 1, ROWS do
    for c = 1, COLS do
      if bricks[r][c] then
        local x = OX + (c - 1) * (BW + GAP)
        local y = OY + (r - 1) * (BH + GAP)
        if bx + 3 >= x and bx - 3 <= x + BW and
           by + 3 >= y and by - 3 <= y + BH then
          bricks[r][c] = false
          bricks_left = bricks_left - 1
          score = score + ROW_PTS[r]
          if score > best then best = score end
          -- Reflect on shallow axis
          local overlap_x = math.min((bx + 3) - x, (x + BW) - (bx - 3))
          local overlap_y = math.min((by + 3) - y, (y + BH) - (by - 3))
          if overlap_x < overlap_y then
            bvx = -bvx
          else
            bvy = -bvy
          end
          if bricks_left <= 0 then
            state = "win"
          end
          return
        end
      end
    end
  end

  -- Bottom out
  if by > H + 4 then
    lives = lives - 1
    if lives <= 0 then
      state = "over"
    else
      reset_ball()
      state = "serve"
    end
  end
end

draw_title()

while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      return
    elseif ev == "left" then
      pad_vx = pad_vx - 8.0
    elseif ev == "right" then
      pad_vx = pad_vx + 8.0
    elseif ev == "click" then
      if state == "title" or state == "over" then
        start_game(false)
      elseif state == "win" then
        level = level + 1
        start_game(true)
      elseif state == "serve" then
        state = "play"
      end
    end
  end

  if state == "play" or state == "serve" then
    update()
    if state == "win" then
      draw_overlay("CLEAR!", GOLD, "click: next level   hold: exit")
    elseif state == "over" then
      draw_overlay("GAME OVER", SPARK, "click: play again   hold: exit")
    else
      draw_world()
      if state == "serve" then
        mr.text(112, 118, "click to launch", GOLD, 8, BG)
      end
      mr.flush()
    end
    mr.sleep(28)
  else
    mr.sleep(40)
  end
end
