<p align="center">
  <img src="docs/images/banner.png" alt="FoxClover — a calm, minimalist pocket radio OS built for pure listening and DX" width="100%">
</p>

<p align="center">
  <b>English</b> · <a href="README.ko.md">한국어</a>
</p>

<p align="center">
  <a href="https://github.com/GNBD/FoxClover/blob/main/v2/prebuilt/README.md"><img src="https://img.shields.io/badge/Version-2.2.13-BAACF0?style=flat-square&amp;labelColor=152130" alt="Version 2.2.13"></a>
  <img src="https://img.shields.io/badge/ESP32--S3-N16R8-66C973?style=flat-square&amp;labelColor=152130" alt="ESP32-S3 N16R8">
  <img src="https://img.shields.io/badge/SI4732-receiver-66C973?style=flat-square&amp;labelColor=152130" alt="SI4732 receiver">
  <img src="https://img.shields.io/badge/ESP--IDF-v5.5.2-BAACF0?style=flat-square&amp;labelColor=152130" alt="ESP-IDF v5.5.2">
  <a href="https://github.com/GNBD/FoxClover/blob/main/LICENSE"><img src="https://img.shields.io/badge/License-MIT-66C973?style=flat-square&amp;labelColor=152130" alt="License MIT"></a>
  <img src="https://img.shields.io/badge/Build-270102120525-BAACF0?style=flat-square&amp;labelColor=152130" alt="Build 270102120525">
</p>

<p align="center">
  <sub>Firmware for the ATS-Mini pocket radio · ESP32-S3 N16R8 + SI4732 · 320×170 · AM / FM / LW / SW · SSB · RDS</sub>
</p>

## Why FoxClover

FoxClover is an ATS-Mini pocket radio firmware built around **Lua add-ons you can extend without reflashing** — focused on what actually matters every time you pick the radio up: **pure listening, crisp reception, eye-friendly dark themes, fast buttery transitions, and practical DX tools that fit a tiny screen.** The core stays lean and reliable, and everything extra comes as a Lua add-on.

Nothing was thrown away. The earlier `miniradio` line (v1.2.33) is preserved untouched on the [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) branch, and its v1.2.33 release stays exactly as it was. FoxClover lives on `main` in [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2).

> **Early days:** FoxClover is still young and its full direction isn't set in stone yet — we're exploring what actually belongs on a pocket radio and will keep shaping and adding useful features over time. Ideas and feedback are always welcome in Issues.

And why the name **FoxClover**? Simply because we love foxes and four-leaf clovers.

