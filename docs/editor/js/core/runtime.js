/*
 * SPDX-License-Identifier: MIT
 * runtime.js - compact runtime layout format for the firmware.
 *
 * Tab separated: type x y w h modes fill stroke color font align bind chip max <TAB> text
 * The firmware parser lives in main/ui_runtime.c.
 * FoxClover 2.2.0 standalone editor adds parse() so a downloaded .layout can be
 * imported back into the editor without changing the UIR1 format.
 */
(function (root, factory) {
  const api = factory();
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  if (root) root.MRRuntime = api;
})(typeof globalThis !== "undefined" ? globalThis : this, function () {
  const TYPE = { rect: 0, text: 1, bar: 2, line: 3, freq: 4, rsq: 5, rds: 6, sig: 7, bandmap: 8, menu: 10, wifi: 11, decode: 12, batt_icon: 13 };
  const COLOR = { bg: 0, panel: 1, fg: 2, muted: 3, line: 4, accent: 5, accenth: 6,
    ok: 7, warn: 8, red: 9, track: 10, hsel: 11, none: 12 };
  const FONT = { tiny: 0, small: 1, large: 2 };
  const ALIGN = { l: 0, c: 1, r: 2 };
  const BIND = [
    "none", "freq", "mode", "band", "rssi", "snr", "clock", "date", "ps", "rt",
    "pty", "preset", "pname", "ats", "batt", "vol", "bw", "step", "bfo",
    "agc", "sm", "afc", "avc", "sq", "stereo", "line1", "line2", "line3",
    "eibi", "toast", "wifi", "status", "battv", "sleep", "dec_level",
  ];
  const PALETTE_KEYS = ["bg", "panel", "hl", "hsel", "cell", "line", "track",
    "fg", "muted", "accent", "accenth", "gold", "ok", "warn", "red", "blue"];

  /* reverse tables for parse() — keep in sync with ui_runtime.c / ui_custom.h */
  const TYPE_BY_ID = [];
  for (const k of Object.keys(TYPE)) TYPE_BY_ID[TYPE[k]] = k;
  const COLOR_BY_ID = [];
  for (const k of Object.keys(COLOR)) COLOR_BY_ID[COLOR[k]] = k;
  const FONT_BY_ID = ["tiny", "small", "large"];
  const ALIGN_BY_ID = ["l", "c", "r"];

  function rgb565(hex) {
    const m = /^#?([0-9a-fA-F]{6})$/.exec(hex || "");
    if (!m) return 0;
    const n = parseInt(m[1], 16);
    const r = (n >> 16) & 255, g = (n >> 8) & 255, b = n & 255;
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
  }

  function hexFrom565(v) {
    const r5 = (v >> 11) & 31, g6 = (v >> 5) & 63, b5 = v & 31;
    const r = (r5 << 3) | (r5 >> 2);
    const g = (g6 << 2) | (g6 >> 4);
    const b = (b5 << 3) | (b5 >> 2);
    const h = (x) => x.toString(16).padStart(2, "0");
    return "#" + h(r) + h(g) + h(b);
  }

  function layerOf(w, depth, pool) {
    depth = depth || 0;
    if (w.parent && depth < 5) {
      const p = pool.find((x) => x.uid === w.parent);
      if (p && p !== w) return layerOf(p, depth + 1, pool);
    }
    return w.z == null ? 0 : w.z;
  }
  function sortedFor(items) {
    return (items || [])
      .map((w, i) => ({ w, i, z: layerOf(w, 0, items) }))
      .sort((a, b) => (a.z - b.z) || (a.i - b.i))
      .map((x) => x.w);
  }
  function clean(s) {
    let v = String(s == null ? "" : s).replace(/[\t\r\n]+/g, " ");
    if (typeof TextEncoder !== "undefined") {
      const enc = new TextEncoder();
      while (enc.encode(v).length > 63) v = v.slice(0, -1);
    } else {
      v = v.slice(0, 63);
    }
    return v;
  }

  function line(w, forceMode) {
    const t = TYPE[w.t];
    if (t == null || w.hidden) return null;
    if (w.t === "menu") {
      return [10, Math.round(w.x), Math.round(w.y), Math.round(w.w), Math.round(w.h),
        7, 0, 0, 0, 0, w.orient === "h" ? 1 : 0, w.kind === "settings" ? 1 : 0,
        0, 0, 100].join("\t") + "\t";
    }
    const mode = forceMode || (w.modes == null ? 7 : w.modes);
    const bind = BIND.indexOf(w.bind);
    const events = w.events && typeof w.events === "object"
      ? Object.keys(w.events)
          .filter((k) => w.events[k])
          .map((k) => k + "=" + w.events[k])
          .join(",")
      : "";
    return [
      t, Math.round(w.x), Math.round(w.y), Math.round(w.w), Math.round(w.h),
      mode,
      COLOR[w.fill] != null ? COLOR[w.fill] : 0,
      COLOR[w.stroke] != null ? COLOR[w.stroke] : 0,
      COLOR[w.color] != null ? COLOR[w.color] : 0,
      FONT[w.font || w.size] != null ? FONT[w.font || w.size] : 0,
      ALIGN[w.align] != null ? ALIGN[w.align] : 0,
      bind >= 0 ? bind : 0,
      w.chip ? 1 : 0,
      w.max || 0,
      Math.max(50, Math.min(200, Math.round(w.scale || 100))),
      w.uid || 0,
      events,
    ].join("\t") + "\t" + clean(w.text);
  }

  function generate(project) {
    const out = ["UIR1"];
    const pal = project.ui && project.ui.palette;
    if (pal) {
      out.push("PAL\t" + PALETTE_KEYS.map((k) => rgb565(pal[k])).join("\t"));
    }
    const layouts = project.ui && project.ui.layouts;
    if (layouts) {
      const masks = { FM: 1, AM: 2, SSB: 4 };
      for (const k of ["FM", "AM", "SSB"]) {
        for (const w of sortedFor(layouts[k] || [])) {
          const ln = line(w, masks[k]);
          if (ln) out.push(ln);
        }
      }
    } else {
      for (const w of sortedFor((project.ui && project.ui.items) || [])) {
        const ln = line(w, 0);
        if (ln) out.push(ln);
      }
    }
    return out.join("\n") + "\n";
  }

  /* ---------- parse: UIR1 text -> UI project (for Import .layout) ---------- */
  function intField(s) {
    if (s == null || !/^-?\d+$/.test(s.trim())) return null;
    return parseInt(s, 10);
  }

  function parse(text) {
    if (typeof text !== "string") return null;
    if (text.charCodeAt(0) === 0xFEFF) text = text.slice(1);
    const lines = text.replace(/\r/g, "").split("\n");
    const layouts = { FM: [], AM: [], SSB: [] };
    const shared = [];        /* modes == 0 lines: one layout for all modes */
    let anyMasked = false;
    let palette = null;
    let count = 0;
    let sawUir = false;

    for (const ln of lines) {
      if (!ln || ln[0] === "#") continue;
      if (ln === "UIR1") { sawUir = true; continue; }
      if (ln.indexOf("PAL\t") === 0) {
        const toks = ln.slice(4).split("\t");
        if (toks.length !== PALETTE_KEYS.length) return null;
        palette = {};
        for (let i = 0; i < toks.length; i++) {
          const v = intField(toks[i]);
          if (v == null || v < 0 || v > 65535) return null;
          palette[PALETTE_KEYS[i]] = hexFrom565(v);
        }
        continue;
      }
      const f = ln.split("\t");
      const tabs = f.length - 1;
      if (tabs !== 14 && tabs !== 15 && tabs !== 17) return null;
      const nnum = (tabs === 17) ? 15 : tabs;
      const v = [];
      for (let i = 0; i < nnum; i++) {
        const x = intField(f[i]);
        if (x == null) return null;
        v.push(x);
      }
      if (v[0] < 0 || v[0] > 13 || TYPE_BY_ID[v[0]] == null) return null;
      if (v[3] < 1 || v[3] > 320 || v[4] < 1 || v[4] > 170) return null;
      const t = TYPE_BY_ID[v[0]];
      const w = {
        t,
        x: v[1], y: v[2], w: v[3], h: v[4],
        modes: Math.max(0, Math.min(7, v[5] | 0)),
      };
      const fill = COLOR_BY_ID[v[6]];
      const stroke = COLOR_BY_ID[v[7]];
      const color = COLOR_BY_ID[v[8]];
      if (fill && (fill !== "bg" || t === "rect")) w.fill = fill;
      if (stroke && stroke !== "bg") w.stroke = stroke;
      if (color && color !== "bg") w.color = color;
      w.font = FONT_BY_ID[v[9]] || "tiny";
      w.align = ALIGN_BY_ID[v[10]] || "l";
      const bindName = BIND[v[11]];
      if (v[11] > 0 && bindName && bindName !== "none") w.bind = bindName;
      if (v[12] === 1) w.chip = 1;
      if (v[13] > 0) w.max = v[13];

      let textField = f[tabs];
      if (t === "menu") {
        w.orient = v[10] === 1 ? "h" : "v";
        w.kind = v[11] === 1 ? "settings" : "menu";
        w.fill = w.stroke = w.color = undefined;
        w.font = w.align = undefined;
        w.bind = undefined;
        w.chip = undefined;
        w.max = undefined;
        w.text = undefined;
        if (tabs === 15 || tabs === 17) w.scale = v[14];
      } else {
        if (tabs === 15 || tabs === 17) {
          if (v[14] < 50 || v[14] > 200) return null;
          w.scale = v[14];
        }
        if (tabs === 17) {
          const uid = intField(f[15]);
          if (uid == null || uid < 0 || uid > 65535) return null;
          if (uid > 0) w.uid = uid;
          if (f[16]) {
            const ev = {};
            for (const kv of f[16].split(",")) {
              const i = kv.indexOf("=");
              if (i > 0) ev[kv.slice(0, i)] = kv.slice(i + 1);
            }
            if (Object.keys(ev).length) w.events = ev;
          }
          textField = f[17];
        }
        if (textField) w.text = textField;
      }

      const m = w.modes;
      if (m === 0 || m === 7) {
        /* UC_M_* 0/7 = every mode: keep it as the shared (non-per-mode) layout,
           exactly how the editor exports a single-layout project (modes=7). */
        delete w.modes;
        shared.push(w);
      } else {
        anyMasked = true;
        if (m & 1) layouts.FM.push(w);
        if (m & 2) layouts.AM.push(w);
        if (m & 4) layouts.SSB.push(w);
      }
      count++;
    }

    if (!count && !sawUir) return null;
    if (!count) return null;

    return {
      format: "gnbd-ui-project",
      schemaVersion: 1,
      manifest: {
        name: "my-ui",
        version: "0.1.0",
        author: "",
        license: "MIT",
        license_accepted: true,
        created: new Date().toISOString(),
        generator: "FoxClover UI Editor",
      },
      target: { board: "ESP32-S3-N16R8", firmware: "FoxClover" },
      ui: {
        bg: "bg",
        items: anyMasked ? layouts.FM : shared,
        layouts: anyMasked ? layouts : null,
        activeMode: "FM",
        palette,
      },
      meta: {},
      importedFrom: "layout",
    };
  }

  return { generate, parse, TYPE, COLOR, FONT, ALIGN, BIND, PALETTE_KEYS };
});
