# FoxClover 2.1.1 (`v2/`)

ATS-Mini (ESP32-S3 N16R8 + SI4732) firmware source. See the repository root
[README](../README.md) for the project direction, highlights, branch layout
and flashing instructions.

## 2.1.1 changes (since 2.1.0)

* **Unified FoxClover naming**:
  - `v2/CMakeLists.txt`: `project(foxclover VERSION 2.1.1)`, `PROJECT_VER "2.1.1"`.
    The build now produces `build/foxclover.bin` and `esp_app_desc.project_name`
    is `foxclover`. Build number `261229155625`.
  - `main/version.c`: `app_project_name()` fallback `"FoxClover"`.
  - `main/setup.c`: setup welcome title `"FoxClover"` (was `"GNBD miniradio"`).
  - `main/ui/ui_misc.c`: About GitHub page `"FoxClover"`. The legal line
    `"MIT - miniradio Contributors"` and every `Copyright (c) miniradio
    Contributors` header are untouched.
  - `main/addons.c`: the Morse beacon sends `CQ DE FOXCLOVER`; the add-on
    loading screen reads `FoxClover` (was `MINI RADIO`).
  - `main/ble.c`: `DEVICE_NAME "FoxClover"` (BLE advertising name).
  - `main/wifi.c` + `ui/ui_wifi.c` + `menu.c` + `wifi_ui.c`: Wi-Fi AP SSID is
    now `FoxClover` (was `MINI-radio`) and the Wi-Fi screens/toasts show it.
* **About emblem (Option C "Badge + Wave Arcs")** — `about_mark()` in
  `main/ui/ui_misc.c` replaces the old 4-dot + stick-triangle mark with a
  34x34 rounded badge (`UI_BG` fill, `UI_LINE` 1 px outline, r 7): left/right
  radio wave arcs (two arcs per side, r 12 / 15, 3-degree cos/sin polylines;
  left `UI_ACCENT_ALT`, right `UI_ACC`), a 2 px fox-ear roofline in
  `UI_ACCENT_ALT` and a 4-leaf clover in `UI_ACC` (four r 3 circles at
  (+-3,+-3) + filled r 3 centre circle + 4 px curved stem). The 34x34 box
  (y 29..62) clears the panel top (y 24) and the `FoxClover` wordmark (y 64).
* **Prebuilt images renamed**: `prebuilt/foxclover.bin` (app, `0x10000`) and
  `prebuilt/foxclover-merged.bin` (full, `0x0`); the old `miniradio-v2*.bin`
  files were removed. `bootloader.bin` and `partition-table.bin` are unchanged
  (the merged image is assembled with the unchanged prebuilt bootloader).
* **Not touched**: `web.c` / `web_ui.h` (legacy embedded Web UI still carries
  `MINI-radio` text; separate Web UI phase), generated
  `ui/ui_editor_assets.c`, `ui_boot_reveal()` timing, `sdkconfig`
  (`sha256 bdfe37a0...f976`), no eFuse / Secure Boot / Flash Encryption.
* **Host tests**: `test_splash_brand.py` checks 2.1.1 + `project(foxclover ...)`,
  BLE `DEVICE_NAME "FoxClover"`, setup/About `FoxClover`, `CQ DE FOXCLOVER`,
  the add-on loading screen, the Wi-Fi AP SSID and the emblem primitives/box
  fit; `test_v210_bands.py` version assertion updated to 2.1.1. All 6 suites
  pass (EXIT=0).

## 2.1.0 changes (since 2.0.1)

* **Splash colour wipe — loading bar removed**: the 4 px bar is gone. The
  splash now paints the whole wordmark in muted grey (`UI_MUTED`) and then
  draws the vivid theme wordmark on top inside a tight clip rectangle whose
  width grows with progress: `clip x = word_x .. word_x + word_w * pct / 100`
  (`ui_draw_splash_wipe()` in `ui_core.c`, `splash_wipe_clip_w()` in
  `splash_brand.h`). Works for `Fox` (3), `Clover` (6) and `FoxClover` (9);
  smooth monotonic ease-out steps from `splash_progress()`, only the wordmark
  band is redrawn (zero extra RAM). `ui_boot_reveal()` fade-out 120 ms /
  atomic flush / fade-in 240 ms is untouched.
