# FoxClover Add-on Development Guide — Rules & Real Pitfalls (v2.2.5)

Practical rules for Lua add-ons that run reliably on **FoxClover v2.2.5**. Every limit below was checked against the current firmware source (`v2/components/display/display.cpp`, `v2/main/lua_mr.c`, `v2/main/addons.c`, `v2/main/adc_theory.h`) and [`v2/docs/lua-api.md`](../v2/docs/lua-api.md).

## 1. Display command queue: 2048 commands / 16,384 chars in 2.2.5 (512 / 8,192 in 2.2.2, 192 in 2.2.1) — batch, don't redraw everything

An add-on task does not own the screen. Every draw call (`mr.clear`, `mr.rect`, `mr.text`, `mr.line`, `mr.circle`, `mr.fill_circle`, `mr.pixel`, `mr.scroll_rect`, `mr.flush`) is pushed into a display command queue (`v2/components/display/display.cpp`). The UI task drains that queue separately.

- **FoxClover 2.2.5:** `DISPLAY_CMD_MAX = 2048` commands, `DISPLAY_TEXT_MAX = 16,384` text bytes, both in PSRAM (0 B internal RAM).
- **FoxClover 2.2.2:** `DISPLAY_CMD_MAX = 512` commands, `DISPLAY_TEXT_MAX = 8,192` text bytes.
- **FoxClover 2.2.1:** `DISPLAY_CMD_MAX = 192` commands, `DISPLAY_TEXT_MAX = 3072` text bytes.

If more commands are waiting than the queue holds, the overflow is **dropped silently** (`s_cmd_dropped++`). On screen that looks like dashed or missing lines, text that never appears, partial frames, and lag.

**2.2.5 diagnostics:** `mr.disp_dropped()` returns how many draw requests have been dropped so far — a waterfall/spectrum add-on can poll it and slow its frame rate or redraw fewer cells when it grows. `mr.flush(true)` (sync flush) waits until everything queued before it has actually reached the panel (at most **150 ms**, bails out on an exit request) and returns `true` (flushed) / `false` (timeout or exit). Plain `mr.flush()` is still the immediate async call.

**Three real-world rules (found in third-party add-on testing):**

1. **Never redraw the whole screen every frame** — especially in a polling loop that runs every few hundred ms. Draw the static layout (header, cards, labels, footer) once, then redraw only the changed rectangles/text on each tick. Redrawing everything each frame makes rendering noticeably sluggish and floods the queue.
2. **Avoid per-tile `mr.flush()` during the initial screen draw.** If you flush inside a loop while drawing tiles/cards one by one, they visibly pop in sequentially. Batch the static frame first, then call `mr.flush()` once. Only if the static frame is huge should you split it into about **2 chunks of <= 140–150 commands** (a safe ceiling for the old 192-command queue in 2.2.1) and flush between them. 2.2.2's 512-command / 8,192-byte queue gives much more headroom, but batching still avoids sequential pop-in.
3. **For scrolling regions use `mr.scroll_rect(x, y, w, h, dx, dy[, fill_col])`.** It shifts the pixels inside the rectangle in **one deferred command** (positive dx/dy moves right/down; vacated area is filled with `fill_col`, default `COLOR_BG`) — ideal for waterfalls. Do not redraw every row.

```lua
-- BAD: one frame queues 250+ commands; the tail is dropped on 2.2.1
-- and the frame turns sluggish on 2.2.2
for i = 1, 60 do
  mr.rect(8 + i * 5, 40, 4, 90, CARD2, 0)
  mr.rect(8 + i * 5, 40, 4, rssi * 2, col, 0)
  mr.text(8 + i * 5, 132, "12", MUTED, 8, CARD2)
end
mr.flush()
```

```lua
-- BAD: flushing inside the tile loop makes tiles pop in one by one
for i = 1, 20 do
  draw_tile(i)
  mr.flush()          -- visible sequential pop-in
end
```

```lua
-- GOOD: draw the whole static frame first, flush once
for i = 1, 20 do draw_tile(i) end   -- if this exceeds ~140-150 cmds,
mr.flush()                          -- split into 2 chunks and flush between them

-- GOOD: per-tick updates only redraw the two bars that moved
if need_bg then
  for i = 1, 60 do mr.rect(8 + i * 5, 40, 4, 90, CARD2, 0) end
  mr.flush()          -- ~60 cmds, then the UI task drains them
  need_bg = false
end
draw_bar(prev_i)      -- ~3 cmds
draw_bar(cur_i)       -- ~3 cmds
mr.flush()
```

