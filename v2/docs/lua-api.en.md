# FoxClover v2.2.13 — Lua Add-on API (the `mr` module)

[한국어](lua-api.md) · English

Runs one `.lua` file anywhere under `/flash` with Lua 5.4.7. An add-on does radio, screen, input and file work through the single `mr` table, and with `Root` on it can also touch SI4732 properties, GPIO and I²C.

- Screen: 320×170 RGB565, coordinates in pixels, colours from `mr.COLOR_*` or `mr.rgb(r,g,b)`.
- There is only one add-on kind: the **execution type (app)**. While it runs, other features (BLE, Wi-Fi, audio sources) stop so the add-on has the screen and input to itself; when it ends, the main radio returns.
- One add-on = one FreeRTOS task. The **Lua heap and script buffer live in PSRAM**, and the **task stack (16 KiB, falling back to 12 KiB → 10 KiB) lives in internal RAM**; everything is returned when the add-on ends. A stack placed in PSRAM would panic at once in calls that suspend the SPI flash cache, such as LittleFS/NVS/Wi-Fi, so internal RAM is used. When no add-on is running, the memory it holds is only a few bytes of status flags. It waits up to 400 ms for the previous add-on task's stack to actually be reclaimed before creating the new task (to soften `LOW MEM: task`).
- Script file cap **512 KiB** (2.2.10: 128 KiB → 512 KiB; anything larger does not run). A run does not reserve the whole cap: it allocates only **the real file size + 1 B** from PSRAM, and if memory is short it fails cleanly with `E_NOMEM`.
- Lua heap cap **2 MiB** (2.2.10: 1 MiB → 2 MiB, PSRAM only, no internal RAM fallback).
- Display deferred command queue **2048 commands / 16,384 chars** (expanded in 2.2.5 from 512 commands / 8,192 chars; both in PSRAM) — it is best to send draw commands in chunks of roughly 140–150 at a time. Work that shifts a large rectangle cell by cell, like a waterfall, is handled with the single command `mr.scroll_rect()`. The number of commands dropped because the queue was full is read with `mr.disp_dropped()`, and `mr.flush(true)` waits until the panel transfer has finished (section 4).
- Available standard libraries: `base`, `table`, `string`, `math`, `utf8`.
- One run executes up to 8,000,000 instructions. Past that it ends with an `E_BUDGET` error.

---

## 1. Add-on files

```lua
-- @name Signal meter

function main()
  ...
end
```

| Header | Meaning |
|---|---|
| `-- @wifi` | Declares that the network is needed. At run time only Wi-Fi is kept up (section 7) |
| `-- @name name` | Name used by language packs (section 9). For an add-on, the file name is its name |
| `-- @hold` | 2.2.12: a long press no longer closes the add-on; it is passed on as a `"long"` input event. **Add-ons that declare it must implement their own exit (`mr.exit()` / `return`).** Without it (the default) a long press still exits immediately, as before |

- The file body runs first; if the global `main` is a function, it is then called once.
- Headers are read only from the comment block at the very top of the file. `-- @wifi` and `-- @hold` are recognised only at the start of a line inside that block.
- There is no resident entry point (nothing like `on_tick()`). The only kind of add-on is the execution type.

### How to install and run

1. **File manager** (Settings ▸ Files): put the `.lua` anywhere under `/flash` and pick that file in the list; a `Run / Language pack / Back` choice sheet appears. There is no install or move step.
   - `Run`: after confirming `Unknown sources`, run it right there
   - `Language pack`: install to `/flash/lang/<code>.lua` (section 9)
2. **Web file API** (`/files` page, `/api/addons` list): upload the `.lua`, then `Run`.
3. **USB-Serial/JTAG console** — in a terminal:

   ```
   mrput addons/hello.lua
   -- @name Hello
   function main()
     mr.clear(mr.COLOR_BG)
     mr.text(20, 60, "hello", mr.COLOR_TEXT, 15)
     mr.flush()
     mr.sleep(2000)
   end
   mrend
   ```

   - `mrls [dir]`: list, `mrdel <path>`: delete
   - `mraddon <name>.lua`: run `/flash/addons/<name>.lua`
   - `mrscreen files|lang|radio|menu`: open that screen (development)
   - `mrwifi [scan]`: Wi-Fi diagnostics, `mrcrash`: check the panic/error screen path (development)
   - Paths cannot leave `/flash`.
4. On first boot **6** built-in Fox add-ons are installed to `/flash/addons` and an empty `/flash/lang` folder is created automatically. The six built-ins are `fox_morse.lua`, `fox_clover_catch.lua`, `fox_breaker.lua`, `fox_snake.lua`, `fox_weather_dx.lua`, `fox_spectrum.lua` (embedded in the firmware image as constants, 0 B extra internal RAM use) and their CRCs are registered in `.trust`. Existing user `.lua` files in `/flash/addons` are not touched. The 5 built-in languages (EN·KO·RU·DE·PT) live in the firmware so no file is needed, and example language packs are in `example-lang-packs/`.
5. **Settings ▸ Add-ons ▸ Get Add-ons** (2.2.3) — fetches the list from the official catalog in the FoxClover repository (`example-addons/index.json`) and installs an entry when you press it. Only native C does the download (Lua stays read-only on `/flash`).
   - The only allowed addresses are `index.json` and verified `<file>.lua` under `https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/`. Redirects are followed only while they stay inside the same path.
   - TLS is verified with the ESP-IDF certificate bundle (`esp_crt_bundle_attach`).
   - Size caps: catalog 32 KiB, script 512 KiB (`ADDON_SCRIPT_MAX`).
   - The `sha256` in `index.json` is checked with mbedTLS SHA-256; a mismatch is discarded.
   - Only on a match is it installed to `/flash/addons/<file>` through a temporary file → rename, and its CRC registered in `.trust`. **It never auto-runs right after download.**
   - If it is already present it is shown as `Installed` and can be downloaded again. If Wi-Fi is off, it raises STA to a saved AP (or the selected SSID) and tries; while you stay on the Get Add-ons screen Wi-Fi stays up so refreshing the list and installing several items does not toggle it every time. On leaving the screen it turns back off as before. If there is no Wi-Fi network to connect to, it shows a `Wi-Fi is off` notice. All buffers are allocated in PSRAM and freed on the success, HTTP error, size over cap, SHA mismatch, out of memory and cancel paths.
