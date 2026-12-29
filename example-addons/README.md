# FoxClover Example Add-ons

A small collection of ready-to-run Lua add-ons for FoxClover.

> **Beta.** Add-ons are execution-only Lua apps that run in FoxClover's sandbox: the radio keeps playing in the background while an add-on owns the screen, the script file is capped at 64 KiB, and a failing add-on returns to the radio with a visible reason instead of rebooting. **FoxClover v2.2.1 or newer** is recommended for the full set of live APIs (`mr.read_rsq()`, `mr.get_eibi()`, `mr.get_time()`). API reference: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md).

## Add-ons

| File | Category | `-- @wifi` | Controls (dial) | What it does | Download |
|---|---|---|---|---|---|
| [`fox_weather_dx.lua`](fox_weather_dx.lua) | Weather & Space DX | Yes | Turn: page · Click: refresh · Hold: exit | Animated 3-page display: **NOW** (live clock, animated sky scene, temp, feels-like, humidity, wind, pressure, PM2.5/PM10), **7-DAY** forecast (mini icons, rain %, global min→max range bars) and **SPACE DX** (SFI, Kp, solar wind, NOAA R/S/G scales, Kp history bars). Data: Open-Meteo + NOAA SWPC. Edit `LAT` / `LON` at the top of the file for your city (default: Seoul, Korea). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_weather_dx.lua) |
| [`fox_band_scan.lua`](fox_band_scan.lua) | DX tool | No | Turn: move cursor & listen · Click: re-scan · Hold: exit | Live band scanner. Auto-detects the current band's exact range, sweeps it muted, and draws a live RSSI/SNR bar graph plus the TOP 3 stations (with EiBi names on AM/SW). Requires 2.2.1+. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_band_scan.lua) |
| [`fox_clover_catch.lua`](fox_clover_catch.lua) | Mini-game | No | Turn: move · Click: start / restart · Hold: exit | Four-Leaf Catch — steer the little fox, catch clovers (+10) and DX stars (+30), and dodge static sparks (-1 heart). The radio keeps playing. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_clover_catch.lua) |
| [`fox_breaker.lua`](fox_breaker.lua) | Mini-game | No | Turn: move paddle · Click: launch / restart · Hold: exit | Fox Breaker — classic breakout with a FoxClover neon dark theme and clover brick pattern. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_breaker.lua) |
| [`fox_snake.lua`](fox_snake.lua) | Mini-game | No | Turn: steer 90° · Click: start / restart · Hold: exit | Clover Snake — classic snake tuned for a single rotary dial (left = counter-clockwise, right = clockwise). | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_snake.lua) |
| [`fox_api_test.lua`](fox_api_test.lua) | Developer tool | Yes | Turn: scroll pages · Click: network + seek test · Hold: exit | Lua API self-test suite: runs ~72 live `mr.*` calls (getters, setters with restore, permission checks, drawing, filesystem) and restores the radio state. Destructive or blocking APIs stay `SKIP`. Click adds a live `http_get` and `seek` + restore test. | [raw](https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_api_test.lua) |

Minimum firmware: the weather and band scanner add-ons need 2.2.1+ (live `mr.get_time()`, `mr.read_rsq()`, `mr.get_eibi()`); the mini-games and API test run on 2.2.0+.

## How to install

1. **Download** the `.lua` file you want — from this folder, or the `raw` link in the table above.
2. **Upload it to the radio.** Open the radio's Web UI → **Files** tab → go to `/flash/addons/` → **Upload** the `.lua` file. (The Web UI's **Add-ons** tab uploads straight into `/flash/addons` too.)
3. **Run it on the radio.** On the main radio screen, press the dial to open the menu → **Add-ons**. Every `.lua` in `/flash/addons/` appears automatically in alphabetical order, below **Add-on Settings**.
   - The first time, turn **Unknown sources** on: **Add-ons → Add-on Settings → Unknown sources**. While it is off, third-party `.lua` files are blocked with `Unknown sources is off`. (`Root` is not needed for any of these examples.)
4. **Wi-Fi add-ons.** For `-- @wifi` add-ons (`fox_weather_dx.lua`, `fox_api_test.lua`), connect the radio to Wi-Fi (STA) first — **Menu → Network → Wi-Fi** or Web UI → **System → Wi-Fi**. The add-on brings Wi-Fi up by itself while it runs. For `fox_weather_dx.lua`, edit `LAT` / `LON` near the top of the file for your city (default: Seoul, KR).
5. **Exit.** Long-press the dial at any time to leave an add-on and return to the radio.

## index.json

[`index.json`](index.json) is a machine-readable catalog of these six add-ons (id, file, title, category, `@wifi`, minimum firmware, bytes, SHA-256 and raw URL) for tools and web browsers.
