# Third-Party Notices

This project includes or references the following third-party software, fonts, data and services.

## ESP32-SI4732 Radio (display driver basis)
- Author: Max Arnold
- License: MIT
- Source: https://github.com/esp32-si4732/ats-mini
- Full text: `MIT.txt`

## LovyanGFX
- License: MIT / Apache-2.0 (see upstream)
- Full text: `lovyan_gfx.txt`

## ESP-IDF
- License: Apache License 2.0
- Full text: `Apache-2.0.txt`

## LittleFS (joltwallet)
- License: MIT (see upstream)
- Full text: `littlefs.txt`

## Lua
- Copyright: Lua.org, PUC-Rio
- License: MIT
- Full text: `MIT.txt`

## PU2CLR SI4735 (SSB patch reference)
- Author: Ricardo Lima Caratti
- License: MIT
- Note: SSB patch data may originate from Silicon Labs AN332; verify before redistribution.

## DejaVu Fonts
- License: DejaVu Fonts License (Bitstream Vera based)
- See: `../components/lovyan_gfx/src/lgfx/Fonts/GFXFF/license.txt`

## SSB Patch Data
- Origin: Silicon Labs (AN332)
- License: verify separately before redistribution

## Lucide Icons (ISC)

24x24 menu and Decode tile icons in `v2/main/ui/ui_icons.h` and `v2/main/ui/ui_dx_icons.h` are rasterized from [Lucide](https://lucide.dev). See `licenses/lucide-ISC.txt`.

## minimp3 (CC0-1.0)

MP3 decoder in `v2/components/minimp3` (https://github.com/lieff/minimp3). See `licenses/minimp3.txt`.

## Fonts

### Galmuri9 / Galmuri (SIL OFL 1.1)
- Author: Lee Minseo
- License: SIL Open Font License 1.1
- Used for: 10×10 tiny Hangul bitmap font `kr10.bin` embedded from `v2/components/display/fonts/kr10.bin`
- Full text: `v2/components/display/fonts/OFL-Galmuri.txt`

### Noto Sans CJK (SIL OFL 1.1)
- License: SIL Open Font License 1.1
- Used for: 16×16 Japanese / Chinese bitmap font `cjk16.bin` embedded from `v2/components/display/fonts/cjk16.bin`
- Full text: `v2/components/display/fonts/OFL-NotoCJK.txt`

### Liberation Sans (SIL OFL 1.1)
- License: SIL Open Font License 1.1
- Used for: 4bpp anti-aliased Latin bitmap fonts in `v2/components/display/aafont_data.h`
- Full text: `v2/components/display/fonts/OFL-Liberation.txt`

### NanumGothic (SIL OFL 1.1)
- Copyright: NHN Corporation
- License: SIL Open Font License 1.1
- Used for: 16×16 Hangul bitmap font `kr16.bin` embedded from `v2/components/display/fonts/kr16.bin`
- Full text: `v2/components/display/fonts/OFL.txt`

## Data & Web Services

### Open-Meteo
- License: CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)
- Source: https://open-meteo.com
- Used for: Weather forecast, air quality and place-name search (Weather pages and the built-in weather add-on)

### NOAA SWPC
- Source: https://www.swpc.noaa.gov
- License: Space Weather data, public domain
- Used for: SFI, Kp, solar wind and the NOAA R / S / G scales (Where? page and the built-in weather add-on; `services.swpc.noaa.gov`)

### EiBi
- Source: http://www.eibispace.de/dx/eibi.txt
- Used for: Shortwave broadcast schedule (station names, frequencies, times, transmitter sites)

### ESP Web Tools
- License: Apache-2.0
- Source: https://github.com/esphome/esp-web-tools
- Full text: `Apache-2.0.txt`
- Used for: Browser-based USB installer on the documentation site (`docs/vendor/esp-web-tools/`)

### Google Blockly
- License: Apache-2.0
- Source: https://github.com/google/blockly
- Full text: `Apache-2.0.txt`
- Used for: Block-based visual editor of the Add-on Studio on the documentation site (`docs/studio/`, Blockly 11.2.2 loaded from the unpkg CDN at runtime)
