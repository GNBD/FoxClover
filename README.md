<p align="center">
  <img src="docs/images/banner.png" alt="FoxClover — a calm, minimalist pocket radio OS built for pure listening and DX" width="100%">
</p>

<p align="center">
  <b>English</b> · <a href="README.ko.md">한국어</a>
</p>

<p align="center">
  <a href="https://github.com/GNBD/FoxClover/blob/main/v2/prebuilt/README.md"><img src="https://img.shields.io/badge/Version-2.2.9-BAACF0?style=flat-square&amp;labelColor=152130" alt="Version 2.2.9"></a>
  <img src="https://img.shields.io/badge/ESP32--S3-N16R8-66C973?style=flat-square&amp;labelColor=152130" alt="ESP32-S3 N16R8">
  <img src="https://img.shields.io/badge/SI4732-receiver-66C973?style=flat-square&amp;labelColor=152130" alt="SI4732 receiver">
  <img src="https://img.shields.io/badge/ESP--IDF-v5.5.2-BAACF0?style=flat-square&amp;labelColor=152130" alt="ESP-IDF v5.5.2">
  <a href="https://github.com/GNBD/FoxClover/blob/main/LICENSE"><img src="https://img.shields.io/badge/License-MIT-66C973?style=flat-square&amp;labelColor=152130" alt="License MIT"></a>
  <img src="https://img.shields.io/badge/Build-261231114415-BAACF0?style=flat-square&amp;labelColor=152130" alt="Build 261231114415">
</p>

<p align="center">
  <sub>Firmware for the ATS-Mini pocket radio · ESP32-S3 N16R8 + SI4732 · 320×170 · AM / FM / LW / SW · SSB · RDS</sub>
</p>

## Why FoxClover

FoxClover began as an attempt to squeeze every digital text decoder — CW, RTTY, PSK31, SSTV, FT8 and friends — into one firmware. On a tiny 320×170 pocket radio that turned out messy and half-baked, so we stopped pretending. Instead of shipping decoders that almost work, the project pivoted to what actually matters every time you pick the radio up: **pure listening, crisp reception, eye-friendly dark themes, fast buttery transitions, and practical DX tools that fit a tiny screen.**

Nothing was thrown away. The earlier `miniradio` line (v1.2.33, with the decoders) is preserved untouched on the [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) branch, and its v1.2.33 release stays exactly as it was. FoxClover lives on `main` in [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2).

> **Early days:** FoxClover is still young and its full direction isn't set in stone yet — we're exploring what actually belongs on a pocket radio and will keep shaping and adding useful features over time. Ideas and feedback are always welcome in Issues.

And why the name **FoxClover**? Simply because we love foxes and four-leaf clovers.

## What's new in 2.2.9

- **Smoother internal UI motion (surgical, Animations-aware)** — the menu transition slides (`ANIM_TO_RADIO`, `ANIM_FORWARD`, `ANIM_BACK`) are now time-based: `anim_tick()` reads `esp_timer_get_time()` and derives progress from absolute elapsed time (`anim_time_t()` / `anim_ease()` in the new pure header `ui/ui_motion.h`), 11 slots of 17 ms (187 ms total), ease-out cubic. Late or skipped frames never stretch the motion and the end frame is always exactly `p = 1000`. Each frame marks only the rows that actually changed (`display_clear_dirty()` + `display_mark_dirty()` strip for TO_RADIO / FORWARD; full-screen invalidate for BACK, where every row shifts), and `anim_cancel()` resets the slide offset, the strip cursor and the display clip. `main.c` shortens its loop delay to 1 ms only while `anim_busy()`; idle cadence and power behaviour are unchanged, and with Animations OFF every transition stays instant. The RSSI / SNR bars on the radio screen get a tiny Q8 fixed-point low-pass (two `int16_t`, 4 B) so they glide between RSQ samples instead of jumping; first sample, band / frequency / mode change, no-RSQ and Animations OFF snap straight to the target so tuning stays snappy. A lightweight `ui_dx_meter_tick()` redraws only the two meter rows (y 120..139) and only when the shown value changes. Optional cursor / slider-knob glides and category-row focus animation were intentionally skipped (those screens redraw whole rows/pages per detent — partial glides risked flicker or stale pixels).
- **Build stats** — build `261231114415`; `foxclover.bin` 2,478,336 B (+880 B vs 2.2.8), app0 free 1,191,680 B (`0x122F00`); `.dram0.bss` 118,048 B (+40 B), `.dram0.data` 24,184 B (±0 B), `.rtc_noinit` 4 B (±0 B); `sdkconfig` unchanged; Secure Boot / Flash Encryption / eFuse off; `LUA_32BITS=1`; new host suite `test_v229.py`.

