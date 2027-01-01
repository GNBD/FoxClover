# FoxClover Language Pack Guide (v2.2.2)

[한국어](GUIDE.ko.md) · English

FoxClover 2.2.2 ships **five built-in languages** — English (`en`), 한국어 (`ko`),
Русский (`ru`), Deutsch (`de`) and Português (`pt`) — and can load additional
data-only Lua packs from **`/flash/lang/<code>.lua`**. This folder holds the
canonical key template ([`ko.lua`](ko.lua)) and the rules below.

## 1. Pack format

A language pack is a plain Lua file that returns one table. Keys are the English
source strings used by the firmware; values are the translated strings.

```lua
-- @lang xx
-- @name My Language
-- @flag US
return {
  ["Settings"] = "My Settings",
  ["Radio"] = "My Radio",
}
```

| Header | Meaning |
|---|---|
| `-- @lang xx` | Language code stored in NVS and used for `/flash/lang/xx.lua` (letters/digits/`_`/`-`, up to 7 chars, lowercased). If omitted, the file name is used. |
| `-- @name My Language` | Name shown under the flag in Settings ▸ System ▸ Language. |
| `-- @flag XX` | 24×16 flag code shown in the picker. |

- Default is **English** when a key is missing or the pack fails to load.
- Built-in codes `en`, `ko`, `ru`, `de`, `pt` cannot be replaced by installing a
  pack with the same code (the File ▸ Language pack action rejects them).
- The loader also accepts the alias header `-- @lang xx` only in the top comment
  block; malformed Lua or a missing/empty table falls back to English with a
  `Language pack failed` toast.

## 2. Installing a pack

1. Upload `xx.lua` to `/flash` (Web UI **Files** tab, `/api/files/upload`, or the
   USB-Serial console `mrput`).
2. On the device open **Settings ▸ Files** (or Files tile), select `xx.lua`, and
   choose **Language pack**. It is copied to `/flash/lang/<code>.lua`.
3. Open **Settings ▸ System ▸ Language**. The 5×2 flag grid shows the five
   built-in packs on the first row and up to five `/flash/lang` packs on the
   second row. Pick one — it applies immediately and is saved in NVS.

You can also place a pack directly at `/flash/lang/<code>.lua`; opening the
Language screen rescans the folder.

## 3. Limits

| Item | Limit |
|---|---|
| Strings per pack (`MAX_STR`) | 256 |
| Key length (`KEY_LEN`) | 64 bytes (stay under 64 incl. terminator → max 63 bytes) |
| Value length (`VAL_LEN`) | 96 bytes (stay under 96 incl. terminator → max 95 bytes) |

- Keys and values are UTF-8. Duplicate keys keep the first value.
- The string table is allocated in PSRAM (no internal RAM cost).
- Keys longer than 63 bytes or values longer than 95 bytes are silently
  truncated by `snprintf` — keep them short.
- `ko.lua` in this folder lists every key used by FoxClover v2.2.3 (215 strings).
  Copy it as a starting point; after a firmware update, compare against the new
  `lang.c` built-in table for new or changed keys.

## 4. Flag codes

Supported 24×16 pixel-art flags (`ui_flags.h`):

`KR` `GB` `US` `JP` `CN` `DE` `FR` `IT` `ES` `RU` `PT` `BR`

An unknown code shows a grey placeholder icon with a cross (the pack still works).

## 5. Character sets and fonts

The firmware draws text with 4bpp anti-aliased Latin glyphs plus fixed-cell wide
glyph tables:

| Script | Coverage | Notes |
|---|---|---|
| ASCII + **Latin-1** (`U+00A0..U+00FF`) | Full | German `ä ö ü ß`, Portuguese `ã ç é ê í ó õ ú`, French, Spanish, Italian, etc. all work with zero extra font data. |
| Cyrillic (`U+0410..U+044F`, etc.) | Built-in `cyrfont16` | Russian works; wide cells are fixed square width, so long Russian lines may look wider than Latin. |
| Korean (Hangul `U+AC00..U+D7A3`) | Built-in 16×16 `krfont` (NanumGothic, OFL) | 1-bit bitmap, thinner than the AA Latin font. |
| Japanese kana / kanji, Chinese hanzi | **Not built in** | These characters render as hollow boxes. Use romanization or another language. |

Non-Latin-1 European characters outside these tables (e.g. Greek, Polish `ł`,
Turkish `ğ` is Latin-1? `ğ` is `U+011F` — not Latin-1) are not available in the
AA font and show as hollow boxes.

## 6. Testing checklist

- Language screen shows the new flag and name on row 2 (up to 5 external packs).
- Selecting it applies immediately; the top bar, Settings grid and About show
  translated text where keys exist, English elsewhere.
- Longest translated rows fit: menus use `fit_text()` with `..` truncation, so
  overflow is clipped rather than broken — prefer short labels.
- Re-open **Language** after uploading a new pack; rescans happen on every open.
- Check the serial log: `language <code> (N strings)` on success,
  `language pack <code> missing/invalid -> en` on failure.

## Reference

- API and add-on documentation: [`v2/docs/lua-api.en.md`](../v2/docs/lua-api.en.md) (한국어: [`v2/docs/lua-api.md`](../v2/docs/lua-api.md))
- Source of built-in tables: `v2/main/lang.c` (`KR[]`, `RU[]`, `DE[]`, `PT[]`)
- Built-in pack names and flags: `scan_packs()` in `v2/main/lang.c`
- Flag renderer: `v2/main/ui/ui_flags.h`, `v2/main/ui/ui_lang.c`