* **Extras > Bands (propagation & band condition board, `HMI_BANDS`)**:
  - New pure header `main/bands_model.h` (no ESP-IDF headers; host-tested):
    ITU HF season (`Bxx WINTER` from the last Sunday of October, `Axx SUMMER`
    from the last Sunday of March), solar elevation at the receiver via
    `dx_math.h` (`DAY` / `TWILIGHT` / `NIGHT` + 0..1 dayness), rating
    `BEST/GOOD/FAIR/POOR/BAD` for 18 bands — BC `60m 49m 41m 31m 25m 22m 19m
    16m 13m` and HAM `80m 60m 40m 30m 20m 17m 15m 12m 10m` — overall summary
    `GREAT/GOOD/FAIR/POOR/STORM`, and the `noaa-scales.json` R/S/G parser.
    Low bands fade in daylight (D-layer) and shine at night while Kp is
    quiet; mid bands follow SFI/Kp; high bands need SFI + daylight (per-meter
    opening threshold: 19m ~100, 10m ~125). Kp >= 6 or G >= 2 -> STORM;
    R >= 2 peels daytime HF and raises an `R2!` alert pill; summer adds the
    80m/60m daytime penalty and a small high-band lift; winter nudges
    low/mid up. Offline uses neutral defaults (SFI 100, Kp 2, R0, G0) and
    the screen shows `--` for every missing live value.
  - `solar.c` fetches `https://services.swpc.noaa.gov/products/noaa-scales.json`
    in the same background `solar_task` (Wi-Fi STA / BLE bridge only, 45 min
    TTL, cached in `/flash/prop.txt` as `r= s= g=`, failure ignored, never
    blocks the UI). New accessors `solar_have_r/s/g()`, `solar_r/s/g()`.
  - `ui_bands.c`: 320x170, zero scrolling — summary line
    `B26 WINTER · SFI 105 · Kp 2 · R0` + `[R2!/G1!/S1!] [DAY] [GOOD]` pills;
    `[ BC | HAM ]` toggle as cursor slot 0 plus a compact weather line
    (`5C  CLEAR · PM2.5 12`, only while weather.c data is fresh); 9 rows in
    two columns (left 5, right 4) with band name + colour badge
    (BEST=accent, GOOD=alt accent, FAIR=FG, POOR=gold, BAD=red).
  - Safe navigation: turn wraps toggle + 9 rows; press on the toggle switches
    BC/HAM instantly; press on a band row opens `ui_draw_confirm()`
    (`Jump to 31m?` / `9580 kHz  AM`) with the default button **NO** — only
    YES tunes (freq + mode + `band_index_for_freq` + `band_clamp_freq` +
    `sync_step` + `radio_apply` + `mark_change`, save pending, `page_radio()`
    to HMI_TUNE). NO or hold returns to Bands untouched; hold on Bands returns
    to Extras.
  - Jump frequencies (verified inside meter band and radio SW / amateur
    limits): BC 4900 6055 7405 9580 11800 13700 15195 17800 21500 kHz AM;
    HAM 3700 LSB, 5357 USB, 7050 LSB, 10136 / 14074 / 18100 / 21074 / 24915 /
    28074 kHz USB. 41m uses 7405 kHz so it does not land on the 40m amateur
    band edge (7300 kHz) that `band_index_for_freq()` would pick.
  - KO + RU translations added for `Bands`, `WINTER`, `SUMMER`, `BEST`,
    `GOOD`, `FAIR`, `POOR`, `BAD`, `Jump to`, `Refresh` (plus
    `DAY`/`TWILIGHT`/`NIGHT`, `GREAT`/`STORM`, `Propagation and band
    conditions`).
* **Host tests**: new `test/host/test_v210_bands.py` (season boundaries,
  propagation model, parser with the real NOAA fixture shape, confirm default
  NO, splash clip wipe; mirrors the C header and, when zig cc is present,
  compiles a harness against `bands_model.h` and compares every result).
  `test_splash_brand.py` updated for 2.1.0 + wipe.
