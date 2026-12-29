# FoxClover 2.0.1 (`v2/`)

ATS-Mini (ESP32-S3 N16R8 + SI4732) firmware source. See the repository root
[README](../README.md) for the project direction, highlights, branch layout
and flashing instructions.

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
  stays minimal: wordmark + 4 px ease-out bar + build number at the bottom.
  Setup welcome and About keep the fixed two-tone **FoxClover**.
* **Per-band / per-mode memory** — each band remembers its last frequency,
  mode and step; each mode (FM / AM / LSB / USB) remembers BW, AGC, RF gain,
  SoftMute, AVC, Squelch, BFO and Hi-Cut.
* **Extras** — Clock, Weather (Open-Meteo current, hourly, 3-day, PM10 /
  PM2.5, cached last answer) and **Where?** (offline world map outline,
  day/night grey line, great-circle arc / distance / bearing to the matched
  EiBi transmitter, NOAA SFI / Kp strip).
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
`prebuilt/miniradio-v2-merged.bin` (see [prebuilt/README.md](prebuilt/README.md)
for offsets, sizes and SHA-256).

## Layout

```
v2/
  CMakeLists.txt  sdkconfig.defaults  partitions.csv
  main/            radio/UI sources, splash.c + splash_brand.h,
                   ui/ui_shell.c (menu shell), ui/ui_tokens.h (theme tokens)
  components/      drivers (si4732, display, encoder, audio, band, battery,
                   rds, storage, lua, lovyan_gfx) + display/fonts/kr16.bin
                   (16x16 Hangul bitmap font, NanumGothic OFL)
  docs/            ui.md, known-issues.md, lua-api.md, screenshots/
  prebuilt/        flashable images
  test/host/       host checks (swap565, hero size, Phase 3 pure logic,
                   theme-reactive splash wordmark)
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
  `test_hero_size.py`, `test_phase3_pure.py`, `test_splash_brand.py`.