## What's new in 2.2.8

- **Clover-Fox boot splash at 60 fps — and both radio arcs now fade out completely** — the same 1.62 s animation, now paced in 60 fps slots (`CFOX_FPS 60` on `esp_timer_get_time()`, late slots skipped, encoder checked every frame) and rendered straight into the existing PSRAM display sprite (swap565), so the old full-frame `bg → fb` copy + byte-swap copy of all 54,400 px every frame is gone. Every settled layer is painted into the background buffer once — the 45×45 leaf layer as a `(colour, alpha)` patch from 505 ms, the stem from 560 ms, the build number from 760 ms, the whole emblem (ears + leaves + core) from 1220 ms, the wordmark from 1300 ms — and only the dirty rect of the layers alive at time t is copied, drawn and pushed (`display_mark_dirty()` + `display_flush()`, 32 % of the screen on average instead of 100 %). `fx_draw_arcs()` no longer calls `atan2f` / `cosf` / `sinf` / `sqrtf` per pixel (row-by-row radial shells, `tan(half angle)` wedge test, identical scan window), triangle SDF edge terms are hoisted, the stem takes one `sqrtf` per pixel, per-pixel divisions became one reciprocal per shape, hot helpers are force-inlined, and the wordmark / build number are sparse glyph caches rasterised once from the same AA fonts. **Both** radio-wave arcs now fade to `0.0` by `FX_T_ARC1` (outer `smoothstep(0,0.14,u) * (1 - smoothstep(0.42,0.98,u))`), so the resting frame is a clean Clover-Fox emblem + `FoxClover` wordmark + build number with no lingering arcs. Host parity vs the 2.2.7 formulas: 0 differing pixels across all 98 slots (5.33 M px), 0 writes outside the dirty rect. Frame rate is logged on serial: `splash: cfox splash: <frames> frames in <ms> ms (<fps> fps)`. All 2.2.7 rules kept (DBFM `ESP_RST_SW` + one-shot skip token, recovery menu, everything else unchanged).
- **Build stats** — build `261231112936`; `foxclover.bin` 2,477,456 B (+7,264 B vs 2.2.7), app0 free 1,192,560 B (`0x123270`); `.dram0.bss` 118,008 B (±0 B), `.dram0.data` 24,184 B (±0 B), `.rtc_noinit` 4 B (±0 B); `sdkconfig` unchanged; Secure Boot / Flash Encryption / eFuse off; `LUA_32BITS=1`; new host suite `test_v228.py`.

## What's new in 2.2.7

