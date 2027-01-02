# FoxClover 2.2.13 — prebuilt images

Every file here is built from this folder's sources with ESP-IDF v5.5.2
(`idf.py build` + merged at `0x0`, target `esp32s3`). Nothing else is flashed:
no eFuse, Secure Boot or Flash Encryption settings are involved.

| File | Flash offset | Size (B) | SHA-256 |
|---|---|---|---|
| `foxclover-merged.bin` | `0x0` (one-click) | 2,863,424 | `bdcd906aa42225a692f4c4f59597f8db25db3246c5b7dd73982dcc1f0e7e1e35` |
| `foxclover.bin` | `0x10000` (app0 / ota_0) | 2,797,888 | `4522dbadca0adda78f648bcfd74eaebe3468e6f2bb9afc61cd1c531f6dbb42f7` |
| `bootloader.bin` | `0x0` | 22,496 | `ab55aec52826d5ed52b45c8c38f173905298aa7155721166078396bddbdc13a3` |
| `partition-table.bin` | `0x8000` | 3,072 | `b143c29658b58b6d8681876d40ee89a3914d88aacf7f263151a33c2051f7de1c` |

App version: `2.2.13` (CMake project `foxclover`; app descriptor
`project_name = "foxclover"`, `version = "2.2.13"`). Build number embedded in
this image: `270102120525` (shown on the splash and About pages). CPU default
clock: 160 MHz (80 / 160 / 240 selectable). **app0 remaining space: 872,128 B
(`0xD4EC0`)** — 17,408 B smaller than 2.2.12. `sdkconfig` unchanged
(`sha256 bdfe37a0…53eb71f976`); Secure Boot / Flash Encryption / eFuse off;
`partition-table.bin` and `bootloader.bin` unchanged (same as 2.2.12:
`ab55aec5…`, 22,496 B). `foxclover-merged.bin` is assembled at `0x0` from
`bootloader.bin`, `partition-table.bin`, `ota_data_initial.bin` (0xE000) and
`foxclover.bin` at `0x10000` (gaps filled with `0xFF`).
`lobject.c.obj` keeps `%d` / `%.7g` (`LUA_32BITS=1`, no `%lld` / `%.14g`).
**GitHub Release:** [FoxClover v2.2.13](https://github.com/GNBD/FoxClover/releases/tag/v2.2.13)

## FoxClover 2.2.13 changes

* **`/addon` two-way communication — `POST /addon/cmd` + `mr.web_poll()`** —
  the Lua add-on web page API from 2.2.12 was one-way (`Lua → browser`).
  Browsers can now send a command back to the running add-on: `POST /addon/cmd`
  (same Basic Auth as the other web routes; 1..2048 B per message; `413 Payload
  Too Large` when empty or over 2 KiB; `503 Service Unavailable` when the
  8-slot ring is full; returns `{"ok":true}`) pushes the body into an
  **8-slot × 2 KiB PSRAM ring** (`ADDON_WEB_CMD_MAX 2048`, `ADDON_WEB_CMD_SLOTS
  8`, no internal RAM). `mr.web_poll()` pops the oldest message as a string
  (PSRAM copy, freed after the push) or returns `nil` when the queue is empty.
  `addon_web_clear()` (add-on exit/error and before every run) now frees the
  page buffers and empties the command ring together.
* **Built-in Web UI `/addon` shortcuts + guides link** — the `Add-ons` tab and
  `System → Links` now have an `Open /addon page` button (`href='/addon'`), and
  the old `gnbdatsmini.netlify.app` guides hint in `web_ui.h` points to
  `gnbd.github.io/FoxClover/`.
* **Add-ons list limit 32 → 64 (`ADDONS_MENU_MAX`)** — the radio `Add-ons`
  menu now lists up to 64 `.lua` files (`ui_addons.h`; `ui_shell.c` list entry
  argument is `uint8_t`). Hidden files (`.trust`, `.autorun`, `.pins`, …) are
  still skipped before counting.
* **`Files` screen encoder lag fix** — every encoder detent used to call
  `reload()` → `flashfs_list()` (folder reopen + `stat()` per file + `qsort()`)
  and every redraw called `flashfs_info()` (`esp_littlefs_info()` over the
  whole 5.6 MB LittleFS). `ui_files.c` now caches `s_fs_tot` / `s_fs_used`
  (one `flashfs_info()` inside `reload()` only), `files_move()` just moves the
  `s_cur` / `s_top` scroll window and redraws with zero flash calls, and
  `reload()` runs only for folder open/up, new folder, rename and delete.
* **Boot auto-run (`Auto-run`, max 1) + Add-ons action sheet + `Pin`** — a new
  pure header `addons_prefs.h` (`.autorun`, `.pins`, name rules, boot policy)
  and `addons_sheet_layout.h` (6-row sheet geometry for 320×170, no overlap with
  the top bar or bottom hint). Stored at `/flash/addons/.autorun` and
  `/flash/addons/.pins`. The chosen add-on runs once at boot, after the
  splash, radio init and `setup_mode()` (`addons_boot_autorun()` in `main.c`);
  when it ends or errors, the normal radio screen returns and the setting
  stays for the next normal boot. This boot skips it when `RECOVERY → CONTINUE
  BOOT` was chosen (`splash_take_recovery_continue()`) or after an abnormal
  reset / coredump (`s_reset_bad || boot_core`) — the saved setting itself is
  kept. `Add-ons → Settings` has 4 rows: `Unknown sources`, `Root`, `Auto-run`
  (shows the current name; pressing clears it) and `Back`. Selecting an add-on
  opens the 6-row action sheet: `Run`, `Auto-run ON/OFF`, `Pin/Unpin`,
  `Rename` (one more NO/YES confirm), `Delete` (one more NO/YES confirm),
  `Back` (hold also closes). Pinned add-ons sort to the top with a `* ` marker
  (`addons_menu_is_pinned()`); Rename/Delete also sync Auto-run, pins, `.trust`
  and the add-on `.data` kv key.
* **[EXPERIMENTAL · NOT WORKING WELL] internal RF/EMI coupled melody —
  `mr.rf_tone`, `mr.rf_play`, `mr.rf_stop`** — drives one spare case-internal
  pin (GPIO **11–14** only) with an LEDC square-wave carrier (100 kHz–30 MHz,
  default 200 kHz LW) keyed at the audio pitch by a 1 MHz `gptimer` alarm ISR
  (50% OOK/AM, 20–5000 Hz clamp) + `esp_timer` one-shot note durations; 64
  notes / 600 s, asynchronous, Root only, off by default, cleaned up on exit.
  `rf_tone.c` uses `LEDC timer 1 / channel 1` — **separate from the backlight's
  timer 0 / channel 0** (sharing them switched the backlight off) — and that
  separation was confirmed on hardware. Phantom GPIO 22–25 (not present on
  ESP32-S3) were removed from the `gpio_mode/read/write` allow list. **Device
  result: not working well** — on LW it is heard only as a single high-tone
  noise and pitches (440/880/1500 Hz) are not distinguishable.
* **[EXPERIMENTAL · UNVERIFIED ON HARDWARE] external I²S microphone RX —
  `mr.mic_setup`, `mr.mic_level`, `mr.mic_stop`** — standalone RX channel
  (INMP441 etc., no full-duplex with the TX DAC) on three distinct GPIO 11–14
  pins, `rate` 8000–48000 (default 16000), `mr.mic_level()` → `rms, peak`
  (0–1000), Root only, off by default, full release on exit. Not verified on
  real hardware (the stock ATS-Mini has no I²S microphone).
  `audio_i2s_pin_reserved()` now also reserves the ESP32-S3 internal flash
  pins **26–32** (alongside the 33–37 PSRAM pins); `audio_stream_pin_busy()`
  blocks the configured/open TX pins for RF/mic setups.
* **Version & docs** — 2.2.13 (CMake, `WEB_UI_VERSION`, Web UI version rows,
  `/docs` banner). `v2/docs/lua-api.md` and `lua-api.en.md` document
  `POST /addon/cmd` + `mr.web_poll()`, the 64-entry Add-ons list, Auto-run /
  Pin, `mr.rf_*` (experimental · not working well) and `mr.mic_*`
  (experimental · unverified on hardware).
* **Build stats** — build `270102120525`; `foxclover.bin` 2,797,888 B
  (+17,408 B vs 2.2.12) · sha256 `4522dbadca0adda78f648bcfd74eaebe3468e6f2bb9afc61cd1c531f6dbb42f7`;
  `foxclover-merged.bin` 2,863,424 B · sha256
  `bdcd906aa42225a692f4c4f59597f8db25db3246c5b7dd73982dcc1f0e7e1e35`;
  `bootloader.bin` 22,496 B (unchanged) · sha256
  `ab55aec52826d5ed52b45c8c38f173905298aa7155721166078396bddbdc13a3`;
  `partition-table.bin` unchanged · sha256
  `b143c29658b58b6d8681876d40ee89a3914d88aacf7f263151a33c2051f7de1c`;
  app0 free 872,128 B (`0xD4EC0`); `sdkconfig` unchanged; Secure Boot / Flash
  Encryption / eFuse off; `LUA_32BITS=1`; host suite `test_v2213.py` added —
  all suites pass.

## FoxClover 2.2.12 changes (previous)

* **Hotfix from the first device test (`fox_websdr.lua`) — SI4732 I²C
  serialization** — the SI4732 was driven from two FreeRTOS tasks without a
  lock: the main loop (`/api/cmd` queued by `web_poll` → `set_band()` /
  `radio_tune()` / `radio_apply()`, `rsq_poll`, `tune_commit`, and the
  `si4732_bus_reset()` recovery inside `radio_tune()`) while the Lua add-on
  task polls `mr.get_rssi()` / `mr.get_snr()` (AM/FM RSQ reads) every frame.
  A command is a `wait CTS → write → wait CTS → read response` pair, so
  interleaving stole responses, and a bus reset bit-banged mid-transfer,
  leaving the chip with no CTS until a reboot (no sound, no tuning clicks, no
  band change). `si4732.c` now serializes every public API with one recursive
  mutex (`s_bus_lock`, created in `si4732_init`): `si4732_command`,
  `si4732_read_response`, `si4732_command_read`, `si4732_get_int_status`,
  `si4732_tune_status`, `si4732_fm_tune` / `si4732_am_tune` (+`dev->func`
  update), `si4732_set_gpo1`, `si4732_bus_reset`, `si4732_deinit`, and the
  SSB patch sequence in `si4732_patch.c` (`si4732_load_ssb_patch`,
  `si4732_ssb_prepare`, `si4732_query_library_id`, `si4732_patch_power_up`).
  `si4732_lock()` / `si4732_unlock()` are exported in `si4732.h`; NULL
  device handles now return `ESP_ERR_INVALID_STATE` instead of being passed to
  the I²C driver. `/api/status` was verified to touch NO I²C (it only reports
  the cached `s_ui` values), so the 250 ms browser poll itself is safe.
* **Hotfix — add-on exit Wi-Fi restore (no double connect)** —
  `addons_restore_system()` used to call `wifi_sta_connect()` unconditionally
  when Wi-Fi was STA before the add-on. With `-- @wifi` the add-on (e.g.
  `fox_websdr.lua`) is already connected, so the exit path ran
  `wifi_boot()` → `esp_wifi_stop()` + `http_stop()` + `esp_wifi_set_config()`
  + `esp_wifi_connect()` on top of the live connection, dropping the browser
  session and churning the STA retries. New pure header `wifi_restore_plan.h`
  decides per mode (0/1/2/3 + running + connected + same SSID): an already
  connected state is a **NOOP** (connection untouched); AP+STA/AP/OFF are
  restored only when the add-on changed things (including shutting Wi-Fi off
  again when it was off before the add-on); the previous SSID/password are
  recorded on entry and kept when the add-on picked another network.
* **Hotfix — mute restore safety (no loud burst on exit)** — `radio.c` now
  tracks the last hard-mute state the chip accepted (`s_hw_muted` /
  `s_hw_mute_known`) through a new `radio_set_mute()`; every direct
  `si4732_set_mute()` call in `radio.c` / `menu.c` / `lua_mr.c` goes through
  it. `radio_mute_is_muted()` falls back to that last known hardware state
  when the I²C property read fails (it used to fall back to
  `s_squelch_muted = false`, so an add-on exit could unmute loudly), and only
  uses the squelch mirror when the hardware state was never seen.
  `radio_restore_mute()` mirrors `s_squelch_muted` and restores the chip
  through `radio_set_mute()`. `radio_apply()` no longer unmutes past an active
  squelch mute after a band/mode change (rsq_poll is paused during add-ons,
  so nothing would have re-muted it).
* **`fox_websdr.lua` updated (`-- @hold` live HOLD counter + [REFRESH]/[EXIT]
  buttons + `WebSDR Closed` overlay)** — long press no longer exits: it shows
  `HOLD #n received! (stays open)`; turn the knob to pick `[REFRESH]` or
  `[EXIT]`, click to run it. The page checks `/addon/data` and shows a
  `WebSDR Closed` overlay when the add-on has exited.
* **`-- @hold` opt-in header + `"long"` input event**
  long press still exits the add-on immediately (100% legacy behaviour). When
  the header block declares `-- @hold` (same rule as `-- @wifi`), long press no
  longer sets the exit flag; it only pushes `"long"` into the add-on's input
  queue (`mr.poll_input()`), and the script must provide its own exit
  (`mr.exit()` / `return`). New `addons_wants_hold()` helper; documented in
  `docs/lua-api.md` (with the mandatory manual-exit warning).
* **Lua add-on `/addon` web page API + sample `fox_websdr.lua`** — new
  `addon_web.c` (PSRAM buffers, mutex-guarded, caps **64 KiB** HTML / **8 KiB**
  JSON). `mr.web_html(html)` sets the page served at `GET /addon`
  (`text/html; charset=utf-8`, `Cache-Control: no-store`), `mr.web_json(tbl_or_str)`
  sets `GET /addon/data` (`application/json`; tables are serialised, depth 12,
  cycles refused), `mr.web_url()` returns `http://<ip>/addon` (nil when Wi-Fi
  is down). Both routes inherit the normal web Basic Auth; with no page the
  route returns a small dark `No add-on web page active` status page and
  `/addon/data` returns `{"ok":false,"error":"no add-on json"}`. Buffers are
  cleared and freed automatically on add-on exit/error (and before the next
  run). Sample `v2/docs/fox_websdr.lua` (`-- @wifi -- @hold`): phone/PC browser
  gets a 60 fps canvas RSSI waterfall, live RSSI/SNR, frequency/band/mode
  controls over `/api/status` + `/api/cmd`, and a `Listen on KiwiSDR ↗` button
  tuned to the current frequency; the radio screen shows the crisp
  `http://<ip>/addon` URL + live RSSI/frequency.
* **Optional external I²S DAC + HTTP MP3 web-radio API — EXPERIMENTAL /
  UNVERIFIED ON HARDWARE** — OFF by default: `i2s_bclk` / `i2s_lrc` /
  `i2s_dout` live in NVS (default **-1**); while disabled no I²S peripheral,
  stream task or DMA RAM exists (zero impact on the stock ATS-Mini, whose
  audio stays SI4732 analog). Pins are validated by the pure header
  `audio_i2s_config.h` (ESP32-S3 GPIOs only; rejects duplicates and LCD,
  SI4732/I²C, encoder, power/amp/mute, battery ADC, USB Serial/JTAG, octal
  PSRAM, UART0 and boot-strap pins). Configure via `GET/POST /api/settings`
  or the Web UI Settings card (`EXTERNAL I2S DAC · EXPERIMENTAL`). When valid
  pins are stored, `mr.audio_play(url)` lazily opens I²S and runs the minimp3
  HTTP(S) stream task with **`buffer_size_tx = 2048`**; Lua API:
  `mr.audio_play(url)` → `true` | `false, err`, `mr.audio_stop()`,
  `mr.audio_vol(0..100)` (alias `mr.audio_volume`), `mr.audio_state()` →
  `"off" | "idle" | "connecting" | "playing" | "error"` + optional error
  string, `mr.audio_active()`, `mr.i2s_setup()` (root only). Add-on exit
  releases I²S back to `"off"`. **Hardware playback has not been verified on
  a stock ATS-Mini.**
* **Build stats** — build `270101153230` (hotfix); `foxclover.bin` 2,780,480 B
  (+8,096 B vs 2.2.11, +656 B vs the first 2.2.12 RC build), merged
  2,846,016 B; app0 free 889,536 B (`0xD92C0`); `sdkconfig` unchanged
  (`bdfe37a0…`); host suite `test_v2212.py` covers the hotfix with a real-C
  SI4732 concurrency harness (two threads, recursive mutex: 0 protocol
  violations with the fix, control run with the mutex stubbed out shows the
  corruption), a mute-restore harness and an 18-case `wifi_restore_plan`
  harness. (First 2.2.12 RC build `270101150009` was 2,779,824 B / merged
  2,845,360 B / app0 free 890,192 B; its `.dram0.bss` 119,320 B,
  `.dram0.data` 24,232 B.)

## FoxClover 2.2.11 changes (previous)

* **Weather hotfixes from the v2.2.10 device test** — sky gradient cache is
  stored as swap565 words (`wx_swap565()`) before the raw
  `display_draw_rgb565()` push (sky blue stays blue, no pink/green stripes);
  sun/moon moved to the open centre gap (x=150) clear of `H/L`/`feels`;
  `0xFFF0BE` 24-bit literal replaced with `wx_rgb(255,240,190)`; centred
  `LOADING` page (3 dots r=5, proper `%3` cycle 0,1,2, centred text);
  numeric page indicator (`1/6`) right-aligned in its top-bar slot so the
  clock has clear air; FINE DUST grade follows US AQI bands (58 -> FAIR,
  34 -> GOOD, 151+ -> VERY BAD; PM2.5 only as fallback) + `VERY BAD`
  translations (`lang.c`, `ko.lua`); legacy v2.2.9 `weather.json` cache
  (no hourly/sunrise) is shown but silently refetched after 20 s; hourly
  JSON string arrays stop at their own `]`.
* **Top-pill overlay flicker fix** — status-chip redraws under the active pill
  re-assert the pill on top (`ui_pill_refresh()`), full-screen redraws cancel
  it (`ui_pill_cancel()`), expiry restores the strip then redraws fresh chips
  (VOL/STEREO/MODE) and flushes; web/BLE volume redraw chips before the pill.
* **Built-in Layout Editor at `/ui` + JSON `/api/ui/*`** — self-contained
  single-page editor (320×170 live canvas, drag/resize, layers, friendly
  properties, 3 templates, 4 palette presets + 16 custom colour pickers,
  Save / Save + apply / Apply / Delete / Reset, offline `.layout` export).
  New API: `GET /api/ui` (`/api/ui/list` alias), `GET/POST /api/ui/layout`,
  `POST /api/ui/activate|delete|reset`. Editor JSON is validated and converted
  by the pure header `ui_layout_fmt.h` to the classic `UIR1`+`PAL` TSV and
  saved atomically; `activate=1` applies live. Removed the dead raw-TSV
  `/api/ui/save`, `/api/ui/project` (`.mrpack`) endpoints and
  `ui_runtime_write`. Boot fallback to the built-in UI on a bad layout kept.
* **Weather URL buffer fix** — the Open-Meteo forecast URL (523 B;
  525 B worst case) overflowed the old 340-byte buffer, so the request was
  truncated every time and the radio stayed on the cached `weather.json`
  (blank `HOURLY`). Now `url[768]` with a checked `snprintf` return (a
  truncated URL is never sent); geocoding URL 256 B, HTTPS→HTTP fallback
  copy 768 B, air-quality check, add-on download URL 192 B; host test
  asserts ≥64 B headroom on every URL buffer.
* **Weather HTTP TX buffer + Wi-Fi STA priority** — `esp_http_client`
  defaults `buffer_size_tx` to 512 B (`DEFAULT_HTTP_BUF_SIZE`) and the
  Open-Meteo forecast request line alone is 512 B (514 B at extreme
  coordinates), so `esp_http_client_open()` failed with "Out of buffer"
  before the request reached the wire. `wx_sta_get()` now uses 2048 B RX and
  2048 B TX; the `fetch_headers()` result is 64-bit and only `< 0` is treated
  as failure (chunked bodies return 0 and are read/de-chunked normally), and
  a failed `weather.json` cache write is logged. `wx_get()` now always tries
  the direct Wi-Fi STA first when it is up: previously a phone linked over
  BLE made it pick the bridge first, where the 210-byte `BRQ` line cut the
  523 B URL. The bridge is only a fallback for URLs that fit one line
  (`NET_BRIDGE_URL_MAX` 201 B; longer URLs are refused instead of silently
  truncated). The CACHED badge now shows why the live fetch failed
  (`CACHED (tls/conn)` on the NOW and LOCATIONS pages; the reason is muted
  and shortened only when it would not fit). Every other HTTP client was
  audited: air-quality and add-on download TX 1024 B, Lua `http_get` /
  `http_post` TX 2048 B (variable URLs); the fixed 27 B EiBi request line
  fits the default.
* **Build stats** — build `270101125809`; `foxclover.bin` 2,772,384 B
  (+44,880 B vs 2.2.10, +640 B vs the previous 2.2.11 build), app0 free
  897,632 B (`0xDB260`); `.dram0.bss` 119,208 B (±0 B), `.dram0.data`
  24,216 B (±0 B), `.rtc_noinit` 4 B (±0 B); host suite `test_v2211.py`
  extended (TX buffer / STA-first harness / cached badge reason).

## FoxClover 2.2.10 changes (previous)

* **Weather 6 pages, theme-linked** — `NOW` (animated sky strip y=18..80 at
  60 fps with dirty-rect redraw + PSRAM gradient cache: 15 stars, crescent
  moon, ~10 s shooting star, sun, drifting clouds, rain + lightning, snow,
  fog; city, hero temp, H/L, feels; `HOURLY` 8 slots; `FINE DUST` / `WIND` /
  `HUMIDITY` tiles), `7-DAY` (blue -> orange temperature-range gradient bars
  + rain %), `DETAILS` (2x3 cards: feels, fine dust PM2.5/PM10/US AQI,
  wind/gust, humidity/dew, visibility/cloud, pressure trend/UV/rain),
  `SUN & SPACE` (sunrise -> sunset arc with current dot, Kp, F10.7, NOAA
  R/S/G, solar wind speed Bt/Bz), `HF BANDS NOW` (MUF/LUF + 160m..10m 5-bar
  signal strip + one-line verdict), `LOCATIONS` (rows start at y=35, h=17
  stride 19 — no title/divider overlap). Open-Meteo query extended (hourly,
  sunrise/sunset, wind direction/gusts, visibility, cloud, dew point,
  precipitation, UV, is_day); `WX_BUF` 24 KiB PSRAM. US AQI parsed from the
  existing air-quality request; neutral Seoul fallback kept.
* **Web UI `System -> Settings` weather location** — inline card injected from
  `web.c` (`web_ui.h` untouched): AUTO (IP) toggle, city / `lat,lon` input,
  saved list (`wxlist`, max 10) Use / Delete via `GET/POST /api/wxloc`.
* **Tiny Korean + multilingual fonts** — `Galmuri9` 10x10 1bpp table for the
  2,350 common KS X 1001 syllables (`kr10.bin`; rare Hangul falls back to
  contrast-boosted `kr16.bin`); Turkish `g/G/s/S/i/I` with accents added to
  all AA sizes; Japanese kana + 2,136 joyo kanji + 3,500 Simplified common
  hanzi deduplicated into one 16x16 table (`cjk16.bin`, 4,565 glyphs).
  OFL license files included (`OFL-Galmuri.txt`, `OFL-NotoCJK.txt`).
* **New Lua APIs** — `mr.get_palette()`, `mr.json_decode(str)` (16 KiB /
  depth 16, pcall-safe), `mr.http_post(url, body[, content_type])` (8 KiB
  body cap, 10 s timeout, 3 redirects, abort on exit),
  `mr.bitmap(x,y,w,h,data[,fg[,bg]])` (1-bit sprite in one display command).
  `mr.http_get()` also ends cleanly with `E_EXIT` when the user leaves.
* **Add-on limits & pacing** — script cap 128 KiB -> 512 KiB (allocated at the
  real file size from PSRAM, clean `E_NOMEM` when short), Lua heap 1 -> 2 MiB,
  add-on input loop paced to a stable 30 fps cap.
* **Themed non-fatal error screen (`HMI_ERROR`)** — 4-theme palette, circular
  `!` icon, polite two-line message, Lua error split into Where (file + line)
  / Code / Message, 10 px footer hint.
* **Hidden About menu** — 7 short presses on About opens 5 safe tools: live
  diagnostics (PSRAM/DRAM, uptime, reset reason, dropped display cmds, chip
  temp), replay the 60 fps splash, preview the themed error screen, FPS
  overlay toggle, fire one weather shooting star.
* **Web/app -> radio sync & pill overlay** — web `/api/cmd?volume=`, `band=`
  and new `brightness=` update the radio screen immediately; volume and
  brightness show the top-pill overlay (slider knob removed) and restore the
  screen beneath afterwards.
* **Cleanup** — dead `.exlu` legacy removed; release notes split out of the
  README into the root `CHANGELOG.md`.
* **Build stats** — build `270101113317`; `foxclover.bin` 2,727,504 B
  (+249,168 B vs 2.2.9), app0 free 942,512 B (`0xE61B0`); `.dram0.bss`
  119,120 B (+1,072 B), `.dram0.data` 24,216 B (+32 B), `.rtc_noinit` 4 B
  (±0 B); `sdkconfig` unchanged; Secure Boot / Flash Encryption / eFuse off;
  `LUA_32BITS=1`; new host suite `test_v2210.py`.

## FoxClover 2.2.9 changes

* **Smoother internal UI motion — surgical, Animations-aware**:
  - `ui/ui_shell.c`: menu transition slides built from the PSRAM snapshots
    (`ANIM_TO_RADIO`, `ANIM_FORWARD`, `ANIM_BACK`) are now time-based.
    `anim_tick()` reads `esp_timer_get_time()` and derives progress from
    absolute elapsed time (`anim_time_t()` / `anim_ease()` in the new pure
    header `ui/ui_motion.h`): 11 slots of 17 ms (187 ms total), ease-out
    cubic. Skipped or late frames never stretch the motion and the end frame
    is always exactly `p = 1000`. Each frame now marks only the rows that
    actually changed (`display_clear_dirty()` then `display_mark_dirty()` for
    the changed strip on TO_RADIO / FORWARD; full-screen invalidate for BACK,
    where every row shifts). `anim_cancel()` resets the slide offset
    `s_shift_y`, the strip cursor and the display clip. `main.c` only shortens
    its loop delay to 1 ms while `anim_busy()`; idle cadence and power
    behaviour are unchanged, and with Animations OFF every transition stays
    instant (no `anim_begin`).
  - `ui/ui_dx.c`: the RSSI / SNR bars get a tiny Q8 fixed-point low-pass
    (`ui_meter_step()` in `ui_motion.h`, two `int16_t` = 4 B state) so the
    bars glide between RSQ samples (250 ms) instead of jumping. First sample,
    band / frequency / mode change, no-RSQ and Animations OFF snap straight
    to the target, so tuning stays snappy. A lightweight `ui_dx_meter_tick()`
    (called from the main loop) redraws only the two meter rows (y 120..139)
    and only when the shown value changes — no full-screen redraw.
  - Optional cursor / slider-knob glide and category-row focus animation were
    intentionally skipped: those screens redraw whole rows/pages per detent,
    so a partial glide risks flicker or stale pixels. Keeping the change
    surgical was the priority.
* **Build stats**: build `261231114415`; `foxclover.bin` 2,478,336 B (+880 B
  vs 2.2.8), merged 2,543,872 B; `.dram0.bss` 118,048 B (+40 B),
  `.dram0.data` 24,184 B (±0 B), `.rtc_noinit` 4 B (±0 B); app0 free
  1,191,680 B (`0x122F00`). Host suites: 15 files, new `test_v229.py`
  (existing suites pass with only the version-string bump). `sdkconfig`
  unchanged, bootloader / partition table byte-identical.

## FoxClover 2.2.8 changes

* **Clover-Fox splash at 60 fps + both radio arcs fade completely out**:
  the 1.62 s animation is now paced in 60 fps slots (`CFOX_FPS 60` on
  `esp_timer_get_time()`, late slots skipped, encoder polled every frame) and
  rendered straight into the existing PSRAM display sprite (`swap565`) —
  the per-frame full-frame `bg -> fb` copy and 54,400 px byte-swap copy are
  gone. `fx_draw_arcs()` no longer calls `atan2f`/`cosf`/`sinf`/`sqrtf` per
  pixel: each band is rasterised row by row over its radial shell with a
  `tan(FX_ARC_HALF_ANGLE)` wedge test (same scan window as before). The
  triangle SDF edge terms are hoisted (`fx_tri_t`, tight rotated ear bbox),
  the stem keeps the minimum squared distance (one `sqrtf` per pixel),
  per-pixel divisions became one precomputed reciprocal per shape, hot
  helpers use `__attribute__((always_inline))` (Xtensa `-Os` does not inline
  `static inline`), and the wordmark / build number are sparse glyph-pixel
  caches (`fx_text_cache_t`) rasterised once from the same AA font tables.
  Static layers are baked into the background buffer once they settle:
  45x45 leaf layer `(colour, alpha)` patch at 505 ms (`FX_T_BAKE_LEAF`), stem
  into `bg` at 560 ms, build number at 760 ms, whole emblem (ears + leaves +
  core, z-order exact) at 1220 ms, wordmark at 1300 ms; only the dirty rect
  of the layers alive at time t is copied and pushed
  (`display_mark_dirty()` + `display_flush()`, 32 % of the screen on average
  vs 100 %). **Visual fix**: the outer arc now also fades to `0.0`
  (`1 - smoothstep(0.42, 0.98, u)`), so both `a_in` and `a_out` are `0.0` at
  `FX_T_TOTAL` and the resting frame is the clean Clover-Fox emblem +
  wordmark + build number with no lingering arcs. Host parity against the
  2.2.7 formulas: 0 differing pixels over all 98 slots (5.33 M px), 0 writes
  outside the dirty rect; the reference `fx_render_frame()` is kept for
  tests. Serial log shows the real frame rate:
  `splash: cfox splash: <frames> frames in <ms> ms (<fps> fps)`.
  All 2.2.7 rules kept (DBFM `ESP_RST_SW` + one-shot `RTC_NOINIT` skip
  token, recovery menu, everything else unchanged).
* **Build stats**: build `261231112936`; `foxclover.bin` 2,477,456 B (+7,264 B vs 2.2.7),
  merged 2,542,992 B; `.dram0.bss` 118,008 B (±0 B), `.dram0.data`
  24,184 B (±0 B), `.rtc_noinit` 4 B (±0 B); app0 free
  1,192,560 B (`0x123270`). Host suites: 14 files, new `test_v228.py`
  (`test_v226.py` updated for the 2.2.8 arc fade and scene pipeline).

## FoxClover 2.2.7 changes

* **DBFM chain-boot splash hotfix**: DBFM (`ats-mini-dualboot`) chain-boots
  FoxClover via `esp_restart()`, so every normal DBFM boot arrives with
  `esp_reset_reason() == ESP_RST_SW (3)`; 2.2.6 rejected `SW` and never showed
  the Clover-Fox splash. `splash_policy.h` now allows `ESP_RST_SW` together
  with `POWERON` / `EXT` / `DEEPSLEEP` and takes a third argument
  `skip_next_boot`. Intentional in-firmware restarts set a one-shot
  `RTC_NOINIT` token (`SPLASH_SKIP_MAGIC 0x4658534B`,
  `s_splash_skip_magic`, 4 B in RTC slow memory, 0 B DRAM `.bss`, survives
  `esp_restart()`, garbage/cleared on power-off) through
  `splash_mark_skip_next_boot()`, called right before the single `esp_restart()`
  call site in `v2/main/` (factory reset / recovery reboot, `splash.c`
  `splash_reset_progress()`). The first `splash_show()` reads and immediately
  clears the token, so it is strictly one-shot. Result: on a normal DBFM boot
  the Clover-Fox animation plays every time, while factory reset / setup
  finish (2nd `splash_show()`) / recovery reboot / crash dump
  (`esp_core_dump_image_get()`) keep the classic wordmark wipe splash. All
  error reasons (`PANIC`, `INT_WDT`, `TASK_WDT`, `WDT`, `BROWNOUT`, `SDIO`,
  `USB`, `JTAG`, `EFUSE`, `PWR_GLITCH`, `CPU_LOCKUP`, `UNKNOWN`) still get
  the wordmark splash. `display_init()` sprite creation re-checked (PSRAM
  sprite `s_use_sprite` is set before `splash_show()`); `splash_fox.h` and
  `cfox_play()` untouched (no pre-clear flicker on the normal frame-0 path).
* **Build stats**: build `261231105957`; `foxclover.bin` 2,470,192 B (+48 B vs 2.2.6),
  merged 2,535,728 B; `.dram0.bss` 118,008 B (±0 B), `.dram0.data`
  24,184 B (±0 B), `.rtc_noinit` +4 B (RTC slow memory); app0 free
  1,199,824 B (`0x124ED0`). Host suites: 13 files, new `test_v227.py`
  (`test_v226.py` updated for the 3-argument policy).

## FoxClover 2.2.6 changes (previous)

* **Clover-Fox animated boot splash** (normal cold boot only): a ~1.6 s
  320x170 splash rendered from pure anti-aliased SDF math — four-leaf clover
  blooms with a staggered `ease_out_back` pop and `#9CF5C2` inner highlight,
  compact wide lavender fox ears rise from behind the top leaves and wiggle,
  dual symmetric radio-wave arcs (inner `#EEE4FF`, outer `#9CF5C2`) expand,
  the two-tone `Fox` (`#B698F8`) + `Clover` (`#37C978`) wordmark fades and
  glides up (`DISPLAY_FONT_LARGE` AA glyphs), and the muted build number sits
  at `y=152`. 30 fps paced by `esp_timer_get_time()`, late frames skipped;
  frames blit through the existing PSRAM display sprite (swap565). Two
  temporary PSRAM buffers (background + frame) are freed before the splash
  returns, so steady-state RAM is basically unchanged (`.dram0.bss` +16 B,
  `.dram0.data` +0 B). `splash_policy.h`: the animation plays only on genuine
  normal boot (`POWERON`, `EXT`, sleep-timer `DEEPSLEEP`); every software /
  panic / watchdog / brownout / SDIO / USB / recovery / factory-reset /
  setup-finish / crash-dump restart keeps the existing wordmark wipe splash.
  Pressing the encoder during the animation still opens `RECOVERY`.
* **Weather `LOCATIONS` page escape fix** (`weather_nav.h` + `weather.c`):
  page 3 no longer wraps the cursor inside the list forever. Turning past the
  last row moves to `NOW` (page 0); turning back past the first row moves to
  `SPACE / DX` (page 2, re-kicks solar data). Entering `LOCATIONS` from
  `SPACE / DX` selects row 0; entering from `NOW` selects the last row with
  the list scrolled so it is visible. Works with 0, 1 and 10 saved cities.
* **Web Login default hint** (`web_ui.h`): the System tab shows a small
  muted `Default: admin / 12345678` hint right under the **Require login**
  switch (static ROM text, 0 B RAM, wraps cleanly on narrow screens).
* **Build stats**: build `261231104214`; `foxclover.bin` 2,470,144 B (+6,864 B vs
  2.2.5), merged 2,535,680 B; `.dram0.bss` 118,008 B (+16 B vs 117,992),
  `.dram0.data` 24,184 B (±0 B); app0 free 1,199,872 B (`0x124F00`).
  Host suites: 12 files, new `test_v226.py`.

## FoxClover 2.2.5 changes (previous)

* **Web UI (embedded `web_ui.h`)**: 14 band chip buttons on the Radio tab
  (built from `s.bands`, active band from `s.band_idx`, wired to the existing
  `/api/cmd?band=0..13`), and `#wa` (Require login) syncs from the new
  `web_auth` boolean in `/api/status` so a refresh shows the real state.
* **Non-fatal fullscreen error screen `HMI_ERROR`** (`ui/ui_error.c`,
  `ui_error_show(source, msg)`): add-on errors no longer end in a 0.6 s toast
  clipped to 39 characters. Black background, red `! ERROR !` header, source
  line, wrapped white message (up to 160 B in 6 lines) and muted
  `Press button to close`. Radio audio keeps playing; no auto-dismiss; a fresh
  button press (click/long, after the 250 ms exit cooldown) returns to the
  radio screen. `main.c` passes the 160 B PSRAM error buffer
  (`addons_last_error()`) without truncation; the boot `crash_report_screen()`
  is untouched. `addons.c` `s_err` moved to a 160 B PSRAM buffer; the blocking
  `addons_error_screen()` loop (which broke on `s_app_exit`) is removed.
* **Per-add-on isolated storage** (`mr.store_get(key[, default])`,
  `mr.store_set(key, val)`, no Root): `addon_store.h` pure codec + `.kv` file
  `/flash/addons/.data/<sanitized stem>.kv` (hidden from the file list and
  add-on menu). Caps 4096 B total, key 32 B `[A-Za-z0-9_.-]`, value 256 B;
  strings/numbers/booleans, `nil` deletes. State lives in PSRAM in the Lua
  context and is flushed once in `mr_lua_close()` only when dirty.
* **Display queue**: `DISPLAY_CMD_MAX` 512 → 2048, `DISPLAY_TEXT_MAX`
  8192 → 16384 (PSRAM only); `display_flush_request()` / `display_flush_done()`
  tag `DOP_FLUSH` with a monotonic sequence; Lua `mr.flush([sync])` (waits
  ≤150 ms, returns bool) and `mr.disp_dropped()`.
* **`audio_stream.c`**: removed the 9,216 B `int32 tmp[1152*2]` from the
  8 KiB stream stack; in-place `as_scale_i16()` + back-to-front
  `as_mono_to_stereo()` (`audio_stream_math.h`); stereo no longer reads int32
  words as int16. `mr.i2s_setup` is Root-only (`root required: i2s_setup`).
* **Weather 4 pages** (`weather.c`, `ui/ui_home.c`): `WX_BUF` 8192 → 16384;
  Open-Meteo adds `pressure_msl`, `forecast_days=7` and
  `precipitation_probability_max`. Pages: NOW (icon, hero temp, FEELS/HUM/WND/
  hPa cards, PM2.5/PM10 marked `est`), 7-DAY (rain %), SPACE/DX (cached SFI,
  Kp, R, S, G, NOAA source), LOCATIONS. `AUTO`/empty location triggers a
  background keyless IP geolocation task (`ipwho.is`, fallback
  `get.geojs.io`, cached in `/flash/wxgeo.txt`, neutral Seoul fallback; never
  runs at boot blocking). Up to 10 saved locations in the new NVS key `wxlist`
  (`storage_wxlist_t`), add/select/delete on the LOCATIONS page; selecting
  updates Weather, `Where?` and `mr.get_location()` immediately. Geocoding
  captures `country` (`weather_country()` / `weather_place()`). Empty keypad
  input now activates `AUTO`.
* **`Where?`** (`ui_where.c` + new `ui_where_itu.h` RODATA ITU→country table):
  map full width 308×104 (x 6..314, y 19..123) and a 2-row 308 px info bar
  (y 124..154): station name (SMALL) + km/BRG, then
  `RX Country, City > TX Country, Place` + SFI/Kp when it fits. `place` comes
  from `weather_place()` (never raw `AUTO`).
* **Quick menu `Seek`**: 12th item (`QK_SEEK`, bit 11 = `0x0800`) runs
  `menu_action_id(RM_SEEK)`; `STATE_QK_ITEMS` 11 → 12, `STATE_QK_ALL`
  0x07FF → 0x0FFF; `state_quick_mask_migrate()` also migrates the previous
  all-on mask `0x07FF` (custom partial masks kept). `storage_load_quick()`
  default mask is `0x0FFF`.
* **Docs / i18n**: `v2/docs/lua-api.md` and `example-addons/GUIDE(.ko).md`
  document the new APIs, `LUA_32BITS=1` / Lua 5.4.7 math notes and the
  `mr.millis()` 350 ms double-click recipe; 25 new keys added to KO/RU/DE/PT
  built-in tables and `example-lang-packs/ko.lua` (EN fallback safe).
* **Build stats**: Build `261231095656`; `foxclover.bin` 2,463,280 B (+12,576 B vs
  2.2.4), merged 2,528,816 B; `.dram0.bss` 117,992 B (−1,080 B vs 2.2.4
  119,072), `.dram0.data` 24,184 B (+112 B); app0 free 1,206,736 B.
  Host suites: 11 files, new `test_v225.py`.

## FoxClover 2.2.4 changes (previous)

Hotfix for 5 bugs found in the 2.2.3 add-on audit (no new features, no
`sdkconfig` change, `.bss` internal RAM delta 0 B):

* **CRITICAL — Wi-Fi "connected" wait no longer reads the one-shot got-ip
  toast flag** (`main.c` clears `s_wifi_got_ip` ~20 ms after connect, while
  `s_sta_connected` stays true until disconnect / `wifi_off()`).
  `addon_dl_net_ready()` (Get Add-ons), `addons_enter_exclusive()`
  (`-- @wifi` add-ons) and Lua `mr.wifi_on()` now wait on `s_sta_connected`
  (same check as `eibi.c`): instant pass when STA is in mode 2/3 and already
  connected, otherwise up to 4 s (existing STA) / 8 s (STA started from off).
  `main.c` and `wifi.c` are untouched — got-ip stays a one-shot toast trigger.
* **HIGH — Get Add-ons no longer drops a standalone SSID**: the
  `wifi_saved_count() == 0` early return was removed from
  `addon_dl_net_ready()`; it now calls `wifi_saved_connect_first()` directly
  (loads the saved list, falls back to `s_wifi_ssid[0]`, returns
  `ESP_ERR_NOT_FOUND` only when nothing is configured) and reports
  `Wi-Fi is off` only when that call fails.
* **HIGH — `install_examples()` no longer auto-trusts a modified built-in**:
  on the upgrade path (and when rebuilding `.trust`) a built-in is registered
  only when the file on `/flash/addons/` still byte-matches the embedded
  source (CRC equals `flashfs_crc(s_examples[i].src, strlen(src))`). A
  user-edited file stays untrusted and goes through the normal confirmation
  flow; user files are never overwritten or deleted.
* **MEDIUM — `.trust` helpers hardened**: `trust_has()` NUL-terminates the
  read buffer explicitly; `trust_register()` moved its 1 KiB `buf` from the
  stack to PSRAM (`heap_caps_malloc(1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`),
  NUL-terminated the read, bounds-checked the newline/append, and frees the
  buffer on every path.
* **MEDIUM — Get Add-ons Wi-Fi thrash + duplicate error line**: `refresh()`
  and `install()` no longer call `addon_dl_net_release()` per request, so the
  STA raised by the screen stays up while browsing/downloading several
  add-ons and is released only in `addons_catalog_end()` (leaving the screen).
  A failed `addon_dl_net_ready()` (timeout after starting STA) releases it
  itself so it never dangles. In `ui_addons.c` the bottom `y=148` status line
  is drawn only when a catalog list is shown (`s_get_cat && n > 0`) — the
  same message is no longer printed twice in the centered error box.
* **Version / tests / docs**: version strings `2.2.4` (CMake, `web.c`,
  `web_ui.h`, `ui_web.c`, docs, READMEs); host suites updated for 2.2.4 and
  `test_v223.py` extended with checks that `s_wifi_got_ip` is gone from
  `addons.c` / `lua_mr.c`, the waits use `s_sta_connected`, Wi-Fi is released
  only in `addons_catalog_end()`, and the built-in trust requires CRC match.
  Build `261230173212`; `foxclover.bin` 2,450,704 B (+32 B vs 2.2.3);
  `.bss` internal RAM delta 0 B.

## FoxClover 2.2.3 changes (previous)

* **6 built-in Fox add-ons replace the 3 old starter scripts** (`signal.lua`,
  `morse.lua`, `waterfall.lua` removed from `addons.c`):
  `fox_morse.lua`, `fox_clover_catch.lua`, `fox_breaker.lua`,
  `fox_snake.lua`, `fox_weather_dx.lua`, `fox_spectrum.lua` (analog dual-needle
  `METER` page kept untouched). Embedded as `const` RODATA (~64 KiB of Lua
  source, 0 B internal RAM). First boot installs missing files into
  `/flash/addons/` and registers every built-in CRC in `.trust` (also on the
  2.2.2 → 2.2.3 upgrade path) without touching or deleting user `.lua` files.
  The embedded `fox_weather_dx.lua` (identical to `example-addons/`) keeps
  `-- @wifi` at the top and builds its URLs from `mr.get_location()` with a
  neutral Seoul fallback (`37.5665, 126.9780`). `example-addons/index.json`
  updated (bytes + SHA-256 + description) for that file.
* **Get Add-ons (Settings ▸ Add-ons ▸ Get Add-ons, top row above Add-on
  Settings)** — whitelisted catalog downloader written in native C only (Lua
  stays read-only):
  - Single hardcoded base
    `https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/`
    for `index.json` and validated `<file>.lua` names (lowercase letters,
    digits, `_ - .`, ends `.lua`, 5..40 chars, no leading `.`, no `..`, no
    `/ \ ? # %`); redirects only followed inside the same directory.
  - TLS verified with the ESP-IDF certificate bundle
    (`esp_crt_bundle_attach`, full bundle enabled in `sdkconfig`).
  - Size caps: catalog 32 KiB, script 128 KiB; content length rejected before
    reading and the streaming read is bounded and discarded if exceeded.
  - SHA-256 of the downloaded bytes computed with `mbedtls_sha256` and
    compared to the catalog `sha256`; any mismatch (e.g. 1-bit flip) or size
    mismatch discards the buffer and leaves `/flash` untouched.
  - Verified bytes are installed atomically (`flashfs_write_file` temp file +
    rename) and their CRC is registered in `.trust` (single entry per file).
    The script is **never auto-executed**.
  - Lists catalog items with localized title, file name, size and
    `Installed` / `Get`; click downloads + verifies + installs and reports
    the result; hold returns. Buffer freed on every exit path (success, HTTP
    error, too large, SHA mismatch, OOM, cancel). PSRAM allocation for the
    catalog struct; `addons_catalog` allocates/frees all download buffers in
    PSRAM. When Wi-Fi is off the downloader briefly raises a saved AP as STA
    (up to 8 s), restores Wi-Fi to off afterwards, and reports
    `Wi-Fi is off` when nothing is saved (AP-only mode is refused clearly).
  - All new UI strings translated in KO / RU / DE / PT (DE/PT Latin-1 only,
    0 duplicate keys; tables now KR 215 / RU 189 / DE 191 / PT 191 keys).
* **Add-on stability audit**: every `heap_caps_malloc` in `addons.c`,
  `lua_mr.c` (`http_get`, `fs_read`, `adc_sample`, `fs_list`) and the new
  downloader frees on every return path. `trust_has()` reads `.trust` into a
  PSRAM buffer. Fixed a real edge bug: a top-level `mr.exit()` (E_EXIT during
  the script body) previously returned NULL from `mr_lua_exec()` like success
  and fell through to `mr_lua_call_main()`; `mr_lua_exit_early()` now stops
  that. Error screens, 400 ms / 16 KB task-reclaim wait, `orig_mute` restore
  and `ui_addon_busy()` guards remain as in 2.2.2.
* **Internal RAM**: +67 B `.bss` total for the new state (catalog pointer,
  56-byte status line, cursor/kind flags, one bool in `lua_mr.c`); all
  download/catalog/JSON buffers are PSRAM.
* **Docs & tests**: `docs/lua-api.md` updated to v2.2.3 (six built-in add-ons,
  Get Add-ons rules, `.trust` auto-registration); root `README.md` /
  `README.ko.md` what's-new and version badge; `example-lang-packs/ko.lua`
  regenerated from KR[] (215 keys). New `test/host/test_v223.py` (catalog
  allow-list / SHA-256 harness with zig cc, real `index.json` 10-entry hash
  match, malformed-entry skip, embedded add-on byte-identity, host Lua 5.4
  syntax check for all 10 example add-ons, mock-`mr` run of the 6 built-ins
  proving no runtime error and max ~62 cmds / ~190 text bytes per flush
  against the 512 / 8,192 queue, language table hygiene, version/prebuilt
  checks). Existing host suites pass with 2.2.3 version assertions.

## FoxClover 2.2.2 changes (previous)

* **Personal coordinates removed**: the weather screen's hardcoded default
  changed from a personal location to a neutral Seoul default
  (`37.5665, 126.9780`, `"SEOUL"`), including the main screen and weather
  prompt fallbacks. `mr.get_location()` reads the stored setting (or that
  neutral default).
* **Add-on `SAVE` overlay & flash-wear fix**: `ui_topbar_slot_redraw()`,
  `ui_notif_push()` and `ui_notif_tick()` now stand down while an add-on owns
  the screen (no `SAVE` chip over add-on pixels). `mark_change()` no longer
  marks settings dirty during add-on transient tuning/RF calls
  (`mr.set_freq`, `set_band`, `set_mode`, `set_vol`, ...), so no 0.8 s/15 s
  NVS save loop while scanning. Explicit `mr.save_settings()` and
  `mr.preset_save()` call `mark_change_force()` and still save during an add-on;
  `save_flush()` pauses automatic saves until the add-on ends.
* **Internal RAM moved to PSRAM (~28.4 KiB freed static BSS)**:
  - `lang.c` string table `s_str` now allocated in PSRAM (`MAX_STR 160 → 256`,
    `KEY_LEN 40 → 64`, `VAL_LEN 96`; 40,960 B in PSRAM instead of 21,760 B
    internal RAM).
  - `display.cpp` command queue `s_cmd` and text buffer `s_text` now in PSRAM
    (`DISPLAY_CMD_MAX 192 → 512`, `DISPLAY_TEXT_MAX 3072 → 8192`; 19,456 B in
    PSRAM instead of 7,296 B internal RAM). ELF confirms `s_str` and
    `s_cmd`/`s_text` are 4-byte pointer symbols in `.bss` (size 4 each).
  - Total internal static RAM freed: **29,056 B (28.4 KiB)**; PSRAM buffers
    added: 58,816 B (57.4 KiB).
* **`LOW MEM: task` root fix**: `addons_run_path()` waits up to **400 ms** for
  the previous `addon_app` task to be reclaimed and for the largest internal
  free block to reach 16 KB before creating the next task; the 16 → 12 → 10 KB
  stack ladder stays and the failure message reports honest free + largest-block
  bytes (`LOW MEM: task (16K need, free N, blk M)`).
* **FM Stereo menu row restored** next to RDS / De-emphasis (`REQ_FM`,
  `TG_STEREO`); translations added to all built-in tables.
* **Add-on error card** no longer auto-closes after 1.8 s — it waits for a
  button click or long press (`press button: return to radio`).
* **Lua limits**: script cap **128 KiB** (PSRAM), Lua heap **1 MiB** (PSRAM),
  `mr.http_get()` body cap **64 KiB** with **10 s** inactivity timeout (buffer
  allocated in PSRAM per call and freed on every path), `mr.fs_read()` up to
  128 KiB.
* **7 new `mr.*` APIs**:
  - `mr.scroll_rect(x, y, w, h, dx, dy[, fill_col])` — one deferred display
    command shifting pixels inside the clipped rectangle (PSRAM queue); pure
    bounds/shift math in `components/display/scroll_rect_math.h` host-tested.
  - `mr.text_w(s[, sz])` — rendered pixel width matching `mr.text()` font tiers.
  - `mr.get_lang()` — current language code.
  - `mr.get_band_range()` — `min_hz, max_hz, step_hz` of the current band.
  - `mr.get_location()` — `{ lat, lon, name }` from the stored weather setting.
  - `mr.get_solar()` — cached `{ sfi, kp, r, s, g, pm10, pm25, ok }` without
    enabling Wi-Fi or fetching.
  - `mr.adc_sample(pin[, count, rate_hz])` — **Root only, EXPERIMENTAL /
    UNVERIFIED on hardware (theory test only)**. Reads raw ADC2 samples on
    GPIO 11..14 (`GPIO11 = ADC2_CH0`), count 16..1024, rate 100..20000 (clamped,
    ≤ ~1 s), PSRAM buffer ≤ 2 KiB; refuses while Wi-Fi is active with
    `nil, "wifi active (ADC2 conflict)"`. Bounds math in `main/adc_theory.h` is
    host-tested; on-device timing/accuracy is not yet verified.
* **Built-in languages: EN · KO · RU · DE · PT** (English / 한국어 / Русский /
  Deutsch / Português) compiled in (DE/PT verified ASCII + Latin-1 only, 186 /
  160 / 162 / 162 entries, 0 duplicate keys). `KR` and `RU` tables deduplicated.
  Language selector shows 5 built-ins in row 1 and external `/flash/lang` packs
  in row 2.
* **New flags `PT` and `BR`** (24×16 palette pixel art, added to `UI_FLAGS`,
  generator `tools/gen-flags.py` updated).
* **About page 2/4**: single approved co-craft credit line
  (`Co-crafted with ...`, centered TINY at y=140 inside the panel — fits 308 px
  width). Internal copyright texts updated to
  `miniradio Contributors & FoxClover` in About, Web UI, licenses and UI Editor.
  Version strings and build id bumped to 2.2.2 / `261230162044`.
* **Docs & examples**: `docs/lua-api.md` updated (FoxClover v2.2.2, new limits,
  limits stack 16 → 12 → 10 KiB, 7 new APIs, `adc_sample` marked unverified,
  five built-in languages). New public `example-lang-packs/` with `GUIDE.md`,
  `GUIDE.ko.md` and `ko.lua` (canonical 186-key template generated from
  `lang.c` KR[]). `example-addons/GUIDE.md` / `GUIDE.ko.md` updated to v2.2.2
  limits and three third-party test findings (`read_rsq().valid` should not
  gate weak-signal rendering; never redraw the whole screen every frame; avoid
  per-tile `mr.flush()` on initial draw/wavefront batching).
* **Tests**: `test/host/test_v222.py` added (weather coords, SAVE guard,
  PSRAM/limits, compiled C harnesses for `adc_theory.h` and
  `scroll_rect_math.h`, PT/BR flags, About fit, docs/examples, hygiene); all
  host suites updated to 2.2.2 and neutral Seoul coordinates.

## FoxClover 2.2.1 changes (previous)

* **Real-time RSQ for Lua add-ons**: new `addon_rsq_refresh()` (`radio.c`) reads
  the chip (`si4732_fm_rsq` / `si4732_am_rsq`) when `s_radio_ok` with a
  **20 ms cache** keyed on `esp_timer_get_time()` + `s_ui.freq_hz` + radio
  func, and updates `s_ui.rsq` / `s_ui.have_rsq`. `mr.get_rssi()` /
  `mr.get_snr()` call it in add-on context (existing scripts get live
  values automatically); new `mr.read_rsq()` returns
  `{ rssi, snr, valid, freq_hz }` (1 I²C transaction). `mr.set_freq()`
  (also `set_mode` / `set_band` / `preset_recall`) calls
  `addon_rsq_invalidate()` so a frequency change never returns a cached
  reading — `fox_band_scan.lua` can scan with real per-frequency RSSI/SNR.
  There is no dedicated radio mutex; the main loop skips `rsq_poll()` while
  an add-on runs and the ESP-IDF `i2c_master` driver serializes bus
  transactions.
* **Add-on exit safety**: fixed a **mute polarity bug** — `mr.get_mute()`
  returned `!s_squelch_muted` (true = sound ON) and ignored `mr.set_mute()`.
  `mr.get_mute()` now reads the chip's `RX_HARD_MUTE` property (true =
  muted) and `mr.set_mute(true)` mutes. `addons_enter_exclusive()` records
  the real pre-entry mute state (`s_prev_muted`); `addons_restore_system()`
  restores **only mute** (frequency and volume stay as the add-on left
  them, per the settled "mute only" choice) and adds a **250 ms exit input
  cooldown** (`s_input_lock = now_ms() + 250`) plus
  `addons_clear_input()` ring flush so an exit tap never double-fires on
  the radio screen.
