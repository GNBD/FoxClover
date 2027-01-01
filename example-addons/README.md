# FoxClover Example Add-ons

A small collection of ready-to-run Lua add-ons for FoxClover.

> **Beta.** Add-ons are execution-only Lua apps that run in FoxClover's sandbox: the radio keeps playing in the background while an add-on owns the screen, the script file is capped at 512 KiB in 2.2.10 and later (128 KiB in 2.2.2–2.2.9, 64 KiB in 2.2.1), and a failing add-on returns to the radio with a visible reason instead of rebooting. **FoxClover v2.2.2 or newer** is recommended for the full set of live APIs (`mr.read_rsq()`, `mr.get_eibi()`, `mr.get_time()`). API reference: [`v2/docs/lua-api.en.md`](../v2/docs/lua-api.en.md) ([한국어](../v2/docs/lua-api.md)).
>
> **Writing your own add-on?** Read the [Add-on Development Guide — rules & real pitfalls](GUIDE.md) ([한국어](GUIDE.ko.md)): the 512-command display queue limit (192 in 2.2.1), the 3 font sizes and `mr.text(..., bg)`, `mr.http_get()` caps, `mr.set_band()`/`mr.set_mode()` errors, RSQ timing and mute restore, memory limits, and hardware boundaries.

## Add-ons (10)

### Utilities & Tools

| File | Min FW | `-- @wifi` | Controls (dial) | What it does | Download |
|---|---|---|---|---|---|
| [`fox_weather_dx.lua`](fox_weather_dx.lua) | 2.2.1 | Yes | Turn: page · Click: refresh · Hold: exit | Animated 3-page display: **NOW** (live clock, animated sky scene, temp, feels-like, humidity, wind, pressure, PM2.5/PM10), **7-DAY** forecast (mini icons, rain %, global min→max range bars) and **SPACE DX** (SFI, Kp, solar wind, NOAA R/S/G scales, Kp history bars). Data: Open-Meteo + NOAA SWPC. Edit `LAT` / `LON` at the top of the file for your city (default: Seoul, Korea). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_weather_dx.lua) |
| [`fox_console.lua`](fox_console.lua) | 2.2.1 | No | Turn: move / adjust · Click: open / edit / confirm · Hold: exit | Fox Console — a 6-screen radio dashboard: **TUNER** (frequency, band, mode, seek up/down), **AUDIO** (volume, mute, stereo, AGC), **SIGNAL** (live RSSI/SNR bars with peak markers), **PRESETS** (recall or save), **SYSTEM** (battery, band, mode, volume, brightness, theme) and **ABOUT**. Safe `pcall` band cycling, string mode names, live `mr.read_rsq()` and clock from `mr.get_time()`. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_console.lua) |
| [`fox_morse.lua`](fox_morse.lua) | 2.2.0 | No | Turn Left: dot · Turn Right: dash · Click: commit / space · Hold: exit | Morse (CW) Paddle Translator — the dial acts as a paddle: left is a dot (`.`), right is a dash (`-`), click commits the letter (or inserts a space when the buffer is empty). The current letter auto-commits after a 1.25 s pause with a progress bar. Shows the dots/dashes, the decoded character, live binary-tree next-letter hints, and the decoded text; covers ITU A–Z, 0–9, common punctuation and SOS. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_morse.lua) |
| [`fox_spectrum.lua`](fox_spectrum.lua) | 2.2.1 | No | Turn: page (LIVE ↔ RF ↔ METER) · Click: reset peaks / cycle span · Hold: exit | Spectrum & VU Suite — 3 pages: **LIVE** (16-segment LED VU bars for RSSI/SNR, scrolling trace and heat strip; audio on), **RF** (± span RF spectrum sweep with peak-hold bars and an SDR scan-bar waterfall; muted while sweeping) and **METER** (dual analog-style needle gauges). Built on RF RSSI/SNR readings, not audio FFT. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_spectrum.lua) |
| [`fox_loop_scan.lua`](fox_loop_scan.lua) | 2.2.1 | No | Turn: cursor across peaks (looping) / ± step (tuned) · Click: stop & tune / resume loop · Hold: exit | Infinite Loop Band Scanner v2 — sweeps every channel on FM in exact 0.1 MHz steps (87.5 → 108.0 MHz, 206 channels) and groups them into 41 crisp peak bars while keeping each bar's strongest exact 0.1 MHz frequency. Big frequency readout, EiBi names on AM/SW. Click stops on the selected exact channel with audio; while stopped, Turn fine-tunes live in ±0.1 MHz steps (5/9 kHz on SW/AM). Restores frequency and mute on exit. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_loop_scan.lua) |
| [`fox_band_scan.lua`](fox_band_scan.lua) | 2.2.1 | No | Turn: move cursor & listen · Click: re-scan · Hold: exit | Live Band Scanner — auto-detects the current band's exact range, sweeps it muted, and draws a live RSSI/SNR bar graph plus the TOP 3 stations (with EiBi names on AM/SW). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_band_scan.lua) |