6. **Settings ▸ Add-ons list** (2.2.13) — shows up to **64** `.lua` files in `/flash/addons`. Pressing an entry opens a 6-row action sheet: `Run` (default — press twice to run straight away) / `Auto-run ON·OFF` / `Pin·Unpin` / `Rename` (keypad, then one more confirm; keeps `.lua`, blocks duplicates) / `Delete` (one more confirm) / `Back` (long press closes too).
   - `Auto-run`: at most **one** boot auto-run add-on (`/flash/addons/.autorun`); turning it on for another entry replaces the old one. It runs once at boot after the splash, radio init and `setup_mode()` have all finished, returns to the radio screen when done, and the setting stays. `Unknown sources`/`trust`/`-- @wifi` checks are the same as a normal run. **Skipped for this boot only**: right after an abnormal reset (panic, WDT, brownout) or a coredump, and when the boot `RECOVERY` menu ended with `CONTINUE BOOT`.
   - `Pin`: pinned entries are grouped at the top (alphabetical inside each group) and get a `*` marker before the name. The list lives in `/flash/addons/.pins`.
   - `Rename`/`Delete` also update/clean `Auto-run`, `Pin`, `.trust` and the per-add-on store (`.data/<stem>.kv`).
   - **Add-on Settings** (2.2.13) has 4 rows: `Unknown sources`, `Root`, `Auto-run` (shows the current name, press to clear), `Back`.

---

## 2. Permissions — `Unknown sources` and `Root`

Both toggles live in Settings ▸ Add-ons ▸ Add-on Settings and are stored in NVS. **Get Add-ons** (2.2.3) at the top of the same Add-ons screen takes items from the official repository catalog and, after size and SHA-256 verification, registers them in the trust list (`.trust`) automatically.

| Stage | Behaviour |
|---|---|
| `Unknown sources` OFF | Only the examples shipped with the firmware (first-party) run. Other `.lua` files are blocked with an `Unknown sources is off` toast |
| `Unknown sources` ON, `Root` OFF | Run any add-on + read state + basic radio control + screen/input + list/read `/flash/addons` |
| `Root` ON | All of the above + `si_set_prop`, GPIO, I²C, I²S (audio), brightness, saving settings, power, reading all of `/flash` |

- First-party status is decided by comparing the file CRC with the CRC list in `/flash/addons/.trust`.
- Calling a Root-only API returns `nil, "root required: <api>"` and shows a `Root required` toast. The script keeps running.
- From 2.2.5 `mr.i2s_setup()` is Root-only too (a hardware access that opens the I²S pins directly). With Root off it returns `nil, "root required: i2s_setup"`.
- `mr.store_get()` / `mr.store_set()` (per-add-on isolated store) work **without Root**. Each add-on writes only its own single file (`/flash/addons/.data/<file>.kv`), so it cannot reach other add-ons or other files on `/flash` (section 6).
- Files starting with a dot (`.`) and paths outside `/flash/addons` are Root-only.
- **eFuse, Secure Boot and Flash Encryption are not exposed through the API either.** No function touches them.

---

## 3. Radio (normal permission)

| Function | Returns | Description |
|---|---|---|
| `mr.get_freq()` | Hz | Current frequency |
| `mr.set_freq(hz)` | Hz | Clamps inside the current band and moves there |
| `mr.get_band()` | index, name | e.g. `0, "VHF"` |
| `mr.get_band_name()` | string | |
| `mr.set_band(idx)` | index, name | Moves to the last frequency used in that band |
| `mr.get_mode()` | index, badge | `0,"FM" 1,"AM" 2,"LSB" 3,"USB"` |
| `mr.set_mode(v)` | index, badge | a number or `"FM"/"AM"/"LSB"/"USB"` |
| `mr.get_vol()` / `mr.set_vol(v)` | 0~63 | |
| `mr.get_rssi()` / `mr.get_snr()` | dBµV / dB | In an add-on context, the live value while running (20 ms cache). 0 before the first measurement |
| `mr.read_rsq()` | `{rssi=, snr=, valid=, freq_hz=}` | 2.2.1: one live RSQ read (20 ms cache). Changing frequency clears the cache at once so the new frequency's value is returned |
| `mr.get_eibi()` | `{name=, country=, site=, lang=, target=}` or `nil` | 2.2.1: EiBi station information for the current frequency, mode and time. `nil` when there is no DB / the clock is not set / FM / no match |
| `mr.get_time()` | `{set=, hour=, min=, sec=, year=, mon=, day=, wday=, utc_hour=, utc_min=, utc_sec=, epoch=}` | 2.2.1: local and UTC time. When the clock is not set, `set=false` and zero values |
| `mr.seek(dir)` | Hz | `true` next, `false` previous. If a seek is already running, `nil, "seek busy"` |
| `mr.get_step()` / `mr.set_step(v)` | Hz | a Hz value or a table index |
| `mr.get_bw()` / `mr.set_bw(idx)` | index | bandwidth table per mode |
| `mr.get_bfo()` / `mr.set_bfo(hz)` | ±5000 Hz | applies in SSB only |
| `mr.scan_ats()` | number stored | FM band auto-store (blocks until it finishes). Not FM: `nil, "FM only"`, time-out: `nil, "timeout"` |
| `mr.get_mute()` / `mr.set_mute(b)` | bool | 2.2.1: `true` = muted. `get_mute()` is the chip's real RX_HARD_MUTE value (polarity fix) |
| `mr.get_agc()` / `mr.set_agc(idx)` | −1 = AUTO, 0~26 (FM) / 0~37 (AM·SSB) | fixed gain (AGC OFF) |
| `mr.get_avc()` / `mr.set_avc(db)` | 12~90 | |
| `mr.get_softmute()` / `mr.set_softmute(db)` | 0~63 | |
| `mr.get_deemph()` / `mr.set_deemph(v)` | 75 or 50 | `75`, `50`, `true`, `false` |
| `mr.get_stereo()` / `mr.set_stereo(b)` | bool | `false` = forced mono |
| `mr.get_rds()` | PS, RT | `nil, nil` when not FM or when PS was not received |
| `mr.get_batt()` | mV, % | `nil` when the battery cannot be read |
| `mr.get_band_range()` | `min_hz, max_hz, step_hz` | 2.2.2: start, end and default step (Hz) of the current band |
| `mr.get_lang()` | string | 2.2.2: active language code (`"en"`, `"ko"`, `"ru"`, `"de"`, `"pt"`, an external pack code) |
| `mr.get_location()` | `{lat=, lon=, name=}` | 2.2.2: weather/location setting stored on the device. `"lat,lon"` as-is; a city name gives the coordinates last resolved for it; empty gives the Seoul default |
| `mr.get_solar()` | `{sfi=, kp=, r=, s=, g=, pm10=, pm25=, ok=}` | 2.2.2: reads only cached space-weather and air-quality values. **Does not turn on Wi-Fi or fetch anything.** `ok` = SFI or Kp present |

### Presets

| Function | Description |
|---|---|
| `mr.preset_count()` | total slots, number in use |
| `mr.preset_get(i)` | `{hz=, band=, mode=, name=}` or nil (i starts at 1) |
| `mr.preset_save(i, name)` | saves the current frequency (name optional) |
| `mr.preset_recall(i)` | the Hz moved to after recall, nil for an empty slot |

### SI4732 / display and system