* **Add-on mini APIs**: `mr.get_eibi()` → `{ name, country, site, lang,
  target }` (nil when no DB / clock unset / FM / no schedule match);
  `mr.get_time()` → `{ set, hour, min, sec, year, mon, day, wday, utc_hour,
  utc_min, utc_sec, epoch }`, safe with `s_clock_set == false` (`set=false`,
  zero values).
* **One-shot fixed Sleep timer**: `sleep_timer_set(min)` is now the only
  setter (`0` = OFF disarms; `1..100` sets `deadline = now + min*60000`).
  `mark_change()` no longer resets `s_sleep_deadline` — volume, tuning and
  saves never reset the countdown. `sleep_check()` only checks expiry (no
  re-arm). `save.c` writes `sleep_min = 0` and `restore_settings()` forces
  `s_sleep_min = 0` / disarmed on boot, so waking from deep sleep never
  re-arms. The timer is wired into the 3×2 menu as
  **Display → Sleep timer** (Auto power off, 0–100 min, value `30m`).
  Deep-sleep path (amp/backlight/SI4732/LDO off, `do_save()`,
  `gpio_hold_en`) unchanged.
* **Splash top-bar guards**: `if (s_boot_splash) return;` added at the top
  of `ui_draw_header()` (`ui_core.c`), `ui_asset_header()` and
  `ui_draw_sleep_badge()` (`ui_dx.c`). `ui_boot_reveal()` clears
  `s_boot_splash` right after the 120 ms fade-out and **before**
  `page_radio()`, so the finished frame keeps its top bar and the splash
  never gets top-bar / SLEEP-badge pixels. 120 ms / 240 ms fade timings
  unchanged.
