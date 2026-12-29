# miniradio v2 — prebuilt images

Every file here is built from this folder's sources with ESP-IDF v5.5.2
(`idf.py build`, target `esp32s3`). Nothing else is flashed: no eFuse,
Secure Boot or Flash Encryption settings are involved.

| File | Flash offset | Size (B) | SHA-256 |
|---|---|---|---|
| `miniradio-v2-merged.bin` | `0x0` (one-click) | 2,287,744 | `dca0f75f7dd85913c5eff2eab0029efe407803d31e9625292af5e68cfe0af4f6` |
| `miniradio-v2.bin` | `0x10000` (app0 / ota_0) | 2,222,208 | `9d12b6fce540c97bb9950fe16452344020433de0c7f8327b23e92cd28c3c90de` |
| `bootloader.bin` | `0x0` | 22,496 | `776725963132267e3a13bb1349e5150ff48e87edc2a12b0e4a61c2406972c256` |
| `partition-table.bin` | `0x8000` | 3,072 | `b143c29658b58b6d8681876d40ee89a3914d88aacf7f263151a33c2051f7de1c` |

Build number embedded in this image: `261229113012` (shown on the splash and
About pages). CPU default clock: 160 MHz (80 / 160 / 240 selectable).

## Flashing

One file (bootloader + partition table + OTA data + app):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 miniradio-v2-merged.bin
```

By offset (ATS-Mini boot manager keeps the app in `app0`):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 miniradio-v2.bin
```

16 MB flash, QIO, 80 MHz. Partition table (`../partitions.csv`):

```
nvs 0x9000 20K | otadata 0xE000 8K | app0 0x10000 3.5M | app1 0x390000 3.5M
ffat 0x710000 1.3M | recovery 0x860000 1.6M | littlefs 0xA00000 5.6M
rec_settings 0xF95000 32K | settings 0xF9D000 128K | coredump 0xFDF000 128K
```

Always keep a 16 MB full-flash backup before writing `0x0`.

## What is in this image

* **Single Slate dark theme** (`#0C141F` base, `#152130` cards, `#E4ECF5`
  text, `#66C973` primary accent, `#BAACF0` secondary accent used sparingly;
  tokens in `../main/ui/ui_tokens.h`). No theme picker.
* **Always-on top bar** on every screen and popup (clock, page/context label,
  SAVE mark, battery % + icon, Wi-Fi bars, Bluetooth rune).
* **3x2 Settings grid** (two pages of six large tiles) with card category
  pages, option sheets and sliders; **Pro / RF** screen gathers AGC, AVC,
  De-emphasis, Soft mute, Squelch, BFO, Hi-Cut.
* Main screen card view: top bar, five live chips (view only), hero frequency
  card with AFC badge, RSSI/SNR meters, dial ruler, AGC/SM/AVC/SQ/de-emphasis
  strip. Tuning redraws only the hero card and signal strip.
* `/flash` file manager (Files): folders, `..`, `.txt` paged viewer, new
  folder / rename via the 4x10 keypad, delete with confirm; `.lua` opens the
  three-way sheet **Run / Language pack / Back**; `.layout` applies a runtime
  TSV layout (copied into `/flash/ui/` if elsewhere, coordinates clamped).
* Lua 5.4.7 add-on engine: execution-only apps (`-- @name`, optional
  `-- @wifi`), exclusive mode (BLE, Wi-Fi and stream audio stopped; Wi-Fi only
  when declared). Lua heap in PSRAM only (512 KiB cap, no internal-RAM
  fallback), script buffer in PSRAM, 12 KiB task stack in internal RAM
  (10 KiB fallback), 8M-instruction hook budget and `pcall` error return to
  the radio with a visible reason. Idle memory = 0.
* Language packs in `/flash/lang` (English default, Korean built in) with a
  5x2 flag picker, English fallback for missing keys, UTF-8 safe `..`
  truncation, and English fallback when a pack is missing/invalid.
* Wi-Fi screen (`OFF AP STA SAVED SCAN`), 15 s background rescan, saved-SSID
  auto connect in NVS, 6/16 RX buffers + BA window 6 + `TCP_OOSEQ_MAX_PBUFS=4`
  so web pages answer in AP and STA; 8 KB httpd stack.
* Weather (Open-Meteo): current, hourly, 3-day page, cached last answer,
  `http://` retry and on-screen reason (`Wi-Fi off`, `tls/conn`, `http <code>`,
  `bad json`); animation redraws the icon region only.
* Settings: CPU 80/160/240 MHz (default 160), AGC default AUTO, De-emphasis
  50/75us, FM Soft mute 0-31 dB, ATS up to 99, FM Hi-Cut, round switches,
  6-step first-boot wizard (welcome, language, time zone, Wi-Fi, unit,
  battery).
* About pages: GitHub QR, About (with a small clover + fox-ear mark),
  Licenses, live Status (1 s refresh). Reset reason is logged on boot.
* **No built-in OTA** (no firmware update endpoint or background check).
* Digital text decoders (CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) are not
  part of this build.

Details: `../docs/ui.md`, `../docs/known-issues.md`, `../docs/lua-api.md`.