| Function | Permission | Description |
|---|---|---|
| `mr.si_get_prop(prop)` | normal | read a 16-bit property (nil if no radio is detected) |
| `mr.si_set_prop(prop, val)` | **Root** | write an AN332 property directly → bool |
| `mr.get_brightness()` | normal | 10~100 % |
| `mr.set_brightness(pct)` | **Root** | backlight (clamped to 10~100) |
| `mr.get_theme()` / `mr.set_theme(v)` | normal | see the table below |
| `mr.save_settings()` | **Root** | save the current values immediately (the main loop does the flash write) |
| `mr.power_off()` | **Root** | amplifier, radio and backlight OFF |
| `mr.adc_sample(pin[, count, rate_hz])` | **Root** | **EXPERIMENTAL / UNVERIFIED (theory and host tests only)** — see section 9.1 below |

Theme numbers: `0` (or `3`) Light, `1` Black, `2` White, `4` Dark, `5` Green,
`7` Blue, `8` Amber, `9` Coral. `6` is reserved for custom layouts, so add-ons
are refused it.

---

## 4. Screen (execution add-ons only)

| Function | Description |
|---|---|
| `mr.clear(color)` | fill the screen |
| `mr.rect(x,y,w,h,color[,r])` | rectangle (rounded when `r>0`) |
| `mr.text(x,y,s,color[,size])` | text. Top-left anchored, background is the screen background colour |
| `mr.line(x1,y1,x2,y2,color)` | straight line |
| `mr.circle(cx,cy,r,color)` / `mr.fill_circle(cx,cy,r,color)` | circle |
| `mr.pixel(x,y,color)` | a dot |
| `mr.toast(msg)` | notification at the bottom of the screen (works without draw permission) |
| `mr.flush([sync])` | pushes what was drawn to the panel. No argument / `false` is the same asynchronous call as before (returns immediately). 2.2.5: with `true`, waits until commands queued before this call have actually reached the panel (at most **150 ms**, bails out at once on an exit request). Returns `true` when it all got through, `false` on time-out/exit |
| `mr.disp_dropped()` | 2.2.5: number of drawing requests dropped because the display command queue was full (integer). For waterfall and spectrum add-ons that draw often, use it to diagnose and lower their frame rate |
| `mr.scroll_rect(x,y,w,h,dx,dy[,fill])` | 2.2.2: shifts pixels inside the rectangle by `(dx,dy)` and fills the vacated area with `fill` (default `COLOR_BG`). Clipped at the screen edge; if `abs(dx)>=w` or `abs(dy)>=h` the whole rectangle is filled. Handled as a single deferred command (for waterfalls) |
| `mr.text_w(s[,sz])` | 2.2.2: pixel width when rendered in the same font tier as `mr.text()` (`sz<=8` TINY, `9..25` SMALL, `>=26` LARGE), including wide Korean and Cyrillic glyphs |
| `mr.bitmap(x,y,w,h,data[,fg[,bg]])` | 2.2.10: draws a **1-bit sprite** as a single deferred command. `data` is row-major MSB-first, `(w+7)/8` bytes per row (at least `((w+7)/8)*h` bytes in total). Bit 1 = `fg` (default `COLOR_TEXT`), 0 = `bg` (default `COLOR_BG`). `w<=320, h<=170`; if the data is short, a pcall-able Lua error |
| `mr.get_palette()` | 2.2.10: the active theme's RGB565 colour table `{bg, panel, cell, hl, hsel, line, track, fg, muted, accent, accent_hi, gold, ok, warn, red, blue, alt, on_accent}`. Lets an add-on follow the theme instead of hard-coding colours |

`size`: `8` or below = small text (8 px), `26` or above = large text (32 px), anything between is normal text (16 px). The default is 15 (normal text).

Colours: `mr.COLOR_BG, COLOR_CARD, COLOR_CHIP, COLOR_TEXT, COLOR_TEXT2,
COLOR_TEXT3, COLOR_ACCENT, COLOR_LINE, COLOR_TRACK, COLOR_GREEN,
COLOR_ORANGE, COLOR_RED, COLOR_WHITE, COLOR_BLACK`
Sizes: `mr.SCREEN_W` (320), `mr.SCREEN_H` (170), `mr.rgb(r,g,b)`.

An add-on is not the task that owns the screen. Draw calls are queued and the
main loop paints them, so after drawing a frame it is best to call `mr.flush()`
and sleep briefly.

---

## 5. Input and time

| Function | Description |
|---|---|
| `mr.poll_input()` | `"left"`, `"right"`, `"click"`, `"long"`, or `nil` when there is none. The second value is −1/+1 for left/right and 0 otherwise. **Does not wait** |
| `mr.input_text(prompt[, default])` | string input with the firmware's shared 4×10 QWERTY keyboard. Returns the string on confirm, `nil` on a long press or after 60 s |
| `mr.millis()` | ms since boot |
| `mr.sleep(ms)` | sleep (max 600000). Other work keeps running meanwhile |
| `mr.exit()` | end the add-on |
| `mr.log(msg)` | writes to the serial log (`addon: <file>: <msg>`) |

`mr.input_text` is the same keyboard the firmware uses: 4 rows × 10 columns
QWERTY (`1234567890`, `qwertyuiop`, `asdfghjkl-`, `zxcvbnm._/`), lowercase and
uppercase (`aA`), symbols (`!@#`), DEL, SPC, OK, and a long press cancels.
Input is limited to 64 characters.

**By default a long press closes the add-on.** (When the keyboard is up, the
keyboard is cancelled first.) From 2.2.12, declaring `-- @hold` at the top of
the file makes a long press push a `"long"` event into the `mr.poll_input()`
queue instead of exiting automatically. In that case **the add-on must provide
its own manual exit (`mr.exit()` or `return`)** — without one, a long press
cannot get out until the add-on ends on its own (the power button and system
shutdown still work). Existing add-ons without `-- @hold` behave 100% as before.

```lua
-- @name Hold demo
-- @hold

while true do
  local ev = mr.poll_input()
  if ev == "long" then mr.exit() end   -- required: exit yourself
  mr.sleep(100)
end
```

```lua
-- @name My app

while true do
  mr.clear(mr.COLOR_BG)
  mr.text(10, 10, "RSSI " .. mr.get_rssi(), mr.COLOR_TEXT, 15)
  mr.flush()
  local ev = mr.poll_input()
  if ev == "long" then mr.exit() end
  mr.sleep(200)
end
```

Example: ask for one name and show it on screen:

```lua
-- @name Ask a name

function main()
  local name = mr.input_text("CALLSIGN", "")
  mr.clear(mr.COLOR_BG)
  mr.text(20, 60, name or "(cancelled)", mr.COLOR_TEXT, 15)
  mr.flush()
  mr.sleep(3000)
end
```

### 5.1 Double click (350 ms) — building it in Lua with `mr.millis()`

The firmware's encoder button produces only four events: `left`, `right`,
`click` and `long`. **A native `double` event was deliberately left out** —
a delay in click response would make tuning and menu work sluggish (a short
press gives an immediate `click`). An add-on that wants a double click builds
one from `mr.millis()` timestamps:

```lua
-- Double-click test: fire when "click" arrives twice on the same spot within 350 ms
local last_click = -100000
local last_x, last_y = -1, -1

local function poll_double()
  local ev, dir = mr.poll_input()
  if ev == "click" then
    local t = mr.millis()
    local x = mr.get_freq() / 1000
    if last_x == x and (t - last_click) <= 350 then
      last_click = -100000              -- consume the second click
      return true                       -- drop this click if it is not needed
    end
    last_click = t                      -- first click: handle the normal click here
    last_x = x
  end
  return false
end
```

- The unit is ms, and `mr.millis()` is the time since boot (it wraps about
  every 49.7 days, so compare differences such as `(t - last_click) <= 350`).
- If the first click's action (for example a channel step) should not run at
  once, build a small state machine that waits 350 ms and runs it when no
  second click arrived.
- Keep calling `mr.poll_input()` inside a `mr.sleep(10)` / `mr.sleep(20)` loop
  so no input is lost.

### 5.2 Lua 5.4.7 · `LUA_32BITS=1` notes

The firmware's Lua is **5.4.7**, built with `LUA_32BITS=1`. Numbers are 32-bit
(`lua_Integer` = int32, `lua_Number` = float), so do not expect large integers
(outside ±2,147,483,647) or more than seven digits of decimal precision. Of
the standard library only `base`, `table`, `string`, `math` and `utf8` are
open (no `os`, `io`, `package`, `debug`), and `LUA_COMPAT_MATHLIB` is off, so
**the old math functions are missing**:

| Available | Not available (do not use) | Use instead |
|---|---|---|
| `math.atan(y, x)` | `math.atan2` | `math.atan(y, x)` — the 2-argument `atan` equals `atan2` |
| `math.floor`, `math.ceil`, `math.abs`, `math.sqrt`, `math.sin/cos/tan`, `math.asin/acos/atan`, `math.exp`, `math.log`, `math.fmod`, `math.min/max`, `math.modf`, `math.ult` | `math.pow`, `math.cosh`, `math.sinh`, `math.tanh`, `math.log10` | `x ^ y`, compute exponentials yourself |

```lua
-- BAD (every one of these calls nil)
-- local b = math.atan2(dy, dx)
-- local r = math.pow(x, 2)

-- GOOD
local b = math.atan(dy, dx)      -- same result as atan2 (-pi..pi)
local r = x * x                  -- or x ^ 2
```

---

## 6. Files — `/flash` (read-only)

Paths are relative to `/flash` (`"addons/x.lua"`) or absolute under `/flash/...`.
`..` cannot escape `/flash`.

| Function | Description |
|---|---|
| `mr.fs_list([dir])` | `{{name=, size=, dir=, lua=}, ...}` (default `addons`) |
| `mr.fs_read(path)` | string (up to 512 KiB), `nil, "read failed"` on failure |
| `mr.fs_size(path)` | bytes, −1 if absent |
| `mr.fs_write(path, data[, append])` | always `nil, "read-only add-on"` |
| `mr.fs_append(path, data)` | same as above |
| `mr.fs_remove(path)` | same as above |
| `mr.fs_mkdir(path)` | same as above |

An add-on's own Lua stack lives in PSRAM, so flash writes are forbidden while
it runs. That is why **an add-on only reads `/flash`.** Creating or changing
files is done in the web file API (section 11) or the file manager. Normal
permission reads only inside `/flash/addons`; Root reads all of `/flash`.

### 6.1 Per-add-on isolated store — `mr.store_get` / `mr.store_set` (2.2.5, no Root needed)

An add-on cannot write to `/flash`, but it can have **a small key/value store
of its own**. Root is not needed, and the only file is
`/flash/addons/.data/<file>.kv`. The file name is made from the script file
name by keeping only safe characters (`A-Za-z0-9_-`) — `..`, `/` and other
folders cannot sneak in, and other add-ons' files cannot be reached. The
`.data` folder starts with a dot, so it does not show in the file manager or
the add-on list.

| Function | Returns | Description |
|---|---|---|
| `mr.store_get(key[, default])` | value, or `default`/`nil` | when the key is absent, the second argument (or `nil`). A value comes back as the string/number/boolean that was stored |
| `mr.store_set(key, val)` | `true` or `nil, reason` | stores a value. `val == nil` **deletes the key**. Strings, numbers (integer/float) and booleans are supported |

- **Limits:** **4096 bytes** in total per add-on, key **1–32 bytes** (`[A-Za-z0-9_.-]`),
  value **256 bytes**. Over that: `nil, "store full"` / `nil, "value too large"`;
  a bad key gives `nil, "invalid key"`; an unsupported type (table, function)
  gives `nil, "unsupported type"`.
- **Format:** one line per entry, `key=type:value` (`s:` string, `n:` number,
  `b:` 0/1). `\` and newlines in strings are escaped so a line never breaks.
  There is no JSON parser.
- **When it is written:** during a run only the PSRAM buffer changes; when the
  add-on **ends** (normal end, error or `mr.exit()`), it is written to flash
  once, and only if something changed. If nothing changed, flash is not
  touched (lifetime protection).
- **Reading:** the first `store_get`/`store_set` reads the file into PSRAM (up
  to 4 KiB). If the file does not exist, it starts with an empty store.

```lua
-- @name Best frequency keeper
local best = { rssi = mr.store_get("best_rssi", 0), hz = mr.store_get("best_hz", 0) }

function main()
  local r = mr.read_rsq()
  if r.rssi > best.rssi then
    best.rssi, best.hz = r.rssi, mr.get_freq()
    mr.store_set("best_rssi", best.rssi)
    mr.store_set("best_hz", best.hz)
    mr.store_set("seen", true)
  end
  -- delete a key
  -- mr.store_set("seen", nil)