* **All-in-one Web UI SPA** (`web_ui.h`, `web.c`): `/`, `/app` and `/radio`
  all serve one unified dark FoxClover SPA (same palette `#0B121C` /
  `#142030` / `#243347`, Fox `#BAACF0`, Clover `#66C973`, Option C emblem,
  4 accent swatches, zero external assets). Tabs: **Radio · Presets ·
  Add-ons · Files · System** (Status, Wi-Fi, Settings, Info, Links → Docs,
  Setup, UI Editor `https://gnbdatsmini.netlify.app/editor/`). New real
  `/api/presets` endpoint (GET JSON list, POST rename); recall / save /
  delete use the existing `/api/cmd?preset= / save= / del=`. Old Hub card
  chooser and duplicate server-rendered pages removed; legacy routes
  `/presets` `/files` `/info` `/settings` `/wifi/*` 302 to `/?tab=…`;
  `/docs`, `/setup`, `/licenses` stay. Mobile 390 px Files rows use a 2-line
  wrap (full file names, no `fox_…` truncation). MIT miniradio Contributors & FoxClover
  credit kept.

## FoxClover 2.2.0 changes

* **Add-on Wi-Fi / `http_get` fixed**: `wifi_saved_connect_first()` starts
  STA with the first saved AP when `-- @wifi` runs after `wifi_off()`
  (`addons.c`) or from `mr.wifi_on()` at mode 0 (`lua_mr.c`); add-on entry
  waits up to 6 s for the IP and logs `add-on wifi: mode=… sta=… ip=…`.
  `mr.wifi_status()` now returns `"apsta"` for mode 3. `mr.http_get()` now
  refuses non-local hosts in AP-only mode (`AP only (no STA)`), sends
  `User-Agent: FoxClover/2.2`, follows up to 3 redirects (301/302/303/307/308)
  and returns `("", status, "exit")` promptly when the add-on is stopped.
