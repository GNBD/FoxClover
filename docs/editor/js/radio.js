/*
 * SPDX-License-Identifier: MIT
 * radio.js - optional talk to the firmware UI storage API.
 *
 * Firmware endpoints (main/ui_web.c):
 *   GET  /api/ui/list
 *   POST /api/ui/save?name=&overwrite=
 *   GET  /api/ui/project?name=
 *   POST /api/ui/project?name=
 *   POST /api/ui/activate?name=
 *   POST /api/ui/delete?name=
 *
 * Standalone (Netlify HTTPS) mode: no radio origin is configured by default,
 * so nothing here touches the network. The recommended path is:
 *   Download .layout -> radio Web UI Files (/flash/ui) -> Theme -> Custom Layout.
 * If the page is served over plain HTTP next to the radio (same origin, e.g.
 * http://192.168.4.1/editor/ on a local copy), an origin can be set manually —
 * browsers block HTTPS pages from calling http:// radios (mixed content).
 */
const Radio = {
  origin: "",
  current: null,

  init() {
    let saved = "";
    try { saved = localStorage.getItem("fc.radioBase") || ""; } catch (e) { saved = ""; }
    this.origin = this.normalizeOrigin(saved);
    return this.origin;
  },

  normalizeOrigin(u) {
    u = String(u || "").trim();
    if (!u) return "";
    if (!/^https?:\/\//i.test(u)) u = "http://" + u;
    try {
      const parsed = new URL(u);
      if (!/^https?:$/.test(parsed.protocol)) return "";
      return parsed.origin;
    } catch (e) { return ""; }
  },

  hasOrigin() { return !!this.origin; },

  setOrigin(u) {
    this.origin = this.normalizeOrigin(u);
    try {
      if (this.origin) localStorage.setItem("fc.radioBase", this.origin);
      else localStorage.removeItem("fc.radioBase");
    } catch (e) { /* ignore */ }
    return this.origin;
  },

  /* absolute URL on the radio origin, e.g. Radio.originUrl("/api/exlu/list") */
  originUrl(path) { return this.origin + path; },

  apiUrl(path) { return this.origin + "/api/ui" + path; },

  nameOk(name) {
    return /^[A-Za-z0-9_-]{1,24}$/.test(name || "");
  },

  async json(res) {
    let data = null;
    try { data = await res.json(); } catch (e) { data = null; }
    if (!res.ok) {
      const msg = data && (data.error || data.message) ? (data.error || data.message) : ("HTTP " + res.status);
      throw new Error(msg);
    }
    return data;
  },

  async request(path, opts) {
    if (!this.origin) throw new Error("no radio");
    let res;
    try {
      res = await fetch(this.apiUrl(path), opts);
    } catch (e) {
      throw new Error("radio unreachable");
    }
    return this.json(res);
  },

  async list() {
    return this.request("/list", { cache: "no-store" });
  },

  async save(project, name, overwrite) {
    if (!this.nameOk(name)) throw new Error("invalid name");
    if (!this.origin) throw new Error("no radio");
    const layout = MRRuntime.generate(project);
    const q = "?name=" + encodeURIComponent(name) + (overwrite ? "&overwrite=1" : "");
    await this.request("/save" + q, {
      method: "POST",
      headers: { "Content-Type": "text/plain" },
      body: layout,
    });
    await this.request("/project?name=" + encodeURIComponent(name), {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(project),
    });
    await this.request("/activate?name=" + encodeURIComponent(name), { method: "POST", body: "" });
    this.current = name;
    return true;
  },

  async load(name) {
    if (!this.nameOk(name)) throw new Error("invalid name");
    const pack = await this.request("/project?name=" + encodeURIComponent(name), { cache: "no-store" });
    if (!ED.load(pack)) throw new Error("project rejected");
    this.current = name;
    if (window.Colors) Colors.render();
    await this.activate(name);
    return true;
  },

  async activate(name) {
    if (!this.nameOk(name)) throw new Error("invalid name");
    await this.request("/activate?name=" + encodeURIComponent(name), { method: "POST", body: "" });
    this.current = name;
    return true;
  },

  async remove(name) {
    if (!this.nameOk(name)) throw new Error("invalid name");
    await this.request("/delete?name=" + encodeURIComponent(name), { method: "POST", body: "" });
    if (this.current === name) this.current = null;
    return true;
  },
};

window.Radio = Radio;
