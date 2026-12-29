# miniradio v2 (renewal)

ATS-Mini (ESP32-S3 N16R8 + SI4732) firmware: the working v1 radio stack with a
calm, single-theme card UI for everyday listeners and DXers.

* Sources: v1 `main/` core and `components/` are the base — AM/FM/LW/SW,
  SSB/BFO, RDS, EiBi, BLE (NUS), Wi-Fi + web UI, weather, splash, quick
  config, battery, audio, LittleFS/Lua runtime. Digital text decoders
  (CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) are **not part of this build**:
  they are dropped from the sources and the image, keeping RAM, flash, CPU and
  RF noise budget for listening quality and stability.
* **Single eye-safe dark theme (Slate)** — base `#0C141F`, card `#152130`,
  text `#E4ECF5`, primary accent grass green `#66C973`, secondary accent
  lavender `#BAACF0` (sparingly). No theme picker; legacy theme values map to
  Slate.
* **Always-on top bar** on every screen and popup: clock, page/context label,
  sync/save marks, battery % + icon, Wi-Fi bars (battery-green when connected),
  Bluetooth rune. Drawn by one function (`ui_topbar_draw`).
* **Main screen**: live card view (band/mode/BW/step/volume chips are a
  read-only view), hero frequency card with AFC badge, RSSI/SNR meters, dial
  ruler, real-value bottom strip (`AGC`, `SM`, `AVC`, `SQ`, de-emphasis).
  Encoder short press opens the menu, long press opens Settings.
* **Settings menu**: spacious **3x2 rounded tiles**, two pages of six:
  Radio, Tune, Audio, Display, Pro/RF, System / Network, Presets, Tools,
  Clock, Files, Add-ons. Category pages: four card rows per page, live value,
  toggle switch or chevron; every category starts with Back (except Network).
* **Pro / RF tuning screen**: expert settings in one place — `AGC`, `AVC`,
  `De-emphasis (50/75us)`, `Soft mute` (FM 0-31 dB, AM depth), `Squelch`,
  `BFO`, `Hi-Cut`.
* **About**: small geometric clover + fox-ear mark on the About page only.
* `/flash` file manager (Files tile): folders, `..`, `.txt` paged viewer, new
  folder / rename with the 4x10 keypad, delete with confirm; `.lua` opens the
  three-way sheet **Run / Language pack / Back**; `.layout` applies a runtime
  TSV layout directly (`/flash/ui/<name>.layout`, or copied there on apply).
* Lua 5.4.7 add-on engine: execution-only apps (`-- @name`, optional
  `-- @wifi`), started straight from Files in exclusive mode. Idle memory is
  zero: the Lua VM heap (PSRAM only, capped at 512 KiB, no internal-RAM
  fallback) and script buffer are allocated on launch and freed on exit; the
  12 KiB task stack (10 KiB fallback) stays in internal RAM because
  `CONFIG_SPI_FLASH_AUTO_SUSPEND` is off. Instruction-budget hook (8M
  instructions) and `pcall` errors return to the radio with a visible reason —
  never a reboot.
* Language: English default, built-in Korean, external `/flash/lang/*.lua`
  packs with automatic English fallback for missing keys, UTF-8 safe truncation
  with `..` tail, and fallback to English if a pack is missing or invalid.
* Settings: Back / Go to Radio on category pages, two pages of tiles, round
  toggle switches, mode-specific rows hidden, live About status page,
  ATS up to 99 stations, FM Hi-Cut, CPU 80 / 160 / 240 MHz (default
  **160 MHz**).
* First-boot wizard (6 steps): welcome, language (5x2 flag grid), time zone,
  Wi-Fi, frequency unit, battery display.
* Wi-Fi screen with scanned/saved networks, 15 s background rescan, saved-SSID
  auto connect and a `SAVED` list; Open-Meteo weather app (current, hourly,
  three-day, icon animation on the icon region only, offline cache); web
  `/api/files` upload/download/delete and `/flash/web/index.html` override.
* **No built-in OTA**: no firmware download/flash endpoint or background
  update check in this image.
* Hardware, radio and wireless settings are identical to v1 (SI4732 over I2C0,
  ST7789 8-bit 8080, EC11 on PCNT, battery ADC, Wi-Fi TX power table).
  Backlight is 20 kHz LEDC PWM, LCD write clock 20 MHz, and the display only
  flushes dirty rectangles (idle = no bus traffic).

## Build

```
. /workspace/tools/idf-env.sh          # ESP-IDF v5.5.2, target esp32s3
# 빌드 번호(app_build_no)를 새로 찍는다: esp_app_desc 는 증분 빌드에서 캐시된다.
rm -f build/esp-idf/esp_app_format/CMakeFiles/__idf_esp_app_format.dir/esp_app_desc.c.obj
IDF_SKIP_CHECK_SUBMODULES=1 idf.py build
IDF_SKIP_CHECK_SUBMODULES=1 idf.py merge-bin
```

Output images are copied to `prebuilt/` (see its README for offsets, sizes and
SHA-256); `merge-bin` writes `build/merged-binary.bin`, which becomes
`prebuilt/miniradio-v2-merged.bin`.

## Layout

```
v2/
  CMakeLists.txt  sdkconfig.defaults  partitions.csv
  main/            radio/UI sources + ui/ui_shell.c (menu shell) + ui/ui_tokens.h
  components/      v1 drivers (si4732, display, encoder, audio, band, battery,
                   rds, storage, lua, lovyan_gfx) + display/fonts/kr16.bin
                   (16x16 Hangul bitmap font, NanumGothic OFL)
  docs/            ui.md, known-issues.md, lua-api.md, screenshots/
  prebuilt/        flashable images
```

## UI

See [docs/ui.md](docs/ui.md). Screenshots in [docs/screenshots](docs/screenshots)
are captures of the firmware's own LovyanGFX output, not mock-ups.

## Notes

* No eFuse, Secure Boot or Flash Encryption options are used.
* `sdkconfig.defaults` adds the BLE (NimBLE) block so a clean checkout builds
  the v1 BLE feature without a local `sdkconfig`. Wi-Fi/LWIP buffers stay at
  6 RX static / 16 RX dynamic / BA window 6 / TCP OOSEQ 4 — do not lower them
  (web UI times out).