* **Add-on exit / launch hardening**: `addons_restore_system()` restores
  AP+STA when the saved mode was 3 (was AP-only); the input ring buffer is
  reset on launch so stale clicks never fire inside a fresh add-on.
* **`mr.text()` optional 6th `bg` argument** (`color_arg(L, 6, UI_BG)`) —
  crisp text on `COLOR_CARD`/custom fills, 5-arg calls unchanged.
* **Taegeukgi fixed**: top-left ☰ geon, top-right ☵ gam, bottom-left ☲ ri,
  bottom-right ☷ gon (the bottom two trigrams were swapped); 24x16 repolished.
* **About memory unified**: SRAM / PSRAM / `/flash` all read
  `used / total KB  FREE n` (the extra block row is labelled `BLK … FREE/MAX`).
* **About `RESET` row removed** on page 2/4 (clean bottom breathing room; no
  handler was tied to it).
* **`Where?` transmitter table rebuilt from live EiBi** (eibi.txt B26
  2026-12-20 + README.TXT site codes): 140 entries, every one verified against
  live records — `KOR k` Gimje (KBS World Radio), `J y` Yamata, `J c` Chiba
  Nagara, major CHN/J/TWN/USA/RUS/D/G/F/IND/AUS/PHL/THA/VTN/KRE sites and
  relay codes (`/PHL-t`, `/OMA-a`, `/GUM-a`, …). `s_clock_set` gating in
  `ui_where.c` unchanged.