```lua
-- GOOD: waterfall scrolls with one command instead of redrawing rows
mr.scroll_rect(VIEW_X, TOP, VIEW_W, VIEW_H, 0, 1, BG)  -- shift down 1 px
mr.rect(NEW_X, TOP, 1, VIEW_H, signal_col, 0)          -- draw only the new row/col
mr.flush()
```

## 2. `mr.text(x, y, s, col, sz, bg)`: pass `bg`, and only 3 font sizes exist

From `l_text()` in `v2/main/lua_mr.c`:

- The 6th argument `bg` is optional. If you omit it, the text is painted on a `UI_BG` (screen background) box. Over a card, chip or pill of another color, that leaves a visible rectangle behind every string. **Pass the surface color as `bg`** whenever the surface is not the screen background.
- `sz` maps to exactly three fonts:

| `sz` | Font | Line height | Typical use |
|---|---|---|---|
| `<= 8` | TINY | 10 px | top bar, labels, hints, values |
| `9..25` | SMALL | 16 px | titles, list rows (default when `sz` is omitted: 15) |
| `>= 26` | LARGE | 32 px | big frequency / value readouts |

There is no in-between size. `sz = 10`, `11`, `12` or `13` all render the same 16 px SMALL font, so they will not shrink a tight layout — use `8` or below for small text and `26` or above for big text.

For alignment, don't guess with `#s * 6`: in 2.2.2 `mr.text_w(s, sz)` returns the real rendered pixel width for the same font tier, Korean and Cyrillic wide glyphs included (right-align with `x - mr.text_w(s, sz)`).

```lua
-- BAD: bg omitted -> a screen-colored box cuts through the card
mr.rect(6, 24, 308, 42, CARD, 5)
mr.text(14, 36, "READY", TEXT, 15)

-- GOOD: same color as the card behind it
mr.rect(6, 24, 308, 42, CARD, 5)
mr.text(14, 36, "READY", TEXT, 15, CARD)
```

## 3. `mr.http_get()` size / timeout limits, and `/flash` is read-only

- `mr.http_get(url[, max])` returns `body, status, reason`.
- `max` is the body cap: **default 4,096 bytes**, clamped to 64..**65,536 bytes (64 KiB)** in **2.2.2** (it was 16,384 bytes in 2.2.1). The response buffer is allocated in PSRAM on call and freed before returning. A larger response is truncated, so JSON over 64 KB will not parse as one object. Ask for only what you need (`mr.http_get(url, 512)`) or choose endpoints with smaller payloads.
- The HTTP client's `timeout_ms` is **10,000 ms (10 s)** in **2.2.2** (it was 8,000 ms in 2.2.1) — an inactivity/read wait, not a total-duration cap. A server that stays silent for 10 s fails with a short reason; up to 3 redirects (301/302/303/307/308) are followed.
- Network needs Wi-Fi: put `-- @wifi` at the top of the file (or call `mr.wifi_on()`). In add-on mode Wi-Fi is off by default, and `http_get` returns `nil, "Wi-Fi is off"` when it is not up.
- `/flash` is **read-only from Lua**: `mr.fs_write`, `mr.fs_append`, `mr.fs_remove` and `mr.fs_mkdir` always return `nil, "read-only add-on"`. Upload files through the Web UI **Files** tab / `/api/files`. `mr.fs_read()` returns up to **128 KiB** in 2.2.2 (64 KiB in 2.2.1).
- **2.2.5 per-add-on store (no Root needed):** `mr.store_get(key[, default])` / `mr.store_set(key, val)` (`nil` value deletes the key). The only file is `/flash/addons/.data/<file stem>.kv`, isolated to that add-on (sanitized stem; no path traversal, no cross add-on access). Caps: **4096 B** total per add-on, key 32 B (`[A-Za-z0-9_.-]`), value 256 B. Strings, numbers and booleans are supported; while running the state lives in PSRAM and is flushed to flash **once on add-on exit only when something changed**.

## 4. `mr.set_band(i)` raises an error; prefer string mode names

- `mr.set_band(idx)` with `idx < 0` or `idx >= band_count` does **not** return `false` — it raises a Lua error (`E_ARG: band index`). When cycling or probing bands, wrap it:

```lua
if not pcall(mr.set_band, idx) then
  -- out of range: wrap around or restore
end
```