end
```

> Note: this store is only for `mr.store_set`/`store_get`. The existing file
> functions such as `mr.fs_write()` still return `nil, "read-only add-on"` in
> 2.2.5.

---

## 7. Network

| Function | Description |
|---|---|
| `mr.wifi_on([ "sta" \| "ap" ])` | turns Wi-Fi on. `"ap"` gives an AP, omitted gives STA. If saved APs exist it joins the strongest of them, otherwise it opens an AP. Returns success (bool) |
| `mr.wifi_off()` | turn off (always `true`) |
| `mr.wifi_status()` | `{mode="off"\|"ap"\|"sta", ssid=, ip=, rssi=}` |
| `mr.http_get(url[, max])` | body string, HTTP status, failure reason. If Wi-Fi is off, `nil, "Wi-Fi is off"` |
| `mr.http_post(url, body[, content_type])` | 2.2.10: POST request. Response body (up to 4 KiB), HTTP status, failure reason (`nil` on success). `content_type` defaults to `"application/json"`. `body` cap **8 KiB**; over it: `nil, 0, "body too large (max 8192)"`. 10 s time-out, up to 3 redirects (307/308 keep POST, 301/302/303 switch to GET), aborted at once on an exit request (`E_EXIT`) |
| `mr.json_decode(str)` | 2.2.10: lightweight C JSON parser. Returns tables/strings/numbers/booleans/`nil`. Input cap **16 KiB**, nesting **16 levels**. On failure `nil, "json: ..."` (pcall-safe) |

- `max` is the body cap (default 4096, clamped to 64..**65536**; 16 KiB → 64 KiB in 2.2.2). The response buffer is allocated in PSRAM only for the call and then returned.
- The HTTP inactivity time-out is **10 s** (`timeout_ms = 10000`; 8 s → 10 s in 2.2.2).
- The third value is `nil` on success, or a short reason such as `"open failed (-1)"`, `"http 404"`, `"empty body"` on failure. Scripts that take only two values keep running unchanged.
- `http_get` uses the URL as given. `https://` is verified with the certificate bundle, and the TLS buffer is allocated in PSRAM.
- If the user long-presses to leave the add-on during `http_get` / `http_post`, it ends cleanly with `E_EXIT` instead of returning an empty body (2.2.10: prevents a fake `E_RUNTIME` error screen on exit).

```lua
-- @name json demo
local t, err = mr.json_decode('{"temp": -8, "sky": ["clear", "calm"]}')
if t then mr.log(t.sky[1] .. " " .. tostring(t.temp)) else mr.log(err) end
```

Because an add-on runs in **exclusive mode** by default, it starts with Wi-Fi
and BLE off. Declaring `-- @wifi` at the top of the file keeps only Wi-Fi up
while it runs (saved AP connected automatically, otherwise AP), and you can
also drive it yourself during the run with `mr.wifi_on()` / `mr.wifi_off()`.
When the add-on ends, the state returns to what it was before the run.

```lua
-- @name Weather line
-- @wifi

function main()
  mr.wifi_on("sta")
  local body, code, why = mr.http_get("http://example.com/now.txt", 256)
  mr.clear(mr.COLOR_BG)
  mr.text(10, 20, tostring(code) .. " " .. (why or "ok"), mr.COLOR_TEXT, 15)
  mr.text(10, 40, body or "-", mr.COLOR_TEXT2, 10)
  mr.flush()
  mr.sleep(5000)
end
```

---

### 7.1 Add-on web page — `mr.web_*` (2.2.12)

A running add-on serves an HTML page and JSON for a phone or PC browser from
the radio's web server. Open `http://<radio IP>/addon` in a browser on the
same network as the radio. Just like the existing web admin screens it
**inherits HTTP Basic Auth unchanged**, and every response is
`Cache-Control: no-store`. No Root permission is needed.

| Function | Description |
|---|---|
| `mr.web_html(html)` | copies HTML (UTF-8, `text/html; charset=utf-8`) to be served at `GET /addon` into PSRAM. Cap **64 KiB** — over it: `false, "html too large (max 65536)"`. `nil` or an empty string clears it → `true` |
| `mr.web_json(tbl_or_str)` | copies JSON (`application/json`) to be served at `GET /addon/data` into PSRAM. A table is serialised to JSON (strings, numbers, booleans, arrays, objects; nesting 12 levels, cycles refused); a string is used as it is. Cap **8 KiB** — over it: `false, "json too large (max 8192)"`. `nil`/empty string clears it |
| `mr.web_url()` | the `"http://<IP>/addon"` string. `nil` when Wi-Fi is off |
| `mr.web_poll()` | (2.2.13) returns the **oldest** message the browser posted to `POST /addon/cmd` as a string, or `nil` when the queue is empty. One message per call, max 2 KiB |

**Browser → add-on (`POST /addon/cmd`, 2.2.13)** — the body (JSON or plain text) is
delivered as it is, max **2048 B**. Success `{"ok":true}`, empty or too large `413`,
full 8-slot × 2 KiB PSRAM ring `503`. Basic Auth and `Cache-Control: no-store` match
`/addon`. The add-on drains it with `mr.web_poll()`; the queue is cleared together
with the page buffers when the add-on exits or errors.

- The page and JSON **exist only while the add-on is running**. When the add-on
  ends or exits with an error, everything is released automatically (no memory
  leak, no stale page), and `GET /addon` returns a small dark status page that
  says `No add-on web page active`. `GET /addon/data` returns
  `{"ok":false,"error":"no add-on json"}`.
- Inside the page the existing web APIs (`/api/status`, `/api/cmd`,
  `/api/presets`, …) can be used as they are (same origin, so the same-origin
  check of `/api/cmd` passes too).
- Example: `v2/docs/fox_websdr.lua` — shows the `http://<IP>/addon` URL and
  live RSSI/frequency on the radio screen, and in the browser a 60 fps canvas
  waterfall, live RSSI/SNR, frequency/band/mode controls, and a
  `Listen on KiwiSDR ↗` button tuned to the current frequency.

```lua
-- @name Web page demo
-- @wifi
-- @hold

function main()
  mr.web_html("<html><body style='background:#0B121C;color:#E8EDF5'>" ..
              "<h1>hello from the radio</h1>" ..
              "<button onclick=\"fetch('/addon/cmd',{method:'POST',body:'ping'})\">ping</button>" ..
              "</body></html>")
  mr.web_json({ rssi = mr.get_rssi(), freq = mr.get_freq() })
  while true do
    local ev = mr.poll_input()
    if ev == "long" then mr.exit() end   -- @hold: exit yourself (required)
    local cmd = mr.web_poll()            -- browser button/text (nil when empty)
    if cmd then mr.log("got: " .. cmd) end
    mr.web_json({ rssi = mr.get_rssi(), snr = mr.get_snr() })
    mr.sleep(500)
  end
end
```

---

## 8. Audio (I²S · internet radio) — EXPERIMENTAL · UNVERIFIED

> **EXPERIMENTAL / UNVERIFIED ON HARDWARE.** The stock ATS-Mini's only audio
> path is the SI4732 analogue one, so playback through an external I²S DAC
> (MAX98357A and the like) has **not been verified on hardware** (theory and
> host tests only). The default is **OFF**, and while the pins are `-1` no I²S
> peripheral, stream task or DMA memory is created at all (no effect on stock
> behaviour or RAM).

**How to enable (OFF by default):** save the three pins in the web settings
screen (System ▸ Settings, *EXTERNAL I2S DAC*) or with `POST /api/settings`.
The values go into NVS (`i2sbclk`, `i2slrc`, `i2sdout` in the `foxclover`
namespace), and when all three are `-1` it is off.

```
GET  /api/settings  -> {"ok":true,"i2s_enabled":false,"i2s_bclk":-1,"i2s_lrc":-1,"i2s_dout":-1,"audio_state":"off","i2s_verified":false}
POST /api/settings  i2s_bclk=11&i2s_lrc=12&i2s_dout=13   (-1,-1,-1 = off)
```