* **NVS namespace `"foxclover"`** (9 chars) + Setup import prompt: when the
  legacy `"miniradio"` namespace holds a valid save and `"foxclover"` is still
  empty, pressing START/SKIP in Setup shows
  `OLD SAVE FOUND / Import to FoxClover?  [NO] [YES]`. YES copies every key
  (u8..i64/str/blob) and reloads settings, clock, presets, names, ATS,
  weather location, theme and brightness, then finishes Setup. NO proceeds
  with first-time Setup. The legacy `"miniradio"` namespace is **never erased**
  (dual-boot with `miniradio-last` in DBFM slot 1 stays safe). No silent
  auto-migration.
* **Splash top-bar flash fixed**: `ui_topbar_slot_redraw()`, `ui_draw_loading()`,
  `ui_draw_status()` and `ui_draw_radio_freq()` return while `s_boot_splash`
  is set, so no top bar / radio pixels mix into the splash flush before
  `boot_fade(lvl, 0, 120, false)`. Fade timings stay 120 ms / 240 ms.
* **Theme picker — `Custom Layout` bar**: the 2x2 cards were tightened
  (H 53, gap 5) and a full-width slim bar `Custom Layout` sits at y 138..153
  showing the number of `.layout` files (or the active name). Pressing it opens
  a dynamic list of every `*.layout` in `/flash/ui/` (`ui_runtime_list()`,
  Back on top, alphabetical, `active` tag). Selecting one activates
  `UI_THEME_CUSTOM` and applies it at once (`LAYOUT APPLIED`); an empty folder
  shows `No .layout in /ui`. Custom palettes keep the fixed two-tone
  `FoxClover` splash wordmark.