### Games

| File | Min FW | `-- @wifi` | Controls (dial) | What it does | Download |
|---|---|---|---|---|---|
| [`fox_clover_catch.lua`](fox_clover_catch.lua) | 2.2.0 | No | Turn: move · Click: start / restart · Hold: exit | Four-Leaf Catch — steer the little fox, catch clovers (+10) and DX stars (+30), and dodge static sparks (-1 heart). The radio keeps playing. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_clover_catch.lua) |
| [`fox_breaker.lua`](fox_breaker.lua) | 2.2.0 | No | Turn: move paddle · Click: launch / restart · Hold: exit | Fox Breaker — classic breakout with a FoxClover neon dark theme and clover brick pattern. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_breaker.lua) |
| [`fox_snake.lua`](fox_snake.lua) | 2.2.0 | No | Turn: steer 90° · Click: start / restart · Hold: exit | Clover Snake — classic snake tuned for a single rotary dial (left = counter-clockwise, right = clockwise). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_snake.lua) |

### Diagnostics & Developer Tools

| File | Min FW | `-- @wifi` | Controls (dial) | What it does | Download |
|---|---|---|---|---|---|
| [`fox_api_test.lua`](fox_api_test.lua) | 2.2.0 | Yes | Turn: scroll pages · Click: network + seek test · Hold: exit | Full API Test — Lua API self-test suite: runs ~72 live `mr.*` calls (getters, setters with restore, permission checks, drawing, filesystem) and restores the radio state. Destructive or blocking APIs stay `SKIP`. Click adds a live `http_get` and `seek` + restore test. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_api_test.lua) |

Minimum firmware: the weather, console, spectrum, loop scanner and band scanner add-ons need 2.2.1+ (live `mr.get_time()`, `mr.read_rsq()`, `mr.get_eibi()`); Morse, the mini-games and the API test run on 2.2.0+.

## How to install

1. **Download** the `.lua` file you want — from this folder, or the `raw` link in the tables above.
2. **Upload it to the radio.** Open the radio's Web UI → **Files** tab → go to `/flash/addons/` → **Upload** the `.lua` file. (The Web UI's **Add-ons** tab uploads straight into `/flash/addons` too.)
3. **Run it on the radio.** On the main radio screen, press the dial to open the menu → **Add-ons**. Every `.lua` in `/flash/addons/` appears automatically in alphabetical order, below **Add-on Settings**.
   - The first time, turn **Unknown sources** on: **Add-ons → Add-on Settings → Unknown sources**. While it is off, third-party `.lua` files are blocked with `Unknown sources is off`. (`Root` is not needed for any of these examples.)
4. **Wi-Fi add-ons.** For `-- @wifi` add-ons (`fox_weather_dx.lua`, `fox_api_test.lua`), connect the radio to Wi-Fi (STA) first — **Menu → Network → Wi-Fi** or Web UI → **System → Wi-Fi**. The add-on brings Wi-Fi up by itself while it runs. For `fox_weather_dx.lua`, edit `LAT` / `LON` near the top of the file for your city (default: Seoul, KR).
5. **Exit.** Long-press the dial at any time to leave an add-on and return to the radio.

## index.json

[`index.json`](index.json) is a machine-readable catalog of all ten add-ons (id, file, title, category, `@wifi`, minimum firmware, bytes, SHA-256 and raw URL) for tools and web browsers.