- **DBFM chain-boot splash fix (hotfix)** — DBFM (`ats-mini-dualboot`) chain-boots FoxClover with `esp_restart()`, so every normal DBFM boot arrived as `ESP_RST_SW` (3) and 2.2.6 rejected it, hiding the Clover-Fox splash. 2.2.7 allows `ESP_RST_SW` and replaces the blind `SW` rejection with an explicit **one-shot `RTC_NOINIT` skip token** (`SPLASH_SKIP_MAGIC 0x4658534B`, 4 B in RTC slow memory, 0 B DRAM `.bss`): `splash_mark_skip_next_boot()` is called right before the single `esp_restart()` call site in `v2/main/` (factory reset / recovery reboot), and the first `splash_show()` reads and clears the token immediately. So on a normal DBFM boot the Clover-Fox animation plays every time, while factory reset / setup finish / recovery reboot / crash dump still show the classic wordmark splash. All error reset reasons (`PANIC`, `INT_WDT`, `TASK_WDT`, `WDT`, `BROWNOUT`, `SDIO`, `USB`, `JTAG`, `EFUSE`, `PWR_GLITCH`, `CPU_LOCKUP`, `UNKNOWN`) still get the wordmark splash. `display_init()` sprite sanity re-checked (PSRAM sprite is created before `splash_show()`); `splash_fox.h` untouched.
- **Build stats** — build `261231105957`; `foxclover.bin` 2,470,192 B (+48 B vs 2.2.6), app0 free 1,199,824 B (`0x124ED0`); `.dram0.bss` 118,008 B (±0 B), `.dram0.data` 24,184 B (±0 B), `.rtc_noinit` +4 B; `sdkconfig` unchanged; Secure Boot / Flash Encryption / eFuse off; `LUA_32BITS=1`; new host suite `test_v227.py`.

## What's new in 2.2.6