* **Legacy built-in UI editor removed** (`ui_editor_assets.c`, ~242 KB source
  → 182 KB smaller app): `/ui/` now serves a tiny FoxClover-styled notice
  pointing to the web editor `https://gnbdatsmini.netlify.app/` and
  explaining `.layout` upload via Files. `/api/ui/*`, `ui_runtime.c`,
  `ui_custom.c`, `ui_exlu.c` and `/flash/ui/*.layout` loading are untouched.
* **Web UI overhaul** (`web_ui.h` + `web.c`): one FoxClover stylesheet and
  brand header (Option C emblem + **Fox** `#BAACF0` / **Clover** `#66C973`
  two-tone wordmark + version chip) across Hub, Web UI, Presets, Wi-Fi,
  Settings, Info, Setup, Docs, Licenses and Files; `#0B121C` navy, `#142030`
  cards, `#243347` borders. New `/radio` & `/app` single-page UI with
  Radio / Status / Add-ons / Files pill tabs, RSSI/SNR fox→clover gradient
  bars, FM/AM/LSB/USB mode pills, visual volume bar, 4 accent swatches
  (Clover / Lavender / Blue / Amber), memory shown as **used / total**.
  `/api/status` adds `sram/psram/flash_used/total`; `/api/addons` adds `size`
  and `wifi`. Zero external assets/CDNs. `/radio` no longer serves the old
  light page. Branding: `AP: FoxClover`, `Basic realm="FoxClover"`,
  `foxclover.png`; `MIT License. Copyright (c) miniradio Contributors & FoxClover`
  preserved.
