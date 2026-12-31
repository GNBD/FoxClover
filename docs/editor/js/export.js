/*
 * SPDX-License-Identifier: MIT
 * export.js - UI project save/load + .layout export (FoxClover standalone).
 *
 * Standalone (Netlify) workflow:
 *   1) ED.downloadLayout()  -> <name>.layout  (UIR1 text, firmware ui_runtime.c)
 *   2) ED.exportPack()      -> <name>.mrpack  (JSON project, editor save)
 *   3) ED.load(...)         -> accepts .mrpack JSON or .layout text (MRRuntime.parse)
 */
Object.assign(ED, {
  /* radio-safe file name: /^[A-Za-z0-9_-]{1,24}$/ (ui_runtime_valid_name) */
  layoutName() {
    let n = (document.getElementById("projName").value || "my-ui").trim()
      .replace(/[^A-Za-z0-9_-]+/g, "-")
      .replace(/^-+|-+$/g, "")
      .slice(0, 24);
    return n || "my-ui";
  },

  pack() {
    if (this.project.layouts) this.syncLayout();
    if (window.Colors) Colors.palette();
    const base = {
      format: MRSchema.FORMAT,
      schemaVersion: MRSchema.SCHEMA_VERSION,
      manifest: {
        name: (document.getElementById("projName").value || "my-ui").trim(),
        version: "0.1.0",
        author: "",
        license: "MIT",
        license_accepted: true,
        created: new Date().toISOString(),
        generator: "FoxClover UI Editor",
      },
      target: { board: "ESP32-S3-N16R8", firmware: "FoxClover" },
      ui: {
        bg: this.project.bg,
        items: this.project.items,
        layouts: this.project.layouts || null,
        activeMode: this.activeLayout(),
        palette: this.project.palette || null,
      },
      meta: {},
    };
    return MRProject.normalize(base);
  },

  load(pack) {
    if (!pack || (!pack.ui && !pack.manifest)) return false;
    this.lastLoadErrors = null;
    const chk = MRValidate.validateProject(pack, {});
    if (!chk.ok) {
      this.lastLoadErrors = chk.errors;
      return false;
    }
    this.snapshot();
    const n = chk.project;
    const ui = n.ui;
    const layouts = ui.layouts || null;
    const active = (layouts && MRSchema.LAYOUTS.indexOf(ui.activeMode) >= 0)
      ? ui.activeMode : "FM";
    this.project = {
      bg: ui.bg || "bg",
      items: layouts ? (layouts[active] || []) : (ui.items || []),
      layouts,
      activeMode: active,
      palette: ui.palette || null,
      meta: {},
    };
    this.project.items.forEach((w) => this.ensureUid(w));
    if (layouts) {
      for (const k of this.layoutKeys) {
        (layouts[k] || []).forEach((w) => this.ensureUid(w));
      }
    }
    this.pmode = Math.max(0, this.layoutKeys.indexOf(active));
    if (window.Colors) Colors.palette();
    document.getElementById("projName").value = n.manifest.name || "my-ui";
    this.setSel(-1);
    this.dirty = false;
    this.uiDirty();
    return true;
  },

  /* ---------- .layout (firmware UIR1 runtime format) ---------- */
  exportLayout() {
    return MRRuntime.generate(this.pack());
  },

  downloadLayout() {
    const name = this.layoutName();
    const text = this.exportLayout();
    const blob = new Blob([text], { type: "text/plain;charset=utf-8" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = name + ".layout";
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1500);
    this.dirty = false;
    this.uiDirty();
    return { name: name + ".layout", bytes: text.length, widgets: text.split("\n").filter((l) => l && l !== "UIR1" && !l.startsWith("PAL\t") && !l.startsWith("#")).length };
  },

  /* ---------- .mrpack (JSON project) ---------- */
  exportPack() {
    const pack = this.pack();
    const blob = new Blob([JSON.stringify(pack, null, 2)], { type: "application/json" });
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = this.layoutName() + ".mrpack";
    a.click();
    URL.revokeObjectURL(a.href);
    this.dirty = false;
    this.uiDirty();
  },

  /* accepts .layout text or a JSON project string; returns {ok, error} */
  importText(text, fileName) {
    if (typeof text !== "string") return { ok: false, error: "empty" };
    const trimmed = text.replace(/^\uFEFF/, "").trimStart();
    if (trimmed.startsWith("{")) {
      let obj;
      try { obj = JSON.parse(trimmed); } catch (e) { return { ok: false, error: e.message }; }
      if (!this.load(obj)) return { ok: false, error: "invalid", errors: this.lastLoadErrors || [] };
      return { ok: true, kind: "project" };
    }
    if (trimmed.startsWith("UIR1") || /^\d+\t-?\d+\t/.test(trimmed)) {
      const pack = MRRuntime.parse(text);
      if (!pack) return { ok: false, error: "layout parse error" };
      const base = (fileName || "").replace(/\.layout$/i, "").replace(/[^A-Za-z0-9_-]+/g, "-").slice(0, 24);
      if (base) pack.manifest.name = base;
      if (!this.load(pack)) return { ok: false, error: "invalid", errors: this.lastLoadErrors || [] };
      return { ok: true, kind: "layout" };
    }
    return { ok: false, error: "unknown format" };
  },

  exportC() {
    return MRLayoutC.generate(this.pack()).content;
  },

  downloadC() {
    const blob = new Blob([this.exportC()], { type: "text/plain" });
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = "ui_custom_layout.h";
    a.click();
    URL.revokeObjectURL(a.href);
    this.dirty = false;
    this.uiDirty();
  },
});