* **Version**: `PROJECT_VER` 2.1.0, build `261229153510`. `web.c` /
  `web_ui.h` untouched; no eFuse / Secure Boot / Flash Encryption.

## 2.0.1 fixes (since 2.0.0)

* **Hangul / Cyrillic AA text**: `aa_draw_cell()` alpha is now
  `(acc * 15 + 32768) >> 16` (0..15) instead of the old `>> 16` then `/255`
  form that evaluated to 0 for every pixel (all wide glyphs were invisible).
* **AFC pill**: `ui_dx_afc_poll()` is called from `rsq_poll()` (HMI_TUNE).
* **2×2 visual Theme Picker** (`HMI_THEME`): four cards each painted in its
  own palette (wordmark, mini AFC pill, theme name, 4 colour swatches); turn
  moves, press applies live with a toast, hold returns to Display.
* **Quick items editor**: toggle switches only — no ON/OFF text.
* **Splash → Main**: splash stays until 100% loaded (radio init, first
  battery poll, bounded first RSQ sample, initial EiBi lookup, bar at 100%),
  then fade-out 120 ms → atomic finished `page_radio()` frame → 8 ms pause →
  ease-out fade-in 240 ms.
* **Transition lag root cause**: `ANIM_TO_RADIO` / `ANIM_FORWARD` /
  `ANIM_BACK` render source and destination once into PSRAM snapshots and
  only `memcpy` slices per frame (one flush per frame, 11 frames kept).
* **EiBi**: live-line regression test (`9580 kHz` @ 05:51 UTC Tue → KBS World
  Radio); old-format DB shows `OLD DB - DOWNLOAD AGAIN` in `Where?` and in
  the Main station line instead of `No station match` / silence.

## What this build is

* **Radio stack**: AM / FM / LW / SW, SSB + BFO, RDS, EiBi v3, BLE (NUS),
  Wi-Fi, weather, clock, battery, audio, LittleFS / Lua runtime, `/flash` file
  manager and `.layout` runtime layouts.
* **No digital text decoders** — CW / RTTY / PSK31 / SSTV / FT8 / FT4 / WSPR /
  JS8 / Olivia are not part of this build. They were dropped from the sources
  and the image to keep RAM, flash, CPU and RF noise budget for listening
  quality and stability. The legacy decoder line (miniradio 1.2.33) is kept on
  the `miniradio-last` branch.
* **4 dark themes** — `Clover` (default: `#0C141F` base, `#152130` cards,
  `#E4ECF5` text, `#66C973` primary accent, `#BAACF0` secondary accent),
  `Lavender`, `Blue`, `Amber` (Settings > Display > Theme — 2×2 visual card
  picker, each card previews its own palette).