* **Add-ons menu auto-list**: the Add-ons category lists **Back**, **Add-on
  Settings**, then every `*.lua` in `/flash/addons` alphabetically
  (`.trust`/hidden/non-lua/dirs filtered) with a size badge; pressing one runs
  `addons/<name>` directly (same trust/`@wifi` checks as Files). Empty folder
  shows `No add-ons in /addons`. Rescanned when entering/returning.
* **Lua `LUA_32BITS` fix**: `luaconf.h` wraps `#define LUA_32BITS 0` in
  `#ifndef`, so the Lua component's `-DLUA_32BITS=1` really takes effect —
  `%d` / `%.7g` number formats (no `%lld` / `%.14g`).

## FoxClover 2.1.1 changes (previous)

* **Unified naming**: CMake project `foxclover` 2.1.1 (`PROJECT_VER` 2.1.1,
  `project_name = "foxclover"`); `version.c` fallback `FoxClover`; setup
  welcome `FoxClover`; About GitHub page `FoxClover`; Morse beacon
  `CQ DE FOXCLOVER`; add-on loading screen `FoxClover`; BLE `DEVICE_NAME`
  `FoxClover`; Wi-Fi AP SSID + Wi-Fi screens/toasts `FoxClover`. Legal
  attribution (`MIT - miniradio Contributors & FoxClover`, `Copyright (c) miniradio
  Contributors & FoxClover`) untouched.
* **About emblem (Option C "Badge + Wave Arcs")**: `about_mark()` in
  `ui_misc.c` now draws a 34x34 rounded badge (`UI_BG` fill / `UI_LINE`
  outline, r 7) with two radio wave arcs per side (r 12 / 15 cos/sin
  polylines, left `UI_ACCENT_ALT`, right `UI_ACC`), a 2 px fox-ear roofline
  (`UI_ACCENT_ALT`) and a solid-centre 4-leaf clover (`UI_ACC`, 4 overlapping
  r 3 circles + filled r 3 centre + 4 px curved stem). Box y 29..62 clears
  the panel top y 24 and the wordmark y 64.
* **Prebuilt refreshed**: `foxclover.bin` / `foxclover-merged.bin` (old
  `miniradio-v2*.bin` removed); `bootloader.bin` / `partition-table.bin`
  unchanged. Host tests updated (2.1.1 / `project(foxclover ...)` / naming /
  emblem checks); all 6 suites pass (EXIT=0).
* **Not touched**: `web.c` / `web_ui.h`, `ui_editor_assets.c`,
  `ui_boot_reveal()` timing, `sdkconfig`.

## FoxClover 2.1.0 changes

* **Splash colour wipe (NO loading bar)**: the 4 px loading bar is removed
  from `splash.c`. `ui_draw_splash_wipe()` (ui_core.c) paints the full
  wordmark in muted grey (`UI_MUTED`) and then draws the vivid theme wordmark
  on top inside a tight clip rectangle growing left to right with progress:
  `clip x = word_x .. word_x + word_w * pct / 100` (`splash_wipe_clip_w()` in
  `splash_brand.h`). `Fox` (Lavender, `#BAACF0`), `Clover` (Clover,
  `#66C973`) and `FoxClover` (Blue/Amber/custom, two-tone) all wipe cleanly;
  smooth monotonic ease-out steps from `splash_progress()`, only the wordmark
  band redraws (zero extra RAM). Build number stays at the bottom (y 154), no
  LOADING / GNBD text. `ui_boot_reveal()` fade-out 120 ms / atomic flush /
  fade-in 240 ms is unchanged.
* **Extras > Bands — propagation & band condition board** (`HMI_BANDS`,
  `HMI_BANDS_CONFIRM`; pure model in `main/bands_model.h`, screen in
  `main/ui/ui_bands.c`):
  - Summary line `B26 WINTER · SFI 105 · Kp 2 · R0` (season from the device
    date: `Bxx WINTER` from the last Sunday of October, `Axx SUMMER` from
    the last Sunday of March) plus pill badges: `R2!`/`G1!`/`S1!` alert when
    active, `DAY`/`TWILIGHT`/`NIGHT` from the solar elevation at the Weather
    location, and overall `GREAT/GOOD/FAIR/POOR/STORM` (second-best band;
    Kp >= 6 or G >= 2 = `STORM`).
  - `[ BC | HAM ]` toggle is cursor slot 0 (press switches instantly); a
    compact weather line (`5C  CLEAR · PM2.5 12`) sits right-aligned while
    weather.c data is fresh (10 min).
  - 9 band rows fit one screen with zero scrolling (left column 5, right
    column 4; y 58..152): band name + rating badge `BEST` (accent), `GOOD`
    (secondary accent), `FAIR` (FG), `POOR` (gold), `BAD` (red).
  - BC: 60m 4900, 49m 6055, 41m 7405, 31m 9580, 25m 11800, 22m 13700,
    19m 15195, 16m 17800, 13m 21500 kHz — AM. HAM: 80m 3700 LSB, 60m 5357
    USB, 40m 7050 LSB, 30m 10136 USB, 20m 14074 USB, 17m 18100 USB,
    15m 21074 USB, 12m 24915 USB, 10m 28074 USB. All were verified inside
    their meter band and inside the radio's SW (2300–26100 kHz) / amateur
    limits.
  - **Safe jump**: pressing a band row never tunes directly — it opens
    `ui_draw_confirm()` (`Jump to 31m?` / `9580 kHz  AM`) with the default
    button **NO**. Only YES applies (frequency + mode + band sync + save
    pending) and returns to the radio screen (HMI_TUNE); NO or hold returns
    to Bands without touching the radio; hold on Bands returns to Extras.
  - **Data**: `solar.c` additionally fetches
    `https://services.swpc.noaa.gov/products/noaa-scales.json` in the same
    background task (45 min TTL, cached `r= s= g=` in `/flash/prop.txt`,
    failure ignored, only over Wi-Fi STA / BLE bridge). The parser reads the
    current `"0"` object and falls back to forecast objects `"1".."3"` when a
    `Scale` is null (NOAA currently sends `null` for G in `"0"`).
    Unparseable input leaves `--`. Offline the model uses neutral defaults
    (SFI 100, Kp 2, R0, G0) and the screen shows `--` for every missing live
    value — it never fakes SFI/Kp/R.
  - Model: low bands fade in daylight (D-layer absorption) and shine at night
    with quiet Kp; mid bands follow SFI/Kp; high bands need SFI and daylight
    with per-meter opening thresholds (19m ~100 … 10m ~125). Kp 4/6/7 degrades
    progressively, R 2/3/4/5 peels daytime HF (no effect at night), SFI 150+
    lifts high bands to BEST, summer adds the 80m/60m daytime penalty and a
    small high-band lift, winter nudges low/mid up.
  - KO / RU translations added: `Bands`, `WINTER`, `SUMMER`, `BEST`, `GOOD`,
    `FAIR`, `POOR`, `BAD`, `Jump to`, `Refresh` (+ `DAY`/`TWILIGHT`/`NIGHT`,
    `GREAT`/`STORM`).
* **Host tests**: `test/host/test_v210_bands.py` (266 checks; season
  boundaries, model flips/storms/blackouts/SFI/season/offline, real NOAA
  fixture parser, confirm-default-NO, splash wipe, wiring, translations; when
  zig cc is available it also compiles `bands_model.h` into a host harness and
  compares every result with the Python mirror). `test_splash_brand.py`
  updated for 2.1.0 and the wipe.

## FoxClover 2.0.1 changes (previous)

* **Hangul / Cyrillic AA text fixed**: `aa_draw_cell()` computed
  `a = (v * 15 + 127) / 255` after `v = acc >> 16` (v ∈ {0,1}), which was 0
  for every pixel, so Korean and Russian glyphs were drawn as background.
  Now `a = (acc * 15 + 32768) >> 16` (0..15, `acc` 0..65536) with shift-only
  math; `a == 0`/`15` skip blending. EN / 한국어 / Русский are all visible.
* **AFC pill live update**: `ui_dx_afc_poll()` is now called from
  `rsq_poll()` (Main / HMI_TUNE only), so the AFC dot switches green (locked)
  ↔ amber (rail/pulling) during periodic RSQ refresh.
* **Quick items editor**: toggle switches only — the redundant `ON`/`OFF`
  text is gone; the switch sits right-aligned with a wider label box.
* **2×2 visual Theme Picker** (Settings > Display > Theme, `HMI_THEME`):
  four cards (`Clover`, `Lavender`, `Blue`, `Amber`), each painted in its own
  palette — rounded panel + border, cursor accent ring, mini two-tone
  `FoxClover` wordmark, mini `AFC` pill, theme name and 4 swatches
  (`accent`, `alt`, `fg`, `muted`). Turn moves (wraps, redraws 2 cards),
  press applies live (`ui_theme_set` + `mark_change`) with a short toast,
  hold returns to Display. Custom `.layout` index 6 is preserved until a
  card is chosen.
* **Boot splash → Main**: the splash stays until load is 100% done (radio
  init/tune, first battery poll, initial RSQ sample ≤ 120 ms, initial EiBi
  station lookup, progress bar 100%), then backlight fade-out (120 ms) →
  finished `page_radio()` frame in one atomic flush while dark → 8 ms latch
  pause → ease-out backlight fade-in (240 ms). Animations OFF = instant
  single-flush swap.
* **Transition lag root-cause fix (no frames cut)**: `ANIM_TO_RADIO` used to
  redraw BOTH full screens + a 108 KB flush every frame. Now the source and
  destination frames are rendered once at transition start into two PSRAM
  snapshots (108,800 B each); each frame only `memcpy`s two horizontal slices
  into the sprite and flushes once. `ANIM_FORWARD` / `ANIM_BACK` use the same
  snapshot compose path (legacy redraw only as a fallback when no sprite).
* **EiBi**: live-line regression test added
  (`9580 kHz 0500-0600 KOR KBS World Radio` @ 05:51 UTC Tue → matched);
  name field zero-padded; when an old-format DB is on `/flash`, `Where?`
  shows `OLD DB - DOWNLOAD AGAIN` instead of `No station match`, and the
  Main station line shows the same hint instead of staying silent.