- **Clover-Fox animated boot splash (normal cold boot only)** — a ~1.6 s 320×170 animation rendered from pure anti-aliased SDF math: the four-leaf clover blooms with a staggered pop (`ease_out_back`) and a `#9CF5C2` inner highlight, compact wide lavender fox ears rise from behind the top leaves and give a small decaying wiggle, dual symmetric radio-wave arcs (inner `#EEE4FF`, outer `#9CF5C2`) expand, and the two-tone **`Fox`** (`#B698F8`) + **`Clover`** (`#37C978`) wordmark fades in with a subtle upward glide (`DISPLAY_FONT_LARGE` glyphs), with the muted build number at `y=152`. Frames are paced at 30 fps by `esp_timer_get_time()` (late frames are skipped, never stretched) and pushed through the existing PSRAM display sprite; the two temporary PSRAM buffers are freed before the splash ends. `splash_policy.h` keeps it strictly to genuine normal boots (`POWERON`, `EXT`, sleep-timer `DEEPSLEEP`; 2.2.7 also allows DBFM's `SW` chain-boot with a one-shot skip token for intentional restarts) — every panic / watchdog / brownout / SDIO / USB / recovery / factory-reset / setup-finish / crash-dump restart keeps the existing wordmark wipe splash. Pressing the encoder during the animation still opens `RECOVERY`.
- **Weather `LOCATIONS` page escape fix** — the 4th page no longer traps the encoder in a wrap-around loop. Turning past the last row moves to `NOW`; turning back past the top row returns to `SPACE / DX` (and re-kicks the solar refresh). Entering `LOCATIONS` from `SPACE / DX` starts at row 0, entering from `NOW` starts at the last row scrolled into view — with 0, 1 or 10 saved cities (`weather_nav.h`).
- **Web Login default hint** — the System tab now shows a small muted `Default: admin / 12345678` hint right under the **Require login** switch (static text, 0 B RAM, wraps on narrow mobile widths).
- **Build stats** — build `261231104214`; `foxclover.bin` 2,470,144 B (+6,864 B vs 2.2.5), app0 free 1,199,872 B (`0x124F00`); `.dram0.bss` 118,008 B (+16 B), `.dram0.data` 24,184 B (±0 B); `sdkconfig` unchanged; Secure Boot / Flash Encryption / eFuse off; `LUA_32BITS=1`; new host suite `test_v226.py`.

## What's new in 2.2.5

- **Web UI (firmware-embedded)** — the Radio tab gets 14 band chip buttons (wired to `/api/cmd?band=0..13`, active band highlighted from `/api/status`), and the System tab's **Require login** switch now mirrors the saved state (`web_auth` in `/api/status`) after a page refresh.
- **Non-fatal fullscreen error screen (`HMI_ERROR`)** — an add-on that ends with an error no longer vanishes into a 0.6 s toast clipped to 39 characters. The radio audio keeps playing and a black/red fullscreen error page shows the complete message (up to 160 B, wrapped into 6 lines) until a fresh button press closes it. The boot crash report stays as it was.
- **Per-add-on isolated storage (`mr.store_get` / `mr.store_set`)** — add-ons can keep small key/value state (string, number, boolean; `nil` deletes) without Root in `/flash/addons/.data/<stem>.kv`, 4096 B per add-on, key 32 B, value 256 B. The state lives in PSRAM while running and is flushed once on exit only when changed.
- **Display queue & sync flush** — queue raised 512 → 2048 commands and 8,192 → 16,384 text bytes (PSRAM only); new `mr.disp_dropped()` and `mr.flush(true)` (waits up to 150 ms for the panel flush).
- **Audio stream safety** — `audio_stream.c` no longer puts a 9,216 B `int32 tmp[]` on its 8 KiB stack and scales volume in place inside `pcm[]` (stereo no longer corrupts samples); `mr.i2s_setup` is now Root-only.
- **Weather 4 pages** — `NOW` (icon, hero temp, `FEELS` / `HUM` / `WND` / `hPa` cards, `PM2.5 est` / `PM10 est`), `7-DAY` (rain probability %), `SPACE / DX` (cached SFI, Kp, R, S, G), `LOCATIONS` (background keyless IP auto-location when the setting is empty/`AUTO`, up to 10 saved places in the new NVS key `wxlist`, neutral Seoul fallback; saved `weather_location` is never overwritten). `mr.get_location()` and `Where?` now show the resolved place (`Korea, Busan` style).
- **`Where?` redesign** — full-width 308×104 map plus a 2-row info bar: station + km/BRG, and `RX Country, City > TX Country, Place` (RODATA ITU→country table) with SFI/Kp when it fits.
- **Quick menu `Seek`** — 12th item (bit 11). The old 11-item "all on" mask `0x07FF` migrates to `0x0FFF`; custom partial masks are kept.
- **Docs** — `v2/docs/lua-api.md` and both add-on guides cover the new APIs, Lua 5.4.7 `LUA_32BITS=1` math notes (`math.atan(y, x)` instead of `math.atan2`; `pow`/`cosh`/`sinh`/`tanh` disabled) and a 350 ms double-click recipe built on `mr.millis()` (no native double event, so clicks stay instant).

## What's new in 2.2.4

- **Wi-Fi wait fix (critical)** — Get Add-ons, `-- @wifi` add-ons and `mr.wifi_on()` no longer poll the one-shot got-ip toast flag (cleared ~20 ms after connect); they wait on the real STA connection state (`s_sta_connected`), so downloads and add-on network calls stop timing out right after connecting.
- **Get Add-ons reliability** — a standalone configured SSID is no longer dropped when the saved list is empty; the Wi-Fi STA raised by the Get Add-ons screen stays up while you browse and install several add-ons and turns off when you leave the screen; the same error message is no longer printed twice.
- **Trust hardening** — a user-edited copy of a built-in add-on is no longer auto-trusted on upgrade (only a byte-identical built-in is registered), and the `.trust` helpers use a PSRAM buffer with explicit NUL termination and checked bounds.
- **No new features**: 5 surgical bug fixes from the 2.2.3 add-on audit, `.bss` internal RAM delta 0 B, `sdkconfig` unchanged.

## What's new in 2.2.3

- **6 built-in Fox add-ons** — the three old starter scripts are replaced by `fox_morse.lua`, `fox_clover_catch.lua`, `fox_breaker.lua`, `fox_snake.lua`, `fox_weather_dx.lua` (uses `mr.get_location()` with a neutral Seoul fallback) and `fox_spectrum.lua` (analog VU/needle `METER` page). They are embedded in flash as constants (0 B internal RAM), installed to `/flash/addons/` on first boot, and registered in `.trust`; existing user `.lua` files are left untouched.
- **Get Add-ons (Settings ▸ Add-ons ▸ Get Add-ons)** — browse the official add-on catalog (`example-addons/index.json`) and install with one press. Native C only (Lua stays read-only), single whitelisted URL (`raw.githubusercontent.com/GNBD/FoxClover/...`), ESP-IDF certificate bundle TLS, 32 KiB catalog / 128 KiB script caps, size + SHA-256 verification, atomic temp-file + rename install, `.trust` CRC registration, and **never auto-runs** the script. Lists `Installed` status; when Wi-Fi is off it briefly raises a saved AP and restores it afterwards.
- **Add-on stability audit** — every PSRAM buffer in the add-on engine, Lua `mr` API and the new downloader is freed on all exit paths (success, HTTP error, size/SHA mismatch, OOM, cancel); a top-level `mr.exit()` no longer falls through to `main()`; error screens stay until dismissed. New UI strings are translated in KO / RU / DE / PT.
- **Docs & tests** — `v2/docs/lua-api.md` updated for the built-in 6 add-ons and Get Add-ons; new host suite `test_v223.py` (URL/filename allow-list, SHA-256 match + 1-bit flip rejection, real `index.json` hashes for all 10 entries, embedded add-on equality + Lua syntax/mock-QoS checks, language table hygiene).

## Screen Gallery

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/main.png" alt="FoxClover main radio screen — 99.80 MHz FM stereo, NHK World Radio Japan 1/3, AFC pill, RSSI / SNR bars and frequency ruler" width="100%">
      <br>
      <b>Main Radio</b><br>
      <sub>HERO frequency · AFC pill · RDS / EiBi station line · RSSI, SNR and ruler</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/menu.png" alt="FoxClover 3×2 Settings menu — six large tiles for Radio, Tune, Audio, Display, Pro/RF and System, each with its own 24×24 icon" width="100%">
      <br>
      <b>3×2 Menu</b><br>
      <sub>Radio · Tune · Audio · Display · Pro/RF · System — six big, friendly tiles</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/settings.png" alt="FoxClover Settings submenu (Display) — clear rows for Back, Brightness 80%, Auto brightness and Theme Clover, each with its live value" width="100%">
      <br>
      <b>Submenu — Display</b><br>
      <sub>Back · Brightness · Auto brightness · Theme — one clear row per setting</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/themes.png" alt="FoxClover theme picker — 2×2 cards for Clover, Lavender, Blue and Amber, each drawn in its own palette" width="100%">
      <br>
      <b>Theme Picker</b><br>
      <sub>2×2 visual cards, each painted in its own palette</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/weather.png" alt="FoxClover Weather screen — 23 °C partly cloudy, humidity, wind, PM10 17, PM2.5 12 and a 3-day forecast" width="100%">
      <br>
      <b>Weather &amp; Air Quality</b><br>
      <sub>Current, hourly and 3-day forecast · PM10 / PM2.5</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/about.png" alt="FoxClover About screen — rounded badge, wave arcs, fox ears and four-leaf clover emblem, FoxClover wordmark, VERSION 2.1.1 and BUILD 261229155625" width="100%">
      <br>
      <b>About</b><br>
      <sub>FoxClover emblem · VERSION 2.1.1 · BUILD 261229155625</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/where.png" alt="FoxClover Where? DX map — world map outline, grey line, great-circle arc and bearing to an EiBi transmitter, SFI 105 Kp 2.3" width="100%">
      <br>
      <b>Where? — DX Map</b><br>
      <sub>See where the station broadcasts from — world map, km and bearing</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/bands-bc.png" alt="FoxClover Extras Bands — broadcast view: B26 WINTER, SFI 105, Kp 2, R0, DAY, GOOD, 9 BC meter bands rated BEST to BAD" width="100%">
      <br>
      <b>Bands — Broadcast (BEST / BAD)</b><br>
      <sub>Today's shortwave broadcast bands at a glance — from BEST to BAD</sub>
    </td>
  </tr>
</table>

<details>
  <summary><b>More — extra &amp; advanced screens</b> (4)</summary>
  <br>
  <table>
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/bands-ham.png" alt="FoxClover Extras Bands — amateur view: 9 HAM meter bands from 80m to 10m, 17m GOOD selected" width="100%">
        <br>
        <b>Bands — Amateur (HAM)</b><br>
        <sub>9 HAM bands, 80 m → 10 m · pressing a row opens a safe Jump confirm (default NO)</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/quick.png" alt="FoxClover Quick items editor — switch-only rows for Volume, Brightness, Band, Mode, Bandwidth and Step" width="100%">
        <br>
        <b>Quick Items</b><br>
        <sub>Switch-only editor for the long-press Quick List</sub>
      </td>
    </tr>
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/i18n.png" alt="FoxClover Language sample — the same words in English, Korean, Russian, German and Portuguese with anti-aliased 4bpp fonts" width="100%">
        <br>
        <b>Languages — EN / KO / RU / DE / PT</b><br>
        <sub>Built-in English, 한국어, Русский, Deutsch and Português with anti-aliased wide glyphs</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/splash-wipe.png" alt="FoxClover splash screen — left-to-right colour wipe of the FoxClover wordmark, no loading bar" width="100%">
        <br>
        <b>Splash — Color Wipe</b><br>
        <sub>Left-to-right colour wipe of the FoxClover wordmark, no loading bar (60 % of the reveal shown)</sub>
      </td>
    </tr>
  </table>
</details>

<p align="center">
  <sub>All UI previews above are host-rendered from the firmware's exact 320×170 layouts, fonts and palettes (not camera captures).</sub>
</p>

## Key Features

### Pure Reception & Memory

- **AM / FM / LW / SW** with SSB + BFO and RDS on the SI4732. No decoder code in the image — RAM, flash, CPU and RF noise budget all go to listening quality and stability.
- **Per-band memory** — every band remembers its last frequency, mode and step.
- **Per-mode memory** — FM / AM / LSB / USB each remember bandwidth, AGC, RF gain, SoftMute, AVC, Squelch, BFO and Hi-Cut.
- **Pro / RF screen** gathers every expert receiver setting in one place.
- **ATS** up to 99 stations, Favorites, and a `/flash` file manager.

### DX & Conditions

- **Extras › Bands** — a propagation and band condition board: 18 meter bands (9 BC + 9 HAM) rated `BEST / GOOD / FAIR / POOR / BAD` from solar elevation, season and space weather, with an overall `GREAT / GOOD / FAIR / POOR / STORM` badge, `DAY / TWILIGHT / NIGHT`, and `R2! / G1! / S1!` alert pills. Everything fits one screen with zero scrolling.
- **ITU season auto-detection** — `Bxx WINTER` from the last Sunday of October, `Axx SUMMER` from the last Sunday of March (for example, 2026-12-29 → `B26 WINTER`).
- **NOAA SWPC** — `SFI`, `Kp` and the NOAA `R / S / G` scales (`noaa-scales.json`), refreshed in the background with a 45-minute cache. Offline it falls back to neutral defaults and shows `--` instead of inventing values.
- **Safe Jump** — pressing a band row never tunes directly. It opens a confirmation sheet (`Jump to 31m?` / `9580 kHz  AM`) that defaults to **NO**; only YES tunes.
- **EiBi v3** — shortwave schedule with ITU country and transmitter site codes. Same-channel stations rotate every 5 seconds (`1/N`), an old database shows `OLD DB - DOWNLOAD AGAIN`, and failed downloads give a specific reason (`NO NET`, `LOW MEM`, `HTTP xxx`, `TIMEOUT`, `PARSE 0`, …).
- **Where?** — offline world map outline, day/night grey line, great-circle arc with distance and bearing to the matched EiBi transmitter, and a NOAA SFI / Kp strip.
- **Weather & air quality** — Open-Meteo current conditions, hourly and 3-day forecast with `PM10` / `PM2.5`, keeping the last answer cached.

### Calm UI & Themes

- **320×170 screen done properly** — fixed-slot top bar with a notification queue (`SAVE`, …), 3×2 Settings grid, 4bpp anti-aliased fonts, 24×24 icons.
- **Four dark themes** — `Clover`, `Lavender`, `Blue` and `Amber`, picked in a 2×2 visual card picker where each card previews its own palette.
- **Theme-reactive splash** — wordmark that follows the theme, revealed by a left-to-right colour wipe (no loading bar), then a 120 ms / 240 ms boot fade.
- **PSRAM snapshot transitions** — menu ↔ radio and forward/back transitions capture source and destination once into PSRAM snapshots and `memcpy` slices per frame: one flush per frame, all 11 frames kept.
- **Quick List** on long press, with a switch-only Quick items editor.
- Six-step first-boot wizard, idle screen-off, auto brightness, battery readout, and CPU 80 / 160 / 240 MHz (default 160).

### Extensibility & Languages

- **Lua 5.4.7 add-ons** — execution-only apps declared with `-- @name` (optional `-- @wifi`). PSRAM-only heap (1 MiB cap, 128 KiB script, 512-command display queue), 8M-instruction budget and `pcall` isolation: a failing add-on returns to the radio with a visible reason instead of rebooting. BLE and Wi-Fi are paused while an add-on owns the screen and restored afterwards. Six Fox add-ons ship built in (restored to `/flash/addons/` on first boot) and **Settings ▸ Add-ons ▸ Get Add-ons** installs more from the verified catalog. Example add-ons and developer guide: [`example-addons/`](example-addons/README.md).
- **`.layout` runtime layouts** and a `/flash` file manager.
- **Multilingual support** — **English / 한국어 / Русский / Deutsch / Português** built in, plus `.lua` language packs in `/flash/lang` (5×2 flag picker, PT/BR flags, Latin-1 + Cyrillic + Korean glyphs) with English fallback for missing keys. Language pack guide: [`example-lang-packs/GUIDE.md`](example-lang-packs/GUIDE.md).

### Zero-bloat Performance

- No digital text decoders and no built-in OTA — the build stays small and quiet.
- Dirty-rectangle-only flushes; idle screens redraw nothing.
- One unified embedded Web UI (SPA) for radio, presets, add-ons, files and system.

## Controls

| Screen | Turn | Press | Hold |
|---|---|---|---|
| **Main radio** | Tune (with the shaft pressed = digit place) | Settings (3×2 menu) | Quick List |
| **Settings** | Move tile | Open category | Back to radio |
| **Quick List** | Move row | Adjust value / open option / toggle | Back to main |
| **Theme picker** | Move cursor | Apply live | Back to Display |
| **Quick items** | Move row | On / off | Back |
| **Extras › Bands** | Toggle `BC \| HAM` ↔ band rows | Switch toggle · open Jump confirm (default **NO**) | Back to Extras |
| **Where?** | Station | Refresh | Back |
| **Weather** | Now / 3-day | Place | Back |

## Themes

| Theme | Accent | Splash wordmark | Character |
|---|---|---|---|
| **Clover** (default) | `#66C973` + `#BAACF0` | `Clover` in clover green | `#0C141F` base · `#152130` cards · `#E4ECF5` text |
| **Lavender** | `#BAACF0` | `Fox` in lavender | deep plum slate |
| **Blue** | `#5FA8E8` | two-tone `FoxClover` | Clover layout with a crisp eye-friendly blue |
| **Amber** | `#E8B04C` | two-tone `FoxClover` | warm amber DX theme |

All four are dark for eye comfort and low display RF noise.

## Flash Prebuilt Firmware

> **Easiest option (Browser + DBFM v4.3.8):** Flash FoxClover together with **DBFM v4.3.8** dual-boot recovery right from Chrome or Edge via Web Serial at **[gnbdatsmini.netlify.app](https://gnbdatsmini.netlify.app/)**.

Prebuilt images are in [`v2/prebuilt/`](https://github.com/GNBD/FoxClover/tree/main/v2/prebuilt), built from `v2/` with ESP-IDF v5.5.2 (`esp32s3`). **eFuse, Secure Boot and Flash Encryption are never touched.**

| File | Flash offset | Size | SHA-256 |
|---|---|---|---|
| [`foxclover-merged.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover-merged.bin) | `0x0` — one-click: bootloader + partition table + OTA data + app | 2,626,192 B | `2712a2b983217d51452c99a66817e185f3231bc2a751e68408ddeb752a476990` |
| [`foxclover.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover.bin) | `0x10000` — app0 / ota_0 | 2,560,656 B | `7a4d6870f5158b9d21f994218049d5198e4ac826dbefe22148b20463fec8ab7c` |

> **Back up the full 16 MB flash before writing at `0x0`.**

```sh
# 1. Full 16 MB backup first (writing 0x0 replaces the bootloader area)
esptool.py --chip esp32s3 -p <port> -b 460800 read_flash 0x0 0x1000000 flash-backup.bin
```

One-click image (bootloader + partition table + OTA data + app):

```sh
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 foxclover-merged.bin
```

App partition only (App0 at `0x10000`):

```sh
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x10000 foxclover.bin
```

- Flash: 16 MB, QIO, 80 MHz. Partition table: `nvs 0x9000 20K | otadata 0xE000 8K | app0 0x10000 3.5M | app1 0x390000 3.5M | ffat 0x710000 1.3M | recovery 0x860000 1.6M | littlefs 0xA00000 5.6M | …`
- `PROJECT_NAME` is `foxclover` from 2.1.1 on, so the images are `foxclover.bin` / `foxclover-merged.bin`; older `miniradio-v2*.bin` names were used up to 2.1.0. The BLE advertising name and the Wi-Fi AP SSID are both `FoxClover`.
- Full details: [`v2/prebuilt/README.md`](https://github.com/GNBD/FoxClover/blob/main/v2/prebuilt/README.md).

## Build from Source

Requires ESP-IDF v5.5.2, target `esp32s3`:

```sh
cd v2
idf.py build
idf.py merge-bin
```

- The build number comes from the app descriptor timestamp (`YYMMDDHHMMSS`) and is cached on incremental builds. To stamp a fresh one, delete `build/esp-idf/esp_app_format/CMakeFiles/__idf_esp_app_format.dir/esp_app_desc.c.obj` before building.
- `idf.py merge-bin` writes `build/merged-binary.bin`; the shipped images are copied to `v2/prebuilt/`.

## Host Tests

Pure-logic and generator checks live in [`v2/test/host/`](https://github.com/GNBD/FoxClover/tree/main/v2/test/host) and run on a normal Python 3 install:

```sh
python3 v2/test/host/test_swap565.py
python3 v2/test/host/test_hero_size.py
python3 v2/test/host/test_phase3_pure.py
python3 v2/test/host/test_splash_brand.py
python3 v2/test/host/test_v201_fixes.py
python3 v2/test/host/test_v210_bands.py
python3 v2/test/host/test_v225.py
python3 v2/test/host/test_v226.py
python3 v2/test/host/test_v227.py
python3 v2/test/host/test_v228.py
python3 v2/test/host/test_v229.py
```

## Repository Layout

| Path / branch | What it is |
|---|---|
| `main` | FoxClover 2.2.9 |
| [`v2-renewal`](https://github.com/GNBD/FoxClover/tree/v2-renewal) | development branch |
| [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) | previous `main` — miniradio 1.2.33, the decoder line, preserved |
| [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2) | FoxClover ESP-IDF project (build target) |
| `main/`, `components/`, `docs/`, `nuttx/` | old miniradio 1.x source line |
| [`v2/docs/ui.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/ui.md) | screen-by-screen UI specification |
| [`v2/docs/lua-api.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/lua-api.md) | Lua add-on API |

## License & Credits

FoxClover is released under the **MIT License** — see [`LICENSE`](https://github.com/GNBD/FoxClover/blob/main/LICENSE). Third-party notices are in [`licenses/`](https://github.com/GNBD/FoxClover/tree/main/licenses).

**MIT License · Copyright (c) miniradio Contributors & FoxClover**

Thanks to: the `miniradio` contributors, **EiBi** (shortwave schedule), **NOAA SWPC** (space weather), **Open-Meteo** (weather and air quality), **LovyanGFX**, and **Lua**.