- The pins must differ from each other, and a pin that collides with LCD,
  SI4732 (I²C/reset), encoder, power/amp control, battery ADC, USB
  Serial/JTAG, octal PSRAM, UART0 or a boot-strap pin is rejected with 400
  (22–25, which do not exist on ESP32-S3, are rejected too). Invalid pins are
  not saved.
- Even with pins saved, I²S opens only when an add-on calls
  `mr.audio_play()`; when the add-on ends, `audio_stream_release()` closes I²S
  and it goes back to `"off"`.
- Internal buffers: stream RX 4096 B / TX **2048 B** (long URLs and Icecast
  request lines), MP3 decoding by `minimp3`, output 16-bit stereo I²S (sample
  rate switches automatically).

| Function | Description |
|---|---|
| `mr.audio_play(url)` | starts playback of an HTTP/HTTPS MP3 stream (ICECAST included). Success `true`, failure `false, err` (e.g. `"I2S DAC not configured (pins -1)"`, `"i2s init failed"`, `"stream task create failed"`). If I²S is not open yet it opens it with the saved pins |
| `mr.audio_stop()` | stops playback. The state goes back to `"idle"` (if I²S is open) or `"off"`, and the error is cleared |
| `mr.audio_vol(0..100)` | software gain (0~100). The old name `mr.audio_volume(pct)` still works too |
| `mr.audio_state()` | `"off" \| "idle" \| "connecting" \| "playing" \| "error"` plus (if there is an error) a short reason string, otherwise `nil` |
| `mr.audio_active()` | `true` if the stream task is actually running |
| `mr.i2s_setup(bclk, lrck, din[, mclk, rate])` | **Root only** — opens I²S directly without a saved pin configuration. The pin collision check is the same. Success `true` (on failure `audio_state()` is `"error"` plus a reason) |

State flow: `off` (disabled/closed) → `idle` (I²S ready) → `connecting`
(connecting) → `playing` → (stop) `idle` / (failure) `error` →
`idle`/`off` on `mr.audio_stop()` or add-on exit.

```lua
-- @name Web radio (external I2S DAC — experimental)
-- @wifi
-- @hold

function main()
  mr.wifi_on("sta")
  local ok, why = mr.audio_play("http://example.com/stream.mp3")
  if not ok then
    mr.toast("PLAY ERR: " .. tostring(why))
    mr.sleep(2000)
    return
  end
  mr.audio_vol(70)
  while true do
    local st, err = mr.audio_state()
    mr.log(st .. (err and (" " .. err) or ""))
    if st ~= "connecting" and st ~= "playing" then break end
    local ev = mr.poll_input()
    if ev == "long" then mr.exit() end
    mr.sleep(500)
  end
  mr.audio_stop()
end
```

When the add-on ends, playback and I²S are cleaned up automatically.

**2.2.5 `audio_stream` fix note:** the old stream task kept a 9,216 B `int32`
temporary buffer on top of an 8 KiB stack, which overflowed the stack, and in
stereo it read `int32` words as `int16`, which broke the sound. Now there is
no temporary buffer: volume is multiplied in place inside `pcm[]` (mono is
duplicated to stereo from the back), and no stack is used. `mr.i2s_setup()`
is Root-only from 2.2.5. External I²S DAC playback has not been verified on
hardware yet (theory and host tests only), so try it at low volume first.

- From 2.2.13 `audio_i2s_pin_reserved()` also reserves the ESP32-S3 internal
  flash pins **26–32** (alongside the 33–37 PSRAM pins).

### 8.1 EXPERIMENTAL · NOT WORKING WELL: internal RF/EMI coupled melody — `mr.rf_*` (2.2.13)

> **EXPERIMENTAL · NOT WORKING WELL · Root only · OFF by default.** The
> stock unit has no speaker DAC, so this drives one spare case-internal pin (GPIO
> **11–14** only) with a square-wave LW/MW/SW carrier and keys it on and off at
> audio tone rates (`hz`, 50% square-wave OOK/AM) to see whether a very weak
> chiptune melody reaches an AM/SW receiver or the radio's own antenna. **Do not attach an external antenna
> or wire** — case-internal weak coupling experiment only (observe local radio
> regulations).
>
> **Device result (2027-01-02): not working well.** On LW (200 kHz) it is heard
> only as a **single high-tone noise** and pitches are not distinguishable
> (440/880/1500 Hz all sound the same). The backlight stays normal after the RF
> carrier was moved to `LEDC timer 1 / channel 1` — separate from the backlight's
> timer 0 / channel 0 — and that was confirmed on the device.

| Function | Description |
|---|---|
| `mr.rf_tone(hz, ms[, pin, carrier_hz])` | Root only. Single tone: `hz` 0 (rest) or 1–20000, `ms` 1–60000. `pin` omitted picks the first free GPIO 11–14. `carrier_hz` omitted/0 = **200000 Hz (LW)**. `true` on success, `nil, err` on failure |
| `mr.rf_play(notes[, pin, carrier_hz])` | Root only. `notes = { {hz=440, ms=200}, {0, 100}, ... }` (positional `{hz, ms}` accepted), max **64 notes**, 600 s total. Asynchronous — never blocks the Lua task |
| `mr.rf_stop()` | Stops the carrier, stops LEDC and returns the pin to input (high impedance). Also cleaned up automatically on add-on exit/error |

- Only **GPIO 11–14** are allowed. A pin used by I2S TX (configured or open), the
  I2S microphone or another active RF carrier is refused.
- Carrier range **100 kHz – 30 MHz** (LW 153–279 kHz / MW 520–1710 kHz / SW 2.3–26.1 MHz
  direct match). LEDC duty resolution is chosen automatically (1–10 bits at an
  80 MHz APB source).
- Implementation: LEDC timer 1 / channel 1 PWM carrier (backlight PWM keeps
  timer 0 / channel 0) + `esp_timer` one-shot note durations + a **1 MHz
  `gptimer` alarm ISR (OOK)** that toggles the pad output enable (OEN_SEL=1,
  `GPIO_ENABLE_REG[n]`) every half audio period `1,000,000 / (2 × hz)` µs to
  produce 50% square-wave OOK (AM) modulation (440 Hz → 1,136 µs, 880 Hz →
  568 µs). A rest (`hz=0`) stops the alarm and turns the output off. The pitch
  is clamped to **20–5000 Hz** for the AM audio band (20000 Hz request →
  5000 Hz, 5 Hz request → 20 Hz). On exit `rf_tone_cleanup()` stops, disables
  and deletes the `gptimer`, stops and deletes the `esp_timer`, calls
  `ledc_stop()` and restores the GPIO to input.
- Without Root: `nil, "root required: rf_tone"` etc. Phantom pins 22–25 (they do
  not exist on ESP32-S3) were also removed from the `gpio_mode/read/write` allow
  list (allowed: 11–14).