* **Theme-reactive splash wordmark** — `Clover` → “Clover” in clover green
  (`#66C973`), `Lavender` → “Fox” in lavender (`#BAACF0`), `Blue` / `Amber` →
  two-tone “FoxClover” (Fox lavender + the theme's accent for Clover). Custom
  `.layout` palettes fall back to the fixed two-tone wordmark. The splash
  stays minimal: wordmark + build number at the bottom (2.1.0 replaced the old
  4 px bar with the left-to-right colour wipe). Setup welcome and About keep
  the fixed two-tone **FoxClover**.
* **Per-band / per-mode memory** — each band remembers its last frequency,
  mode and step; each mode (FM / AM / LSB / USB) remembers BW, AGC, RF gain,
  SoftMute, AVC, Squelch, BFO and Hi-Cut.
* **Extras** — Clock, Weather (Open-Meteo current, hourly, 3-day, PM10 /
  PM2.5, cached last answer), **Where?** (offline world map outline,
  day/night grey line, great-circle arc / distance / bearing to the matched
  EiBi transmitter, NOAA SFI / Kp strip) and **Bands** (2.1.0 propagation &
  band condition board: BC / HAM meter bands rated BEST..BAD with safe jump
  confirmation defaulting to NO).
* **EiBi v3** — ITU country code + transmitter site code, same-channel
  station rotation every 5 s with `1/N`, and specific download failure
  reasons (`NO NET`, `LOW MEM`, `TASK ERR`, `FS ERR`, `HTTP xxx`, `TIMEOUT`,
  `WRITE ERR`, `PARSE 0`, `RENAME ERR`).
* **QUICK** — vertical quick list on long press, `Hi-Cut` included, and an
  toggle-switch editor (switches only) under Settings > Display > Quick items.
* **Language** — English / 한국어 / Русский compiled in, plus `.lua` language
  packs in `/flash/lang` with English fallback for missing keys.
* **Lua 5.4.7 add-ons** — execution-only apps (`-- @name`, optional
  `-- @wifi`), exclusive mode (BLE, Wi-Fi and stream audio stopped, Wi-Fi only
  when declared), Lua heap in PSRAM only (512 KiB cap, no internal-RAM
  fallback), zero idle memory, 12 KiB task stack in internal RAM (16 → 12 →
  10 KiB fallback), 8M-instruction budget and `pcall` error return to the
  radio with a visible reason. BLE / Wi-Fi are restored to their previous
  state after the add-on exits.
* **Top bar** on every screen and popup with fixed slots and a notification
  queue (`SAVE`, ...); 3x2 Settings grid; Pro / RF screen gathers AGC, AVC,
  De-emphasis, Soft mute, Squelch, BFO, Hi-Cut.
* **No built-in OTA** — no firmware update endpoint or background check.
* **Web UI overhaul** is still in progress; not part of this image.

## Build

ESP-IDF v5.5.2, target `esp32s3`:

```sh
idf.py build
idf.py merge-bin
```

The build number (`app_build_no`) comes from the ESP app descriptor time
(`YYMMDDHHMMSS`) and is cached on incremental builds. Delete
`build/esp-idf/esp_app_format/CMakeFiles/__idf_esp_app_format.dir/esp_app_desc.c.obj`
before building to stamp a fresh build number.

`merge-bin` writes `build/merged-binary.bin`, copied to
`prebuilt/foxclover.bin`; the shipped `prebuilt/foxclover-merged.bin` is
assembled at `0x0` from the unchanged `prebuilt/bootloader.bin`,
`prebuilt/partition-table.bin`, `build/ota_data_initial.bin` and the new
`prebuilt/foxclover.bin` (see [prebuilt/README.md](prebuilt/README.md) for
offsets, sizes and SHA-256).

## Layout

```
v2/
  CMakeLists.txt  sdkconfig.defaults  partitions.csv
  main/            radio/UI sources, splash.c + splash_brand.h,
                   bands_model.h (pure Bands model + noaa-scales parser),
                   ui/ui_shell.c (menu shell), ui/ui_tokens.h (theme tokens),
                   ui/ui_bands.c (Extras > Bands), ui/ui_where.c (Where?)
  components/      drivers (si4732, display, encoder, audio, band, battery,
                   rds, storage, lua, lovyan_gfx) + display/fonts/kr16.bin
                   (16x16 Hangul bitmap font, NanumGothic OFL)
  docs/            ui.md, known-issues.md, lua-api.md, screenshots/
  prebuilt/        flashable images
  test/host/       host checks (swap565, hero size, Phase 3 pure logic,
                   theme-reactive splash wordmark, 2.0.1 fixes, 2.1.0 Bands,
                   2.1.1 naming + About emblem)
```

## Notes

* No eFuse, Secure Boot or Flash Encryption options are used.
* `sdkconfig.defaults` adds the BLE (NimBLE) block so a clean checkout builds
  the BLE feature without a local `sdkconfig`. Wi-Fi/LWIP buffers stay at
  6 RX static / 16 RX dynamic / BA window 6 / TCP OOSEQ 4 — do not lower them
  (web UI times out).
* Hardware, radio and wireless settings match the v1 base: SI4732 over I2C0,
  ST7789 8-bit 8080, EC11 on PCNT, battery ADC. Backlight is 20 kHz LEDC PWM,
  LCD write clock 20 MHz, dirty-rectangle-only flushes.
* Host tests: `python3 test/host/test_swap565.py`,
  `test_hero_size.py`, `test_phase3_pure.py`, `test_splash_brand.py`,
  `test_v201_fixes.py`, `test_v210_bands.py`.