> **Version history:** full notes for every release live in [`CHANGELOG.md`](CHANGELOG.md) · downloads on [GitHub Releases](https://github.com/GNBD/FoxClover/releases).

## Lua Add-on Showcase

All 4 screens below are **Lua 5.4.7 script add-ons** — run them without reflashing the firmware, or write and upload your own `.lua` add-on. Built-in Fox add-ons ship with the firmware, more install from **Settings ▸ Add-ons ▸ Get Add-ons**, and your own script goes in `/flash/addons/` ([Lua API](v2/docs/lua-api.en.md) · [한국어](v2/docs/lua-api.md) · [add-on guide](example-addons/GUIDE.md) · [example add-ons](example-addons/README.md)).

<table>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-3d-demo.png" alt="Lua 3D demo add-on screen — ICOSAHEDRON speed 3, green, lavender and sky-blue wireframe icosahedron with a FOX + CLOVER line below" width="100%">
      <br>
      <b>3D Demoscene — ICOSAHEDRON</b><br>
      <sub>Wireframe 3D written purely in Lua — cube, icosahedron, torus, warp and mode-7 · Turn: speed · Click: next scene · Hold: exit</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-meteor.png" alt="Lua meteor shower add-on screen — indigo night-sky gradient, crescent moon and stars, shooting stars with trails, a fox silhouette on a hill" width="100%">
      <br>
      <b>Meteor Shower — night sky</b><br>
      <sub>Shooting stars over a night sky with a fox silhouette · Turn: shower intensity (10 levels) · Click: a quiet wish · Hold: exit</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-spectrum.png" alt="FoxClover FOX SPEC add-on RF page — 9580k with the RF tab selected of LIVE/RF/METER, green and yellow spectrum bars and waterfall, footer +/-150k PK 9585k 56dB and a MUTE badge" width="100%">
      <br>
      <b>FOX SPEC — RF spectrum</b><br>
      <sub>RF page: sweeps a ±150 kHz span into peak-hold bars and a waterfall (3 pages: LIVE · RF · METER) · host render, RF levels simulated</sub>
    </td>
    <td width="50%" align="center" valign="top">
      <img src="docs/images/addon-band-scan.png" alt="FoxClover Band Scanner add-on screen — SCAN SW AM 15164k 54dB/29, RSSI bars across 2300k–26100k, TOP 3 peaks #1 15164k CRI, #2 21597k NHK World, #3 17737k FEBC" width="100%">
      <br>
      <b>Band Scanner — SW sweep</b><br>
      <sub>Sweeps the whole band muted, then draws RSSI bars and the TOP 3 peaks with EiBi station names · host render, RF levels simulated</sub>
    </td>
  </tr>
</table>

<p align="center">
  <sub>Host-side renders of the real Lua add-on scripts, drawn with the firmware's 4bpp fonts, palettes and drawing rules (not camera photos). RF levels shown in FOX SPEC and Band Scanner are simulated on the host.</sub>
</p>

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
      <img src="docs/images/weather.png" alt="FoxClover v2.2.11 Weather NOW screen — Korea, Seoul, CLEAR, -10°, hourly 8 slots, FINE DUST FAIR AQI 58, WIND 14 km/h NW, HUMIDITY 25%" width="100%">
      <br>
      <b>Weather &amp; Air Quality (v2.2.11)</b><br>
      <sub>NOW sky strip · hourly 8 slots · fine dust AQI · wind · humidity (6 pages in total)</sub>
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
  <tr>
    <td colspan="2" align="center" valign="top">
      <img src="docs/images/weather-pages.png" alt="FoxClover v2.2.11 Weather 6 pages — NOW, 7-DAY, DETAILS, SUN & SPACE, HF BANDS NOW, LOCATIONS" width="100%">
      <br>
      <b>Weather 6 Pages (v2.2.11)</b><br>
      <sub>NOW · 7-DAY · DETAILS · SUN &amp; SPACE · HF BANDS NOW · LOCATIONS</sub>
    </td>
  </tr>
</table>

<details>
  <summary><b>More — extra &amp; advanced screens</b> (6)</summary>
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
    <tr>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/splash.gif" alt="FoxClover boot splash animation — the four-leaf clover and fox ears bloom into the FoxClover wordmark" width="100%">
        <br>
        <b>Splash — 60 fps</b><br>
        <sub>Clover-fox boot splash, 1.62 s (optimised in v2.2.9, GIF)</sub>
      </td>
      <td width="50%" align="center" valign="top">
        <img src="docs/images/layout-editor.png" alt="FoxClover v2.2.11 Layout Editor — real browser screen with the 320×170 canvas, layer list, properties panel, templates and palettes" width="100%">
        <br>
        <b>Layout Editor (v2.2.11)</b><br>
        <sub>Local <code>/ui</code> · Web <code>/editor/</code> — real browser UI capture</sub>
      </td>
    </tr>
  </table>
</details>

<p align="center">
  <sub>All screen previews above are host-rendered from the firmware's exact 320×170 layouts, fonts and palettes (not camera captures). The Layout Editor image is a capture of the real browser UI.</sub>
</p>

## Key Features

### Pure Reception & Memory

- **AM / FM / LW / SW** with SSB + BFO and RDS on the SI4732. A lean core keeps RAM, flash, CPU and the RF noise budget on listening quality and stability — and anything extra extends as a Lua add-on.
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
- **Weather & air quality (6 pages)** — Open-Meteo driven `NOW` (animated sky strip, hourly 8 slots, fine dust / US AQI, wind, humidity), `7-DAY`, `DETAILS`, `SUN & SPACE`, `HF BANDS NOW` and `LOCATIONS` (IP auto + up to 10 saved places), keeping the last answer cached.

### Calm UI & Themes

- **320×170 screen done properly** — fixed-slot top bar with a notification queue (`SAVE`, …), 3×2 Settings grid, 4bpp anti-aliased fonts, 24×24 icons.
- **Four dark themes** — `Clover`, `Lavender`, `Blue` and `Amber`, picked in a 2×2 visual card picker where each card previews its own palette.
- **Theme-reactive splash** — wordmark that follows the theme, revealed by a left-to-right colour wipe (no loading bar), then a 120 ms / 240 ms boot fade.
- **PSRAM snapshot transitions** — menu ↔ radio and forward/back transitions capture source and destination once into PSRAM snapshots and `memcpy` slices per frame: one flush per frame, all 11 frames kept.
- **Quick List** on long press, with a switch-only Quick items editor.
- Six-step first-boot wizard, idle screen-off, auto brightness, battery readout, and CPU 80 / 160 / 240 MHz (default 160).

### Extensibility & Languages

- **Lua 5.4.7 add-ons** — execution-only apps declared with `-- @name` (optional `-- @wifi`). PSRAM-only heap (2 MiB cap, 512 KiB script, 512-command display queue), 8M-instruction budget and `pcall` isolation: a failing add-on returns to the radio with a visible reason instead of rebooting. BLE and Wi-Fi are paused while an add-on owns the screen and restored afterwards. Six Fox add-ons ship built in (restored to `/flash/addons/` on first boot) and **Settings ▸ Add-ons ▸ Get Add-ons** installs more from the verified catalog. Example add-ons and developer guide: [`example-addons/`](example-addons/README.md).
- **Built-in Layout Editor (`/ui`)** — design your own 320×170 radio screen in the browser served by the radio: live canvas, drag/resize, layers, friendly properties, 3 templates, 4 palette presets + custom colour pickers, one-click Save / Apply / Reset, plus JSON `/api/ui/*` endpoints. Saved `.layout` files also work from the `/flash` file manager and Theme ▸ Custom Layout.
- **Multilingual support** — **English / 한국어 / Русский / Deutsch / Português** built in, plus `.lua` language packs in `/flash/lang` (5×2 flag picker, PT/BR flags, Latin-1 + Cyrillic + Korean glyphs) with English fallback for missing keys. Language pack guide: [`example-lang-packs/GUIDE.md`](example-lang-packs/GUIDE.md).

### Zero-bloat Performance

- No digital text decoders and no built-in OTA — the build stays small and quiet.
- Dirty-rectangle-only flushes; idle screens redraw nothing.
- One unified embedded Web UI (SPA) for radio, presets, add-ons, files and system, plus the built-in Layout Editor at `/ui`.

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
| **Weather** | 6 pages: Now / 7-Day / Details / Sun & Space / HF Bands / Locations | Place (refresh on Sun & Space) | Back |

## Themes

| Theme | Accent | Splash wordmark | Character |
|---|---|---|---|
| **Clover** (default) | `#66C973` + `#BAACF0` | `Clover` in clover green | `#0C141F` base · `#152130` cards · `#E4ECF5` text |
| **Lavender** | `#BAACF0` | `Fox` in lavender | deep plum slate |
| **Blue** | `#5FA8E8` | two-tone `FoxClover` | Clover layout with a crisp eye-friendly blue |
| **Amber** | `#E8B04C` | two-tone `FoxClover` | warm amber DX theme |

All four are dark for eye comfort and low display RF noise.

## What's new in v2.2.13

- **Two-way `/addon` communication** — `POST /addon/cmd` (web login inherited, up to 2048 B per message) queues browser commands in an 8-slot PSRAM ring, and the add-on reads them with the new `mr.web_poll()` (oldest message or `nil`). The queue is emptied when the add-on exits.
- **Built-in Web UI links** — `Add-ons` tab and `System → Links` now have an `Open /addon page` button, and the guides hint points to `gnbd.github.io/FoxClover/`.
- **Add-ons list 32 → 64** — `ADDONS_MENU_MAX` raised to 64 entries.
- **Files screen lag fix** — storage usage and the file list are cached on `reload()` only; turning the encoder just moves the scroll window (no more per-detent folder scan / LittleFS info sweep).
- **Boot `Auto-run` + Add-ons action sheet + `Pin`** — one add-on can run once at boot (`Add-ons → Settings → Auto-run`, skipped when `RECOVERY → CONTINUE BOOT` is chosen or after an abnormal reset / coredump); selecting an add-on opens a 6-row sheet (`Run` · `Auto-run ON/OFF` · `Pin/Unpin` · `Rename` · `Delete` · `Back`), with pinned add-ons at the top.
- **Experimental — internal RF/EMI melody (`mr.rf_tone` / `mr.rf_play` / `mr.rf_stop`)** — **experimental · not working well**: on the device it is heard on LW only as a single high-tone noise and pitches are not distinguishable. Moving the RF carrier to LEDC timer 1 / channel 1 (separate from the backlight's timer 0 / channel 0) keeps the backlight normal — confirmed on the device.
- **Experimental — external I²S microphone RX (`mr.mic_setup` / `mr.mic_level` / `mr.mic_stop`)** — **experimental · unverified on hardware** (standalone RX on GPIO 11–14 only, Root only, off by default). Internal flash pins GPIO 26–32 are now also reserved for I²S/RF pins.
- **Build** — `270102120525` · `foxclover.bin` 2,797,888 B · `foxclover-merged.bin` 2,863,424 B · app0 free 872,128 B (`0xD4EC0`).

## Flash Prebuilt Firmware

> **Easiest option (Browser + DBFM v4.3.8):** Open **[gnbd.github.io/FoxClover/install.html](https://gnbd.github.io/FoxClover/install.html)** in Chrome or Edge and flash FoxClover together with **DBFM v4.3.8** dual-boot recovery in one click via Web Serial. Back up the full 16 MB flash first with the **16 MB backup** button on that page.

Prebuilt images are in [`v2/prebuilt/`](https://github.com/GNBD/FoxClover/tree/main/v2/prebuilt), built from `v2/` with ESP-IDF v5.5.2 (`esp32s3`). **eFuse, Secure Boot and Flash Encryption are never touched.**

| File | Flash offset | Size | SHA-256 |
|---|---|---|---|
| [`foxclover-merged.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover-merged.bin) | `0x0` — one-click: bootloader + partition table + OTA data + app | 2,863,424 B | `bdcd906aa42225a692f4c4f59597f8db25db3246c5b7dd73982dcc1f0e7e1e35` |
| [`foxclover.bin`](https://raw.githubusercontent.com/GNBD/FoxClover/main/v2/prebuilt/foxclover.bin) | `0x10000` — app0 / ota_0 | 2,797,888 B | `4522dbadca0adda78f648bcfd74eaebe3468e6f2bb9afc61cd1c531f6dbb42f7` |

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
python3 v2/test/host/test_v2210.py
python3 v2/test/host/test_v2211.py
python3 v2/test/host/test_v2212.py
python3 v2/test/host/test_v2213.py
```

## Repository Layout

| Path / branch | What it is |
|---|---|
| `main` | FoxClover 2.2.13 |
| [`v2-renewal`](https://github.com/GNBD/FoxClover/tree/v2-renewal) | development branch |
| [`miniradio-last`](https://github.com/GNBD/FoxClover/tree/miniradio-last) | previous `main` — miniradio 1.2.33, the decoder line, preserved |
| [`v2/`](https://github.com/GNBD/FoxClover/tree/main/v2) | FoxClover ESP-IDF project (build target) |
| `main/`, `components/`, `docs/`, `nuttx/` | old miniradio 1.x source line |
| [`v2/docs/ui.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/ui.md) | screen-by-screen UI specification |
| [`v2/docs/lua-api.en.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/lua-api.en.md) · [`lua-api.md`](https://github.com/GNBD/FoxClover/blob/main/v2/docs/lua-api.md) | Lua add-on API (EN · 한국어) |

## License & Credits

FoxClover is released under the **MIT License** — see [`LICENSE`](https://github.com/GNBD/FoxClover/blob/main/LICENSE). Full third-party notices, license texts and data attributions are in [`licenses/THIRD_PARTY_NOTICES.md`](https://github.com/GNBD/FoxClover/blob/main/licenses/THIRD_PARTY_NOTICES.md).

##--
FoxClover is an independent, non-commercial open-source radio firmware project and is not affiliated with any unrelated artists, shops, or websites using a similar name.

**MIT License · Copyright (c) miniradio Contributors & FoxClover**

Thanks to: the `miniradio` contributors, **Galmuri** (Lee Minseo, SIL OFL 1.1), **Noto Sans CJK** (SIL OFL 1.1), **Liberation Sans** (SIL OFL 1.1), **NanumGothic** (SIL OFL 1.1), **Open-Meteo** (weather and air quality, CC BY 4.0), **NOAA SWPC** (space weather, public domain), **EiBi** (shortwave schedule), **ESP Web Tools** (Apache-2.0), **LovyanGFX** and **Lua**.