### 8.2 EXPERIMENTAL · UNVERIFIED ON HARDWARE: external I2S microphone RX — `mr.mic_*` (2.2.13)

> **EXPERIMENTAL · UNVERIFIED ON HARDWARE · Root only · OFF by default.** A
> standalone **RX** channel for a digital I2S microphone such as INMP441 (no
> full-duplex with the TX MAX98357A yet — `mic_setup` refuses while the TX path
> is configured or open). The stock ATS-Mini has no I2S microphone, so this has
> not been verified on real hardware (theory and host tests only).

| Function | Description |
|---|---|
| `mr.mic_setup(bclk, lrck, din[, rate])` | Root only. Three distinct **GPIO 11–14** pins only (reserved / I2S TX / RF carrier collisions refused). `rate` 8000–48000, default 16000. `true` on success, `nil, err` on failure |
| `mr.mic_level()` | Returns `rms, peak` (integers 0–1000). Reads 32-bit left-slot mono (24-bit sample) and computes RMS/peak. `nil, err` when not set up or on read failure |
| `mr.mic_stop()` | Disables and deletes the I2S channel and returns the pins to input. Also cleaned up automatically on add-on exit/error |

---

## 9. GPIO · I²C (Root only)

```lua
-- @name SHT sensor probe

function main()
  mr.gpio_mode(13, "in")
  mr.gpio_mode(14, "out")
  mr.gpio_write(14, 1)
  local ok = mr.i2c_write(0x44, {0x24, 0x00})
  mr.sleep(20)
  local raw = mr.i2c_read(0x44, 6)
  mr.toast("read " .. #raw .. " bytes")
end
```

| Function | Description |
|---|---|
| `mr.gpio_mode(pin, mode)` | `"out"`, `"in"`, `"pullup"` |
| `mr.gpio_read(pin)` | 0 or 1 |
| `mr.gpio_write(pin, v)` | `true`/`false`, `1`/`0` |
| `mr.i2c_write(addr, {b1, b2, ...})` | 1~32 bytes → bool |
| `mr.i2c_read(addr, len)` | 1~32 bytes as a string, `nil, "i2c read failed"` on failure |

The only usable pins are **11, 12, 13, 14, 22, 23, 24, 25**. Pins the board
uses are refused with `nil, "<pin> is reserved on this board"`. I²C addresses
are `0x08`~`0x77`, and `0x11` (SI4732) is blocked.

### 9.1 `mr.adc_sample(pin[, count, rate_hz])` — Root only, EXPERIMENTAL / UNVERIFIED (theory and host tests only)

> **EXPERIMENTAL / UNVERIFIED on hardware (theory test only).** 2.2.2 finished
> only the API, argument validation and host tests; timing and accuracy on a
> real device have not been checked yet. Use it only as an experiment for CW
> sample detection.

- `pin`: ADC2 pins **11..14** only (ESP32-S3 `GPIO11 = ADC2_CH0` … `GPIO14 = ADC2_CH3`).
- `count`: default 256, clamped **16..1024**. `rate_hz`: default 8000, clamped **100..20000**.
  The whole capture is limited once more with `count <= rate_hz` so it stays at about 1 s or less.
- **Refused while Wi-Fi is on (`s_wifi_mode != 0`)**: `nil, "wifi active (ADC2 conflict)"`.
  ADC2 is shared with the Wi-Fi hardware, so try it only in an add-on that turns Wi-Fi off or does not use `-- @wifi`. A pin outside the allowed range: `nil, "pin not ADC2 (11..14)"`.
- Success: `{ pin=, count=, rate_hz=, samples={ raw, ... } }` — 12-bit raw values (0..4095).
  The buffer takes at most 2 KiB of PSRAM (1024×2 B) and is freed at the end. If an exit request arrives during the loop it leaves with `E_EXIT`. Between samples it yields to the main loop with `taskYIELD()` every 64 samples.
- Failure: `nil, "adc busy"`, `nil, "adc config failed"`, `nil, "adc read failed"`, `nil, "no memory"`.

---

## 10. Language packs (`/flash/lang`)

A language pack is a data-only Lua file. It maps screen-string keys to words
in that language.

```lua
-- @lang ko
-- @name 한국어
-- @flag KR
return {
  ["Radio"] = "라디오",
  ["Settings"] = "설정",
}
```

- **5 built-in languages**: `en` · `ko` · `ru` · `de` · `pt` (English / 한국어 /
  Русский / Deutsch / Português). They are compiled in, so they always work
  without a file in `/flash/lang` and fill the first row of the 5×2 flag
  screen. Adding `/flash/lang/*.lua` puts them in the remaining cells of the
  same screen. Keys that are missing fall back to English.
- Pack limits: up to **256** strings, key **64 bytes**, value **96 bytes**
  (`MAX_STR 256`, `KEY_LEN 64`, `VAL_LEN 96`). The string table lives in PSRAM.
- Flag codes: `KR GB US JP CN DE FR IT ES RU PT BR`. Any other code shows a grey placeholder icon.
- Choose the `.lua` in the file manager and press **Language pack**; the
  header's `-- @lang <code>` (or the file name when absent) becomes the code
  and it is installed to `/flash/lang/<code>.lua`. An existing code is
  overwritten. The 5 built-in codes are excluded from installation.
- Glyphs: Latin-1 European (`U+00A0..U+00FF`, `ä ö ü ß ç ã é …`), Cyrillic
  (Russian) and Hangul 16×16 bitmaps (based on NanumGothic, OFL) are drawn.
  Japanese kana and kanji have no built-in font.
- How to write and install language packs is in
  **[`example-lang-packs/GUIDE.ko.md`](../../example-lang-packs/GUIDE.ko.md)**
  (English: [`GUIDE.md`](../../example-lang-packs/GUIDE.md)), and the full key
  template is in [`example-lang-packs/ko.lua`](../../example-lang-packs/ko.lua).
- The progress text on the boot splash uses the `boot.loading` key. The
  English default is `Loading...`, and in the `ko` pack it is `불러오는 중...`.
  When no language is set or before the pack is read (very early in boot), the
  English default `Loading...` is used as it is.

---

## 11. Web file API (`/api/files`)

From the web UI connected over STA/AP you work with `/flash` directly. Since
an add-on cannot write to `/flash`, uploading and changing files is done
through this API.

| Request | What it does |
|---|---|
| `GET /api/files?path=/flash/addons` | folder listing JSON (`name`, `dir`, `size`) |
| `POST /api/files/upload?path=/flash/addons/x.lua` | stores the body as a file (streamed, up to 256 KiB) |
| `GET /api/files/download?path=/flash/decode/x.txt` | download a file |
| `DELETE /api/files?path=/flash/addons/x.lua` | delete a file/folder |
| `POST /api/files/mkdir?path=/flash/newdir` | create a folder |
| `POST /api/files/copy?src=/flash/a.txt&dst=/flash/sub` | copy into a folder |
| `POST /api/files/move?src=/flash/a.txt&dst=/flash/sub` | move/rename into a folder |
| `GET /api/addons` | the `.lua` list in `/flash/addons` (`file`, `name`, `trusted`) |
| `POST /api/addons/upload?name=x.lua` | add-on upload (up to 512 KiB) |
| `POST /api/addons/run?file=x.lua` | run (only enqueues a request to the main loop and answers at once) |
| `POST /api/addons/delete?file=x.lua` | delete |

