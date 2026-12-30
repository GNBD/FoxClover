-- FoxClover Morse (CW) Paddle Translator (fox_morse.lua)
-- Requires FoxClover 2.2.0+ (uses mr.text(..., bg)).
-- Strictly under FoxClover's DISPLAY_CMD_MAX=192 queue (~45 cmds/frame!).
--
-- Controls:
--   Turn Left  : Dot  (.)
--   Turn Right : Dash (-)
--   Click      : Commit letter  (or insert Space if pattern buffer is empty)
--   Auto       : Commits current letter after 1.2s pause (with progress bar)
--   Long press : Exit

local W, H = 320, 170

-- FoxClover dark palette
local BG     = mr.rgb(10, 16, 26)
local CARD   = mr.rgb(19, 31, 48)
local CARD2  = mr.rgb(13, 21, 33)
local LINE   = mr.rgb(42, 60, 84)
local FOX    = mr.rgb(192, 178, 248)
local CLOVER = mr.rgb(106, 216, 120)
local TEXT   = mr.rgb(242, 248, 255)
local MUTED  = mr.rgb(142, 164, 192)
local GOLD   = mr.rgb(255, 212, 82)
local CORAL  = mr.rgb(240, 102, 102)
local DIM    = mr.rgb(30, 44, 64)

-- Complete ITU International Morse table (A-Z, 0-9, common punctuation & SOS)
local MORSE = {
  [".-"]    = "A", ["-.."]   = "D", ["..-."]  = "F", ["--."]   = "G",
  ["...."]  = "H", [".."]    = "I", [".---"]  = "J", ["-.-"]   = "K",
  [".-.."]  = "L", ["--"]    = "M", ["-."]    = "N", ["---"]   = "O",
  [".--."]  = "P", ["--.-"]  = "Q", [".-."]   = "R", ["..."]   = "S",
  ["-"]     = "T", ["..-"]   = "U", ["...-"]  = "V", [".--"]   = "W",
  ["-..-"]  = "X", ["-.--"]  = "Y", ["--.."]  = "Z", ["-..."]  = "B",
  ["-.-."]  = "C", ["."]     = "E",
  ["-----"] = "0", [".----"] = "1", ["..---"] = "2", ["...--"] = "3",
  ["....-"] = "4", ["....."] = "5", ["-...."] = "6", ["--..."] = "7",
  ["---.."] = "8", ["----."] = "9",
  [".-.-.-"] = ".", ["--..--"] = ",", ["..--.."] = "?", ["-..-."] = "/",
  ["-...-"]  = "=", [".-.-."]  = "+",
  ["...---..."] = "SOS",
}

local AUTO_MS = 1250
local MAX_BUF = 9
local MAX_TEXT = 40

local pattern = ""
local out_text = ""
local last_input_ms = 0
local last_bar_w = -1
local need_bg = true
local ui_dirty = true

local function decode(p)
  if p == "" then return "" end
  return MORSE[p] or "?"
end

local function next_branch_hint(p)
  if p == "" then
    return "L: DOT (.) = E    R: DASH (-) = T", "TRY: ... --- ... (SOS)"
  end
  local dot_c = MORSE[p .. "."] or ""
  local dsh_c = MORSE[p .. "-"] or ""
  local l1
  if dot_c ~= "" and dsh_c ~= "" then
    l1 = "NEXT  L(.): " .. dot_c .. "    R(-): " .. dsh_c
  elseif dot_c ~= "" then
    l1 = "NEXT  L(.): " .. dot_c .. "    R(-): --"
  elseif dsh_c ~= "" then
    l1 = "NEXT  L(.): --    R(-): " .. dsh_c
  else
    -- Check if any longer valid code starts with p
    local has_dot, has_dsh = false, false
    local lp = #p
    for code, _ in pairs(MORSE) do
      if #code > lp and string.sub(code, 1, lp) == p then
        local nxt = string.sub(code, lp + 1, lp + 1)
        if nxt == "." then has_dot = true else has_dsh = true end
      end
    end
    if has_dot or has_dsh then
      l1 = "KEEP GOING:  " .. (has_dot and "L(.) " or "") .. (has_dsh and "R(-)" or "")
    else
      l1 = "CLICK TO COMMIT  (AUTO 1.2s)"
    end
  end
  local cur_ch = decode(p)
  local l2 = (cur_ch ~= "?") and ("NOW: " .. p .. " = " .. cur_ch .. "   CLICK: OK") or ("UNKNOWN: " .. p .. "   CLICK: CLEAR")
  return l1, l2
end

local function commit_pattern(from_click)
  if pattern == "" then
    if from_click then
      if #out_text > 0 and string.sub(out_text, -1) ~= " " then
        out_text = out_text .. " "
        if #out_text > MAX_TEXT then out_text = string.sub(out_text, -MAX_TEXT) end
      end
      ui_dirty = true
    end
    return
  end
  local ch = MORSE[pattern]
  if ch then
    out_text = out_text .. ch
    if #out_text > MAX_TEXT then
      out_text = string.sub(out_text, -MAX_TEXT)
    end
  else
    mr.toast("UNKNOWN " .. pattern)
  end
  pattern = ""
  last_bar_w = -1
  ui_dirty = true