- `mr.set_mode(v)` accepts a number `0..3` or a string `"FM"`, `"AM"`, `"LSB"`, `"USB"` (case-insensitive). Prefer the **string names** so a band/mode table reorder cannot silently pick the wrong mode. An unknown name or an index outside 0..3 raises `E_ARG: mode name` / `E_ARG: mode index`. On a band whose default mode is FM, `set_mode` stays in FM.
- `mr.get_mode()` returns `index, badge_string` (for example `0, "FM"`); use the second value for display and comparisons.

## 5. Live RSQ, tuning settle time, and mute hygiene

- `mr.read_rsq()` returns `{ rssi =, snr =, valid =, freq_hz = }` (FoxClover **2.2.1+**; on 2.2.0 use `mr.get_rssi()` / `mr.get_snr()`). It reads RSSI and SNR from the SI4732 in one RSQ_STATUS command. The value is cached for 20 ms, and the cache is invalidated immediately when `mr.set_freq`, `mr.set_band` or `mr.set_mode` changes tuning.
- **Do NOT gate RSSI/SNR meter or waterfall rendering behind `r.valid`.** On weak stations `r.valid` can be `false` even while `rssi` and `snr` are useful live readings. Show the numbers and bars directly — use `r.valid` only if you want an extra "tuned station" badge.

```lua
-- GOOD: always render the live numbers/bars; valid is only a badge hint
local r = mr.read_rsq()
local rssi, snr = r.rssi or 0, r.snr or 0
draw_bar(rssi, snr)                    -- show weak signals too
if r.valid then draw_badge("TUNED") end

-- BAD: hides every weak signal behind the flag
if r.valid then draw_bar(r.rssi, r.snr) end
```

- After `mr.set_freq(hz)`, let the tuner settle for **~22–30 ms** (`mr.sleep(22)` to `mr.sleep(30)`) before reading RSQ. The example scanners use 22–28 ms per step; reading too early can return the previous channel's value.
- Mute while sweeping: `mr.set_mute(true)` before the scan, then restore `mr.set_mute(orig_mute)` and `mr.set_freq(orig_freq)` when the user leaves the sweep page or exits.
- FoxClover 2.2.1+ restores the pre-add-on **mute** state when an add-on ends, but frequency and volume changes stay as the add-on left them. Save `orig_freq = mr.get_freq()` and `orig_mute = mr.get_mute()` at startup and restore them yourself on `"long"`.

## 6. Memory fragmentation: `LOW MEM: task`

- The Lua heap (PSRAM, cap **1 MiB** in 2.2.2 — 512 KiB in 2.2.1, `LUA_MEM_LIMIT`) and the script buffer (PSRAM, **128 KiB** max in 2.2.2 — 64 KiB in 2.2.1, `ADDON_SCRIPT_MAX`) have room; the bottleneck is the add-on FreeRTOS task stack, which must come from **internal RAM**. `addons.c` tries **16 KB → 12 KB → 10 KB** and gives up with `LOW MEM: task (16K need, free N, blk M)` if none fits.
- In 2.2.2, `addons_run_path()` waits up to **400 ms** for the previous `addon_app` task to be reclaimed (`vTaskDelete` via the idle task) and for the largest internal free block to reach **16 KB** before creating the next task. If it is still tight, the stack ladder runs and the error message reports the honest free / largest-block bytes.
- Internal RAM still returns asynchronously. Starting several add-ons quickly back-to-back, or launching right after Wi-Fi/BLE was shut down, can hit this even though each script is small. Wait a moment between launches; the firmware pauses 50 ms after taking Wi-Fi/BLE down.
- Keep scripts compact (well under 128 KiB) and do not allocate in the draw loop: build tables once, reuse them, avoid string-concatenation-heavy loops. Each run has an **8,000,000 instruction budget**; exceeding it ends the add-on with `E_BUDGET`.

## 7. Hardware boundaries and public distribution rules

