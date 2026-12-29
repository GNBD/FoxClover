-- FoxClover Mini-Game: Clover Snake (fox_snake.lua)
-- Classic Snake tuned for a single rotary dial!
-- Turn dial LEFT = turn counter-clockwise (90 deg)
-- Turn dial RIGHT = turn clockwise (90 deg)
-- Radio keeps playing in the background.
-- Controls: Turn dial = steer 90 deg | Click = start/restart | Long = exit

local W, H = 320, 170
local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(20, 32, 48)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local LEAF_L = mr.rgb(154, 232, 162)
local GOLD   = mr.rgb(255, 214, 102)
local SPARK  = mr.rgb(244, 102, 102)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)

local CELL = 10
local GX, GY = 10, 22
local GW, GH = 30, 14

local seed = (mr.millis() % 65521) + 31
local function rnd(n)
  seed = (seed * 25173 + 13849) % 65536
  return (seed % n)
end

-- Directions: 0=Right, 1=Down, 2=Left, 3=Up
local DX = { [0] = 1, [1] = 0, [2] = -1, [3] = 0 }
local DY = { [0] = 0, [1] = 1, [2] = 0, [3] = -1 }

local state = "title"  -- "title" | "play" | "over"
local snake = {}
local dir = 0
local turn_queue = 0
local food = { x = 20, y = 7, gold = false }
local score, best = 0, 0
local last_step = 0

local function on_snake(x, y)
  for i = 1, #snake do
    if snake[i].x == x and snake[i].y == y then
      return true
    end
  end
  return false
end

local function spawn_food()
  for _ = 1, 200 do
    local x = rnd(GW)
    local y = rnd(GH)
    if not on_snake(x, y) then
      food = { x = x, y = y, gold = (rnd(10) == 0) }
      return
    end
  end
end

local function start_game()
  snake = {
    { x = 10, y = 7 },
    { x = 9,  y = 7 },
    { x = 8,  y = 7 },
    { x = 7,  y = 7 },
  }
  dir = 0
  turn_queue = 0
  score = 0
  spawn_food()
  state = "play"
  last_step = mr.millis()
end

local function draw_cell(cx, cy, col, r)
  local px = GX + cx * CELL + 1
  local py = GY + cy * CELL + 1
  mr.rect(px, py, CELL - 2, CELL - 2, col, r or 2)
end

local function draw_food()
  local px = GX + food.x * CELL + 5
  local py = GY + food.y * CELL + 5
  if food.gold then
    mr.fill_circle(px, py, 3, GOLD)
    mr.pixel(px, py, TEXT)
  else
    mr.fill_circle(px - 2, py - 2, 2, CLOVER)
    mr.fill_circle(px + 2, py - 2, 2, CLOVER)
    mr.fill_circle(px - 2, py + 2, 2, CLOVER)
    mr.fill_circle(px + 2, py + 2, 2, CLOVER)
    mr.pixel(px, py, LEAF_L)
  end
end

local function draw_hud()
  mr.text(8, 5, "SCORE " .. score, TEXT, 8, BG)
  mr.text(106, 5, "BEST " .. best, FOX, 8, BG)
  mr.text(204, 5, "LEN " .. #snake, CLOVER, 8, BG)
  local arrows = { [0] = "DIR:R", [1] = "DIR:D", [2] = "DIR:L", [3] = "DIR:U" }
  mr.text(274, 5, arrows[dir], MUTED, 8, BG)
  mr.line(0, 18, W - 1, 18, LINE)
end

local function draw_play()
  mr.clear(BG)
  draw_hud()
  mr.rect(GX - 2, GY - 2, GW * CELL + 4, GH * CELL + 4, CARD, 4)
  draw_food()
  for i = #snake, 1, -1 do
    local s = snake[i]
    local col = (i == 1) and FOX or ((i % 2 == 0) and CLOVER or LEAF_L)
    draw_cell(s.x, s.y, col, i == 1 and 3 or 2)
  end
  mr.flush()
end

local function draw_title()
  mr.clear(BG)
  mr.line(0, 18, W - 1, 18, LINE)
  mr.text(86, 36, "Clover", CLOVER, 15, BG)
  mr.text(154, 36, "Snake", FOX, 15, BG)
  -- Cute preview snake
  for i = 0, 5 do
    mr.rect(108 + i * 16, 62, 12, 10, i == 5 and FOX or CLOVER, 3)
  end
  mr.rect(58, 86, 204, 48, CARD, 6)
  mr.text(72, 94, "turn LEFT  : turn counter-CW", MUTED, 8, CARD)
  mr.text(72, 106, "turn RIGHT : turn clockwise", MUTED, 8, CARD)
  mr.text(86, 120, "click: start   hold: exit", CLOVER, 8, CARD)
  mr.flush()
end

local function draw_over()
  draw_play()
  mr.rect(60, 50, 200, 70, CARD, 8)
  mr.text(114, 60, "GAME OVER", SPARK, 15, CARD)
  mr.text(88, 84, "SCORE " .. score .. "   BEST " .. best, TEXT, 8, CARD)
  mr.text(84, 102, "click: play again   hold: exit", CLOVER, 8, CARD)
  mr.flush()
end

local function step()
  if turn_queue ~= 0 then
    dir = (dir + turn_queue) % 4
    turn_queue = 0
  end
  local head = snake[1]
  local nx = (head.x + DX[dir]) % GW
  local ny = (head.y + DY[dir]) % GH

  -- Self collision (tail leaves unless eating)
  local eating = (nx == food.x and ny == food.y)
  local check_n = eating and #snake or (#snake - 1)
  for i = 1, check_n do
    if snake[i].x == nx and snake[i].y == ny then
      state = "over"
      draw_over()
      return
    end
  end

  table.insert(snake, 1, { x = nx, y = ny })
  if eating then
    score = score + (food.gold and 30 or 10)
    if score > best then best = score end
    spawn_food()
  else
    table.remove(snake)
  end
  draw_play()
end

draw_title()

while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      return
    elseif ev == "left" and state == "play" then
      turn_queue = -1
    elseif ev == "right" and state == "play" then
      turn_queue = 1
    elseif ev == "click" then
      if state == "title" or state == "over" then
        start_game()
        draw_play()
      end
    end
  end

  if state == "play" then
    local now = mr.millis()
    local interval = math.max(95, 190 - math.floor(score / 40) * 12)
    if now - last_step >= interval then
      last_step = now
      step()
    end
  end
  mr.sleep(20)
end