end

local function draw_header()
  mr.rect(0, 0, W, 19, BG, 0)
  mr.text(8, 5, "FOX", FOX, 8, BG)
  mr.text(34, 5, "CW", CLOVER, 8, BG)
  mr.text(62, 5, "MORSE PADDLE", MUTED, 8, BG)
  mr.rect(246, 2, 66, 14, CARD, 4)
  mr.text(255, 5, "LEN " .. #out_text, FOX, 8, CARD)
  mr.line(0, 19, W - 1, 19, LINE)
end

-- Draw bold geometric dots & dashes inside card (y 71..106)
local function draw_symbols()
  mr.rect(14, 78, 206, 24, CARD, 0)
  if pattern == "" then
    mr.text(16, 86, "TURN LEFT (.)  OR  RIGHT (-)", MUTED, 8, CARD)
    return
  end
  local x = 16
  for i = 1, #pattern do
    local s = string.sub(pattern, i, i)
    if s == "." then
      mr.fill_circle(x + 6, 90, 5, CLOVER)
      x = x + 18
    else
      mr.rect(x, 85, 22, 10, GOLD, 4)
      x = x + 28
    end
    if x > 210 then break end
  end
end

local function draw_progress(now)
  local bar_x, bar_y, bar_w_max = 12, 109, W - 24
  local w = 0
  if pattern ~= "" then
    local elapsed = now - last_input_ms
    local rem = 1.0 - (elapsed / AUTO_MS)
    if rem < 0 then rem = 0 end
    if rem > 1 then rem = 1 end
    w = math.floor(rem * bar_w_max)
  end
  if w == last_bar_w and not ui_dirty and not need_bg then return false end
  last_bar_w = w
  mr.rect(bar_x, bar_y, bar_w_max, 3, DIM, 0)
  if w > 0 then
    mr.rect(bar_x, bar_y, w, 3, FOX, 0)
  end
  return true
end

local function draw_all(now)
  if need_bg then
    mr.clear(BG)
    draw_header()
    -- Output text box
    mr.rect(6, 24, W - 12, 42, CARD2, 5)
    -- Current symbol / preview card
    mr.rect(6, 71, W - 12, 44, CARD, 5)
    -- Hint box
    mr.rect(6, 120, W - 12, 30, CARD2, 4)
    -- Bottom controls
    mr.text(8, 155, "L:DOT  R:DASH  CLICK:OK/SPACE  HOLD:EXIT", MUTED, 8, BG)
    need_bg = false
    ui_dirty = true
  end

  if ui_dirty then
    ui_dirty = false
    draw_header()

    -- Decoded output (2 crisp lines, up to 20 chars/line)
    mr.rect(10, 27, W - 20, 36, CARD2, 0)
    if out_text == "" then
      mr.text(14, 38, "READY...", MUTED, 15, CARD2)
    else
      local l1 = out_text
      local l2 = ""
      if #out_text > 20 then
        l1 = string.sub(out_text, 1, 20)
        l2 = string.sub(out_text, 21)
      end
      mr.text(14, 29, l1, TEXT, 15, CARD2)
      if l2 ~= "" then
        mr.text(14, 46, l2, TEXT, 15, CARD2)
      end
    end

    -- Symbol dots & dashes
    draw_symbols()

    -- Big live decoded preview character on the right
    mr.rect(228, 74, 80, 32, CARD, 0)
    mr.line(224, 77, 224, 105, LINE)
    local ch = decode(pattern)
    if ch == "" then
      mr.text(258, 86, "-", MUTED, 15, CARD)
    elseif #ch > 1 then
      -- e.g. SOS
      mr.text(242, 83, ch, CLOVER, 15, CARD)
    else
      mr.text(256, 76, ch, (ch == "?") and CORAL or GOLD, 26, CARD)
    end

    -- Binary-tree hints
    mr.rect(10, 123, W - 20, 24, CARD2, 0)
    local h1, h2 = next_branch_hint(pattern)
    mr.text(14, 125, h1, CLOVER, 8, CARD2)
    mr.text(14, 136, h2, MUTED, 8, CARD2)

    draw_progress(now)
    mr.flush()
    return
  end

  if draw_progress(now) then
    mr.flush()
  end
end

-- Initial draw
draw_all(mr.millis())

-- Main loop
while true do
  while true do
    local ev = mr.poll_input()
    if not ev then break end
    if ev == "long" then
      return
    elseif ev == "left" then
      if #pattern < MAX_BUF then
        pattern = pattern .. "."
        last_input_ms = mr.millis()
        ui_dirty = true
      end
    elseif ev == "right" then
      if #pattern < MAX_BUF then
        pattern = pattern .. "-"
        last_input_ms = mr.millis()
        ui_dirty = true
      end
    elseif ev == "click" then
      commit_pattern(true)
    end
  end

  local now = mr.millis()
  if pattern ~= "" and (now - last_input_ms >= AUTO_MS) then
    commit_pattern(false)
  end

  draw_all(now)
  mr.sleep(30)
end
