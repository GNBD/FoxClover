# FoxClover Add-on Development Guide — Rules & Real Pitfalls (v2.2.1)

Practical rules for Lua add-ons that run reliably on **FoxClover v2.2.1**. Every limit below was checked against the current firmware source (`v2/components/display/display.cpp`, `v2/main/lua_mr.c`, `v2/main/addons.c`) and [`v2/docs/lua-api.md`](../v2/docs/lua-api.md).

## 1. The display command queue drops above 192 commands (`DISPLAY_CMD_MAX = 192`)

An add-on task does not own the screen. Every draw call (`mr.clear`, `mr.rect`, `mr.text`, `mr.line`, `mr.circle`, `mr.fill_circle`, `mr.pixel`, `mr.flush`) is pushed into a display command queue (`v2/components/display/display.cpp:301`). The UI task drains that queue separately, and the queue holds **192 commands**.

If more than 192 commands are waiting at once, the overflow is **dropped silently** (`s_cmd_dropped++`). On screen that looks like dashed or missing lines, text that never appears, partial frames, and lag.

- Draw static chrome once (first frame or page change), then redraw only what changed.
- Keep one batch comfortably under the limit — **roughly 140–150 commands** is a safe ceiling.
- For a heavy first frame, split it: draw a chunk, call `mr.flush()`, then draw the next chunk.

```lua
-- BAD: one frame queues 250+ commands; the tail is dropped
for i = 1, 60 do
  mr.rect(8 + i * 5, 40, 4, 90, CARD2, 0)
  mr.rect(8 + i * 5, 40, 4, rssi * 2, col, 0)
  mr.text(8 + i * 5, 132, "12", MUTED, 8, CARD2)
end
mr.flush()
```

```lua
-- GOOD: background once, then only the two bars that moved
if need_bg then
  for i = 1, 60 do mr.rect(8 + i * 5, 40, 4, 90, CARD2, 0) end
  mr.flush()          -- ~60 cmds, then the UI task drains them
  need_bg = false
end
draw_bar(prev_i)      -- ~3 cmds
draw_bar(cur_i)       -- ~3 cmds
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
- `max` is the body cap: **default 4,096 bytes**, clamped to 64..**16,384 bytes**. A larger response is truncated, so JSON over 16 KB will not parse as one object. Ask for only what you need (`mr.http_get(url, 512)`) or choose endpoints with smaller payloads.
- The HTTP client's `timeout_ms` is **8000 ms** — an inactivity/read wait, not a total-duration cap. A server that stays silent for 8 s fails with a short reason; up to 3 redirects (301/302/303/307/308) are followed.
- Network needs Wi-Fi: put `-- @wifi` at the top of the file (or call `mr.wifi_on()`). In add-on mode Wi-Fi is off by default, and `http_get` returns `nil, "Wi-Fi is off"` when it is not up.
- `/flash` is **read-only from Lua**: `mr.fs_write`, `mr.fs_append`, `mr.fs_remove` and `mr.fs_mkdir` always return `nil, "read-only add-on"`. Add-ons cannot persist CSV or config files; keep state in RAM for the run. Upload files through the Web UI **Files** tab / `/api/files`.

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
- After `mr.set_freq(hz)`, let the tuner settle for **~22–30 ms** (`mr.sleep(22)` to `mr.sleep(30)`) before reading RSQ. The example scanners use 22–28 ms per step; reading too early can return the previous channel's value.
- Mute while sweeping: `mr.set_mute(true)` before the scan, then restore `mr.set_mute(orig_mute)` and `mr.set_freq(orig_freq)` when the user leaves the sweep page or exits.
- FoxClover 2.2.1 restores the pre-add-on **mute** state when an add-on ends, but frequency and volume changes stay as the add-on left them. Save `orig_freq = mr.get_freq()` and `orig_mute = mr.get_mute()` at startup and restore them yourself on `"long"`.

## 6. Memory fragmentation: `LOW MEM: task`

- The Lua heap (PSRAM, cap **512 KiB**, `LUA_MEM_LIMIT`) and the script buffer (PSRAM, **64 KiB** max, `ADDON_SCRIPT_MAX`) have room; the bottleneck is the add-on FreeRTOS task stack, which must come from **internal RAM**. `addons.c` tries **16 KB → 12 KB → 10 KB** and gives up with `LOW MEM: task (heap N B)` if none fits.
- Internal RAM returns asynchronously. Starting several add-ons quickly back-to-back, or launching right after Wi-Fi/BLE was shut down, can hit this even though each script is small. Wait a moment between launches; the firmware already pauses 50 ms after taking Wi-Fi/BLE down.
- Keep scripts compact (well under 64 KiB) and do not allocate in the draw loop: build tables once, reuse them, avoid string-concatenation-heavy loops. Each run has an **8,000,000 instruction budget**; exceeding it ends the add-on with `E_BUDGET`.

## 7. Hardware boundaries and public distribution rules

- **No audio capture in Lua.** On the stock board the SI4732's audio output goes to the amplifier and is not wired to an ESP32-S3 ADC input, so an add-on cannot sample audio. Audio FFTs and digital-mode decoders are not possible in Lua; spectrum, waterfall and VU tools are built from RF readings (RSSI/SNR via `mr.read_rsq()`), not audio.
- **GPIO / ADC (Root only).** Usable pins are 11, 12, 13, 14, 22, 23, 24, 25. GPIO11 is `ADC2_CH0` on the ESP32-S3, and ADC2 is shared with the Wi-Fi radio — ADC reads on GPIO11 can fail or conflict while Wi-Fi is active.
- **Unknown sources.** Anyone installing a third-party `.lua` must first turn on **Add-ons → Add-on Settings → Unknown sources**. While it is off, the add-on is blocked with `Unknown sources is off`. Root is not required for these examples; Root-only calls return `nil, "root required: <api>"` without stopping the script.
- **No personal data in shared scripts.** Never hardcode your own GPS coordinates, addresses or callsigns in an add-on you publish. Put a clearly marked constant at the top (as `fox_weather_dx.lua` does with its default Seoul `LAT` / `LON`) so each user sets their own location.
- **Exit cleanly.** Handle `"long"` in the input loop (or return from the script) and wrap risky calls in `pcall`. In 2.2.1 a failing add-on shows the first error line on screen and returns to the radio instead of rebooting, but restoring radio state (frequency, mute) is your script's job.

## Reference

- API reference: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md)
- Typography: [`v2/docs/ui.md`](../v2/docs/ui.md) (Typography & icons)
- Firmware source: `v2/components/display/display.cpp` (command queue), `v2/main/lua_mr.c` (Lua bindings), `v2/main/addons.c` (task stack, script cap, exit restore)