- The `/files` page has the upload, list, download and delete UI.
- If `/flash/web/index.html` exists, `/` serves that file instead of the
  default page, and static files in `/flash/web/` open at `/web/<name>`. In
  other words the web UI itself can be swapped for one on LittleFS.
- A `wifi.txt` left by old firmware shows up neither in the listing nor in
  downloads. The Wi-Fi saved list now lives only in NVS.

---

## 12. Notes

- An add-on task has the same priority as the UI main loop, and only one runs
  at a time. Screen drawing is handled by the main loop instead, so input is
  not held up while drawing.
- While it runs, BLE, Wi-Fi and audio source streams are stopped (`-- @wifi` is
  the exception).
- When a run starts it takes Wi-Fi/BLE down, sleeps 50 ms, waits up to 400 ms
  for the previous add-on task's stack to be reclaimed (aiming for a largest
  internal RAM block of 16 KiB), then launches the Lua task. The task stack is
  16 KiB of internal RAM (12 KiB → 10 KiB on failure), taken after entering
  exclusive mode has freed internal RAM.
- The script is read once by `addons_run_path()` for the CRC and `-- @wifi`
  checks, and that buffer is handed to the task as it is (the task never reads
  flash again).
- When it ends, or you leave with a long press, the Lua state, task stack and
  script buffer are all freed and the main radio screen returns.
- Ending with an error is written to the serial log (`addon: <file>: ...`). A
  syntax error shows as `E_SYNTAX: ...` and a runtime error as `E_RUNTIME: ...`.
- **Error screen (`HMI_ERROR`, themed redesign in 2.2.10):** when an add-on ends
  with an error, a **non-fatal full-screen error screen** appears instead of a
  0.6 s toast. It is a calm card design that follows the four theme colours
  (`UI_BG`/`UI_PANEL`/`UI_LINE`/`UI_ACC`/`UI_FG`/`UI_MUTED`), with a circular
  `!` icon, a polite two-line message ("The add-on hit a problem. / It stopped
  for now."), and the Lua error split into three lines: `Where` (e.g.
  `addons/yuri_meteor3.lua (line 97)`), `Code` (`E_RUNTIME`) and `Message`.
  The footer hint is 10 px small text. **The radio sound keeps playing**, the
  screen never goes away by itself, and only a fresh button press closes it
  and returns to the radio screen. The existing crash report screen for boot
  panics/WDT is unchanged.
- Even when an add-on ends with an error, store changes made with
  `mr.store_set()` are still written to flash in `mr_lua_close()`.
- While an add-on runs, frequent operations such as `mr.set_freq()`,
  `set_band()`, `set_mode()` and `set_vol()` do not turn on automatic saving
  (`mark_change()` → 0.8 s/15 s NVS save) (flash lifetime protection, and no
  `SAVE` chip over the add-on screen). Only **explicit saves**,
  `mr.save_settings()` and `mr.preset_save()`, save as an exception. Automatic
  saving is put off until after the add-on ends.
- The top-bar notification slot and the `SAVE` chip are not drawn while an
  add-on owns the screen.

---

## 13. App screen notes (2.2.5) — Weather · Where? · Quick

- **Weather 6 pages (2.2.10, follows the four themes automatically)** — turn to
  change page:
  `NOW` (sky strip y=18..80 60 fps animation + city, current temperature,
  high/low, feels-like + `HOURLY` 8 slots + `FINE DUST`/`WIND`/`HUMIDITY`
  tiles), `7-DAY` (blue → orange temperature-range gradient bars), `DETAILS`
  (2×3 detailed metric cards), `SUN & SPACE` (sunrise-to-sunset arc +
  Kp·F10.7·NOAA R/S/G·solar wind Bt/Bz), `HF BANDS NOW` (MUF/LUF + 160m–10m
  5-bar signal strip + a one-line verdict), `LOCATIONS` (below; starts at
  `y=35` to fix the overlap with the header). Air-quality `PM2.5`/`PM10`/`US AQI`
  are Open-Meteo **model estimates**.
- **Web UI weather location setting (2.2.10):** in the `System → Settings`
  `WEATHER LOCATION` card you can switch AUTO (IP), type a city or
  coordinates, and choose, add or delete from the saved list (`wxlist`, max 10)
  (`GET/POST /api/wxloc`). It uses the same list as the radio-side setting.
- **Hidden menu (2.2.10):** seven short presses on the `About` screen open
  five safe tools: diagnostics (PSRAM/DRAM, uptime, reset reason, dropped
  commands, chip temperature), replay the 60 fps splash, preview the error
  screen, toggle the FPS overlay, and fire one weather shooting star at once
  (no eFuse or reset).
- **Location:** `weather_location` (NVS `wxloc`) stays compatible. When the
  value is empty or `AUTO`, a **background task** resolves country, city and
  coordinates with keyless IP geolocation (`https://ipwho.is/`, falling back
  to `https://get.geojs.io/v1/ip/geo.json`), and when offline or failing it
  falls back to the neutral default `SEOUL` / `Korea`. It never blocks boot,
  and the result is cached in `/flash/wxgeo.txt`. An existing user's saved
  `weather_location` is not overwritten automatically. When a city name is
  entered, Open-Meteo geocoding reads the country as well (`weather_country()`,
  `weather_place()` in `"Korea, Busan"` form).
- **LOCATIONS page (5/6):** turn = move between rows, click = select, long press =
  back on `Current Location (IP)`/`+ Add City`, delete on a saved location.
  `Current Location (IP)` sets `AUTO` and re-detects the IP at once;
  `+ Add City` takes a city name or `lat,lon` on the keypad. Up to **10**
  locations can be saved, in the new NVS key `wxlist`. Selecting one switches
  Weather, `Where?` and `mr.get_location()` to that location at once.
- **`Where?`** — the map is full width `308×104`, with a 2-line info bar
  below: station name + km/BRG, and `RX Country, City  >  TX Country, Place`
  (+ SFI/Kp when there is room). Country names come from the RODATA ITU table
  (`ui_where_itu.h`); an unknown code falls back to `<ITU> <site>`.
- **Quick menu**: a 12th item `Seek` (bit 11 = `0x0800`) was added. It does
  the same as SEEK in the menu. A setting saved with all 11 items on
  (`0x07FF`) migrates automatically to all 12 on (`0x0FFF`), and a mask where
  the user turned on only some items stays as it is.