## FoxClover 2.0.0 changes (previous)

* **Language switching fixed**: English / 한국어 / Русский are compiled in
  (fast lookup, no `/flash/lang/*.lua` needed); other languages stay loadable
  as `.lua` packs from `/flash/lang`. Opening Language rescans packs.
* **4 dark themes** (Clover / Lavender / Blue / Amber) in Settings > Display >
  Theme — 2×2 visual card picker (2.0.1), each card drawn in its own palette
  with wordmark, AFC pill, name and swatches. Clover is the default (`#66C973` + lavender `#BAACF0`).
* **Theme-reactive splash wordmark** — Clover → “Clover” (#66C973),
  Lavender → “Fox” (#BAACF0), Blue / Amber → two-tone “FoxClover” (Fox
  lavender + theme accent for Clover); custom `.layout` palettes use the
  fixed two-tone. Setup welcome and About keep the two-tone FoxClover.
  Minimal splash: wordmark + build number only (2.1.0: left-to-right colour
  wipe over the grey wordmark; the old 4 px bar is gone).
* **Setup wizard runs without reboot** — Wi-Fi / language / time zone /
  theme / battery view apply live and boot continues straight to the radio.
* **Add-on hardening**: 16 KB → 12 KB → 10 KB stack fallback, on-screen
  ADD-ON ERROR card (~1.8 s, hold to return) instead of crash/hang, stack
  high-water logged, VM closed on every path, deferred display text copied
  safely, input/ring/redraws paused while an add-on owns the screen.
* **Top bar**: power mark moved off the left edge (x 5), clock x 13, BLE rune
  centred, fixed slots unchanged. Battery icon colour logic untouched; when
  ≤ 3.70 V the battery **text** alternates LOW ↔ voltage every 2 s.
* **Main**: AFC pill updates during periodic RSQ refresh and its colour is
  corrected (green = locked/OK, amber = tuning/rail); SNR row moved up 2 px
  for more gap to the scale labels; EiBi station line rotates same-channel
  matches every 5 s with `1/N` (`NHK World 1/3 → CRI 2/3`), redrawing only
  the station-line rect.
* **Menu → Main**: no blank intermediate flush; Animations ON slides the menu
  down revealing Main (OFF = instant single-flush swap). Splash → Main:
  backlight fade-out → one atomic frame → fade-in.
* **Weather**: 3-DAY FORECAST uses compact 24x16 icons clipped to each cell;
  current-weather panel height 88 px (no overlap with the forecast row); PM10 /
  PM2.5 lines added (Open-Meteo air quality, cached 45 min).
* **Extras** category: Clock, Weather, **Where?** — offline world map outline,
  day/night grey line, great-circle arc to the matched EiBi transmitter
  (built-in ~110 site table keyed by ITU + site code), distance (km) and
  bearing, and a NOAA SFI / Kp strip. Without a match/number it still draws
  the map, grey line and cached SFI/Kp. 2.1.0 adds **Bands** (propagation &
  band condition board: BC / HAM bands rated BEST..BAD, NOAA R/S/G, season
  B/A, safe jump confirmation defaulting to NO).
* **EiBi**: direct Wi-Fi STA download preferred, works in AP+STA
  (`s_wifi_mode == 3`), retries, 30 s timeout; errors are specific (`NO NET`,
  `LOW MEM`, `TASK ERR`, `FS ERR`, `HTTP xxx`, `TIMEOUT`, `WRITE ERR`,
  `PARSE 0`, `RENAME ERR`); database v3 stores ITU + site code. An old v2 DB
  shows `OLD DB - DOWNLOAD AGAIN` instead of garbage.
* **Per-band / per-mode memory**: each band remembers its last frequency,
  mode and step; each mode (FM / AM / LSB / USB) remembers BW, AGC, RF gain,
  SoftMute, AVC, Squelch, BFO and Hi-Cut. New NVS keys (`bandmem`, `modemem`)
  with magics; existing settings/presets/Wi-Fi are migrated in place.
* **Quick**: `Hi-Cut` item added; Settings > Display > Quick items uses toggle
  switches only (2.0.1; saved in NVS; the last remaining item cannot be turned off).
* **About > Status**: `INT free / largest block` line
  (`heap_caps_get_free_size/largest_free_block(MALLOC_CAP_INTERNAL)`).

## Flashing

One file (bootloader + partition table + OTA data + app):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 foxclover-merged.bin
```

By offset (ATS-Mini boot manager keeps the app in `app0`):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 foxclover.bin
```

16 MB flash, QIO, 80 MHz. Partition table (`../partitions.csv`):

```
nvs 0x9000 20K | otadata 0xE000 8K | app0 0x10000 3.5M | app1 0x390000 3.5M
ffat 0x710000 1.3M | recovery 0x860000 1.6M | littlefs 0xA00000 5.6M
rec_settings 0xF95000 32K | settings 0xF9D000 128K | coredump 0xFDF000 128K
```

Always keep a 16 MB full-flash backup before writing `0x0`.

## What is in this image

* **4 dark themes** (Clover default: `#0C141F` base, `#152130` cards,
  `#E4ECF5` text, `#66C973` primary accent, `#BAACF0` secondary accent;
  Lavender / Blue / Amber variants; tokens in `../main/ui/ui_tokens.h`).
* **Always-on top bar** on every screen and popup with fixed, non-overlapping
  slots: clock (x 12) | notification slot (x 44..102: transient chip such as
  `SAVE` from a small FIFO queue, else page/context label or main-screen
  message) | centred title | BLE (x 208) | Wi-Fi (x 222) | battery % (right
  284) | battery icon (x 290). Right cluster order is always BLE → Wi-Fi →
  battery; empty slots leave their space empty so nothing shifts. Only the
  58x16 notification slot is redrawn when a chip starts or expires.
* **3x2 Settings grid** (two pages of six large tiles) with card category
  pages, option sheets and sliders; **Pro / RF** screen gathers AGC, AVC,
  De-emphasis, Soft mute, Squelch, BFO, Hi-Cut.
* Main screen (read-only, hybrid calm layout): fixed top bar, compact status
  pills (mode green tint / STEREO lavender tint / bandwidth / step / volume),
  giant HERO frequency with unit, calm AFC pill, RDS/EiBi station line, slim
  RSSI/SNR bars, thin frequency ruler with a green needle and the cue
  `Press: Menu · Hold: Quick`. Short press opens the 3x2 menu, long press opens
  the vertical Quick List (1:1 encoder scroll; Volume/Brightness turn-editable,
  enums open their option sheet). Tuning redraws only hero/signal regions.
* 4bpp anti-aliased fonts (Liberation Sans Bold, SIL OFL 1.1; TINY/SMALL/
  LARGE/HERO with matched ascent, cap height and baseline; Latin-1 accents;
  CJK/Cyrillic cells resampled to the same line box). AA pixels are blended in
  logical RGB565 and stored as `swap565` (byte-swapped) words, identical to
  LovyanGFX sprite writes (fixed: raw fast-path wrote host-order RGB565 and
  rendered lime-yellow on the panel).
* 24x24 Lucide dot-art menu icons (`main/ui/ui_icons.h`, Lucide ISC notice in
  `licenses/`), crisp 1-px pixels, per-icon Slate token colours.
* Main-screen hero frequency uses ONE font size per band+format (band
  worst-case width at HERO: FM 87.50–108.00, MW, SW all stay HERO; SSB bands
  use LARGE for the whole band) — `99.90 ↔ 100.00` no longer changes size. The
  unit (`MHz`/`kHz`) sits in a fixed corner above the fixed-width 64 px AFC
  pill (dot colour only: green locked / amber tuning / muted none).
* `/flash` file manager (Files): the Files tile opens the list immediately.
  Clicking an entry opens a context sheet — `.lua` Run / Language pack,
  `.layout` Apply, `.txt` View, folder Open — plus Rename, Delete (with NO/YES
  confirm) and Back. `..` navigates up; the trailing `New folder` row keeps the
  old keypad flow. A `.layout` applies a runtime TSV layout (copied into
  `/flash/ui/` if elsewhere, coordinates clamped, >16 KiB rejected). Text
  files open the paged viewer.
* Lua 5.4.7 add-on engine: execution-only apps (`-- @name`, optional
  `-- @wifi`), exclusive mode (BLE, Wi-Fi and stream audio stopped; Wi-Fi only
  when declared). Lua heap in PSRAM only (1 MiB cap in 2.2.2, no internal-RAM
  fallback), script buffer in PSRAM (128 KiB cap), 16 KiB task stack in
  internal RAM (16 KiB → 12 KiB → 10 KiB fallback, up to 400 ms reclaim wait),
  display command queue 512 commands / 8,192 text bytes in PSRAM,
  8M-instruction hook budget and `pcall` error return to the radio with a
  visible reason. Idle memory = 0.
* Languages: English / 한국어 / Русский / Deutsch / Português compiled in, plus
  `.lua` language packs in `/flash/lang` with a 5x2 flag picker (12 flags incl.
  PT / BR), English fallback for missing keys, UTF-8 safe `..` truncation.
* Wi-Fi screen (`OFF AP STA SAVED SCAN`), 15 s background rescan, saved-SSID
  auto connect in NVS, 6/16 RX buffers + BA window 6 + `TCP_OOSEQ_MAX_PBUFS=4`
  so web pages answer in AP and STA; 8 KB httpd stack.
* Weather (Open-Meteo): current, hourly, 3-day page, cached last answer,
  `http://` retry and on-screen reason (`Wi-Fi off`, `tls/conn`, `http <code>`,
  `bad json`); animation redraws the icon region only.
* Screen transitions and language changes call `ui_invalidate()`: cancel
  animation/toast snapshot, clear clip, fill the whole sprite and flush, then
  the target screen redraws fully — no ghost pixels after a language switch or
  popup exit. Toast backgrounds are captured when the toast is actually drawn
  and re-captured automatically if the screen changed under it.
* Settings: CPU 80/160/240 MHz (default 160; legacy/unset values sanitize to
  160), AGC default AUTO, De-emphasis
  50/75us, FM Soft mute 0-31 dB, ATS up to 99, FM Hi-Cut, round switches,
  6-step first-boot wizard (welcome, language, time zone, Wi-Fi, unit,
  battery).
* About pages: GitHub QR, About (with a small clover + fox-ear mark),
  Licenses, live Status (1 s refresh). Reset reason is logged on boot.
* **No built-in OTA** (no firmware update endpoint or background check).
* Digital text decoders (CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) are not
  part of this build.

Details: `../docs/ui.md`, `../docs/known-issues.md`, `../docs/lua-api.md`.
