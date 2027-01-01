/* FoxClover Add-on Studio (BETA · WIP)
   Standalone Blockly -> FoxClover Lua (.lua) visual builder.
   Target runtime: FoxClover v2.2.11+ (v2.2.12+ blocks: -- @hold, Web, Audio I2S)
   • Lua 5.4.7 • LUA_32BITS=1 • 320x170 RGB565. */
(function () {
  'use strict';

  const W = 320, H = 170;
  const BLOCKLY_VER = '11.2.2';
  const CDN = 'https://unpkg.com/blockly@' + BLOCKLY_VER + '/';
  const STORE_LANG = 'foxclover-lang';

  const I18N = window.FOXCLOVER_I18N || { ko: { pageTitle: '', ui: {}, blocks: {}, categories: {} }, en: { pageTitle: '', ui: {}, blocks: {}, categories: {} } };

  /* ---------- Clover theme colours (RGB565, see v2/main/ui/ui_core.c) ---------- */
  const COLORS = {
    COLOR_BG: 0x08A3, COLOR_CARD: 0x1106, COLOR_CHIP: 0x1947,
    COLOR_TEXT: 0xE77E, COLOR_TEXT2: 0x8CD6, COLOR_TEXT3: 0x29EA,
    COLOR_ACCENT: 0x664E, COLOR_LINE: 0x29EA, COLOR_TRACK: 0x2188,
    COLOR_GREEN: 0x664E, COLOR_ORANGE: 0xED89, COLOR_RED: 0xE34D,
    COLOR_WHITE: 0xFFFF, COLOR_BLACK: 0x0000
  };
  const PALETTE = {
    bg: 0x08A3, panel: 0x1106, cell: 0x1947, hl: 0x1988, hsel: 0x19C6,
    line: 0x29EA, track: 0x2188, fg: 0xE77E, muted: 0x8CD6,
    accent: 0x664E, accent_hi: 0x8F13, gold: 0xEE2D, ok: 0x664E,
    warn: 0xED89, red: 0xE34D, blue: 0x7D9C, alt: 0xBD7E, on_accent: 0x08A3
  };
  const COLOR_KEYS = ['COLOR_BG', 'COLOR_CARD', 'COLOR_CHIP', 'COLOR_TEXT', 'COLOR_TEXT2', 'COLOR_TEXT3', 'COLOR_LINE', 'COLOR_TRACK', 'COLOR_ACCENT', 'COLOR_GREEN', 'COLOR_ORANGE', 'COLOR_RED', 'COLOR_WHITE', 'COLOR_BLACK'];
  const COLOR_LABELS = { COLOR_BG: 'BG', COLOR_CARD: 'CARD', COLOR_CHIP: 'CHIP', COLOR_TEXT: 'TEXT', COLOR_TEXT2: 'TEXT2', COLOR_TEXT3: 'TEXT3', COLOR_LINE: 'LINE', COLOR_TRACK: 'TRACK', COLOR_ACCENT: 'ACCENT', COLOR_GREEN: 'GREEN', COLOR_ORANGE: 'ORANGE', COLOR_RED: 'RED', COLOR_WHITE: 'WHITE', COLOR_BLACK: 'BLACK' };
  const PALETTE_KEYS = ['bg', 'panel', 'cell', 'hl', 'hsel', 'line', 'track', 'fg', 'muted', 'accent', 'accent_hi', 'gold', 'ok', 'warn', 'red', 'blue', 'alt', 'on_accent'];

  /* block category colours */
  const C_EVENTS = '#E8B04C';
  const C_DISPLAY = '#4C8DE0';
  const C_RADIO = '#5DBE6E';
  const C_NET = '#B49BE8';
  const C_WEB = '#2EC4B6';
  const C_AUDIO = '#E865A8';
  const C_STORE = '#E8825A';

  const HAT_KEY = { fc_on_start: 'start', fc_on_draw: 'draw', fc_on_knob: 'knob', fc_on_click: 'click', fc_on_long: 'long' };
  const WIFI_BLOCKS = { fc_http_get: 1, fc_http_post: 1, fc_web_html: 1, fc_web_json: 1, fc_web_url: 1 };
  const V2212_BLOCKS = { fc_web_html: 1, fc_web_json: 1, fc_web_url: 1, fc_audio_play: 1, fc_audio_stop: 1, fc_audio_vol: 1, fc_audio_state: 1 };
  const SIM_WEB_URL = 'http://192.168.4.1/addon';

  const HTTP_SIM_BODY = '{"site":"FoxClover","sim":true}';

  /* ---------- global state ---------- */
  let ws = null;
  let lang = 'ko';
  let localeMsgs = { ko: {}, en: {} };
  let currentTemplate = 'hello';
  let codeText = '';
  let studioTheme = null;
  let updateTimer = null;
  let suppressChanges = false;
  let quietUntil = 0;
  let simStore = new Map();
  let runtime = null;
  let runTimer = null;
  let lastToast = '', lastToastAt = 0, toastTimer = null;

  const $ = (id) => document.getElementById(id);
  const M = (key) => (Blockly.Msg && Blockly.Msg[key] !== undefined ? Blockly.Msg[key] : key);

  /* =====================================================================
     Canvas (2x backing store, coordinates stay 320x170)
     ===================================================================== */
  let c2d = null;
  function initScreen() {
    const cv = $('screen');
    c2d = cv.getContext('2d');
    c2d.setTransform(2, 0, 0, 2, 0, 0);
    c2d.imageSmoothingEnabled = false;
    c2d.textBaseline = 'top';
    clearCanvasBg();
  }
  function css565(v) {
    v = (v | 0) & 0xFFFF;
    const r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    return 'rgb(' + Math.round(r * 255 / 31) + ',' + Math.round(g * 255 / 63) + ',' + Math.round(b * 255 / 31) + ')';
  }
  function clearCanvasBg() {
    if (!c2d) return;
    c2d.fillStyle = css565(COLORS.COLOR_BG);
    c2d.fillRect(0, 0, W, H);
  }
  function rrPath(g, x, y, w, h, r) {
    if (!(r > 0)) { g.beginPath(); g.rect(x, y, w, h); return; }
    r = Math.min(r, w / 2, h / 2);
    g.beginPath();
    g.moveTo(x + r, y);
    g.arcTo(x + w, y, x + w, y + h, r);
    g.arcTo(x + w, y + h, x, y + h, r);
    g.arcTo(x, y + h, x, y, r);
    g.arcTo(x, y, x + w, y, r);
    g.closePath();
  }
  const screen = {
    clear(col) {
      c2d.fillStyle = css565(col == null ? COLORS.COLOR_BG : col);
      c2d.fillRect(0, 0, W, H);
    },
    rect(x, y, w, h, col, r) {
      if (!(w > 0) || !(h > 0)) return;
      rrPath(c2d, x, y, w, h, r || 0);
      c2d.fillStyle = css565(col);
      c2d.fill();
    },
    line(x1, y1, x2, y2, col) {
      c2d.strokeStyle = css565(col);
      c2d.lineWidth = 1;
      c2d.beginPath();
      c2d.moveTo(x1 + 0.5, y1 + 0.5);
      c2d.lineTo(x2 + 0.5, y2 + 0.5);
      c2d.stroke();
    },
    circle(cx, cy, r, col) {
      if (!(r > 0)) return;
      c2d.beginPath();
      c2d.arc(cx, cy, r, 0, Math.PI * 2);
      c2d.fillStyle = css565(col);
      c2d.fill();
    },
    text(x, y, s, col, size, bg) {
      s = s == null ? '' : String(s);
      let px, lh, weight, family;
      if (size <= 8) { px = 10; lh = 10; weight = 600; family = 'ui-monospace,"Liberation Mono",monospace'; }
      else if (size >= 26) { px = 30; lh = 32; weight = 800; family = '"Noto Sans KR","Pretendard","Segoe UI",system-ui,sans-serif'; }
      else { px = 15; lh = 16; weight = 700; family = '"Noto Sans KR","Pretendard","Segoe UI",system-ui,sans-serif'; }
      c2d.font = weight + ' ' + px + 'px ' + family;
      const wpx = Math.ceil(c2d.measureText(s).width);
      c2d.fillStyle = css565(bg == null ? COLORS.COLOR_BG : bg);
      c2d.fillRect(x, y, wpx + 1, lh);
      c2d.fillStyle = css565(col == null ? COLORS.COLOR_TEXT : col);
      c2d.fillText(s, x, y);
    }
  };

  /* =====================================================================
     Block definitions — messages are read at block-creation time so a
     locale switch simply reloads the workspace with the new language.
     ===================================================================== */
  function colorOptions(defKey) {
    const keys = COLOR_KEYS.slice();
    const i = keys.indexOf(defKey);
    if (i > 0) { keys.splice(i, 1); keys.unshift(defKey); }
    return keys.map((k) => [COLOR_LABELS[k], k]);
  }
  function bgOptions() {
    const out = [[M('FC_AUTO_BG'), '']];
    COLOR_KEYS.forEach((k) => out.push([COLOR_LABELS[k], k]));
    return out;
  }
  function sizeOptions() {
    return [[M('FC_SIZE_SMALL'), '15'], [M('FC_SIZE_TINY'), '8'], [M('FC_SIZE_LARGE'), '26']];
  }
  function paletteOptions() {
    return PALETTE_KEYS.map((k) => [k, k]);
  }

  function jb(type, makeJson) {
    Blockly.Blocks[type] = { init: function () { this.jsonInit(makeJson()); } };
  }

  function defineFoxBlocks() {
    /* ----- Events (amber) ----- */
    jb('fc_on_start', () => ({
      message0: '▶ ' + M('FC_ON_START'),
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'DO' }],
      colour: C_EVENTS, hat: 'cap', tooltip: 'Runs once when the add-on starts.'
    }));
    jb('fc_on_draw', () => ({
      message0: '◉ ' + M('FC_ON_DRAW'),
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'DO' }],
      colour: C_EVENTS, hat: 'cap', tooltip: 'Runs every frame (~30 fps).'
    }));
    jb('fc_on_knob', () => ({
      message0: '◀▶ ' + M('FC_ON_KNOB'),
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'DO' }],
      colour: C_EVENTS, hat: 'cap', tooltip: 'Knob left = -1, right = +1 (read with the dir block).'
    }));
    jb('fc_on_click', () => ({
      message0: '● ' + M('FC_ON_CLICK'),
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'DO' }],
      colour: C_EVENTS, hat: 'cap', tooltip: 'Runs when the button is clicked.'
    }));
    jb('fc_on_long', () => ({
      message0: '⏱ ' + M('FC_ON_LONG'),
      message1: '%1',
      args1: [{ type: 'input_statement', name: 'DO' }],
      colour: C_EVENTS, hat: 'cap', tooltip: M('FC_ON_LONG_TIP')
    }));
    jb('fc_knob_dir', () => ({
      message0: M('FC_KNOB_DIR'),
      output: 'Number', colour: C_EVENTS
    }));
    jb('fc_exit', () => ({
      message0: '⏏ ' + M('FC_EXIT'),
      previousStatement: null, nextStatement: null, colour: C_EVENTS,
      tooltip: M('FC_EXIT_TIP')
    }));

    /* ----- Display (blue) ----- */
    jb('fc_clear', () => ({
      message0: M('FC_CLEAR') + ' %1',
      args0: [{ type: 'field_dropdown', name: 'COLOR', options: colorOptions('COLOR_BG') }],
      previousStatement: null, nextStatement: null, colour: C_DISPLAY
    }));
    jb('fc_text', () => ({
      message0: M('FC_TEXT') + ' %1 ' + M('FC_AT_X') + ' %2 ' + M('FC_AT_Y') + ' %3',
      args0: [
        { type: 'input_value', name: 'TEXT' },
        { type: 'input_value', name: 'X' },
        { type: 'input_value', name: 'Y' }
      ],
      message1: M('FC_COLOR') + ' %1 ' + M('FC_SIZE') + ' %2 ' + M('FC_BG') + ' %3',
      args1: [
        { type: 'field_dropdown', name: 'COLOR', options: colorOptions('COLOR_TEXT') },
        { type: 'field_dropdown', name: 'SIZE', options: sizeOptions() },
        { type: 'field_dropdown', name: 'BG', options: bgOptions() }
      ],
      previousStatement: null, nextStatement: null, colour: C_DISPLAY,
      tooltip: 'mr.text(x, y, s, color, size[, bg])'
    }));
    jb('fc_rect', () => ({
      message0: M('FC_RECT') + ' x %1 y %2 ' + M('FC_W') + ' %3 ' + M('FC_H') + ' %4',
      args0: [
        { type: 'input_value', name: 'X' },
        { type: 'input_value', name: 'Y' },
        { type: 'input_value', name: 'W' },
        { type: 'input_value', name: 'H' }
      ],
      message1: M('FC_COLOR') + ' %1 ' + M('FC_RADIUS') + ' %2',
      args1: [
        { type: 'field_dropdown', name: 'COLOR', options: colorOptions('COLOR_ACCENT') },
        { type: 'input_value', name: 'R' }
      ],
      previousStatement: null, nextStatement: null, colour: C_DISPLAY,
      tooltip: 'mr.rect(x, y, w, h, color[, radius])'
    }));
    jb('fc_line', () => ({
      message0: M('FC_LINE') + ' (%1, %2) → (%3, %4)',
      args0: [
        { type: 'input_value', name: 'X1' },
        { type: 'input_value', name: 'Y1' },
        { type: 'input_value', name: 'X2' },
        { type: 'input_value', name: 'Y2' }
      ],
      message1: M('FC_COLOR') + ' %1',
      args1: [{ type: 'field_dropdown', name: 'COLOR', options: colorOptions('COLOR_TEXT') }],
      previousStatement: null, nextStatement: null, colour: C_DISPLAY,
      tooltip: 'mr.line(x1, y1, x2, y2, color)'
    }));
    jb('fc_fill_circle', () => ({
      message0: M('FC_FILL_CIRCLE') + ' (%1, %2) ' + M('FC_R') + ' %3',
      args0: [
        { type: 'input_value', name: 'X' },
        { type: 'input_value', name: 'Y' },
        { type: 'input_value', name: 'R' }
      ],
      message1: M('FC_COLOR') + ' %1',
      args1: [{ type: 'field_dropdown', name: 'COLOR', options: colorOptions('COLOR_ACCENT') }],
      previousStatement: null, nextStatement: null, colour: C_DISPLAY,
      tooltip: 'mr.fill_circle(cx, cy, r, color)'
    }));
    jb('fc_rgb', () => ({
      message0: 'rgb( %1 , %2 , %3 )',
      args0: [
        { type: 'input_value', name: 'R' },
        { type: 'input_value', name: 'G' },
        { type: 'input_value', name: 'B' }
      ],
      output: 'Number', colour: C_DISPLAY,
      tooltip: 'mr.rgb(r, g, b) → RGB565 colour value'
    }));
    jb('fc_palette', () => ({
      message0: M('FC_PALETTE') + ' %1',
      args0: [{ type: 'field_dropdown', name: 'KEY', options: paletteOptions() }],
      output: 'Number', colour: C_DISPLAY,
      tooltip: 'mr.get_palette().<key> — current theme colour'
    }));

    /* ----- Radio (clover green) ----- */
    jb('fc_get_freq', () => ({ message0: M('FC_GET_FREQ'), output: 'Number', colour: C_RADIO, tooltip: 'mr.get_freq() → Hz' }));
    jb('fc_set_freq', () => ({
      message0: M('FC_SET_FREQ') + ' %1',
      args0: [{ type: 'input_value', name: 'HZ' }],
      previousStatement: null, nextStatement: null, colour: C_RADIO,
      tooltip: 'mr.set_freq(hz)'
    }));
    jb('fc_get_rssi', () => ({ message0: M('FC_GET_RSSI'), output: 'Number', colour: C_RADIO, tooltip: 'mr.get_rssi()' }));
    jb('fc_get_snr', () => ({ message0: M('FC_GET_SNR'), output: 'Number', colour: C_RADIO, tooltip: 'mr.get_snr()' }));
    jb('fc_get_eibi', () => ({ message0: M('FC_GET_EIBI'), output: 'String', colour: C_RADIO, tooltip: 'mr.get_eibi() station name' }));

    /* ----- Net & JSON (lavender) ----- */
    jb('fc_http_get', () => ({
      message0: M('FC_HTTP_GET') + ' %1',
      args0: [{ type: 'input_value', name: 'URL' }],
      output: 'String', colour: C_NET,
      tooltip: 'mr.http_get(url) → response body (adds -- @wifi)'
    }));
    jb('fc_http_post', () => ({
      message0: M('FC_HTTP_POST') + ' %1 ' + M('FC_BODY') + ' %2',
      args0: [
        { type: 'input_value', name: 'URL' },
        { type: 'input_value', name: 'BODY' }
      ],
      output: 'String', colour: C_NET,
      tooltip: 'mr.http_post(url, body) → response body (adds -- @wifi)'
    }));
    jb('fc_json_decode', () => ({
      message0: M('FC_JSON_DECODE') + ' %1',
      args0: [{ type: 'input_value', name: 'TEXT' }],
      output: null, colour: C_NET, tooltip: 'mr.json_decode(str) → table or nil'
    }));
    jb('fc_json_field', () => ({
      message0: M('FC_JSON_FIELD') + ' %1 ' + M('FC_OF') + ' %2',
      args0: [
        { type: 'input_value', name: 'KEY' },
        { type: 'input_value', name: 'TABLE' }
      ],
      output: null, colour: C_NET, tooltip: 'field lookup on a decoded JSON table'
    }));
    jb('fc_to_text', () => ({
      message0: M('FC_TO_TEXT') + ' %1',
      args0: [{ type: 'input_value', name: 'VALUE' }],
      output: 'String', colour: C_NET, tooltip: 'tostring(value)'
    }));

    /* ----- Web page (cyan/teal, v2.2.12, adds -- @wifi) ----- */
    jb('fc_web_html', () => ({
      message0: M('FC_WEB_HTML') + '( %1 )',
      args0: [{ type: 'input_value', name: 'HTML' }],
      previousStatement: null, nextStatement: null, colour: C_WEB,
      tooltip: M('FC_WEB_HTML_TIP')
    }));
    jb('fc_web_json', () => ({
      message0: M('FC_WEB_JSON') + '( %1 )',
      args0: [{ type: 'input_value', name: 'VAL' }],
      previousStatement: null, nextStatement: null, colour: C_WEB,
      tooltip: M('FC_WEB_JSON_TIP')
    }));
    jb('fc_web_url', () => ({
      message0: M('FC_WEB_URL'),
      output: 'String', colour: C_WEB, tooltip: M('FC_WEB_URL_TIP')
    }));

    /* ----- Audio (I2S, rose/magenta, v2.2.12, EXPERIMENTAL · UNVERIFIED) ----- */
    jb('fc_audio_play', () => ({
      message0: '⚠ ' + M('FC_AUDIO_PLAY') + '( %1 )',
      args0: [{ type: 'input_value', name: 'URL' }],
      previousStatement: null, nextStatement: null, colour: C_AUDIO,
      tooltip: M('FC_AUDIO_PLAY_TIP')
    }));
    jb('fc_audio_stop', () => ({
      message0: '⚠ ' + M('FC_AUDIO_STOP') + '()',
      previousStatement: null, nextStatement: null, colour: C_AUDIO,
      tooltip: M('FC_AUDIO_STOP_TIP')
    }));
    jb('fc_audio_vol', () => ({
      message0: '⚠ ' + M('FC_AUDIO_VOL') + '( %1 )',
      args0: [{ type: 'input_value', name: 'PCT' }],
      previousStatement: null, nextStatement: null, colour: C_AUDIO,
      tooltip: M('FC_AUDIO_VOL_TIP')
    }));
    jb('fc_audio_state', () => ({
      message0: '⚠ ' + M('FC_AUDIO_STATE'),
      output: 'String', colour: C_AUDIO, tooltip: M('FC_AUDIO_STATE_TIP')
    }));

    /* ----- Store (coral) ----- */
    jb('fc_store_get', () => ({
      message0: M('FC_STORE_GET') + ' %1 ' + M('FC_DEFAULT') + ' %2',
      args0: [
        { type: 'input_value', name: 'KEY' },
        { type: 'input_value', name: 'DEFAULT' }
      ],
      output: null, colour: C_STORE,
      tooltip: 'mr.store_get(key, default) — per-add-on store, no Root needed'
    }));
    jb('fc_store_set', () => ({
      message0: M('FC_STORE_SET') + ' %1 = %2',
      args0: [
        { type: 'input_value', name: 'KEY' },
        { type: 'input_value', name: 'VALUE' }
      ],
      previousStatement: null, nextStatement: null, colour: C_STORE,
      tooltip: 'mr.store_set(key, value)'
    }));

    installGenerators();
  }

  /* =====================================================================
     Lua code generation
     ===================================================================== */
  const ORD_NONE = 99, ORD_ATOMIC = 0, ORD_HIGH = 1;

  function installGenerators() {
    const L = Blockly.Lua.forBlock;
    const gv = (b, g, name, fb) => g.valueToCode(b, name, ORD_NONE) || fb;

    L.fc_on_start = () => null;
    L.fc_on_draw = () => null;
    L.fc_on_knob = () => null;
    L.fc_on_click = () => null;
    L.fc_on_long = () => null;

    L.fc_knob_dir = () => ['dir', ORD_ATOMIC];
    L.fc_exit = () => 'mr.exit()\n';

    L.fc_clear = (b) => 'mr.clear(mr.' + b.getFieldValue('COLOR') + ')\n';
    L.fc_text = (b, g) => {
      const args = [
        gv(b, g, 'X', '0'), gv(b, g, 'Y', '0'), gv(b, g, 'TEXT', "''"),
        'mr.' + b.getFieldValue('COLOR'), b.getFieldValue('SIZE')
      ];
      const bg = b.getFieldValue('BG');
      if (bg) args.push('mr.' + bg);
      return 'mr.text(' + args.join(', ') + ')\n';
    };
    L.fc_rect = (b, g) => {
      const args = [
        gv(b, g, 'X', '0'), gv(b, g, 'Y', '0'), gv(b, g, 'W', '0'), gv(b, g, 'H', '0'),
        'mr.' + b.getFieldValue('COLOR'), gv(b, g, 'R', '0')
      ];
      return 'mr.rect(' + args.join(', ') + ')\n';
    };
    L.fc_line = (b, g) => {
      const args = [gv(b, g, 'X1', '0'), gv(b, g, 'Y1', '0'), gv(b, g, 'X2', '0'), gv(b, g, 'Y2', '0'), 'mr.' + b.getFieldValue('COLOR')];
      return 'mr.line(' + args.join(', ') + ')\n';
    };
    L.fc_fill_circle = (b, g) => {
      const args = [gv(b, g, 'X', '0'), gv(b, g, 'Y', '0'), gv(b, g, 'R', '0'), 'mr.' + b.getFieldValue('COLOR')];
      return 'mr.fill_circle(' + args.join(', ') + ')\n';
    };
    L.fc_rgb = (b, g) => ['mr.rgb(' + gv(b, g, 'R', '0') + ', ' + gv(b, g, 'G', '0') + ', ' + gv(b, g, 'B', '0') + ')', ORD_HIGH];
    L.fc_palette = (b) => ['mr.get_palette().' + b.getFieldValue('KEY'), ORD_HIGH];

    L.fc_get_freq = () => ['mr.get_freq()', ORD_HIGH];
    L.fc_set_freq = (b, g) => 'mr.set_freq(' + gv(b, g, 'HZ', '0') + ')\n';
    L.fc_get_rssi = () => ['mr.get_rssi()', ORD_HIGH];
    L.fc_get_snr = () => ['mr.get_snr()', ORD_HIGH];
    L.fc_get_eibi = () => ['((mr.get_eibi() or {}).name or "-")', ORD_ATOMIC];

    L.fc_http_get = (b, g) => ['mr.http_get(' + gv(b, g, 'URL', "''") + ')', ORD_HIGH];
    L.fc_http_post = (b, g) => ['mr.http_post(' + gv(b, g, 'URL', "''") + ', ' + gv(b, g, 'BODY', "''") + ')', ORD_HIGH];
    L.fc_json_decode = (b, g) => ['mr.json_decode(' + gv(b, g, 'TEXT', "''") + ')', ORD_HIGH];
    L.fc_json_field = (b, g) => {
      const fn = g.provideFunction_('fc_field', [
        'local function ' + g.FUNCTION_NAME_PLACEHOLDER_ + '(t, k)',
        '  if type(t) == "table" then',
        '    return t[k]',
        '  end',
        '  return nil',
        'end'
      ]);
      return [fn + '(' + gv(b, g, 'TABLE', '{}') + ', ' + gv(b, g, 'KEY', "''") + ')', ORD_HIGH];
    };
    L.fc_to_text = (b, g) => ['tostring(' + gv(b, g, 'VALUE', 'nil') + ')', ORD_HIGH];

    /* Web page (v2.2.12) */
    L.fc_web_html = (b, g) => 'mr.web_html(' + gv(b, g, 'HTML', "''") + ')\n';
    L.fc_web_json = (b, g) => 'mr.web_json(' + gv(b, g, 'VAL', '{}') + ')\n';
    L.fc_web_url = () => ['mr.web_url()', ORD_HIGH];

    /* Audio I2S (v2.2.12, EXPERIMENTAL · UNVERIFIED) */
    L.fc_audio_play = (b, g) => 'mr.audio_play(' + gv(b, g, 'URL', "''") + ')\n';
    L.fc_audio_stop = () => 'mr.audio_stop()\n';
    L.fc_audio_vol = (b, g) => 'mr.audio_vol(' + gv(b, g, 'PCT', '70') + ')\n';
    L.fc_audio_state = () => ['mr.audio_state()', ORD_HIGH];

    L.fc_store_get = (b, g) => ['mr.store_get(' + gv(b, g, 'KEY', "''") + ', ' + gv(b, g, 'DEFAULT', 'nil') + ')', ORD_HIGH];
    L.fc_store_set = (b, g) => 'mr.store_set(' + gv(b, g, 'KEY', "''") + ', ' + gv(b, g, 'VALUE', 'nil') + ')\n';

    /* FoxClover Lua 5.4 has math.atan(y, x) but no math.atan2 (LUA_COMPAT_MATHLIB off). */
    L.math_atan2 = (b, g) => {
      const x = gv(b, g, 'X', '0');
      const y = gv(b, g, 'Y', '0');
      return ['math.deg(math.atan(' + y + ', ' + x + '))', ORD_HIGH];
    };
  }

  function sanitizeName(raw) {
    let s = String(raw == null ? '' : raw).trim().replace(/[^A-Za-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '');
    if (!s) s = 'my_addon';
    return s.slice(0, 32);
  }

  function collectBlocks() {
    const res = { start: [], draw: [], knob: [], click: [], long: [], top: [] };
    if (!ws) return res;
    const tops = ws.getTopBlocks(true);
    for (let i = 0; i < tops.length; i++) {
      const b = tops[i];
      const k = HAT_KEY[b.type];
      if (k) res[k].push(b); else res.top.push(b);
    }
    return res;
  }

  function handlerCode(g, blocks) {
    let out = '';
    for (let i = 0; i < blocks.length; i++) {
      const c = g.statementToCode(blocks[i], 'DO');
      if (c && c.trim()) out += c;
    }
    return out;
  }

  function isHoldOn() {
    const el = $('holdToggle');
    return !!(el && el.checked);
  }

  function analyzeWorkspace() {
    const info = { wifi: false, v2212: false, hasLong: false, hasExit: false, hasV2212Block: false };
    const all = ws ? ws.getAllBlocks(false) : [];
    for (let i = 0; i < all.length; i++) {
      const t = all[i].type;
      if (WIFI_BLOCKS[t]) info.wifi = true;
      if (V2212_BLOCKS[t]) { info.v2212 = true; info.hasV2212Block = true; }
      if (t === 'fc_on_long') info.hasLong = true;
      if (t === 'fc_exit') info.hasExit = true;
    }
    if (isHoldOn()) info.v2212 = true;
    return info;
  }

  /* ---------- -- @studio: round-trip payload (UTF-8 base64 JSON) ---------- */
  function b64EncodeUtf8(str) {
    const bytes = new TextEncoder().encode(str);
    let bin = '';
    const CH = 0x8000;
    for (let i = 0; i < bytes.length; i += CH) {
      bin += String.fromCharCode.apply(null, bytes.subarray(i, i + CH));
    }
    return btoa(bin);
  }
  function b64DecodeUtf8(b64) {
    const bin = atob(String(b64 || '').replace(/\s+/g, ''));
    const bytes = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
    return new TextDecoder().decode(bytes);
  }
  function studioPayload() {
    let state = null;
    try { state = ws ? Blockly.serialization.workspaces.save(ws) : null; } catch (e) { state = null; }
    const obj = { v: 1, name: sanitizeName($('scriptName').value), hold: isHoldOn(), ws: state };
    return b64EncodeUtf8(JSON.stringify(obj));
  }
  function parseStudioPayload(text) {
    const lines = String(text == null ? '' : text).split(/\r?\n/);
    for (let i = lines.length - 1; i >= 0; i--) {
      const m = /^\s*--\s*@studio:\s*([A-Za-z0-9+/=_-]+)\s*$/.exec(lines[i]);
      if (!m) continue;
      try {
        const obj = JSON.parse(b64DecodeUtf8(m[1]));
        if (obj && typeof obj === 'object') return obj;
      } catch (e) { return { bad: true }; }
    }
    return null;
  }

  function buildCode() {
    const prog = collectBlocks();
    const has = {
      start: prog.start.length > 0, draw: prog.draw.length > 0,
      knob: prog.knob.length > 0, click: prog.click.length > 0, long: prog.long.length > 0
    };
    const hold = isHoldOn();
    const info = analyzeWorkspace();
    const g = Blockly.Lua;
    g.init(ws);

    let topCode = '';
    for (let i = 0; i < prog.top.length; i++) {
      let c = g.blockToCode(prog.top[i]);
      if (Array.isArray(c)) c = c[0];
      if (c) topCode += c;
    }
    const cStart = handlerCode(g, prog.start);
    const cDraw = handlerCode(g, prog.draw);
    const cKnob = handlerCode(g, prog.knob);
    const cClick = handlerCode(g, prog.click);
    const cLong = handlerCode(g, prog.long);

    const parts = [];
    if (topCode.trim()) parts.push(topCode.replace(/\s+$/, ''));
    if (has.start) parts.push('local function fc_on_start()\n' + cStart + 'end');
    if (has.draw) parts.push('local function fc_on_draw()\n' + cDraw + 'end');
    if (has.knob) parts.push('local function fc_on_knob(dir)\n' + cKnob + 'end');
    if (has.click) parts.push('local function fc_on_click()\n' + cClick + 'end');
    if (has.long) parts.push('local function fc_on_long()\n' + cLong + 'end');

    const main = [];
    main.push('function main()');
    if (has.start) main.push('  fc_on_start()');
    main.push('  while true do');
    main.push('    local ev, dir = mr.poll_input()');
    if (hold) {
      /* -- @hold: no automatic long -> exit; the long press becomes an input event. */
      if (has.long) {
        main.push('    if ev == "long" then');
        main.push('      fc_on_long() -- @hold: long press is delivered to the block');
        main.push('    end');
      } else {
        main.push('    -- @hold: long press no longer exits — add an exit add-on block (mr.exit())');
      }
    } else {
      main.push('    if ev == "long" then');
      main.push('      break -- hold to exit');
      main.push('    end');
    }
    if (has.knob) {
      main.push('    if ev == "left" then');
      main.push('      fc_on_knob(-1)');
      main.push('    elseif ev == "right" then');
      main.push('      fc_on_knob(1)');
      if (has.click) {
        main.push('    elseif ev == "click" then');
        main.push('      fc_on_click()');
      }
      main.push('    end');
    } else if (has.click) {
      main.push('    if ev == "click" then');
      main.push('      fc_on_click()');
      main.push('    end');
    }
    if (has.draw) main.push('    fc_on_draw()');
    main.push('    mr.flush()');
    main.push('    mr.sleep(33) -- ~30 fps loop');
    main.push('  end');
    main.push('  mr.exit()');
    main.push('end');

    if (parts.length) parts.push(main.join('\n'));
    else parts.push(main.join('\n'));

    const body = parts.join('\n\n') + '\n';
    const gen = g.finish(body).replace(/^\n+/, '');

    const name = sanitizeName($('scriptName').value);
    const header = ['-- @name ' + name];
    if (info.wifi) header.push('-- @wifi');
    if (hold) header.push('-- @hold');
    header.push('-- FoxClover Add-on Studio (BETA) - visual blocks to FoxClover Lua');
    header.push('-- Target: FoxClover ' + (info.v2212 ? 'v2.2.12+' : 'v2.2.11+') + ' (Lua 5.4.7, LUA_32BITS=1, 320x170 RGB565)');
    header.push('');
    const trailer = '-- @studio: ' + studioPayload();
    return header.join('\n') + '\n' + gen + trailer + '\n';
  }

  /* =====================================================================
     Templates (Blockly serialization JSON)
     ===================================================================== */
  const mkNum = (n) => ({ type: 'math_number', fields: { NUM: String(n) } });
  const mkTxt = (s) => ({ type: 'text', fields: { TEXT: String(s) } });
  const vt = (id) => ({ type: 'variables_get', fields: { VAR: { id: id } } });
  const vset = (id, val) => ({ type: 'variables_set', fields: { VAR: { id: id } }, inputs: { VALUE: { block: val } } });
  const arith = (op, a, b) => ({ type: 'math_arithmetic', fields: { OP: op }, inputs: { A: { block: a }, B: { block: b } } });
  const cmp = (op, a, b) => ({ type: 'logic_compare', fields: { OP: op }, inputs: { A: { block: a }, B: { block: b } } });
  const round = (x) => ({ type: 'math_round', fields: { OP: 'ROUND' }, inputs: { NUM: { block: x } } });
  const toText = (x) => ({ type: 'fc_to_text', inputs: { VALUE: { block: x } } });
  const join = (...parts) => parts.reduceRight((acc, p) => acc ? ({ type: 'text_join', inputs: { ADD0: { block: p }, ADD1: { block: acc } } }) : p, null);
  const nz = (v) => (v && typeof v === 'object') ? v : mkNum(v);
  const clear = (c) => ({ type: 'fc_clear', fields: { COLOR: c } });
  const text = (s, x, y, color, size, bg) => ({
    type: 'fc_text', fields: { COLOR: color, SIZE: String(size), BG: bg || '' },
    inputs: { TEXT: { block: s }, X: { block: mkNum(x) }, Y: { block: mkNum(y) } }
  });
  const rect = (x, y, w, h, color, r) => ({
    type: 'fc_rect', fields: { COLOR: color },
    inputs: { X: { block: nz(x) }, Y: { block: nz(y) }, W: { block: nz(w) }, H: { block: nz(h) }, R: { block: nz(r) } }
  });
  const circle = (x, y, r, color) => ({
    type: 'fc_fill_circle', fields: { COLOR: color },
    inputs: { X: { block: nz(x) }, Y: { block: nz(y) }, R: { block: nz(r) } }
  });
  const knobDir = () => ({ type: 'fc_knob_dir' });
  const getFreq = () => ({ type: 'fc_get_freq' });
  const getRssi = () => ({ type: 'fc_get_rssi' });
  const getSnr = () => ({ type: 'fc_get_snr' });
  const getEibi = () => ({ type: 'fc_get_eibi' });
  const setFreq = (hz) => ({ type: 'fc_set_freq', inputs: { HZ: { block: nz(hz) } } });
  const storeGet = (key, def) => ({ type: 'fc_store_get', inputs: { KEY: { block: mkTxt(key) }, DEFAULT: { block: def } } });
  const storeSet = (key, val) => ({ type: 'fc_store_set', inputs: { KEY: { block: mkTxt(key) }, VALUE: { block: val } } });
  const hat = (type, x, y, body) => ({ type: type, x: x, y: y, inputs: { DO: { block: chain(body) } } });

  function chain(list) {
    const arr = Array.isArray(list) ? list.slice() : [list];
    for (let i = arr.length - 2; i >= 0; i--) arr[i].next = { block: arr[i + 1] };
    return arr[0];
  }

  const TEMPLATES = {
    hello() {
      return {
        variables: [{ name: 'turn', id: 'v_turn' }, { name: 'clicks', id: 'v_clicks' }],
        blocks: [
          hat('fc_on_start', 24, 24, [
            clear('COLOR_BG'),
            vset('v_turn', mkNum(0)),
            vset('v_clicks', mkNum(0))
          ]),
          hat('fc_on_draw', 360, 24, [
            clear('COLOR_BG'),
            rect(0, 0, 320, 26, 'COLOR_CARD', 0),
            text(mkTxt('FOXCLOVER · ADD-ON STUDIO'), 8, 7, 'COLOR_ACCENT', 8, 'COLOR_CARD'),
            circle(294, 60, 14, 'COLOR_ACCENT'),
            circle(294, 60, 6, 'COLOR_BG'),
            text(mkTxt('Hello, FoxClover!'), 14, 42, 'COLOR_TEXT', 26, 'COLOR_BG'),
            text(join(mkTxt('Turns: '), toText(vt('v_turn'))), 14, 98, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(join(mkTxt('Clicks: '), toText(vt('v_clicks'))), 14, 120, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(mkTxt('Turn the knob · Click the button'), 14, 148, 'COLOR_TEXT3', 8, 'COLOR_BG')
          ]),
          hat('fc_on_knob', 24, 250, [
            vset('v_turn', arith('ADD', vt('v_turn'), knobDir()))
          ]),
          hat('fc_on_click', 24, 390, [
            vset('v_clicks', arith('ADD', vt('v_clicks'), mkNum(1)))
          ])
        ]
      };
    },
    rssi() {
      return {
        variables: [],
        blocks: [
          hat('fc_on_draw', 24, 24, [
            clear('COLOR_BG'),
            text(mkTxt('LIVE RSSI'), 10, 8, 'COLOR_ACCENT', 15, 'COLOR_BG'),
            text(join(mkTxt('FREQ '), toText(round(arith('DIVIDE', getFreq(), mkNum(1000)))), mkTxt(' kHz')), 168, 8, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(mkTxt('RSSI'), 14, 34, 'COLOR_TEXT2', 8, 'COLOR_BG'),
            rect(14, 48, 292, 22, 'COLOR_TRACK', 4),
            rect(14, 48, arith('MULTIPLY', getRssi(), mkNum(5)), 22, 'COLOR_ACCENT', 4),
            text(join(toText(getRssi()), mkTxt(' dBµV')), 14, 78, 'COLOR_TEXT', 26, 'COLOR_BG'),
            text(join(mkTxt('SNR '), toText(getSnr()), mkTxt(' dB  ·  EiBi: '), getEibi()), 14, 118, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(mkTxt('Turn ±5 kHz · Click +200 kHz'), 14, 148, 'COLOR_TEXT3', 8, 'COLOR_BG')
          ]),
          hat('fc_on_knob', 24, 500, [
            setFreq(arith('ADD', getFreq(), arith('MULTIPLY', knobDir(), mkNum(5000))))
          ]),
          hat('fc_on_click', 24, 640, [
            setFreq(arith('ADD', getFreq(), mkNum(200000)))
          ])
        ]
      };
    },
    counter() {
      return {
        variables: [{ name: 'count', id: 'v_count' }, { name: 'step', id: 'v_step' }, { name: 'last', id: 'v_last' }, { name: 'best', id: 'v_best' }],
        blocks: [
          hat('fc_on_start', 24, 24, [
            clear('COLOR_BG'),
            vset('v_count', mkNum(0)),
            vset('v_step', mkNum(1)),
            vset('v_last', mkNum(0)),
            vset('v_best', storeGet('best', mkNum(0)))
          ]),
          hat('fc_on_draw', 360, 24, [
            clear('COLOR_BG'),
            text(mkTxt('KNOB COUNTER'), 10, 8, 'COLOR_ACCENT', 15, 'COLOR_BG'),
            text(toText(vt('v_count')), 124, 36, 'COLOR_TEXT', 26, 'COLOR_BG'),
            text(join(mkTxt('Last dir: '), toText(vt('v_last'))), 10, 86, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(join(mkTxt('Step: '), toText(vt('v_step'))), 10, 108, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(join(mkTxt('Best: '), toText(vt('v_best'))), 10, 130, 'COLOR_TEXT2', 15, 'COLOR_BG'),
            text(mkTxt('Turn ±step · Click toggles step'), 10, 152, 'COLOR_TEXT3', 8, 'COLOR_BG')
          ]),
          hat('fc_on_knob', 24, 300, [
            vset('v_count', arith('ADD', vt('v_count'), arith('MULTIPLY', knobDir(), vt('v_step')))),
            vset('v_last', knobDir()),
            {
              type: 'controls_if',
              extraState: { elseIfCount: 0, hasElse: false },
              inputs: {
                IF0: { block: cmp('GT', vt('v_count'), vt('v_best')) },
                DO0: { block: chain([vset('v_best', vt('v_count')), storeSet('best', vt('v_count'))]) }
              }
            }
          ]),
          hat('fc_on_click', 24, 520, [
            {
              type: 'controls_if',
              extraState: { elseIfCount: 0, hasElse: true },
              inputs: {
                IF0: { block: cmp('EQ', vt('v_step'), mkNum(1)) },
                DO0: { block: vset('v_step', mkNum(5)) },
                ELSE: { block: vset('v_step', mkNum(1)) }
              }
            }
          ])
        ]
      };
    }
  };

  /* =====================================================================
     Toolbox + Blockly workspace
     ===================================================================== */
  function shNum(n) { return { shadow: { type: 'math_number', fields: { NUM: String(n) } } }; }
  function shTxt(s) { return { shadow: { type: 'text', fields: { TEXT: String(s) } } }; }
  function B(type, inputs, extra) {
    const o = { kind: 'block', type: type };
    if (inputs) o.inputs = inputs;
    if (extra) Object.assign(o, extra);
    return o;
  }

  function buildToolbox() {
    const C = I18N[lang].categories;
    return {
      kind: 'categoryToolbox',
      contents: [
        { kind: 'category', name: C.events, colour: C_EVENTS, contents: [
          B('fc_on_start'), B('fc_on_draw'), B('fc_on_knob'), B('fc_on_click'), B('fc_on_long'),
          B('fc_knob_dir'), B('fc_exit')
        ] },
        { kind: 'category', name: C.display, colour: C_DISPLAY, contents: [
          B('fc_clear'),
          B('fc_text', { TEXT: shTxt('Hello'), X: shNum(20), Y: shNum(60) }),
          B('fc_rect', { X: shNum(40), Y: shNum(40), W: shNum(80), H: shNum(40), R: shNum(4) }),
          B('fc_line', { X1: shNum(10), Y1: shNum(10), X2: shNum(110), Y2: shNum(10) }),
          B('fc_fill_circle', { X: shNum(160), Y: shNum(85), R: shNum(20) }),
          B('fc_rgb', { R: shNum(120), G: shNum(200), B: shNum(120) }),
          B('fc_palette')
        ] },
        { kind: 'category', name: C.radio, colour: C_RADIO, contents: [
          B('fc_get_freq'),
          B('fc_set_freq', { HZ: shNum(6000000) }),
          B('fc_get_rssi'), B('fc_get_snr'), B('fc_get_eibi')
        ] },
        { kind: 'category', name: C.net, colour: C_NET, contents: [
          B('fc_http_get', { URL: shTxt('https://example.com/now.txt') }),
          B('fc_http_post', { URL: shTxt('https://example.com/api'), BODY: shTxt('{}') }),
          B('fc_json_decode', { TEXT: shTxt('{"site":"FoxClover"}') }),
          B('fc_json_field', { KEY: shTxt('site') }),
          B('fc_to_text')
        ] },
        { kind: 'category', name: C.web, colour: C_WEB, contents: [
          B('fc_web_html', { HTML: shTxt('<html><body><h1>Hello from FoxClover</h1></body></html>') }),
          B('fc_web_json', { VAL: shTxt('{"ok":true}') }),
          B('fc_web_url')
        ] },
        { kind: 'category', name: C.audio, colour: C_AUDIO, contents: [
          B('fc_audio_play', { URL: shTxt('http://example.com/stream.mp3') }),
          B('fc_audio_stop'),
          B('fc_audio_vol', { PCT: shNum(70) }),
          B('fc_audio_state')
        ] },
        { kind: 'category', name: C.store, colour: C_STORE, contents: [
          B('fc_store_get', { KEY: shTxt('best'), DEFAULT: shNum(0) }),
          B('fc_store_set', { KEY: shTxt('best'), VALUE: shNum(0) })
        ] },
        { kind: 'category', name: C.logic, colour: '210', contents: [
          B('controls_if'), B('logic_compare'), B('logic_operation'), B('logic_negate'),
          B('logic_boolean'), B('logic_null'), B('logic_ternary')
        ] },
        { kind: 'category', name: C.loops, colour: '120', contents: [
          B('controls_repeat_ext', { TIMES: shNum(10) }),
          B('controls_whileUntil'),
          B('controls_for', { FROM: shNum(1), TO: shNum(10), BY: shNum(1) }),
          B('controls_forEach'),
          B('controls_flow_statements')
        ] },
        { kind: 'category', name: C.math, colour: '230', contents: [
          B('math_number'),
          B('math_arithmetic', { A: shNum(1), B: shNum(1) }),
          B('math_single', { NUM: shNum(9) }),
          B('math_trig', { NUM: shNum(45) }),
          B('math_constant'),
          B('math_number_property', { NUMBER_TO_CHECK: shNum(0) }),
          B('math_round', { NUM: shNum(3.1) }),
          B('math_on_list'),
          B('math_modulo', { DIVIDEND: shNum(64), DIVISOR: shNum(10) }),
          B('math_constrain', { VALUE: shNum(50), LOW: shNum(1), HIGH: shNum(100) }),
          B('math_random_int', { FROM: shNum(1), TO: shNum(100) }),
          B('math_random_float'),
          B('math_atan2', { X: shNum(1), Y: shNum(1) })
        ] },
        { kind: 'category', name: C.text, colour: '160', contents: [
          B('text'), B('text_join'), B('text_append'), B('text_length'), B('text_isEmpty'),
          B('text_indexOf'), B('text_charAt', { VALUE: shTxt('text'), AT: shNum(1) }),
          B('text_getSubstring'), B('text_changeCase'), B('text_trim'), B('text_print')
        ] },
        { kind: 'category', name: C.lists, colour: '260', contents: [
          B('lists_create_empty'), B('lists_create_with'), B('lists_repeat'), B('lists_length'),
          B('lists_isEmpty'), B('lists_indexOf'), B('lists_getIndex'), B('lists_setIndex'),
          B('lists_getSublist'), B('lists_split'), B('lists_sort'), B('lists_reverse')
        ] },
        { kind: 'category', name: C.variables, colour: '330', custom: 'VARIABLE' },
        { kind: 'category', name: C.functions, colour: '290', custom: 'PROCEDURE' }
      ]
    };
  }

  function buildOptions() {
    return {
      toolbox: buildToolbox(),
      renderer: 'zelos',
      theme: studioTheme,
      media: CDN + 'media/',
      trashcan: true,
      sounds: false,
      oneBasedIndex: true,
      zoom: { controls: true, wheel: true, startScale: 0.85, maxScale: 1.6, minScale: 0.45, scaleSpeed: 1.1 },
      grid: { spacing: 24, length: 3, colour: '#1c2d42', snap: false },
      move: { scrollbars: true, drag: true, wheel: true }
    };
  }

  function makeTheme() {
    studioTheme = Blockly.Theme.defineTheme('foxcloverStudio', {
      base: Blockly.Themes.Zelos,
      name: 'foxcloverStudio',
      componentStyles: {
        workspaceBackgroundColour: '#0E1724',
        toolboxBackgroundColour: '#111B28',
        toolboxForegroundColour: '#E4ECF5',
        flyoutBackgroundColour: '#0C141F',
        flyoutForegroundColour: '#E4ECF5',
        flyoutOpacity: 1,
        scrollbarColour: '#2A3E55',
        scrollbarOpacity: 0.7,
        insertionMarkerColour: '#BAACF0',
        insertionMarkerOpacity: 0.5,
        cursorColour: '#66C973',
        markerColour: '#66C973',
        selectedGlowColour: '#BAACF0'
      },
      fontStyle: { family: 'Pretendard, "Noto Sans KR", "Segoe UI", system-ui, sans-serif', weight: '600', size: 11 }
    });
  }

  function loadTemplate(key, quiet) {
    currentTemplate = TEMPLATES[key] ? key : 'hello';
    simStore = new Map();
    const holdEl = $('holdToggle');
    if (holdEl) holdEl.checked = false;
    setIoMsg('', '');
    const data = TEMPLATES[currentTemplate]();
    const ser = {
      blocks: { languageVersion: 0, blocks: data.blocks },
      variables: data.variables
    };
    suppressChanges = true;
    quietUntil = Date.now() + 300;
    if (updateTimer) { clearTimeout(updateTimer); updateTimer = null; }
    stopPreview(false);
    try {
      Blockly.serialization.workspaces.load(ser, ws);
      ws.cleanUp();
    } catch (e) {
      console.error('template load failed', e);
    }
    suppressChanges = false;
    if (updateTimer) { clearTimeout(updateTimer); updateTimer = null; }
    updateCode();
    clearCanvasBg();
    updateReadout(null);
    setStatus('idle');
    fitWorkspaceLater();
  }
  function fitWorkspaceLater() {
    setTimeout(() => {
      if (!ws) return;
      try { ws.zoomToFit(); } catch (e) { /* ignore */ }
    }, 60);
  }

  function onWorkspaceChange(ev) {
    if (suppressChanges) return;
    if (Date.now() < quietUntil) return;
    if (ev && ev.isUiEvent) return;
    scheduleUpdate();
  }
  function scheduleUpdate() {
    if (updateTimer) clearTimeout(updateTimer);
    updateTimer = setTimeout(() => {
      updateTimer = null;
      if (suppressChanges) return;
      stopPreview(false);
      updateCode();
      clearCanvasBg();
      updateReadout(null);
      setStatus('edited');
    }, 140);
  }

  function updateCode() {
    try {
      codeText = buildCode();
    } catch (e) {
      codeText = '-- code generation error: ' + (e && e.message ? e.message : String(e));
    }
    $('codeOut').textContent = codeText;
    refreshIndicators();
  }

  function refreshIndicators() {
    const info = analyzeWorkspace();
    const tag = $('luaTag');
    if (tag) {
      tag.textContent = 'FoxClover ' + (info.v2212 ? 'v2.2.12+' : 'v2.2.11+');
      tag.classList.toggle('v2212', info.v2212);
    }
    const warn = $('holdWarn');
    if (warn) {
      const ui = I18N[lang].ui;
      const hold = isHoldOn();
      let msg = '';
      if (hold && !info.hasExit) msg = ui.holdWarnExit || '';
      else if (!hold && info.hasLong) msg = ui.holdWarnOn || '';
      warn.textContent = msg;
      warn.hidden = !msg;
    }
  }

  function setIoMsg(text, cls) {
    const el = $('ioMsg');
    if (!el) return;
    el.textContent = text || '';
    el.classList.remove('ok', 'err');
    if (cls) el.classList.add(cls);
  }

  function tf(key, vars) {
    let s = (I18N[lang].ui && I18N[lang].ui[key]) || '';
    if (vars) {
      Object.keys(vars).forEach((k) => { s = s.replace(new RegExp('\\{' + k + '\\}', 'g'), String(vars[k])); });
    }
    return s;
  }
  function simToast(msg) {
    const el = $('simToast');
    if (!el) return;
    const now = Date.now();
    if (msg === lastToast && now - lastToastAt < 1400) return;
    lastToast = msg; lastToastAt = now;
    el.textContent = msg;
    el.hidden = false;
    el.classList.remove('show');
    void el.offsetWidth;
    el.classList.add('show');
    if (toastTimer) clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { el.hidden = true; el.classList.remove('show'); }, 1700);
  }
  function hideSimToast() {
    const el = $('simToast');
    if (toastTimer) { clearTimeout(toastTimer); toastTimer = null; }
    lastToast = ''; lastToastAt = 0;
    if (!el) return;
    el.hidden = true;
    el.classList.remove('show');
    el.textContent = '';
  }
  function simMsg(key, vars) {
    const prefix = (I18N[lang].ui && I18N[lang].ui.simPrefix) || 'Simulated';
    const bodyText = tf(key, vars);
    return prefix + ' · ' + bodyText;
  }

  /* =====================================================================
     Simulated preview interpreter over the Blockly AST
     (executes the real blocks; hardware/network calls are simulated)
     ===================================================================== */
  class BudgetSig {}
  class ExitSig {}
  class ReturnSig { constructor(v) { this.value = v === undefined ? null : v; } }
  const BREAK_SIG = { sig: 'break' };
  const CONTINUE_SIG = { sig: 'continue' };

  function toNum(v) {
    if (typeof v === 'number') return isFinite(v) ? v : 0;
    if (typeof v === 'string') { const n = Number(v); return isNaN(n) ? 0 : n; }
    if (typeof v === 'boolean') return v ? 1 : 0;
    return 0;
  }
  function strOf(v) {
    if (v === null || v === undefined) return 'nil';
    if (typeof v === 'boolean') return v ? 'true' : 'false';
    if (typeof v === 'number') {
      if (Number.isInteger(v)) return String(v);
      return String(Math.round(v * 1e6) / 1e6);
    }
    if (typeof v === 'string') return v;
    return 'table';
  }
  function truthy(v) { return v !== null && v !== undefined && v !== false; }
  function luaEq(a, b) {
    if (a === null || a === undefined) return b === null || b === undefined;
    if (b === null || b === undefined) return false;
    return a === b;
  }
  function luaCmp(op, a, b) {
    if (op === 'EQ') return luaEq(a, b);
    if (op === 'NEQ') return !luaEq(a, b);
    const comparable = (typeof a === 'number' && typeof b === 'number') || (typeof a === 'string' && typeof b === 'string');
    if (!comparable) return false;
    if (op === 'LT') return a < b;
    if (op === 'LTE') return a <= b;
    if (op === 'GT') return a > b;
    if (op === 'GTE') return a >= b;
    return false;
  }
  function luaMod(a, b) { if (b === 0) return 0; return a - Math.floor(a / b) * b; }

  function fieldVar(b, name) {
    const f = b.getField(name || 'VAR');
    if (f && typeof f.getText === 'function') return f.getText();
    const id = b.getFieldValue(name || 'VAR');
    const v = ws && ws.getVariableById ? ws.getVariableById(id) : null;
    return v ? v.name : String(id);
  }
  function fieldColor(b, name) {
    const k = b.getFieldValue(name);
    return COLORS[k] !== undefined ? COLORS[k] : COLORS.COLOR_BG;
  }
  function rgb565(r, g, b) {
    r = Math.max(0, Math.min(255, Math.floor(r)));
    g = Math.max(0, Math.min(255, Math.floor(g)));
    b = Math.max(0, Math.min(255, Math.floor(b)));
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  }
  function eibiName(freqHz) {
    const k = Math.round(freqHz / 1000);
    if (k === 4625) return 'WWR sim';
    if (k >= 5950 && k <= 6200) return 'DW sim';
    if (k >= 7200 && k <= 7450) return 'RFA sim';
    if (k >= 87500 && k <= 108000) return 'FM';
    return 'SW sim';
  }
  function updateRadio(rt, freq) {
    rt.freq = Math.max(100000, Math.min(30000000, Math.round(freq)));
    const s = Math.floor(rt.freq / 5000);
    rt.rssi = 8 + ((s * 7) % 50);
    rt.snr = 3 + ((s * 11) % 18);
  }
  function fmtFreq(hz) {
    const k = hz / 1000;
    const s = Number.isInteger(k) ? String(k) : k.toFixed(1);
    return s + ' kHz';
  }

  function makeRuntime() {
    const rt = {
      vars: Object.create(null),
      scopes: [],
      procs: Object.create(null),
      store: simStore,
      freq: 4625000,
      rssi: 0,
      snr: 0,
      steps: 0,
      budget: 400000,
      printed: '',
      env: { dir: 0 },
      web: { html: null, json: null },
      audio: { state: 'off', vol: 50, url: null },
      prog: null,
      running: false
    };
    updateRadio(rt, 4625000);
    return rt;
  }
  function tick(rt, n) {
    rt.steps += (n || 1);
    if (rt.steps > rt.budget) throw new BudgetSig();
  }
  function getVar(rt, name) {
    for (let i = rt.scopes.length - 1; i >= 0; i--) {
      if (rt.scopes[i].has(name)) return rt.scopes[i].get(name);
    }
    return name in rt.vars ? rt.vars[name] : null;
  }
  function setVar(rt, name, val) {
    for (let i = rt.scopes.length - 1; i >= 0; i--) {
      if (rt.scopes[i].has(name)) { rt.scopes[i].set(name, val); return; }
    }
    rt.vars[name] = val;
  }
  function inputVal(rt, b, name) {
    const t = b.getInputTargetBlock(name);
    return t ? evalBlock(rt, t) : null;
  }
  function hasInput(b, name) { return !!b.getInput(name); }

  function registerProcedures(rt) {
    const all = ws ? ws.getAllBlocks(false) : [];
    for (let i = 0; i < all.length; i++) {
      const b = all[i];
      if (b.type === 'procedures_defnoreturn' || b.type === 'procedures_defreturn') {
        const name = b.getFieldValue('NAME');
        if (name) rt.procs[name] = b;
      }
    }
  }
  function procParams(def) {
    if (def.arguments_ && def.arguments_.length) return def.arguments_.slice();
    if (def.argumentVarModels_ && def.argumentVarModels_.length) {
      return def.argumentVarModels_.map((m) => (typeof m.getName === 'function' ? m.getName() : m.name));
    }
    return [];
  }
  function callProcedure(rt, name, args) {
    const def = rt.procs[name];
    if (!def) return null;
    const params = procParams(def);
    const scope = new Map();
    for (let i = 0; i < params.length; i++) scope.set(params[i], i < args.length ? args[i] : null);
    rt.scopes.push(scope);
    try {
      const body = def.getInputTargetBlock('STACK');
      if (body) execChain(rt, body);
      if (def.type === 'procedures_defreturn') {
        const ret = def.getInputTargetBlock('RETURN');
        return ret ? evalBlock(rt, ret) : null;
      }
      return null;
    } catch (e) {
      if (e instanceof ReturnSig) return e.value;
      throw e;
    } finally {
      rt.scopes.pop();
    }
  }
  function callArgs(rt, b) {
    const args = [];
    for (let i = 0; hasInput(b, 'ARG' + i); i++) args.push(inputVal(rt, b, 'ARG' + i));
    return args;
  }

  function execChain(rt, block) {
    let b = block;
    while (b) {
      tick(rt);
      execBlock(rt, b);
      b = b.getNextBlock();
    }
  }

  function loopBody(rt, body) {
    if (!body) return 'done';
    try {
      execChain(rt, body);
      return 'done';
    } catch (e) {
      if (e === BREAK_SIG) return 'break';
      if (e === CONTINUE_SIG) return 'continue';
      throw e;
    }
  }

  function execBlock(rt, b) {
    switch (b.type) {
      /* ---- FoxClover display ---- */
      case 'fc_clear': screen.clear(fieldColor(b, 'COLOR')); return;
      case 'fc_text': {
        const t = b.getInputTargetBlock('TEXT');
        const s = t ? strOf(evalBlock(rt, t)) : '';
        const x = toNum(inputVal(rt, b, 'X'));
        const y = toNum(inputVal(rt, b, 'Y'));
        const size = parseInt(b.getFieldValue('SIZE'), 10) || 15;
        const bgk = b.getFieldValue('BG');
        const bg = bgk ? COLORS[bgk] : null;
        screen.text(x, y, s, fieldColor(b, 'COLOR'), size, bg);
        return;
      }
      case 'fc_rect':
        screen.rect(
          toNum(inputVal(rt, b, 'X')), toNum(inputVal(rt, b, 'Y')),
          toNum(inputVal(rt, b, 'W')), toNum(inputVal(rt, b, 'H')),
          fieldColor(b, 'COLOR'), toNum(inputVal(rt, b, 'R'))
        );
        return;
      case 'fc_line':
        screen.line(
          toNum(inputVal(rt, b, 'X1')), toNum(inputVal(rt, b, 'Y1')),
          toNum(inputVal(rt, b, 'X2')), toNum(inputVal(rt, b, 'Y2')),
          fieldColor(b, 'COLOR')
        );
        return;
      case 'fc_fill_circle':
        screen.circle(
          toNum(inputVal(rt, b, 'X')), toNum(inputVal(rt, b, 'Y')),
          toNum(inputVal(rt, b, 'R')), fieldColor(b, 'COLOR')
        );
        return;
      case 'fc_set_freq':
        updateRadio(rt, toNum(inputVal(rt, b, 'HZ')));
        return;
      case 'fc_store_set': {
        const k = strOf(inputVal(rt, b, 'KEY'));
        rt.store.set(k, inputVal(rt, b, 'VALUE'));
        return;
      }
      /* ---- web page (v2.2.12, simulated) ---- */
      case 'fc_web_html': {
        const html = strOf(inputVal(rt, b, 'HTML'));
        rt.web.html = html;
        simToast(simMsg('simWebHtml', { n: html.length }));
        return;
      }
      case 'fc_web_json': {
        const v = inputVal(rt, b, 'VAL');
        let s = '';
        if (typeof v === 'string') s = v;
        else { try { s = JSON.stringify(v); } catch (e) { s = String(v); } }
        rt.web.json = s;
        simToast(simMsg('simWebJson'));
        return;
      }
      /* ---- audio I2S (v2.2.12, EXPERIMENTAL · UNVERIFIED, simulated) ---- */
      case 'fc_audio_play': {
        rt.audio.url = strOf(inputVal(rt, b, 'URL'));
        rt.audio.state = 'playing';
        simToast(simMsg('simAudioPlay', { state: rt.audio.state }));
        return;
      }
      case 'fc_audio_stop': {
        rt.audio.state = rt.audio.state === 'off' ? 'off' : 'idle';
        rt.audio.url = null;
        simToast(simMsg('simAudioStop', { state: rt.audio.state }));
        return;
      }
      case 'fc_audio_vol': {
        let pct = Math.round(toNum(inputVal(rt, b, 'PCT')));
        if (!isFinite(pct)) pct = 0;
        pct = Math.max(0, Math.min(100, pct));
        rt.audio.vol = pct;
        simToast(simMsg('simAudioVol', { n: pct }));
        return;
      }
      case 'fc_exit':
        throw new ExitSig();
      /* ---- variables / text ---- */
      case 'variables_set':
        setVar(rt, fieldVar(b), inputVal(rt, b, 'VALUE'));
        return;
      case 'math_change': {
        const n = fieldVar(b);
        setVar(rt, n, toNum(getVar(rt, n)) + toNum(inputVal(rt, b, 'DELTA')));
        return;
      }
      case 'text_append': {
        const n = fieldVar(b);
        setVar(rt, n, strOf(getVar(rt, n)) + strOf(inputVal(rt, b, 'TEXT')));
        return;
      }
      case 'text_print':
        rt.printed = strOf(inputVal(rt, b, 'TEXT'));
        return;
      /* ---- control flow ---- */
      case 'controls_if': {
        let i = 0;
        while (hasInput(b, 'IF' + i)) {
          if (truthy(inputVal(rt, b, 'IF' + i))) {
            execChain(rt, b.getInputTargetBlock('DO' + i));
            return;
          }
          i++;
        }
        if (hasInput(b, 'ELSE')) execChain(rt, b.getInputTargetBlock('ELSE'));
        return;
      }
      case 'controls_repeat_ext':
      case 'controls_repeat': {
        let n = 0;
        if (b.type === 'controls_repeat_ext') n = Math.floor(toNum(inputVal(rt, b, 'TIMES')));
        else n = Math.floor(toNum(b.getFieldValue('TIMES')));
        const body = b.getInputTargetBlock('DO');
        for (let i = 0; i < n; i++) {
          tick(rt);
          const r = loopBody(rt, body);
          if (r === 'break') break;
        }
        return;
      }
      case 'controls_whileUntil': {
        const until = b.getFieldValue('MODE') === 'UNTIL';
        const body = b.getInputTargetBlock('DO');
        for (;;) {
          tick(rt);
          const c = truthy(inputVal(rt, b, 'BOOL'));
          if (until ? c : !c) break;
          const r = loopBody(rt, body);
          if (r === 'break') break;
        }
        return;
      }
      case 'controls_for': {
        const name = fieldVar(b);
        const from = toNum(inputVal(rt, b, 'FROM'));
        const to = toNum(inputVal(rt, b, 'TO'));
        const by = toNum(inputVal(rt, b, 'BY'));
        if (by === 0) return;
        const body = b.getInputTargetBlock('DO');
        const n = by > 0 ? Math.floor((to - from) / by + 1e-9) + 1 : Math.floor((from - to) / (-by) + 1e-9) + 1;
        const scope = new Map([[name, from]]);
        rt.scopes.push(scope);
        try {
          for (let i = 0; i < n; i++) {
            tick(rt);
            scope.set(name, from + by * i);
            const r = loopBody(rt, body);
            if (r === 'break') break;
          }
        } finally {
          rt.scopes.pop();
        }
        return;
      }
      case 'controls_forEach': {
        const name = fieldVar(b);
        const list = inputVal(rt, b, 'LIST');
        const body = b.getInputTargetBlock('DO');
        if (!Array.isArray(list)) return;
        const scope = new Map([[name, null]]);
        rt.scopes.push(scope);
        try {
          for (let i = 0; i < list.length; i++) {
            tick(rt);
            scope.set(name, list[i]);
            const r = loopBody(rt, body);
            if (r === 'break') break;
          }
        } finally {
          rt.scopes.pop();
        }
        return;
      }
      case 'controls_flow_statements':
        if (b.getFieldValue('FLOW') === 'CONTINUE') throw CONTINUE_SIG;
        throw BREAK_SIG;
      /* ---- procedures ---- */
      case 'procedures_ifreturn': {
        const hasCond = hasInput(b, 'CONDITION');
        if (!hasCond || truthy(inputVal(rt, b, 'CONDITION'))) {
          const hasVal = hasInput(b, 'VALUE');
          throw new ReturnSig(hasVal ? inputVal(rt, b, 'VALUE') : null);
        }
        return;
      }
      case 'procedures_callnoreturn':
        callProcedure(rt, b.getFieldValue('NAME'), callArgs(rt, b));
        return;
      case 'procedures_defnoreturn':
      case 'procedures_defreturn':
        return;
      default:
        return;
    }
  }

  function listLenOf(v) {
    if (Array.isArray(v)) return v.length;
    if (typeof v === 'string') return v.length;
    return 0;
  }
  function listIndexOf(v) {
    if (Array.isArray(v)) return v;
    if (typeof v === 'string') return v.split('');
    return [];
  }
  function resolveIndex(where, at, len) {
    switch (where) {
      case 'FIRST': return 0;
      case 'LAST': return len - 1;
      case 'FROM_START': return at - 1;
      case 'FROM_END': return len - at;
      case 'RANDOM': return len > 0 ? Math.floor(Math.random() * len) : -1;
      default: return at - 1;
    }
  }
  function resolveTextIndex(where, at, len) {
    switch (where) {
      case 'FIRST': return 1;
      case 'LAST': return len;
      case 'FROM_START': return at;
      case 'FROM_END': return len - at + 1;
      default: return at;
    }
  }

  function evalBlock(rt, b) {
    tick(rt);
    switch (b.type) {
      /* ---- FoxClover display ---- */
      case 'fc_rgb':
        return rgb565(toNum(inputVal(rt, b, 'R')), toNum(inputVal(rt, b, 'G')), toNum(inputVal(rt, b, 'B')));
      case 'fc_palette': {
        const k = b.getFieldValue('KEY');
        return PALETTE[k] !== undefined ? PALETTE[k] : 0;
      }
      /* ---- radio ---- */
      case 'fc_get_freq': return rt.freq;
      case 'fc_get_rssi': return rt.rssi;
      case 'fc_get_snr': return rt.snr;
      case 'fc_get_eibi': return eibiName(rt.freq);
      case 'fc_knob_dir': return rt.env.dir;
      /* ---- net (simulated) ---- */
      case 'fc_http_get': return HTTP_SIM_BODY;
      case 'fc_http_post': return HTTP_SIM_BODY;
      case 'fc_json_decode': {
        try { return JSON.parse(strOf(inputVal(rt, b, 'TEXT'))); } catch (e) { return null; }
      }
      case 'fc_json_field': {
        const key = strOf(inputVal(rt, b, 'KEY'));
        const t = inputVal(rt, b, 'TABLE');
        if (t && typeof t === 'object') {
          if (Array.isArray(t)) { const i = Number(key); return t[i - 1] !== undefined ? t[i - 1] : null; }
          return t[key] !== undefined ? t[key] : null;
        }
        return null;
      }
      case 'fc_to_text': return strOf(inputVal(rt, b, 'VALUE'));
      /* ---- web page (v2.2.12, simulated) ---- */
      case 'fc_web_url':
        simToast(simMsg('simWebUrl', { url: SIM_WEB_URL }));
        return SIM_WEB_URL;
      /* ---- audio I2S (v2.2.12, EXPERIMENTAL · UNVERIFIED, simulated) ---- */
      case 'fc_audio_state':
        simToast(simMsg('simAudioState', { state: rt.audio.state }));
        return rt.audio.state;
      /* ---- store ---- */
      case 'fc_store_get': {
        const k = strOf(inputVal(rt, b, 'KEY'));
        if (rt.store.has(k)) return rt.store.get(k);
        return hasInput(b, 'DEFAULT') ? inputVal(rt, b, 'DEFAULT') : null;
      }
      /* ---- logic ---- */
      case 'logic_compare':
        return luaCmp(b.getFieldValue('OP'), inputVal(rt, b, 'A'), inputVal(rt, b, 'B'));
      case 'logic_operation': {
        const a = inputVal(rt, b, 'A');
        if (b.getFieldValue('OP') === 'AND') return truthy(a) ? inputVal(rt, b, 'B') : a;
        return truthy(a) ? a : inputVal(rt, b, 'B');
      }
      case 'logic_negate': return !truthy(inputVal(rt, b, 'BOOL'));
      case 'logic_boolean': return b.getFieldValue('BOOL') === 'TRUE';
      case 'logic_null': return null;
      case 'logic_ternary': return truthy(inputVal(rt, b, 'IF')) ? inputVal(rt, b, 'THEN') : inputVal(rt, b, 'ELSE');
      /* ---- math ---- */
      case 'math_number': return parseFloat(b.getFieldValue('NUM')) || 0;
      case 'math_arithmetic': {
        const op = b.getFieldValue('OP');
        const a = toNum(inputVal(rt, b, 'A'));
        const d = toNum(inputVal(rt, b, 'B'));
        if (op === 'ADD') return a + d;
        if (op === 'MINUS') return a - d;
        if (op === 'MULTIPLY') return a * d;
        if (op === 'DIVIDE') return d === 0 ? (a === 0 ? NaN : (a > 0 ? Infinity : -Infinity)) : a / d;
        if (op === 'POWER') return Math.pow(a, d);
        return 0;
      }
      case 'math_single': {
        const op = b.getFieldValue('OP');
        const x = toNum(inputVal(rt, b, 'NUM'));
        const D = 180 / Math.PI;
        switch (op) {
          case 'ROOT': return Math.sqrt(x);
          case 'ABS': return Math.abs(x);
          case 'NEG': return -x;
          case 'LN': return Math.log(x);
          case 'LOG10': return Math.log(x) / Math.LN10;
          case 'EXP': return Math.exp(x);
          case 'POW10': return Math.pow(10, x);
          case 'ROUND': return Math.floor(x + 0.5);
          case 'ROUNDUP': return Math.ceil(x);
          case 'ROUNDDOWN': return Math.floor(x);
          case 'SIN': return Math.sin(x / D);
          case 'COS': return Math.cos(x / D);
          case 'TAN': return Math.tan(x / D);
          case 'ASIN': return Math.asin(x) * D;
          case 'ACOS': return Math.acos(x) * D;
          case 'ATAN': return Math.atan(x) * D;
          default: return 0;
        }
      }
      case 'math_trig': {
        const op = b.getFieldValue('OP');
        const x = toNum(inputVal(rt, b, 'NUM'));
        const D = 180 / Math.PI;
        if (op === 'SIN') return Math.sin(x / D);
        if (op === 'COS') return Math.cos(x / D);
        if (op === 'TAN') return Math.tan(x / D);
        if (op === 'ASIN') return Math.asin(x) * D;
        if (op === 'ACOS') return Math.acos(x) * D;
        if (op === 'ATAN') return Math.atan(x) * D;
        return 0;
      }
      case 'math_constant': {
        const c = b.getFieldValue('CONSTANT');
        if (c === 'PI') return Math.PI;
        if (c === 'E') return Math.E;
        if (c === 'GOLDEN_RATIO') return (1 + Math.sqrt(5)) / 2;
        if (c === 'SQRT2') return Math.SQRT2;
        if (c === 'SQRT1_2') return Math.SQRT1_2;
        if (c === 'INFINITY') return Infinity;
        return 0;
      }
      case 'math_number_property': {
        const prop = b.getFieldValue('PROPERTY');
        const n = toNum(inputVal(rt, b, 'NUMBER_TO_CHECK'));
        if (prop === 'EVEN') return n % 2 === 0;
        if (prop === 'ODD') return Math.abs(n % 2) === 1;
        if (prop === 'WHOLE') return Number.isInteger(n);
        if (prop === 'POSITIVE') return n > 0;
        if (prop === 'NEGATIVE') return n < 0;
        if (prop === 'DIVISIBLE_BY') { const d = toNum(inputVal(rt, b, 'DIVISOR')); return d !== 0 && luaMod(n, d) === 0; }
        if (prop === 'PRIME') {
          if (n < 2 || !Number.isInteger(n)) return false;
          for (let i = 2; i * i <= n; i++) if (n % i === 0) return false;
          return true;
        }
        return false;
      }
      case 'math_round': {
        const op = b.getFieldValue('OP');
        const x = toNum(inputVal(rt, b, 'NUM'));
        if (op === 'ROUNDUP') return Math.ceil(x);
        if (op === 'ROUNDDOWN') return Math.floor(x);
        return Math.floor(x + 0.5);
      }
      case 'math_on_list': {
        const op = b.getFieldValue('OP');
        const arr = listIndexOf(inputVal(rt, b, 'LIST')).map(toNum);
        if (op === 'RANDOM') return arr.length ? arr[Math.floor(Math.random() * arr.length)] : 0;
        if (!arr.length) return 0;
        if (op === 'SUM') return arr.reduce((s, v) => s + v, 0);
        if (op === 'MIN') return Math.min.apply(null, arr);
        if (op === 'MAX') return Math.max.apply(null, arr);
        if (op === 'AVERAGE') return arr.reduce((s, v) => s + v, 0) / arr.length;
        if (op === 'MEDIAN') { const t = arr.slice().sort((a, c) => a - c); const m = Math.floor(t.length / 2); return t.length % 2 ? t[m] : (t[m - 1] + t[m]) / 2; }
        if (op === 'MODE') {
          const cnt = new Map(); let best = 0;
          arr.forEach((v) => { const c = (cnt.get(v) || 0) + 1; cnt.set(v, c); if (c > best) best = c; });
          const out = []; cnt.forEach((c, v) => { if (c === best) out.push(v); });
          return out.length ? out[0] : 0;
        }
        if (op === 'STD_DEV') {
          const mean = arr.reduce((s, v) => s + v, 0) / arr.length;
          const v2 = arr.reduce((s, v) => s + (v - mean) * (v - mean), 0) / arr.length;
          return Math.sqrt(v2);
        }
        return 0;
      }
      case 'math_modulo': return luaMod(toNum(inputVal(rt, b, 'DIVIDEND')), toNum(inputVal(rt, b, 'DIVISOR')));
      case 'math_constrain': {
        const v = toNum(inputVal(rt, b, 'VALUE')), lo = toNum(inputVal(rt, b, 'LOW')), hi = toNum(inputVal(rt, b, 'HIGH'));
        return Math.min(Math.max(v, lo), hi);
      }
      case 'math_random_int': {
        const a = Math.ceil(toNum(inputVal(rt, b, 'FROM'))), d = Math.floor(toNum(inputVal(rt, b, 'TO')));
        const lo = Math.min(a, d), hi = Math.max(a, d);
        return lo + Math.floor(Math.random() * (hi - lo + 1));
      }
      case 'math_random_float': return Math.random();
      case 'math_atan2': {
        const x = toNum(inputVal(rt, b, 'X')), y = toNum(inputVal(rt, b, 'Y'));
        return Math.atan2(y, x) * 180 / Math.PI;
      }
      /* ---- text ---- */
      case 'text': return b.getFieldValue('TEXT');
      case 'text_join': {
        let out = '';
        for (let i = 0; hasInput(b, 'ADD' + i); i++) out += strOf(inputVal(rt, b, 'ADD' + i));
        return out;
      }
      case 'text_length': return listLenOf(strOf(inputVal(rt, b, 'VALUE')));
      case 'text_isEmpty': return strOf(inputVal(rt, b, 'VALUE')).length === 0;
      case 'text_indexOf': {
        const s = strOf(inputVal(rt, b, 'VALUE'));
        const find = strOf(inputVal(rt, b, 'FIND'));
        const idx = b.getFieldValue('END') === 'LAST' ? s.lastIndexOf(find) : s.indexOf(find);
        return idx < 0 ? 0 : idx + 1;
      }
      case 'text_charAt': {
        const s = strOf(inputVal(rt, b, 'VALUE'));
        const where = b.getFieldValue('WHERE');
        const at = toNum(inputVal(rt, b, 'AT'));
        let idx;
        if (where === 'FIRST') idx = 0;
        else if (where === 'LAST') idx = s.length - 1;
        else if (where === 'FROM_START') idx = at - 1;
        else if (where === 'FROM_END') idx = s.length - at;
        else idx = s.length ? Math.floor(Math.random() * s.length) : -1;
        return idx >= 0 && idx < s.length ? s.charAt(idx) : '';
      }
      case 'text_getSubstring': {
        const s = strOf(inputVal(rt, b, 'STRING'));
        const len = s.length;
        const w1 = b.getFieldValue('WHERE1'), w2 = b.getFieldValue('WHERE2');
        let i1 = resolveTextIndex(w1, toNum(inputVal(rt, b, 'AT1')), len);
        let i2 = resolveTextIndex(w2, toNum(inputVal(rt, b, 'AT2')), len);
        i1 = Math.max(1, Math.min(len, i1)); i2 = Math.max(1, Math.min(len, i2));
        const a = Math.min(i1, i2), d = Math.max(i1, i2);
        return len ? s.slice(a - 1, d) : '';
      }
      case 'text_changeCase': {
        const s = strOf(inputVal(rt, b, 'TEXT'));
        const c = b.getFieldValue('CASE');
        if (c === 'UPPERCASE') return s.toUpperCase();
        if (c === 'LOWERCASE') return s.toLowerCase();
        return s.replace(/(^|\s)(\S)/g, (m, a, d) => a + d.toUpperCase());
      }
      case 'text_trim': {
        const s = strOf(inputVal(rt, b, 'TEXT'));
        const m = b.getFieldValue('MODE');
        if (m === 'LEFT') return s.replace(/^\s+/, '');
        if (m === 'RIGHT') return s.replace(/\s+$/, '');
        return s.trim();
      }
      /* ---- lists ---- */
      case 'lists_create_empty': return [];
      case 'lists_create_with': {
        const out = [];
        for (let i = 0; hasInput(b, 'ADD' + i); i++) out.push(inputVal(rt, b, 'ADD' + i));
        return out;
      }
      case 'lists_repeat': {
        const item = inputVal(rt, b, 'ITEM');
        const n = Math.max(0, Math.floor(toNum(inputVal(rt, b, 'NUM'))));
        const out = [];
        for (let i = 0; i < n; i++) out.push(item);
        return out;
      }
      case 'lists_length': return listLenOf(inputVal(rt, b, 'VALUE'));
      case 'lists_isEmpty': return listLenOf(inputVal(rt, b, 'VALUE')) === 0;
      case 'lists_indexOf': {
        const list = listIndexOf(inputVal(rt, b, 'VALUE'));
        const find = inputVal(rt, b, 'FIND');
        if (b.getFieldValue('END') === 'LAST') {
          for (let i = list.length - 1; i >= 0; i--) if (luaEq(list[i], find)) return i + 1;
          return 0;
        }
        for (let i = 0; i < list.length; i++) if (luaEq(list[i], find)) return i + 1;
        return 0;
      }
      case 'lists_getIndex': {
        const list = listIndexOf(inputVal(rt, b, 'VALUE'));
        const mode = b.getFieldValue('MODE') || 'GET';
        const where = b.getFieldValue('WHERE') || 'FROM_START';
        const at = toNum(inputVal(rt, b, 'AT'));
        const idx = resolveIndex(where, at, list.length);
        if (idx < 0 || idx >= list.length) return null;
        const v = list[idx];
        if (mode !== 'GET') list.splice(idx, 1);
        return v;
      }
      case 'lists_setIndex': {
        const list = listIndexOf(inputVal(rt, b, 'LIST'));
        const mode = b.getFieldValue('MODE') || 'SET';
        const where = b.getFieldValue('WHERE') || 'FROM_START';
        const at = toNum(inputVal(rt, b, 'AT'));
        const val = inputVal(rt, b, 'TO');
        if (mode === 'SET') {
          const idx = resolveIndex(where, at, list.length);
          if (idx >= 0 && idx < list.length) list[idx] = val;
        } else {
          if (where === 'LAST') list.push(val);
          else if (where === 'FIRST') list.unshift(val);
          else if (where === 'FROM_END') { const idx = Math.max(0, list.length - at + 1); list.splice(idx, 0, val); }
          else { const idx = Math.max(0, Math.min(list.length, at - 1)); list.splice(idx, 0, val); }
        }
        return null;
      }
      case 'lists_getSublist': {
        const list = listIndexOf(inputVal(rt, b, 'LIST'));
        const len = list.length;
        let i1 = resolveIndex(b.getFieldValue('WHERE1'), toNum(inputVal(rt, b, 'AT1')), len) + 1;
        let i2 = resolveIndex(b.getFieldValue('WHERE2'), toNum(inputVal(rt, b, 'AT2')), len) + 1;
        if (!len) return [];
        i1 = Math.max(1, Math.min(len, i1)); i2 = Math.max(1, Math.min(len, i2));
        return list.slice(Math.min(i1, i2) - 1, Math.max(i1, i2));
      }
      case 'lists_split': {
        const delim = strOf(inputVal(rt, b, 'DELIM'));
        if (b.getFieldValue('MODE') === 'SPLIT') {
          const s = strOf(inputVal(rt, b, 'INPUT'));
          if (delim === '') return s.split('');
          return s.split(delim);
        }
        const list = listIndexOf(inputVal(rt, b, 'INPUT'));
        return list.map(strOf).join(delim);
      }
      case 'lists_sort': {
        const list = listIndexOf(inputVal(rt, b, 'LIST')).slice();
        const type = b.getFieldValue('TYPE');
        const dir = b.getFieldValue('DIRECTION') === '1' ? 1 : -1;
        if (type === 'NUMERIC') list.sort((a, d) => (toNum(a) - toNum(d)) * dir);
        else list.sort((a, d) => (strOf(a) < strOf(d) ? -1 : strOf(a) > strOf(d) ? 1 : 0) * dir);
        return list;
      }
      case 'lists_reverse': return listIndexOf(inputVal(rt, b, 'LIST')).slice().reverse();
      /* ---- variables / procedures ---- */
      case 'variables_get': return getVar(rt, fieldVar(b));
      case 'procedures_callreturn': return callProcedure(rt, b.getFieldValue('NAME'), callArgs(rt, b));
      default:
        return null;
    }
  }

  /* =====================================================================
     Preview lifecycle
     ===================================================================== */
  function setStatus(kind, extra) {
    const ui = I18N[lang].ui;
    const el = $('statusLine'), rs = $('runState');
    el.classList.remove('err', 'ok');
    rs.classList.remove('running', 'err');
    if (kind === 'running') {
      rs.textContent = ui.statusRunning;
      rs.classList.add('running');
      el.textContent = ui.runHint || ui.statusRunning;
      el.classList.add('ok');
    } else if (kind === 'edited') {
      rs.textContent = ui.statusStopped;
      el.textContent = ui.statusEdited;
    } else if (kind === 'budget') {
      rs.textContent = ui.statusStopped;
      rs.classList.add('err');
      el.textContent = ui.statusBudget;
      el.classList.add('err');
    } else if (kind === 'error') {
      rs.textContent = ui.statusStopped;
      rs.classList.add('err');
      el.textContent = ui.statusErr + (extra ? ': ' + extra : '');
      el.classList.add('err');
    } else if (kind === 'exited') {
      rs.textContent = ui.statusStopped;
      el.textContent = ui.statusExited;
      el.classList.add('ok');
    } else {
      rs.textContent = '—';
      el.textContent = ui.statusIdle;
    }
  }
  function updateReadout(rt) {
    if (!rt) {
      $('roFreq').textContent = '—';
      $('roRssi').textContent = '—';
      $('roSnr').textContent = '—';
      $('roEibi').textContent = '—';
      return;
    }
    $('roFreq').textContent = fmtFreq(rt.freq);
    $('roRssi').textContent = rt.rssi + ' dBµV';
    $('roSnr').textContent = rt.snr + ' dB';
    $('roEibi').textContent = eibiName(rt.freq);
  }
  function stopPreview(resetStatus) {
    if (runTimer) { clearInterval(runTimer); runTimer = null; }
    if (runtime) runtime.running = false;
    runtime = null;
    hideSimToast();
    if (resetStatus) setStatus('idle');
  }
  function handleRuntimeError(rt, e) {
    if (e instanceof ExitSig) {
      stopPreview(false);
      setStatus('exited');
      return;
    }
    stopPreview(false);
    if (e instanceof BudgetSig) setStatus('budget');
    else setStatus('error', e && e.message ? e.message : String(e));
  }
  function runPreview() {
    stopPreview(false);
    clearCanvasBg();
    const prog = collectBlocks();
    const rt = makeRuntime();
    rt.prog = prog;
    rt.running = true;
    runtime = rt;
    registerProcedures(rt);
    try {
      rt.steps = 0;
      for (let i = 0; i < prog.top.length; i++) execChain(rt, prog.top[i]);
      if (prog.start.length) {
        rt.steps = 0;
        for (let i = 0; i < prog.start.length; i++) execChain(rt, prog.start[i].getInputTargetBlock('DO'));
      }
      if (prog.draw.length) {
        rt.steps = 0;
        for (let i = 0; i < prog.draw.length; i++) execChain(rt, prog.draw[i].getInputTargetBlock('DO'));
      }
    } catch (e) {
      handleRuntimeError(rt, e);
      return;
    }
    setStatus('running');
    updateReadout(rt);
    runTimer = setInterval(frameTick, 50);
  }
  function frameTick() {
    const rt = runtime;
    if (!rt || !rt.running) return;
    if (!rt.prog.draw.length) return;
    try {
      rt.steps = 0;
      for (let i = 0; i < rt.prog.draw.length; i++) execChain(rt, rt.prog.draw[i].getInputTargetBlock('DO'));
      updateReadout(rt);
    } catch (e) {
      handleRuntimeError(rt, e);
    }
  }
  function dispatchEvent(kind, dir) {
    if (!runtime || !runtime.running) {
      runPreview();
      if (!runtime || !runtime.running) return;
    }
    const rt = runtime;
    try {
      rt.steps = 0;
      if (kind === 'long') {
        if (!isHoldOn()) {
          /* legacy default: long press exits the add-on */
          stopPreview(false);
          setStatus('exited');
          return;
        }
        for (let i = 0; i < rt.prog.long.length; i++) execChain(rt, rt.prog.long[i].getInputTargetBlock('DO'));
      } else if (kind === 'knob') {
        if (rt.prog.knob.length) {
          rt.env.dir = dir;
          for (let i = 0; i < rt.prog.knob.length; i++) execChain(rt, rt.prog.knob[i].getInputTargetBlock('DO'));
        }
      } else if (kind === 'click') {
        for (let i = 0; i < rt.prog.click.length; i++) execChain(rt, rt.prog.click[i].getInputTargetBlock('DO'));
      }
      if (rt.prog.draw.length) {
        rt.steps = 0;
        for (let i = 0; i < rt.prog.draw.length; i++) execChain(rt, rt.prog.draw[i].getInputTargetBlock('DO'));
      }
      updateReadout(rt);
    } catch (e) {
      handleRuntimeError(rt, e);
    }
  }

  /* =====================================================================
     Language + UI wiring
     ===================================================================== */
  function normalizeLang(v) {
    const s = String(v == null ? '' : v).trim().toLowerCase();
    if (s.indexOf('ko') === 0) return 'ko';
    if (s.indexOf('en') === 0) return 'en';
    return null;
  }
  function getInitialLang() {
    try {
      const m = /[?&]lang=([^&#]*)/.exec(window.location.search || '');
      if (m) {
        const q = normalizeLang(decodeURIComponent(m[1].replace(/\+/g, ' ')));
        if (q) { try { localStorage.setItem(STORE_LANG, q); } catch (e) { /* ignore */ } return q; }
      }
    } catch (e) { /* ignore */ }
    try {
      const saved = normalizeLang(localStorage.getItem(STORE_LANG));
      if (saved) return saved;
    } catch (e) { /* ignore */ }
    return normalizeLang(navigator.language || '') === 'ko' ? 'ko' : 'en';
  }
  function syncLangUrl() {
    try {
      if (!/[?&]lang=/.test(window.location.search || '')) return;
      const url = new URL(window.location.href);
      url.searchParams.set('lang', lang);
      window.history.replaceState(null, '', url.toString());
    } catch (e) { /* ignore */ }
  }
  function captureMsg(src) {
    const fakeRoot = { Blockly: { Msg: {} } };
    new Function(src).call(fakeRoot);
    return fakeRoot.Blockly.Msg;
  }
  async function loadLocaleMessages() {
    const [enSrc, koSrc] = await Promise.all([
      fetch(CDN + 'msg/en.js').then((r) => { if (!r.ok) throw new Error('locale en'); return r.text(); }),
      fetch(CDN + 'msg/ko.js').then((r) => { if (!r.ok) throw new Error('locale ko'); return r.text(); })
    ]);
    localeMsgs.en = captureMsg(enSrc);
    localeMsgs.ko = captureMsg(koSrc);
  }

  function applyLocale(newLang, first) {
    lang = newLang;
    try { localStorage.setItem(STORE_LANG, lang); } catch (e) { /* ignore */ }
    syncLangUrl();
    const dict = I18N[lang];
    Blockly.setLocale(localeMsgs[lang] || {});
    Object.assign(Blockly.Msg, dict.blocks);
    document.documentElement.lang = lang;
    document.title = dict.pageTitle;
    const nodes = document.querySelectorAll('[data-i18n]');
    for (let i = 0; i < nodes.length; i++) {
      const k = nodes[i].getAttribute('data-i18n');
      if (dict.ui[k] !== undefined) nodes[i].textContent = dict.ui[k];
    }
    $('loading').textContent = dict.ui.loading;
    $('langKo').classList.toggle('on', lang === 'ko');
    $('langEn').classList.toggle('on', lang === 'en');
    $('runBtn').title = dict.ui.run;
    $('downloadBtn').title = dict.ui.download;
    if ($('holdWrap')) $('holdWrap').title = dict.ui.holdTip;
    if ($('importBtn')) $('importBtn').title = dict.ui.importTip;

    let state = null;
    if (ws) {
      try { state = Blockly.serialization.workspaces.save(ws); } catch (e) { state = null; }
      ws.dispose();
      ws = null;
    }
    stopPreview(false);
    ws = Blockly.inject('blockly', buildOptions());
    ws.addChangeListener(onWorkspaceChange);
    if (state && !first) {
      suppressChanges = true;
      quietUntil = Date.now() + 300;
      try { Blockly.serialization.workspaces.load(state, ws); } catch (e) { console.error(e); }
      suppressChanges = false;
      if (updateTimer) { clearTimeout(updateTimer); updateTimer = null; }
      updateCode();
      clearCanvasBg();
      updateReadout(null);
      setStatus('idle');
      fitWorkspaceLater();
    } else {
      loadTemplate(currentTemplate);
    }
    refreshIndicators();
    if (!first) setTimeout(() => { try { ws.resize(); } catch (e) { /* ignore */ } }, 30);
  }

  function importStudioData(data, fileName) {
    stopPreview(false);
    const nameEl = $('scriptName');
    if (nameEl) nameEl.value = sanitizeName(data.name || 'my_addon');
    const holdEl = $('holdToggle');
    if (holdEl) holdEl.checked = !!data.hold;
    suppressChanges = true;
    quietUntil = Date.now() + 300;
    if (updateTimer) { clearTimeout(updateTimer); updateTimer = null; }
    let ok = true;
    try {
      ws.clear();
      Blockly.serialization.workspaces.load(data.ws || data.workspace, ws);
    } catch (e) {
      console.error('import failed', e);
      ok = false;
    }
    suppressChanges = false;
    if (!ok) {
      setIoMsg(I18N[lang].ui.importBad, 'err');
      setStatus('error', I18N[lang].ui.importBad);
      return false;
    }
    updateCode();
    clearCanvasBg();
    updateReadout(null);
    setStatus('idle');
    fitWorkspaceLater();
    const shownName = fileName || (sanitizeName($('scriptName').value) + '.lua');
    setIoMsg(tf('importOk', { name: shownName }), 'ok');
    return true;
  }

  function bindUi() {
    $('langKo').addEventListener('click', () => { if (lang !== 'ko') applyLocale('ko', false); });
    $('langEn').addEventListener('click', () => { if (lang !== 'en') applyLocale('en', false); });

    $('templateSelect').addEventListener('change', (e) => {
      currentTemplate = e.target.value;
      loadTemplate(currentTemplate);
    });

    $('scriptName').addEventListener('input', () => {
      if (updateTimer) clearTimeout(updateTimer);
      updateTimer = setTimeout(() => { updateTimer = null; updateCode(); }, 120);
    });

    $('runBtn').addEventListener('click', () => { runPreview(); });
    $('turnL').addEventListener('click', () => dispatchEvent('knob', -1));
    $('turnR').addEventListener('click', () => dispatchEvent('knob', 1));
    $('clickBtn').addEventListener('click', () => dispatchEvent('click'));
    $('longBtn').addEventListener('click', () => dispatchEvent('long'));

    $('holdToggle').addEventListener('change', () => {
      stopPreview(false);
      updateCode();
      clearCanvasBg();
      updateReadout(null);
      setStatus('edited');
    });

    $('importBtn').addEventListener('click', () => { $('importFile').click(); });
    $('importFile').addEventListener('change', async (e) => {
      const file = e.target.files && e.target.files[0];
      e.target.value = '';
      if (!file) return;
      const ui = I18N[lang].ui;
      let text = '';
      try { text = await file.text(); } catch (err) { setIoMsg(ui.importBad, 'err'); return; }
      const data = parseStudioPayload(text);
      if (!data) {
        setIoMsg(ui.importNoStudio, 'err');
        setStatus('error', ui.importNoStudio);
        return;
      }
      if (data.bad || !(data.ws || data.workspace)) {
        setIoMsg(ui.importBad, 'err');
        setStatus('error', ui.importBad);
        return;
      }
      importStudioData(data, file.name);
    });

    $('downloadBtn').addEventListener('click', () => {
      const name = sanitizeName($('scriptName').value) + '.lua';
      const blob = new Blob([codeText], { type: 'text/x-lua;charset=utf-8' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = name;
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 1500);
    });

    $('copyBtn').addEventListener('click', async () => {
      const ui = I18N[lang].ui;
      const btn = $('copyBtn');
      let ok = false;
      try {
        if (navigator.clipboard && navigator.clipboard.writeText) {
          await navigator.clipboard.writeText(codeText);
          ok = true;
        }
      } catch (e) { ok = false; }
      if (!ok) {
        try {
          const ta = document.createElement('textarea');
          ta.value = codeText;
          ta.style.position = 'fixed';
          ta.style.opacity = '0';
          document.body.appendChild(ta);
          ta.select();
          ok = document.execCommand('copy');
          ta.remove();
        } catch (e) { ok = false; }
      }
      btn.textContent = ok ? ui.copied : ui.copyFail;
      setTimeout(() => { btn.textContent = I18N[lang].ui.copy; }, 1300);
    });
  }

  async function init() {
    bindUi();
    lang = getInitialLang();
    document.documentElement.lang = lang;
    try {
      if (!window.Blockly || !Blockly.Lua) throw new Error('Blockly core not loaded');
      await loadLocaleMessages();
    } catch (e) {
      console.error(e);
      const el = $('loading');
      el.classList.add('err');
      el.textContent = I18N[lang].ui.loadFail || 'Failed to load Blockly.';
      return;
    }
    defineFoxBlocks();
    makeTheme();
    initScreen();
    applyLocale(lang, true);
    $('loading').classList.add('hidden');
    window.FoxCloverStudio = {
      getCode: () => codeText,
      getLang: () => lang,
      getTemplate: () => currentTemplate,
      runPreview: () => runPreview(),
      turn: (d) => dispatchEvent('knob', d),
      click: () => dispatchEvent('click'),
      long: () => dispatchEvent('long'),
      isHold: () => isHoldOn(),
      setHold: (v) => {
        const el = $('holdToggle');
        if (el) el.checked = !!v;
        stopPreview(false);
        updateCode();
        clearCanvasBg();
        updateReadout(null);
        setStatus('edited');
      },
      loadTemplate: (k) => { $('templateSelect').value = k; loadTemplate(k); },
      setLang: (l) => applyLocale(l, false),
      importText: (text, fileName) => {
        const ui = I18N[lang].ui;
        const data = parseStudioPayload(text);
        if (!data) return { ok: false, error: ui.importNoStudio };
        if (data.bad || !(data.ws || data.workspace)) return { ok: false, error: ui.importBad };
        return { ok: importStudioData(data, fileName || 'import.lua') };
      },
      getState: () => ({
        name: $('scriptName').value,
        hold: isHoldOn(),
        ws: ws ? Blockly.serialization.workspaces.save(ws) : null
      }),
      getIndicators: () => ({
        luaTag: $('luaTag') ? $('luaTag').textContent : '',
        warn: (!$('holdWarn') || $('holdWarn').hidden) ? '' : $('holdWarn').textContent,
        ioMsg: $('ioMsg') ? $('ioMsg').textContent : '',
        simToast: (!$('simToast') || $('simToast').hidden) ? '' : $('simToast').textContent,
        status: $('statusLine') ? $('statusLine').textContent : ''
      })
    };
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();
})();