- **No audio capture in Lua.** On the stock board the SI4732's audio output goes to the amplifier and is not wired to an ESP32-S3 ADC input, so an add-on cannot sample audio. Audio FFTs and digital-mode decoders are not possible in Lua; spectrum, waterfall and VU tools are built from RF readings (RSSI/SNR via `mr.read_rsq()`), not audio.
- **GPIO (Root only).** Usable GPIO pins are 11, 12, 13, 14, 22, 23, 24, 25.
- **ADC2 test sampler (Root only, EXPERIMENTAL / UNVERIFIED on hardware — theory test only).** `mr.adc_sample(pin[, count, rate_hz])` in 2.2.2 reads raw ADC2 samples on GPIO 11..14 (`GPIO11 = ADC2_CH0`). `count` 16..1024, `rate_hz` 100..20000 (clamped, at most ~1 s). ADC2 is shared with the Wi-Fi radio, so with Wi-Fi active it refuses with `nil, "wifi active (ADC2 conflict)"`; turn Wi-Fi off (or don't use `-- @wifi`) first. Hardware timing and accuracy have not been verified on a device yet.
- **Unknown sources.** Anyone installing a third-party `.lua` must first turn on **Add-ons → Add-on Settings → Unknown sources**. While it is off, the add-on is blocked with `Unknown sources is off`. Root is not required for these examples; Root-only calls return `nil, "root required: <api>"` without stopping the script.
- **No personal data in shared scripts.** Never hardcode your own GPS coordinates, addresses or callsigns in an add-on you publish. Put a clearly marked constant at the top (as `fox_weather_dx.lua` does with its default Seoul `LAT` / `LON`) so each user sets their own location. In 2.2.2, `mr.get_location()` returns `{ lat, lon, name }` from the radio's stored weather/location setting so scripts don't need a hardcoded default at all.
- **Exit cleanly.** Handle `"long"` in the input loop (or return from the script) and wrap risky calls in `pcall`. A failing add-on shows a **non-fatal fullscreen error screen** (black background, red `! ERROR !` / `ADD-ON ERROR`, white wrapped message up to 160 B in 6 lines, muted `Press button to close`) instead of rebooting. Since **2.2.5** the radio audio keeps playing, the screen never auto-closes, and only a fresh button press (click or long press) returns to the radio screen; the old 0.6 s toast (clipped to 39 chars) is no longer used for errors. Restoring radio state (frequency, mute) is your script's job.
- **Saving settings in 2.2.2.** While an add-on runs, transient tuning calls (`mr.set_freq`, `mr.set_band`, `mr.set_mode`, `mr.set_vol`, …) no longer trigger automatic NVS saves (protected flash lifetime; no `SAVE` chip over the add-on screen). Only explicit `mr.save_settings()` and `mr.preset_save()` save during an add-on; automatic saving resumes after the add-on ends.

## 8. New APIs in 2.2.2 — all 7 at a glance

Seven Lua APIs were added in **FoxClover 2.2.2**. Full argument and return specs plus examples live in [`v2/docs/lua-api.md`](../v2/docs/lua-api.md).

| API | Returns | In one line |
|---|---|---|
| `mr.scroll_rect(x, y, w, h, dx, dy[, fill_col])` | — | Shifts the pixels inside the rectangle in **one deferred command** (positive dx/dy moves right/down; vacated area takes `fill_col`, default `COLOR_BG`). Made for waterfalls |
| `mr.text_w(s[, sz])` | pixel width | Width of `s` as `mr.text()` would render it in the same font tier (`sz <= 8` TINY, `9..25` SMALL, `>= 26` LARGE), Korean/Cyrillic wide cells included — use it instead of `#s * 6` for right/center alignment |
| `mr.get_lang()` | string | Active language code (`"en"`, `"ko"`, `"ru"`, `"de"`, `"pt"`, external pack code) |
| `mr.get_band_range()` | `min_hz, max_hz, step_hz` | Current band's start, end and default step in Hz — no need to hardcode FM `87.5..108 MHz` or `100 kHz` |
| `mr.get_location()` | `{ lat=, lon=, name= }` | Stored weather/location setting: `"lat,lon"` as-is, a city name with its last resolved coordinates, or the neutral Seoul default when empty |
| `mr.get_solar()` | `{ sfi=, kp=, r=, s=, g=, pm10=, pm25=, ok= }` | Cached space-weather and air-quality values only — **never turns on Wi-Fi or starts a fetch**. `ok` is `true` only when SFI or Kp is present; missing fields are `0` |
| `mr.adc_sample(pin[, count, rate_hz])` | `{ pin=, count=, rate_hz=, samples={ ... } }` or `nil, reason` | **Root only, EXPERIMENTAL / UNVERIFIED on hardware (theory test only)**. Raw 12-bit ADC2 samples on GPIO `11..14` (ADC2_CH0..3). `count` 16..1024, `rate_hz` 100..20000 (clamped, at most ~1 s total; defaults 256 samples at 8000 Hz). Refuses with `nil, "wifi active (ADC2 conflict)"` while Wi-Fi is active |

## 9. New and changed APIs in 2.2.5 — at a glance

What changed for Lua in **FoxClover 2.2.5**. Full argument and return specs live in [`v2/docs/lua-api.md`](../v2/docs/lua-api.md).

| API | Returns | In one line |
|---|---|---|
| `mr.store_get(key[, default])` | value, or `default`/`nil` | **No Root needed.** Per-add-on isolated store read (string, number, boolean). Missing key returns `default` (or `nil`); bad key returns `nil, "invalid key"` |
| `mr.store_set(key, val)` | `true` or `nil, reason` | **No Root needed.** Store a value; `val == nil` deletes the key. Caps: 4096 B total / key 32 B / value 256 B; over cap gives `nil, "store full"` or `nil, "value too large"`. Flushed once on exit only when dirty |
| `mr.disp_dropped()` | integer | Draw requests dropped because the display command queue was full |
| `mr.flush([sync])` | nothing, or `true`/`false` | Default is async (same as before). With `true`, waits up to 150 ms for queued commands to reach the panel and returns whether they did |
| `mr.i2s_setup(bclk, lrck, din[, mclk, rate])` | bool, or `nil, reason` | **Root only since 2.2.5** — without Root it returns `nil, "root required: i2s_setup"` |

- **`audio_stream` note:** 2.2.5 removed the 9,216 B stack buffer (`int32 tmp[1152*2]`) from the stream task and scales volume in place inside `int16 pcm[]` (the stereo path also no longer reads `int32` words as `int16`, which corrupted the sound). Decoding to an external I2S DAC has not been verified on hardware yet — start with a low volume.
- **`Weather` 4 pages / IP auto-location:** the Weather app now has `NOW`, `7-DAY`, `SPACE / DX` and `LOCATIONS` pages. When the location setting is empty or `AUTO`, a background task resolves country/city/coordinates with a keyless IP geolocation API (`ipwho.is`, fallback `get.geojs.io`; neutral Seoul fallback when offline). Up to 10 saved locations live in the new NVS key `wxlist`. `mr.get_location()` returns the resolved city name and coordinates when the setting is `AUTO`, and the `Where?` screen shows `RX Country, City > TX Country, Place`.

## 10. Double-click (350 ms) and Lua 5.4.7 · `LUA_32BITS=1` notes

### 10.1 Build double-click yourself with `mr.millis()`

The encoder button only reports `left`, `right`, `click` and `long`. A native `double` event was **deliberately left out** so the short click stays instant. If your add-on wants a double click, make one from timestamps:

```lua
-- double click: two "click" events on the same frequency within 350 ms
local last_click = -100000
local last_x = -1

local function poll_double()
  local ev = mr.poll_input()
  if ev == "click" then
    local t = mr.millis()
    local x = mr.get_freq() / 1000
    if last_x == x and (t - last_click) <= 350 then
      last_click = -100000        -- consume the second click
      return true
    end
    last_click = t                -- first click: do the normal click action here
    last_x = x
  end
  return false
end
```

`mr.millis()` is milliseconds since boot and wraps after about 49.7 days, so always compare the **difference** as `(t - last) <= 350`. Keep calling `mr.poll_input()` from your `mr.sleep(10)`..`mr.sleep(20)` loop so no input is lost.

### 10.2 Lua 5.4.7 · `LUA_32BITS=1` — math functions that are not there

The firmware runs Lua 5.4.7 built with `LUA_32BITS=1` (32-bit integers, float numbers). Only `base`, `table`, `string`, `math` and `utf8` are open, and `LUA_COMPAT_MATHLIB` is off, so the old compatibility functions are missing:

| Available | Not available | Use instead |
|---|---|---|
| `math.atan(y, x)` | `math.atan2` | `math.atan(y, x)` — the two-argument `atan` equals `atan2` |
| `math.exp`, `math.log`, `math.sqrt`, `math.floor`, `math.fmod`, `math.abs`, `math.sin/cos/tan` | `math.pow`, `math.cosh`, `math.sinh`, `math.tanh`, `math.log10` | `x ^ y`, hand-written exponentials |

```lua
local b = math.atan(dy, dx)   -- good (math.atan2 is nil)
local r = x ^ 2               -- instead of math.pow
```

## Reference

- API reference: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)
- Typography: [`v2/docs/ui.md`](../v2/docs/ui.md) (Typography & icons)
- Language packs: [`example-lang-packs/GUIDE.md`](../example-lang-packs/GUIDE.md)
- Firmware source: `v2/components/display/display.cpp` + `scroll_rect_math.h` (command queue, scroll), `v2/main/lua_mr.c` (Lua bindings), `v2/main/addons.c` (task stack, script cap, exit restore), `v2/main/adc_theory.h` (ADC2 test sampler bounds)
