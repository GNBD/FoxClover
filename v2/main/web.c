/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Embedded web UI and HTTP API.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <sys/stat.h>
#include <dirent.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "mbedtls/sha256.h"
#include "mbedtls/base64.h"
#include "esp_littlefs.h"
#include "audio.h"
#include "app.h"
#include "ui_web.h"
#include "display.h"
#include "flashfs.h"
#include "addons.h"
#include "addon_web.h"
#include "audio_stream.h"
#include "web_ui.h"
#include "ui_queue.h"

/* HTTP handlers run sequentially in one task, so share a single page buffer.
   40 KB 를 내부 DRAM 에 두면 Wi-Fi/BLE 까지 켰을 때 애드온 태스크 스택이
   들어갈 자리가 모자라므로 PSRAM 에서 한 번만 잡는다. */
#define WEB_PAGE_MAX 40960
static char *s_page;

static char *web_page(void)
{
    if (!s_page) {
        s_page = (char *)heap_caps_malloc(WEB_PAGE_MAX,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_page) {
            s_page = (char *)heap_caps_malloc(WEB_PAGE_MAX, MALLOC_CAP_8BIT);
        }
        if (s_page) {
            s_page[0] = '\0';
        }
    }
    return s_page;
}
#define page (web_page())

void json_escape(char *dst, size_t n, const char *src)
{
    size_t o = 0;
    if (n == 0) {
        return;
    }
    for (; src && *src && o + 2 < n; ++src) {
        unsigned char c = (unsigned char)*src;
        if (c == '"' || c == '\\') {
            dst[o++] = '\\';
            dst[o++] = (char)c;
        } else if (c < 0x20) {
            dst[o++] = ' ';
        } else {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
}

void html_escape(char *dst, size_t n, const char *src)
{
    size_t o = 0;
    if (n == 0) {
        return;
    }
    for (; src && *src && o + 6 < n; ++src) {
        switch (*src) {
        case '&':  memcpy(dst + o, "&amp;", 5);  o += 5; break;
        case '<':  memcpy(dst + o, "&lt;", 4);   o += 4; break;
        case '>':  memcpy(dst + o, "&gt;", 4);   o += 4; break;
        case '"':  memcpy(dst + o, "&quot;", 6); o += 6; break;
        case '\'': memcpy(dst + o, "&#39;", 5);  o += 5; break;
        default:   dst[o++] = *src; break;
        }
    }
    dst[o] = '\0';
}

#define WEB_UI_VERSION "2.2.13"

#define WEB_THEME_HEAD \
    "<meta name='color-scheme' content='dark'>" \
    "<script>try{var a=localStorage.getItem('fcAccent');" \
    "if(a==='lavender'||a==='blue'||a==='amber')document.documentElement.dataset.accent=a;}" \
    "catch(e){}</script>"

/* FoxClover 2.2.0 공통 브랜드 헤더: Option C 엠블럼 + 투톤 워드마크 + 버전 칩.
   % 지정자가 없으므로 기존 snprintf 인자 목록을 바꾸지 않는다. */
#define WEB_BRAND_HTML \
    "<div class='fbrand'><span class='fmark'>" \
    "<svg width='26' height='26' viewBox='0 0 24 24' fill='none' stroke='#BAACF0' " \
    "stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>" \
    "<path d='M5 11L8 4L12 8L16 4L19 11'/>" \
    "<circle cx='7.5' cy='14' r='2.4' fill='#66C973' stroke='none'/>" \
    "<circle cx='12' cy='14' r='2.4' fill='#66C973' stroke='none'/>" \
    "<circle cx='10' cy='17' r='2.4' fill='#66C973' stroke='none'/>" \
    "<circle cx='14' cy='17' r='2.4' fill='#66C973' stroke='none'/>" \
    "<circle cx='12' cy='15.5' r='2.2' fill='#66C973' stroke='none'/>" \
    "</svg></span><span class='fword'><span class='ffox'>Fox</span>" \
    "<span class='fclov'>Clover</span></span>" \
    "<span class='fver'>" WEB_UI_VERSION "</span></div>"

/* All pages share this one inline FoxClover stylesheet: #0B121C dark navy,
   #142030 cards, #243347 borders, Fox #BAACF0 / Clover #66C973 accents.
   Zero external fonts/CDNs. */
static const char WEB_STYLE[] =
    ":root{--bg:#0B121C;--glow:#13233A;--card:#142030;--card2:#101B29;--text:#E8EDF5;--muted:#8A97AB;"
    "--line:#243347;--accent:#66C973;--accent-soft:rgba(102,201,115,.15);--danger:#FF7A7A;"
    "--danger-soft:rgba(255,122,122,.14);--chip:#1B2A3D;--round-text:#D5DEEA;--fox:#BAACF0;"
    "--clover:#66C973;--track:#1C2B3D;--navbg:rgba(11,18,28,.92);--nav-muted:#7D8A9C;"
    "--topbg:rgba(11,18,28,.88);--backdrop:rgba(0,0,0,.62);--handle:#3A4553;--iconbg:#1B2A3D;"
    "--icontext:#C7D2E0;--shadow:0 10px 30px rgba(0,0,0,.35);color-scheme:dark}"
    "html[data-accent=lavender]{--accent:#BAACF0;--accent-soft:rgba(186,172,240,.16)}"
    "html[data-accent=blue]{--accent:#5FA8E8;--accent-soft:rgba(95,168,232,.17)}"
    "html[data-accent=amber]{--accent:#E8B04C;--accent-soft:rgba(232,176,76,.17)}"
    "*{box-sizing:border-box}html{-webkit-text-size-adjust:100%}"
    "body{margin:0;padding:0 0 104px;color:var(--text);line-height:1.45;"
    "font-family:system-ui,-apple-system,'Segoe UI',Roboto,'Noto Sans KR','Malgun Gothic',sans-serif;"
    "background:radial-gradient(120% 70% at 50% -10%,var(--glow) 0%,var(--bg) 58%) fixed}"
    "a{color:var(--accent);text-decoration:none}"
    ".top{position:sticky;top:0;z-index:9;display:flex;align-items:center;gap:10px;"
    "padding:14px 18px 12px;background:var(--topbg);"
    "backdrop-filter:blur(16px);-webkit-backdrop-filter:blur(16px);border-bottom:1px solid var(--line)}"
    ".fbrand{display:flex;align-items:center;gap:9px;flex:1;min-width:0}"
    ".fmark{width:36px;height:36px;border-radius:10px;background:var(--card);border:1px solid var(--line);"
    "display:inline-flex;align-items:center;justify-content:center;flex:0 0 auto}"
    ".fword{font-size:23px;font-weight:800;letter-spacing:-.5px;line-height:1;white-space:nowrap}"
    ".ffox{color:var(--fox)}.fclov{color:var(--clover)}"
    ".fver{font-size:11px;font-weight:700;color:var(--muted);border:1px solid var(--line);"
    "border-radius:999px;padding:2px 8px;white-space:nowrap}"
    ".brand{font-size:22px;font-weight:800;letter-spacing:-.5px}"
    ".pill{display:inline-flex;align-items:center;gap:6px;font-size:11px;"
    "font-weight:700;background:var(--accent-soft);color:var(--accent);"
    "border-radius:99px;padding:6px 12px;white-space:nowrap}"
    ".pill.gray{background:var(--chip);color:var(--muted)}"
    ".wrap{max-width:680px;margin:0 auto;padding:4px 16px 0}"
    ".card{background:linear-gradient(180deg,var(--card) 0%,var(--card2) 100%);"
    "border:1px solid var(--line);border-radius:20px;padding:18px;margin-bottom:12px;box-shadow:var(--shadow)}"
    ".hero{text-align:center;padding:24px 18px 20px}"
    ".freq{font-size:44px;font-weight:800;letter-spacing:-1.5px;line-height:1.1}"
    ".chips{display:flex;justify-content:center;gap:8px;flex-wrap:wrap;margin-top:10px}"
    ".chip{background:var(--accent-soft);color:var(--accent);font-size:12px;"
    "font-weight:700;padding:5px 12px;border-radius:99px}"
    ".chip.gray{background:var(--chip);color:var(--muted)}"
    ".station{min-height:18px;margin-top:10px;font-size:13px;font-weight:600;color:var(--muted)}"
    ".grid3{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;text-align:center}"
    ".metric{padding:6px 2px}.metric .v{font-size:19px;font-weight:800;letter-spacing:-.3px}"
    ".metric .k{font-size:10px;font-weight:700;color:var(--muted);letter-spacing:.6px;margin-top:4px}"
    ".sec{font-size:11px;font-weight:800;color:var(--muted);letter-spacing:.12em;margin:0 0 10px}"
    ".btns{display:flex;flex-wrap:wrap;gap:8px}"
    ".btn{display:inline-flex;align-items:center;justify-content:center;gap:6px;"
    "padding:11px 14px;border:1px solid var(--line);border-radius:13px;background:var(--card2);"
    "color:var(--text);font-size:13px;font-weight:700;cursor:pointer;text-decoration:none;"
    "font-family:inherit;touch-action:manipulation}"
    ".btn:active{transform:scale(.98)}"
    ".btn.primary{background:var(--accent);border-color:var(--accent);color:#07130A}"
    ".btn.soft{background:var(--accent-soft);border-color:transparent;color:var(--accent)}"
    ".btn.danger{background:var(--danger-soft);border-color:transparent;color:var(--danger)}"
    ".field{display:flex;gap:8px}"
    "input,select{width:100%;padding:12px 13px;border:1px solid var(--line);border-radius:13px;"
    "background:var(--card2);color:var(--text);font-size:14px;outline:none;font-family:inherit}"
    "input:focus,select:focus{border-color:var(--accent);box-shadow:0 0 0 2px var(--accent-soft)}"
    "input[type=range]{padding:0;background:transparent;accent-color:var(--accent);height:28px}"
    "input[type=radio]{width:20px;height:20px;flex:0 0 auto;padding:0;margin:0;accent-color:var(--accent)}"
    ".chipbtn{border:1px solid var(--line);border-radius:12px;padding:9px 13px;background:var(--card2);"
    "color:var(--muted);font-size:12px;font-weight:800;cursor:pointer;font-family:inherit}"
    ".chipbtn.on{background:var(--accent-soft);border-color:var(--accent);color:var(--accent)}"
    ".rowline{display:flex;align-items:center;justify-content:space-between;gap:10px;"
    "padding:11px 0;border-bottom:1px solid var(--line);font-size:14px}"
    ".rowline:last-child{border-bottom:0}.rowline .k{color:var(--muted);font-weight:600}"
    ".rowline .v{font-weight:700;text-align:right;word-break:break-all}"
    ".setrow{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:9px 0}"
    ".setrow .k{color:var(--muted);font-weight:600;font-size:14px}.setrow .v{font-weight:700;font-size:14px}"
    ".setrow select{width:auto;min-width:112px;padding:9px 12px;border-radius:12px;font-size:14px;font-weight:700;text-align:right}"
    ".hint{color:var(--muted);font-size:12px;margin-top:8px}"
    ".switch{position:relative;display:inline-block;width:46px;height:26px;flex:0 0 auto}"
    ".switch input{opacity:0;width:0;height:0}"
    ".slider{position:absolute;cursor:pointer;top:0;left:0;right:0;bottom:0;background:var(--track);"
    "border-radius:999px;transition:.2s}"
    ".slider:before{content:'';position:absolute;height:20px;width:20px;left:3px;top:3px;background:#fff;"
    "border-radius:50%;transition:.2s;box-shadow:0 1px 3px rgba(0,0,0,.25)}"
    ".switch input:checked+.slider{background:var(--accent)}"
    ".switch input:checked+.slider:before{transform:translateX(20px)}"
    ".fold{padding:0;overflow:hidden}"
    ".fold>summary{list-style:none;display:flex;align-items:center;justify-content:space-between;"
    "padding:16px 18px;cursor:pointer;-webkit-tap-highlight-color:transparent}"
    ".fold>summary::-webkit-details-marker{display:none}"
    ".fold>summary .sec{margin:0}.foldbody{padding:0 18px 18px}"
    ".chev{width:9px;height:9px;border-right:2px solid var(--nav-muted);border-bottom:2px solid var(--nav-muted);"
    "transform:rotate(45deg);margin:-4px 4px 0 0;transition:transform .2s ease}"
    ".fold[open] .chev{transform:rotate(-135deg);margin-top:4px}"
    ".item{display:flex;align-items:center;gap:12px;padding:13px 0;border-bottom:1px solid var(--line)}"
    ".item:last-child{border-bottom:0}"
    ".item .pick{display:flex;align-items:center;gap:12px;flex:1;min-width:0;color:inherit}"
    ".item .num{flex:0 0 42px;height:42px;border-radius:12px;background:var(--accent-soft);color:var(--accent);"
    "font-size:12px;font-weight:800;display:flex;align-items:center;justify-content:center}"
    ".item .txt{display:flex;flex-direction:column;min-width:0}"
    ".item .txt b{font-size:15px;letter-spacing:-.2px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
    ".item .txt small{color:var(--muted);font-size:12px;font-weight:600}"
    ".item .del{font-size:12px;font-weight:700;color:var(--danger);background:var(--danger-soft);"
    "border-radius:10px;padding:7px 10px}"
    ".nmf{display:flex;align-items:center;gap:6px;margin:-8px 0 12px}"
    ".nmf input{flex:1;min-width:0;border:1px solid var(--line);border-radius:10px;padding:8px 10px;font-size:13px;"
    "background:var(--card2);color:inherit}"
    ".addp{display:flex;gap:8px;flex-wrap:wrap;margin-top:6px}"
    ".addp select,.addp input{flex:1 1 84px;min-width:0;border:1px solid var(--line);border-radius:10px;"
    "padding:9px 10px;font-size:13px;background:var(--card2);color:inherit}"
    ".addp .btn{flex:0 0 auto}"
    ".err{padding:10px 12px;border-radius:10px;background:var(--danger-soft);color:var(--danger);"
    "font-size:13px;font-weight:600;margin-bottom:10px}"
    ".ap{display:flex;align-items:center;gap:10px;padding:12px 0;border-bottom:1px solid var(--line);"
    "font-size:14px;font-weight:600}"
    ".ap:last-child{border-bottom:0}.ap .rssi{margin-left:auto;color:var(--muted);font-size:12px;font-weight:600}"
    ".sub{color:var(--muted);font-size:13px;margin-top:6px}"
    ".empty{padding:24px 0;text-align:center;color:var(--muted);font-size:14px}"
    ".bottom{position:fixed;left:0;right:0;bottom:0;z-index:20;display:flex;justify-content:space-around;"
    "background:var(--navbg);backdrop-filter:blur(16px);-webkit-backdrop-filter:blur(16px);"
    "border-top:1px solid var(--line);padding:8px 8px calc(8px + env(safe-area-inset-bottom))}"
    ".nav{display:flex;flex-direction:column;align-items:center;gap:3px;min-width:56px;padding:6px 8px;"
    "border-radius:14px;color:var(--nav-muted);font-size:10px;font-weight:700;text-decoration:none}"
    ".nav svg{width:24px;height:24px;fill:none;stroke:currentColor;stroke-width:1.9;stroke-linecap:round;stroke-linejoin:round}"
    ".nav.on{background:var(--accent-soft);color:var(--accent)}"
    ".modal{position:fixed;inset:0;z-index:40;display:none}.modal.open{display:block}"
    ".modal .backdrop{position:absolute;inset:0;background:var(--backdrop);opacity:0;transition:opacity .22s ease}"
    ".modal.open .backdrop{opacity:1}"
    ".sheet{position:absolute;left:0;right:0;bottom:0;max-height:88vh;overflow:auto;background:var(--card);"
    "border:1px solid var(--line);border-radius:24px 24px 0 0;"
    "padding:10px 20px calc(26px + env(safe-area-inset-bottom));transform:translateY(100%);"
    "transition:transform .26s ease;-webkit-overflow-scrolling:touch}"
    ".modal.open .sheet{transform:translateY(0)}"
    ".handle{width:36px;height:4px;border-radius:99px;background:var(--handle);margin:6px auto 14px}"
    ".sheet-head{display:flex;align-items:center;justify-content:space-between;margin-bottom:8px}"
    ".sheet-head h2{font-size:20px;margin:0;letter-spacing:-.4px}"
    ".iconbtn{width:36px;height:36px;border:0;border-radius:50%;background:var(--iconbg);color:var(--icontext);"
    "font-size:21px;line-height:1;cursor:pointer;font-family:inherit}"
    ".netlist{margin-top:2px}"
    ".hubfoot{margin:16px auto 0;padding:14px 4px 26px;text-align:center;font-size:11px;line-height:1.7;color:var(--muted)}"
    ".hubfoot a{color:var(--accent);text-decoration:none}"
    ".hubtag{font-size:12px;color:var(--muted)}"
    ".choose{display:block;text-decoration:none;color:inherit}"
    ".choose b{display:block;font-size:17px;margin-bottom:4px}"
    ".choose span{font-size:12px;color:var(--muted)}"
    "@media(min-width:600px){.sheet{left:50%;right:auto;width:520px;transform:translate(-50%,100%)}"
    ".modal.open .sheet{transform:translate(-50%,0)}}"
    "@media(max-width:420px){.freq{font-size:38px}.card{padding:15px}.fword{font-size:21px}}";

bool web_authorized(httpd_req_t *req);
esp_err_t web_require_auth(httpd_req_t *req);

static esp_err_t serve_flash_file(httpd_req_t *req, const char *rel,
                                  const char *ctype)
{
    char full[176];
    if (!flashfs_path(rel, full, sizeof(full))) {
        return ESP_FAIL;
    }
    FILE *f = fopen(full, "rb");
    if (!f) {
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, ctype);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[1024];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
            break;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

/* FoxClover 2.2.10: System -> Settings weather location card, injected into
   the SPA from web.c (web_ui.h untouched). Inline HTML/CSS/JS only. */
static const char WXLOC_HTML[] =
"<style>.wxr-row{display:flex;align-items:center;gap:8px;padding:9px 0;border-bottom:1px solid var(--line,#243347)}.wxr-row:last-child{border-bottom:0}.wxr-n{flex:1;min-width:0;font-weight:700;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}.wxr-btns{display:flex;flex-wrap:wrap;gap:8px;margin-top:8px}.wxr-btns .btn{flex:1 1 84px}</style>\n"
"<div class='card' id='sec-wxloc'><div class='sec'>WEATHER LOCATION</div>\n"
"<div class='setrow'><span class='k'>Auto location (IP)</span><label class='switch'><input type='checkbox' id='wxlAuto' onchange='wxlAuto(this.checked)'><span class='slider0'></span></label></div>\n"
"<div class='hint'>Current: <b id='wxlCur'>--</b> &middot; AUTO uses this network's IP (neutral Seoul fallback).</div>\n"
"<div class='fieldrow' style='margin-top:8px'><input type='text' id='wxlCity' maxlength='40' placeholder='City or lat,lon (e.g. Busan or 36.07,129.33)'></div>\n"
"<div class='wxr-btns'><button class='btn pri' onclick='wxlSet()'>Set location</button><button class='btn soft' onclick='wxlAdd()'>+ Add to list</button></div>\n"
"<div class='sec' style='margin-top:14px'>SAVED CITIES &middot; MAX 10</div>\n"
"<div id='wxlList'><div class='hint'>Loading...</div></div>\n"
"<div class='hint'>Same list as the radio's Weather &rarr; LOCATIONS page.</div></div>\n"
"<script>\n"
"(function(){\n"
"const g=id=>document.getElementById(id);\n"
"async function wxlLoad(){try{const r=await fetch('/api/wxloc',{cache:'no-store'});const d=await r.json();if(!d.ok)return;\n"
"var a=g('wxlAuto');if(a&&document.activeElement!==a)a.checked=!!d.auto;\n"
"var c=g('wxlCur');if(c)c.textContent=d.loc||'AUTO';\n"
"var el=g('wxlList');if(!el)return;el.innerHTML='';\n"
"(d.list||[]).forEach(function(x,i){var row=document.createElement('div');row.className='wxr-row';\n"
"var nm=document.createElement('span');nm.className='wxr-n';nm.textContent=x.name||x.loc;row.appendChild(nm);\n"
"var b1=document.createElement('button');b1.className='btn soft sm';b1.textContent='Use';b1.onclick=function(){wxlPost('do=set&loc='+encodeURIComponent(x.loc)).then(wxlLoad);};row.appendChild(b1);\n"
"var b2=document.createElement('button');b2.className='btn dgr sm';b2.textContent='Delete';b2.onclick=function(){if(confirm('Delete '+x.name+'?'))wxlPost('do=del&i='+i).then(wxlLoad);};row.appendChild(b2);\n"
"el.appendChild(row);});\n"
"if(!(d.list||[]).length)el.innerHTML='<div class=\"hint\">No saved cities yet.</div>';\n"
"}catch(e){}}\n"
"async function wxlPost(q){try{await fetch('/api/wxloc?'+q,{method:'POST'});}catch(e){}return new Promise(function(r){setTimeout(r,350);});}\n"
"window.wxlLoad=wxlLoad;window.wxlPost=wxlPost;\n"
"window.wxlAuto=function(v){wxlPost('do=auto').then(wxlLoad);if(!v)wxlLoad();};\n"
"window.wxlSet=function(){var inp=g('wxlCity');var v=(inp&&inp.value||'').trim();wxlPost('do=set&loc='+encodeURIComponent(v)).then(function(){if(inp)inp.value='';wxlLoad();});};\n"
"window.wxlAdd=function(){var inp=g('wxlCity');var v=(inp&&inp.value||'').trim();if(!v)return;wxlPost('do=add&loc='+encodeURIComponent(v)+'&name='+encodeURIComponent(v)).then(function(){if(inp)inp.value='';wxlLoad();});};\n"
"document.querySelectorAll('nav button').forEach(function(b){if(b.dataset&&b.dataset.t==='system')b.addEventListener('click',function(){setTimeout(wxlLoad,60);});});\n"
"wxlLoad();setInterval(function(){if(document.getElementById('tab-system')&&document.getElementById('tab-system').classList.contains('on'))wxlLoad();},4000);\n"
"})();\n"
"</script>\n"
;

/* FoxClover 2.2.1: 하나의 통합 SPA (Radio / Presets / Add-ons / Files / System).
   /, /app, /radio 모두 같은 페이지를 내려준다. */
static esp_err_t serve_web_ui(httpd_req_t *req)
{
    if (!s_setup_done) {
        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", "/setup");
        return httpd_resp_send(req, "", 0);
    }
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    /* 업로드한 /flash/web/index.html 이 있으면 기본 페이지 대신 서빙 */
    if (flashfs_ready() && flashfs_size("web/index.html") >= 0) {
        if (serve_flash_file(req, "web/index.html",
                             "text/html; charset=utf-8") == ESP_OK) {
            return ESP_OK;
        }
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    {
        /* 2.2.10: inject the weather-location card before the INFO card
           (inside System -> Settings) without touching web_ui.h. */
        const char *mark = "<div class='card' id='sec-info'>";
        const char *at = strstr(WEB_UI_HTML, mark);
        if (at) {
            httpd_resp_send_chunk(req, WEB_UI_HTML, at - WEB_UI_HTML);
            httpd_resp_send_chunk(req, WXLOC_HTML, sizeof(WXLOC_HTML) - 1);
            httpd_resp_send_chunk(req, at, strlen(at));
            httpd_resp_send_chunk(req, NULL, 0);
            return ESP_OK;
        }
    }
    return httpd_resp_send(req, WEB_UI_HTML, sizeof(WEB_UI_HTML) - 1);
}

esp_err_t http_root_handler(httpd_req_t *req)
{
    return serve_web_ui(req);
}

/* 2.2.1: 옛 페이지 주소(북마크)는 통합 SPA 의 해당 탭으로 보낸다. */
static esp_err_t legacy_redirect(httpd_req_t *req, const char *loc)
{
    if (!s_setup_done) {
        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", "/setup");
        return httpd_resp_send(req, "", 0);
    }
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", loc);
    return httpd_resp_send(req, "", 0);
}

static esp_err_t http_files_redirect(httpd_req_t *req)
{
    return legacy_redirect(req, "/?tab=files");
}

static esp_err_t http_presets_redirect(httpd_req_t *req)
{
    return legacy_redirect(req, "/?tab=presets");
}

static esp_err_t http_info_redirect(httpd_req_t *req)
{
    return legacy_redirect(req, "/?tab=system");
}

static esp_err_t http_settings_redirect(httpd_req_t *req)
{
    return legacy_redirect(req, "/?tab=system");
}

static esp_err_t http_wifi_redirect(httpd_req_t *req)
{
    return legacy_redirect(req, "/?tab=system&sub=wifi");
}

esp_err_t http_docs_handler(httpd_req_t *req)
{
    if (!s_setup_done) {
        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", "/setup");
        return httpd_resp_send(req, "", 0);
    }
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    /* 업로드한 /flash/web/index.html 이 있으면 기본 페이지 대신 서빙 */
    if (flashfs_ready() && flashfs_size("web/index.html") >= 0) {
        if (serve_flash_file(req, "web/index.html",
                             "text/html; charset=utf-8") == ESP_OK) {
            return ESP_OK;
        }
    }
    int n = snprintf(page, WEB_PAGE_MAX,
        "<!doctype html><html><head><meta charset='utf-8'>" WEB_THEME_HEAD
        "<meta name='viewport' content='width=device-width,initial-scale=1,"
        "viewport-fit=cover'><meta name='theme-color' content='#0B121C'>"
        "<title>Docs - FoxClover</title><style>%s"
        ".doc h3{margin:14px 0 6px;font-size:14px}"
        ".doc p,.doc li{font-size:13px;line-height:1.7;color:var(--muted)}"
        ".doc ul{margin:6px 0 0 18px;padding:0}"
        ".doc code{background:var(--chip);border-radius:5px;padding:1px 5px;"
        "font-size:12px}"
        ".doc .k{display:inline-block;min-width:74px;color:var(--muted);"
        "font-size:12px;font-weight:700}"
        ".banner{background:linear-gradient(135deg,rgba(186,172,240,.18),rgba(102,201,115,.16));border:1px solid var(--line)}"
        ".banner b{display:block;font-size:15px;margin-bottom:2px}"
        ".banner span{font-size:12px;opacity:.88}"
        "</style></head><body>"
        "<div class='top'>" WEB_BRAND_HTML
        "<a class='pill' href='/'>Docs</a></div>"
        "<main class='wrap doc'>"

        "<section class='card banner'><div><b>FoxClover 2.2.13 &middot; Layout Editor</b>"
        "<span>320x170 layouts &middot; built-in editor at /ui &middot; JSON API /api/ui/*</span></div></section>"

        "<section class='card'>"
        "<div class='sec'>NOTICE</div>"
        "<p style='font-size:13px;line-height:1.7;color:var(--muted)'>FoxClover ships its own layout editor on this radio. Open <b>/ui</b> to design a 320x170 radio screen: pick a palette, drag widgets on the live canvas, then press <b>Save + apply</b> and the radio switches to your layout instantly. Saved layouts live in <code>/flash/ui/*.layout</code> and can also be picked in <b>Theme &rarr; Custom Layout</b>. <b>Reset</b> returns to the built-in screens (Clover theme).</p></section>"

        "<section class='card'><div class='sec'>QUICK START</div>"
        "<ul><li>Open the editor: <b>/ui</b> (System &rarr; UI Editor in the Web UI)</li>"
        "<li>Choose a saved layout or press <b>New</b>, then <b>+ Text</b>, <b>+ Rect</b>, <b>+ Freq</b> ... to add widgets</li>"
        "<li>Tap a widget on the canvas to select it, drag to move, drag the green corner to resize</li>"
        "<li>Change binding (clock, frequency, RSSI ...), font, colors and palette in the right panel</li>"
        "<li>Press <b>Save + apply</b> &mdash; the radio screen shows the layout immediately</li></ul>"
        "</section>"

        "<section class='card'><div class='sec'>WIDGETS</div>"
        "<ul><li><span class='k'>text</span>static text or a live binding (clock, freq, mode, band, RDS, EiBi, battery, volume ...)</li>"
        "<li><span class='k'>freq</span>large frequency digits + unit</li>"
        "<li><span class='k'>rsq</span>RSSI / SNR bars with numbers</li>"
        "<li><span class='k'>rds</span>RDS card in FM, EiBi card in AM / SSB</li>"
        "<li><span class='k'>sig</span>RSSI / SNR history graph</li>"
        "<li><span class='k'>bandmap</span>centered dial with band marks</li>"
        "<li><span class='k'>bar</span>value bar (rssi, snr, battery, volume ...)</li>"
        "<li><span class='k'>rect / line</span>panel fills, borders, separators</li>"
        "<li><span class='k'>wifi / batt_icon</span>Wi-Fi bars, battery gauge</li>"
        "<li><span class='k'>menu</span>MENU / SETTINGS panel position (not drawn)</li></ul>"
        "</section>"

        "<section class='card'><div class='sec'>PALETTE</div>"
        "<ul><li>4 palettes: <b>Clover, Lavender, Blue, Amber</b> &mdash; the same theme tokens as the built-in themes</li>"
        "<li><b>Custom</b> opens 16 color pickers (bg, panel, fg, muted, line, accent, accent_hi, gold, ok, warn, red, blue, track, hsel ...)</li>"
        "<li>The chosen palette is stored inside the layout file (no RGB565 numbers to type)</li></ul>"
        "</section>"

        "<section class='card'><div class='sec'>API</div>"
        "<ul><li><code>GET /api/ui</code> &mdash; version, active layout, saved list, limits, enum names</li>"
        "<li><code>GET /api/ui/layout?name=X</code> &mdash; one layout as JSON</li>"
        "<li><code>POST /api/ui/layout?name=X[&amp;activate=1]</code> &mdash; save JSON layout (validated) and optionally apply live</li>"
        "<li><code>POST /api/ui/activate?name=X</code> &middot; <code>POST /api/ui/delete?name=X</code> &middot; <code>POST /api/ui/reset</code></li>"
        "<li>Names: letters, digits, <code>_</code>, <code>-</code> (1&ndash;24). Limits: 128 widgets, 16 KB layout file</li>"
        "<li>A broken layout is rejected on save; on boot the radio falls back to the built-in UI</li></ul>"
        "</section>"

        "<section class='card'><div class='sec'>LICENSE</div>"
        "<p>Editor and firmware code: MIT. Bundled components keep their own"
        " licenses (lovyan_gfx, littlefs, ESP-IDF, display). See the Licenses"
        " page on the radio for the full notices.</p>"
        "<a class='btn' style='width:100%%;margin-top:10px' href='/licenses'>"
        "Open Licenses</a></section>"

        "<div class='hubfoot'>Designed &amp; developed by <b>@gnbd</b><br>"
        "<a href='https://gnbdatsmini.netlify.app/docs' target='_blank'"
        " rel='noopener noreferrer'>gnbdatsmini.netlify.app</a></div>"
        "</main></body></html>", WEB_STYLE);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, n < 0 ? 0 : (size_t)n);
}

esp_err_t http_radio_handler(httpd_req_t *req)
{
    /* FoxClover 2.2.1: /radio is the same unified SPA as / and /app. */
    return serve_web_ui(req);
}

void do_save(void);
void wifi_off(void);
esp_err_t wifi_start_ap(void);
esp_err_t wifi_sta_connect(void);

void url_decode(char *s)
{
    char *o = s;
    while (*s) {
        if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char h[3] = { s[1], s[2], 0 };
            *o++ = (char)strtol(h, NULL, 16);
            s += 3;
        } else if (*s == '+') {
            *o++ = ' ';
            s++;
        } else {
            *o++ = *s++;
        }
    }
    *o = '\0';
}

static char s_web_user[16] = "admin";
static char s_web_pass[65];
static bool s_web_auth_on;

static void sha256_hex(const char *s, char *out)
{
    unsigned char d[32];
    mbedtls_sha256((const unsigned char *)s, strlen(s), d, 0);
    for (int i = 0; i < 32; ++i) {
        sprintf(out + i * 2, "%02x", d[i]);
    }
    out[64] = '\0';
}

static void web_auth_init(void)
{
    char u[16];
    char p[65];
    if (storage_load_web_auth(u, sizeof(u), p, sizeof(p)) == ESP_OK) {
        snprintf(s_web_user, sizeof(s_web_user), "%s", u);
        if (strlen(p) == 64) {
            snprintf(s_web_pass, sizeof(s_web_pass), "%s", p);
        } else {
            sha256_hex(p, s_web_pass);
            storage_save_web_auth(s_web_user, s_web_pass);
        }
    } else {
        sha256_hex("12345678", s_web_pass);
        storage_save_web_auth(s_web_user, s_web_pass);
    }
    storage_load_web_auth_on(&s_web_auth_on);
}

static bool basic_auth_ok(httpd_req_t *req)
{
    char hdr[160];
    if (!s_web_pass[0]) {
        return false;
    }
    if (httpd_req_get_hdr_value_str(req, "Authorization", hdr, sizeof(hdr)) !=
        ESP_OK) {
        return false;
    }
    if (strncmp(hdr, "Basic ", 6) != 0) {
        return false;
    }
    unsigned char dec[160];
    size_t dlen = sizeof(dec) - 1;
    if (mbedtls_base64_decode(dec, sizeof(dec) - 1, &dlen,
                              (const unsigned char *)(hdr + 6),
                              strlen(hdr + 6)) != 0) {
        return false;
    }
    dec[dlen] = '\0';
    char *colon = strchr((char *)dec, ':');
    if (!colon) {
        return false;
    }
    *colon = '\0';
    if (strcmp((char *)dec, s_web_user) != 0) {
        return false;
    }
    char h[65];
    sha256_hex(colon + 1, h);
    return strcmp(h, s_web_pass) == 0;
}

bool web_authorized(httpd_req_t *req)
{
    return !s_setup_done || !s_web_auth_on || basic_auth_ok(req);
}

esp_err_t web_require_auth(httpd_req_t *req)
{
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate",
                       "Basic realm=\"FoxClover\", charset=\"UTF-8\"");
    if (strncmp(req->uri, "/api/", 5) == 0) {
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"error\":\"auth\"}");
    }
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, "<h1>401</h1>Authentication required");
}

static void form_get(const char *body, const char *key, char *out, size_t n)
{
    out[0] = '\0';
    size_t kl = strlen(key);
    const char *p = body;
    while (p && *p) {
        if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
            const char *v = p + kl + 1;
            size_t i = 0;
            while (v[i] && v[i] != '&' && i + 1 < n) {
                out[i] = v[i];
                i++;
            }
            out[i] = '\0';
            url_decode(out);
            return;
        }
        p = strchr(p, '&');
        if (p) {
            p++;
        }
    }
}

esp_err_t http_webauth_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char q[64];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        char on[8];
        if (httpd_query_key_value(q, "on", on, sizeof(on)) == ESP_OK) {
            s_web_auth_on = (on[0] == '1');
            storage_save_web_auth_on(s_web_auth_on);
            httpd_resp_set_type(req, "application/json");
            return httpd_resp_sendstr(req, "{\"ok\":true}");
        }
    }
    char body[192];
    int len = httpd_req_recv(req, body, sizeof(body) - 1);
    if (len > 0) {
        body[len] = '\0';
        char u[32];
        char p[64];
        form_get(body, "u", u, sizeof(u));
        form_get(body, "p", p, sizeof(p));
        if (u[0]) {
            snprintf(s_web_user, sizeof(s_web_user), "%.15s", u);
        }
        if (strlen(p) >= 4) {
            sha256_hex(p, s_web_pass);
        }
        storage_save_web_auth(s_web_user, s_web_pass);
    }
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/settings");
    return httpd_resp_send(req, "OK", 2);
}

esp_err_t http_screenshot_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    void *png = NULL;
    size_t len = 0;
    if (display_capture_png(&png, &len) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "capture failed");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "image/png");
    httpd_resp_set_hdr(req, "Content-Disposition",
                       "attachment; filename=\"foxclover.png\"");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_send(req, (const char *)png, len);
    display_capture_free(png);
    return err;
}

static const char SETUP_JS[] =
    "const $=id=>document.getElementById(id);"
    "let wifiOk=0;"
    "function msg(t){$('msg').textContent=t;}"
    "$('utc').value=document.body.dataset.utc;"
    "$('unit').value=document.body.dataset.unit;"
    "$('batt').value=document.body.dataset.batt;"
    "function syncTime(){fetch('/api/cmd?set=time&v='+"
    "Math.floor(Date.now()/1000),{cache:'no-store'})"
    ".then(()=>msg('Browser time set'));}"
    "function scan(){fetch('/api/cmd?wifi=scan',{cache:'no-store'})"
    ".then(()=>setTimeout(loadNets,1200));}"
    "async function loadNets(){try{const r=await fetch('/api/wifi',"
    "{cache:'no-store'});const j=await r.json();const s=$('ssid');"
    "const cur=s.value;s.innerHTML='';(j.networks||[]).forEach(n=>{"
    "const o=document.createElement('option');o.value=n.ssid;"
    "o.textContent=n.ssid+' ('+n.rssi+')';s.appendChild(o);});"
    "if(cur)s.value=cur;$('wstat').textContent=(j.state||'')+"
    "(j.ip?' '+j.ip:'');if(j.scanning)setTimeout(loadNets,1200);}"
    "catch(e){}}"
    "async function connectWifi(){const ssid=$('ssid').value;"
    "const pass=$('pass').value;if(!ssid){msg('Select a network');return;}"
    "wifiOk=1;const b=new URLSearchParams({action:'wifi',ssid:ssid,pass:pass});"
    "const r=await fetch('/api/setup',{method:'POST',body:b});"
    "const j=await r.json();msg(j.ok?'Connecting...':(j.error||'Connect failed'));"
    "setTimeout(loadNets,1500);}"
    "function skipWifi(){wifiOk=0;msg('Wi-Fi skipped - offline mode');}"
    "async function finish(){const b=new URLSearchParams({action:'finish',"
    "wifi:wifiOk,utc:$('utc').value,unit:$('unit').value,batt:$('batt').value});"
    "const r=await fetch('/api/setup',{method:'POST',body:b});"
    "const j=await r.json();if(j.ok){msg('Saved. Rebooting...');"
    "document.querySelectorAll('button,select,input').forEach(x=>x.disabled=true);}"
    "else{msg(j.error||'Error');}}"
    "setTimeout(scan,400);setInterval(loadNets,3000);";

esp_err_t http_setup_handler(httpd_req_t *req)
{
    if (s_setup_done) {
        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", "/");
        return httpd_resp_send(req, "", 0);
    }
    char utc_opts[1200];
    size_t o = 0;
    utc_opts[0] = '\0';
    for (int h = -12; h <= 14; ++h) {
        int w = snprintf(utc_opts + o, sizeof(utc_opts) - o,
                         "<option value='%d'>UTC%+d</option>", h, h);
        if (w < 0 || (size_t)w >= sizeof(utc_opts) - o) {
            break;
        }
        o += (size_t)w;
    }
    char wifi_esc[80];
    html_escape(wifi_esc, sizeof(wifi_esc),
                s_wifi_ssid[0] ? s_wifi_ssid : "-");
    int utc_h = s_utc_min / 60;
    if (utc_h < -12) utc_h = -12;
    if (utc_h > 14) utc_h = 14;

    int n = snprintf(page, WEB_PAGE_MAX,
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1,"
        "viewport-fit=cover'><title>Setup - FoxClover</title>"
        "<style>%s</style></head><body data-utc='%d' data-unit='%d'"
        " data-batt='%d'><div class='top'>" WEB_BRAND_HTML
        "<span class='pill'>Setup</span></div><main class='wrap'>"
        "<section class='card'><div class='sec'>1  TIME</div>"
        "<div class='setrow'><span class='k'>UTC offset</span>"
        "<select id='utc'>%s</select></div>"
        "<button class='btn soft' style='width:100%%;margin-top:8px'"
        " type='button' onclick='syncTime()'>Use browser time</button>"
        "<div class='hint'>With Wi-Fi, time syncs automatically via NTP."
        " Without Wi-Fi, use browser time.</div></section>"
        "<section class='card'><div class='sec'>2  WI-FI</div>"
        "<div class='hint'>AP: FoxClover / %s</div>"
        "<div class='setrow'><span class='k'>Network</span>"
        "<select id='ssid'></select></div>"
        "<input id='pass' type='password' maxlength='63'"
        " placeholder='Wi-Fi password'>"
        "<div class='btns' style='margin-top:8px'>"
        "<button class='btn soft' type='button' onclick='scan()'>Scan</button>"
        "<button class='btn primary' type='button' onclick='connectWifi()'>"
        "Connect</button>"
        "<button class='btn soft' type='button' onclick='skipWifi()'>"
        "Skip</button></div>"
        "<div class='hint' id='wstat'>Scanning...</div>"
        "<div class='hint'>Current: %s</div></section>"
        "<section class='card'><div class='sec'>3  DISPLAY</div>"
        "<div class='setrow'><span class='k'>Frequency unit</span>"
        "<select id='unit'><option value='0'>MHz</option>"
        "<option value='1'>kHz</option></select></div>"
        "<div class='setrow'><span class='k'>Battery display</span>"
        "<select id='batt'><option value='0'>ICON</option>"
        "<option value='1'>VOLT</option><option value='2'>PERCENT</option>"
        "<option value='3'>%% + ICON</option>"
        "<option value='4'>V + ICON</option></select></div></section>"
        "<section class='card'><button class='btn primary'"
        " style='width:100%%' type='button' onclick='finish()'>"
        "Finish setup</button><div class='hint' id='msg'></div></section>"
        "</main><script>%s</script></body></html>",
        WEB_STYLE, utc_h, s_unit_mode, s_batt_view, utc_opts, s_ap_pass,
        wifi_esc, SETUP_JS);
    if (n < 0) {
        n = 0;
    } else if (n >= (int)WEB_PAGE_MAX) {
        n = (int)WEB_PAGE_MAX - 1;
    }
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, n);
}

static esp_err_t setup_json(httpd_req_t *req, const char *status,
                            const char *body)
{
    if (status) {
        httpd_resp_set_status(req, status);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

esp_err_t http_setup_api_handler(httpd_req_t *req)
{
    if (s_setup_done) {
        return setup_json(req, "403 Forbidden",
                          "{\"ok\":false,\"error\":\"setup done\"}");
    }
    char body[512];
    int len = httpd_req_recv(req, body, sizeof(body) - 1);
    if (len <= 0) {
        return setup_json(req, "400 Bad Request",
                          "{\"ok\":false,\"error\":\"empty\"}");
    }
    body[len] = '\0';
    char action[16];
    form_get(body, "action", action, sizeof(action));
    if (strcmp(action, "wifi") == 0) {
        char ssid[33];
        char pass[65];
        form_get(body, "ssid", ssid, sizeof(ssid));
        form_get(body, "pass", pass, sizeof(pass));
        if (!ssid[0]) {
            return setup_json(req, "400 Bad Request",
                              "{\"ok\":false,\"error\":\"select network\"}");
        }
        snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", ssid);
        snprintf(s_wifi_pass, sizeof(s_wifi_pass), "%s", pass);
        if (wifi_setup_connect(s_wifi_ssid, s_wifi_pass) != ESP_OK) {
            return setup_json(req, "500 Internal Server Error",
                              "{\"ok\":false,\"error\":\"wifi failed\"}");
        }
        return setup_json(req, NULL, "{\"ok\":true}");
    }
    if (strcmp(action, "finish") == 0) {
        char v[24];
        form_get(body, "utc", v, sizeof(v));
        int utc_h = atoi(v);
        if (utc_h < -12) utc_h = -12;
        if (utc_h > 14) utc_h = 14;
        s_utc_min = (int16_t)(utc_h * 60);
        form_get(body, "unit", v, sizeof(v));
        s_unit_mode = atoi(v) ? 1 : 0;
        s_ui.unit_mode = s_unit_mode;
        form_get(body, "batt", v, sizeof(v));
        int batt = atoi(v);
        if (batt < 0) batt = 0;
        if (batt > 4) batt = 4;
        s_batt_view = (uint8_t)batt;
        s_ui.batt_view = s_batt_view;
        form_get(body, "wifi", v, sizeof(v));
        int want_wifi = atoi(v) != 0;
        if (want_wifi && !s_wifi_ssid[0]) {
            return setup_json(req, "400 Bad Request",
                              "{\"ok\":false,\"error\":\"no wifi\"}");
        }
        web_cmd_t c;
        memset(&c, 0, sizeof(c));
        c.type = WEB_CMD_SETUP_FINISH;
        c.a = want_wifi ? 1 : 0;
        if (!web_cmd_push(&c)) {
            return setup_json(req, "500 Internal Server Error",
                              "{\"ok\":false,\"error\":\"busy\"}");
        }
        return setup_json(req, NULL, "{\"ok\":true}");
    }
    return setup_json(req, "400 Bad Request",
                      "{\"ok\":false,\"error\":\"unknown action\"}");
}

esp_err_t http_licenses_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    int n = snprintf(page, WEB_PAGE_MAX,
        "<!doctype html><html><head><meta charset='utf-8'>" WEB_THEME_HEAD
        "<meta name='viewport' content='width=device-width,initial-scale=1,"
        "viewport-fit=cover'><title>Licenses - FoxClover</title>"
        "<style>%s</style></head><body>"
        "<div class='top'>" WEB_BRAND_HTML
        "<span class='pill'>Notices</span></div>"
        "<main class='wrap'>"
        "<section class='card'><div class='sec'>MINIRADIO</div>"
        "<div class='sub'>MIT License. Copyright (c) miniradio"
        " Contributors &amp; FoxClover.</div>"
        "<div class='sub'>Radio firmware author: GNBD.</div></section>"
        "<section class='card'><div class='sec'>DISPLAY PORT</div>"
        "<div class='sub'>ESP32-SI4732 Radio / Max Arnold. MIT License."
        " ST7789/GC9307 LovyanGFX backend.</div></section>"
        "<section class='card'><div class='sec'>LOVYANGFX</div>"
        "<div class='sub'>BSD 2-Clause License. Includes TFT_eSPI derived"
        " code under the FreeBSD License. See components/lovyan_gfx/"
        "license.txt.</div></section>"
        "<section class='card'><div class='sec'>LITTLEFS</div>"
        "<div class='sub'>joltwallet LittleFS. MIT License. See"
        " managed_components/joltwallet__littlefs/LICENSE.</div></section>"
        "<section class='card'><div class='sec'>ESP-IDF / MBEDTLS</div>"
        "<div class='sub'>Apache License 2.0.</div></section>"
        "<section class='card'><div class='sec'>SI4732 SSB PATCH</div>"
        "<div class='sub'>Pu2CLR SI4735 Arduino Library SSB patch data."
        " Silicon Laboratories AN332. Copyright respective authors.</div>"
        "</section>"
        "<div class='hubfoot'>AP: FoxClover &middot; "
        "<a href='/'>Web UI</a><br>"
        "MIT License. Copyright (c) miniradio Contributors &amp; FoxClover</div>"
        "</main></body></html>",
        WEB_STYLE);
    if (n < 0) {
        n = 0;
    } else if (n >= (int)WEB_PAGE_MAX) {
        n = (int)WEB_PAGE_MAX - 1;
    }
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, n);
}

void fmt_freq_web(uint32_t hz, radio_mode_t mode, char *buf, size_t n)
{
    if (mode == RADIO_MODE_FM) {
        snprintf(buf, n, "%lu.%02lu MHz",
                 (unsigned long)(hz / 1000000),
                 (unsigned long)((hz / 10000) % 100));
    } else if (s_unit_mode == 1) {
        snprintf(buf, n, "%lu kHz", (unsigned long)(hz / 1000));
    } else {
        snprintf(buf, n, "%lu.%03lu MHz",
                 (unsigned long)(hz / 1000000),
                 (unsigned long)((hz / 1000) % 1000));
    }
}

const char *wifi_state_str(void)
{
    if (s_wifi_mode == 3) {
        return s_sta_connected ? "STA" : "AP";
    }
    if (s_wifi_mode == 1) {
        return "AP";
    }
    if (s_wifi_mode == 2) {
        return "STA";
    }
    if (s_ui.wifi_state == 3) {
        return "SCAN";
    }
    return "OFF";
}

const char *wifi_ip_str(void)
{
    if (s_wifi_mode == 3) {
        return s_sta_connected ? s_sta_ip : "192.168.4.1";
    }
    if (s_wifi_mode == 1) {
        return "192.168.4.1";
    }
    if (s_wifi_mode == 2 && s_sta_connected) {
        return s_sta_ip;
    }
    return "";
}

void local_datetime(int *y, int *mo, int *d, int *h, int *mi);
int bw_max(void);

esp_err_t http_status_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char freq[28];
    char bands[320];
    char station[160];
    char ssid[80];
    char steps[320];
    char bws[240];

    fmt_freq_web(s_ui.freq_hz, s_ui.mode, freq, sizeof(freq));
    json_escape(station, sizeof(station), s_ui.station ? s_ui.station : "");
    json_escape(ssid, sizeof(ssid), s_wifi_ssid);

    int slot = mode_slot(s_ui.mode);
    size_t so = 0;
    steps[0] = '\0';
    for (int i = 0; i <= step_count(slot); ++i) {
        char lbl[16];
        if (i == 0) {
            snprintf(lbl, sizeof(lbl), "BAND");
        } else {
            int hz = (int)step_at(slot, i - 1);
            if (hz % 1000 == 0) {
                snprintf(lbl, sizeof(lbl), "%dK", hz / 1000);
            } else {
                snprintf(lbl, sizeof(lbl), "%dH", hz);
            }
        }
        int w = snprintf(steps + so, sizeof(steps) - so, "%s\"%s\"",
                         i ? "," : "", lbl);
        if (w < 0) {
            break;
        }
        so += (size_t)w;
        if (so >= sizeof(steps)) {
            so = sizeof(steps) - 1;
            break;
        }
    }
    steps[so] = '\0';

    static const char *fm[]  = {"AUTO", "40K", "60K", "84K", "110K"};
    static const char *am[]  = {"1K", "1.8K", "2K", "2.5K", "3K", "4K", "6K"};
    static const char *ssb[] = {"500", "1K", "1.2K", "2.2K", "3K", "4K"};
    so = 0;
    bws[0] = '\0';
    for (int i = 0; i <= bw_max(); ++i) {
        const char *lbl = (slot == 0) ? fm[i] : (slot == 1 ? am[i] : ssb[i]);
        int w = snprintf(bws + so, sizeof(bws) - so, "%s\"%s\"",
                         i ? "," : "", lbl);
        if (w < 0) {
            break;
        }
        so += (size_t)w;
        if (so >= sizeof(bws)) {
            so = sizeof(bws) - 1;
            break;
        }
    }
    bws[so] = '\0';

    int yy, mo, dd, hh, mm;
    local_datetime(&yy, &mo, &dd, &hh, &mm);
    int sq = mode_dsp_slot(s_ui.mode);

    /* FoxClover 2.2.0: used / total memory for the web UI Status & Add-ons tabs */
    size_t sram_tot = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    size_t sram_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t sram_used = (sram_tot > sram_free) ? (sram_tot - sram_free) : 0;
    size_t ps_tot = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    size_t ps_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t ps_used = (ps_tot > ps_free) ? (ps_tot - ps_free) : 0;
    size_t fl_tot = 0, fl_used = 0;
    flashfs_info(&fl_tot, &fl_used);

    size_t bo = 0;
    bands[0] = '\0';
    for (size_t i = 0; i < band_count && bo < sizeof(bands); ++i) {
        char name[32];
        json_escape(name, sizeof(name), band_table[i].name);
        int w = snprintf(bands + bo, sizeof(bands) - bo, "%s\"%s\"",
                         i ? "," : "", name);
        if (w < 0) {
            break;
        }
        bo += (size_t)w;
        if (bo >= sizeof(bands)) {
            bo = sizeof(bands) - 1;
        }
    }
    bands[bo] = '\0';

    int n = snprintf(page, WEB_PAGE_MAX,
        "{\"freq\":\"%s\",\"freq_hz\":%lu,\"band\":\"%s\",\"band_idx\":%d,"
        "\"bands\":[%s],\"mode\":\"%s\",\"stereo\":%s,"
        "\"step\":%d,\"steps\":[%s],\"bw\":%d,\"bws\":[%s],"
        "\"bfo\":%ld,\"bfo_max\":%d,\"ssb\":%s,"
        "\"rds\":%s,\"stereo_force\":%s,\"deemph75\":%s,\"agc\":%s,"
        "\"agc_idx\":%d,\"agc_sel\":%d,\"agc_max\":%u,"
        "\"avc\":%u,\"softmute\":%u,\"squelch_on\":%s,\"squelch\":%u,"
        "\"squelch_type\":\"%s\","
        "\"rssi\":%d,\"snr\":%d,\"volume\":%u,\"vmax\":%u,"
        "\"battery\":%u,\"mv\":%u,\"preset\":%d,"
        "\"wifi\":\"%s\",\"ip\":\"%s\",\"ssid\":\"%s\","
        "\"utc_min\":%d,\"follow\":%s,\"web_auth\":%s,"
        "\"date\":\"%04d-%02d-%02d\",\"clock\":\"%02d:%02d\","
        "\"seeking\":%s,\"radio\":%s,\"lineflt\":%s,\"nb\":%s,\"nbprobe\":%d,"
        "\"sram_used\":%u,\"sram_total\":%u,\"psram_used\":%u,"
        "\"psram_total\":%u,\"flash_used\":%u,\"flash_total\":%u,"
        "\"station\":\"%s\"}",
        freq, (unsigned long)s_ui.freq_hz, band_table[s_ui.band_idx].name,
        s_ui.band_idx, bands, mode_str(s_ui.mode),
        (s_ui.mode == RADIO_MODE_FM && s_ui.stereo) ? "true" : "false",
        (step_idx_cur() < 0) ? 0 : (step_idx_cur() + 1), steps,
        bw_index(slot, s_bw[slot]), bws, (long)s_bfo, BFO_MAX_HZ,
        band_is_ssb(s_ui.mode) ? "true" : "false",
        s_rds_on ? "true" : "false",
        s_stereo_force ? "true" : "false",
        s_deemph_75 ? "true" : "false",
        (s_agc_idx < 0) ? "true" : "false",
        (int)s_agc_idx, agc_sel_index(), (unsigned)agc_max_idx(),
        s_avc, s_softmute,
        s_squelch_on ? "true" : "false",
        s_squelch_on ? s_squelch_thr[sq] : 0,
        s_squelch_type[sq] ? "SNR" : "RSSI",
        s_ui.have_rsq ? s_ui.rsq.rssi : 0,
        s_ui.have_rsq ? s_ui.rsq.snr : 0,
        s_ui.volume, (unsigned)AUDIO_VOLUME_MAX,
        s_ui.have_battery ? s_ui.battery.percent : 0,
        s_ui.have_battery ? s_ui.battery.millivolt : 0,
        s_ui.preset_slot, wifi_state_str(), wifi_ip_str(), ssid,
        s_utc_min, s_follow_browser ? "true" : "false",
        s_web_auth_on ? "true" : "false",
        yy, mo, dd, hh, mm,
        s_ui.seeking ? "true" : "false", s_ui.radio_ok ? "true" : "false",
        radio_am_line_filter() ? "true" : "false",
        radio_am_nb() ? "true" : "false", radio_nb_probe_result(),
        (unsigned)sram_used, (unsigned)sram_tot,
        (unsigned)ps_used, (unsigned)ps_tot,
        (unsigned)fl_used, (unsigned)fl_tot,
        station);
    if (n < 0) {
        n = 0;
    } else if (n >= (int)WEB_PAGE_MAX) {
        n = (int)WEB_PAGE_MAX - 1;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, n);
}

esp_err_t http_wifi_api_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    static char nets[2048];
    size_t o = 0;
    nets[0] = '\0';

    if (!s_scan_running) {
        for (uint16_t i = 0; i < s_scan_n; ++i) {
            if (s_scan_buf[i][0] == '\0') {
                continue;
            }
            char e[200];
            json_escape(e, sizeof(e), s_scan_buf[i]);
            size_t need = strlen(e) + 64;
            if (sizeof(nets) - o <= need) {
                break;
            }
            int w = snprintf(nets + o, sizeof(nets) - o,
                             "%s{\"ssid\":\"%s\",\"rssi\":%d,\"secure\":%s}",
                             o ? "," : "", e, s_scan_rssi[i],
                             s_scan_secure[i] ? "true" : "false");
            if (w < 0 || (size_t)w >= sizeof(nets) - o) {
                break;
            }
            o += (size_t)w;
            nets[o] = '\0';
        }
    }

    char ssid_esc[80];
    json_escape(ssid_esc, sizeof(ssid_esc), s_wifi_ssid);

    int n = snprintf(page, WEB_PAGE_MAX,
        "{\"state\":\"%s\",\"ip\":\"%s\",\"ssid\":\"%s\",\"rssi\":%d,"
        "\"scanning\":%s,\"networks\":[%s]}",
        wifi_state_str(), wifi_ip_str(), ssid_esc,
        s_ui.wifi_rssi ? s_ui.wifi_rssi : 0,
        s_scan_running ? "true" : "false", nets);
    if (n < 0) {
        n = 0;
    } else if (n >= (int)WEB_PAGE_MAX) {
        n = (int)WEB_PAGE_MAX - 1;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, n);
}

/* /api/adc — decode 입력용 ADC 샘플 스냅샷 (기본 GPIO 11, ADC2).
   ?n=개수(16..2048) &gpio=핀번호. Wi-Fi가 ADC2를쓰는 중이면 err 반환. */
esp_err_t http_adc_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char q[128];
    char val[16];
    int gpio = 11;
    int n = 256;
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        if (httpd_query_key_value(q, "gpio", val, sizeof(val)) == ESP_OK) {
            gpio = atoi(val);
        }
        if (httpd_query_key_value(q, "n", val, sizeof(val)) == ESP_OK) {
            n = atoi(val);
        }
    }
    if (n < 16) {
        n = 16;
    }
    if (n > 2048) {
        n = 2048;
    }

    adc_unit_t unit;
    adc_channel_t chan;
    adc_oneshot_unit_handle_t h = NULL;
    const char *err = NULL;
    int got = 0;

    if (adc_oneshot_io_to_channel(gpio, &unit, &chan) != ESP_OK) {
        err = "gpio";
    } else {
        adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = unit };
        if (adc_oneshot_new_unit(&ucfg, &h) != ESP_OK) {
            h = NULL;
            err = "busy";
        } else {
            adc_oneshot_chan_cfg_t ccfg = {
                .atten = ADC_ATTEN_DB_12,
                .bitwidth = ADC_BITWIDTH_DEFAULT,
            };
            if (adc_oneshot_config_channel(h, chan, &ccfg) != ESP_OK) {
                err = "cfg";
            }
        }
    }

    size_t o = (size_t)snprintf(page, WEB_PAGE_MAX,
                                "{\"gpio\":%d,\"fs\":8000,\"n\":%d,\"data\":[",
                                gpio, n);
    if (o >= WEB_PAGE_MAX) {
        o = WEB_PAGE_MAX - 1;
    }

    if (!err) {
        int64_t next = esp_timer_get_time();
        for (int i = 0; i < n; ++i) {
            int raw = 0;
            if (adc_oneshot_read(h, chan, &raw) != ESP_OK) {
                err = "read";
                break;
            }
            int w = snprintf(page + o, WEB_PAGE_MAX - o, "%s%d",
                             i ? "," : "", raw);
            if (w < 0 || (size_t)w >= WEB_PAGE_MAX - o) {
                break;
            }
            o += (size_t)w;
            got = i + 1;
            next += 1000000 / 8000;
            int64_t now = esp_timer_get_time();
            if (next > now) {
                esp_rom_delay_us((uint32_t)(next - now));
            } else {
                next = now;
            }
        }
    }
    if (h) {
        adc_oneshot_del_unit(h);
    }

    if (o < WEB_PAGE_MAX) {
        int w = snprintf(page + o, WEB_PAGE_MAX - o, "],\"got\":%d%s%s%s}",
                         got, err ? ",\"err\":\"" : "",
                         err ? err : "", err ? "\"" : "");
        if (w > 0 && (size_t)w < WEB_PAGE_MAX - o) {
            o += (size_t)w;
        }
    }
    page[o < WEB_PAGE_MAX ? o : WEB_PAGE_MAX - 1] = '\0';

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, (ssize_t)o);
}

/* GET /api/stream — raw PCM s16le 8 kHz mono, chunked. 브라우저 /listen에서 재생. */
esp_err_t http_pcm_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char q[64];
    int gpio = 11;
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        char v[12];
        if (httpd_query_key_value(q, "gpio", v, sizeof(v)) == ESP_OK) {
            gpio = atoi(v);
        }
    }
    adc_unit_t unit;
    adc_channel_t chan;
    if (adc_oneshot_io_to_channel(gpio, &unit, &chan) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad gpio");
    }
    adc_oneshot_unit_handle_t h = NULL;
    adc_oneshot_unit_init_cfg_t uc = { .unit_id = unit };
    if (adc_oneshot_new_unit(&uc, &h) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "adc busy");
    }
    adc_oneshot_chan_cfg_t cc = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    adc_oneshot_config_channel(h, chan, &cc);

    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    static int16_t blk[256];
    esp_err_t err = ESP_OK;
    int64_t next = esp_timer_get_time();
    while (1) {
        for (int i = 0; i < 256; ++i) {
            int raw = 0;
            adc_oneshot_read(h, chan, &raw);
            blk[i] = (int16_t)(raw - 2048);
            next += 125;                    /* 8 kHz */
            int64_t now = esp_timer_get_time();
            if (next > now) {
                esp_rom_delay_us((uint32_t)(next - now));
            } else {
                next = now;
            }
        }
        err = httpd_resp_send_chunk(req, (const char *)blk, sizeof(blk));
        if (err != ESP_OK) {
            break;                          /* 클라이언트 끊김 */
        }
    }
    httpd_resp_send_chunk(req, NULL, 0);
    adc_oneshot_del_unit(h);
    return err;
}

/* GET /listen — ADC 라이브 재생 페이지 (ScriptProcessor,8k→ctx rate 선형 보간) */
esp_err_t http_listen_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    static const char html[] =
        "<!doctype html><meta charset=utf-8><meta name=viewport "
        "content='width=device-width,initial-scale=1'><title>listen</title>"
        "<body style='background:#0b0f16;color:#e8edf5;font-family:sans-serif;"
        "text-align:center;padding-top:48px'>"
        "<button id=b style='font-size:22px;padding:16px 36px;background:#16202e;"
        "color:#e8edf5;border:1px solid #2b3a4d;border-radius:12px'>▶ PLAY</button>"
        "<div id=s style='margin-top:18px;color:#8fa3ba'></div>"
        "<script>"
        "let ctx,proc,run=false,rd;"
        "const N=16384,M=N-1,ring=new Float32Array(N);let w=0,r=0,n=0;"
        "const $=id=>document.getElementById(id);"
        "$('b').onclick=async()=>{"
        "if(run){run=false;try{rd.cancel()}catch(e){};"
        "if(proc)proc.disconnect();if(ctx)ctx.close();"
        "$('b').textContent='▶ PLAY';return;}"
        "run=true;$('b').textContent='■ STOP';$('s').textContent='connecting...';"
        "ctx=new AudioContext();"
        "proc=ctx.createScriptProcessor(2048,0,1);let pos=0;"
        "proc.onaudioprocess=e=>{"
        "const o=e.outputBuffer.getChannelData(0);"
        "const st=8000/ctx.sampleRate;"
        "for(let i=0;i<o.length;i++){"
        "if(n<2){o[i]=0;continue;}"
        "const a=ring[r],b=ring[(r+1)&M];"
        "o[i]=a+(b-a)*pos;pos+=st;"
        "while(pos>=1){pos-=1;r=(r+1)&M;n--;}}};"
        "proc.connect(ctx.destination);"
        "try{"
        "const resp=await fetch('/api/stream',{cache:'no-store'});"
        "if(!resp.ok)throw new Error('HTTP '+resp.status);"
        "rd=resp.body.getReader();let carry=null,bytes=0;"
        "while(run){"
        "const {done,value}=await rd.read();if(done)break;"
        "let u=value;"
        "if(carry){const t=new Uint8Array(carry.length+u.length);"
        "t.set(carry);t.set(u,carry.length);u=t;}"
        "const c=u.length>>1;"
        "const dv=new DataView(u.buffer,u.byteOffset,c*2);"
        "for(let i=0;i<c;i++){"
        "if(n>=N){r=(r+1)&M;n--;}"
        "ring[w]=dv.getInt16(i*2,true)/32768;w=(w+1)&M;n++;}"
        "bytes+=c*2;"
        "carry=(u.length&1)?u.subarray(c*2):null;"
        "if(n>2400)$('s').textContent='streaming '+(bytes/1024|0)+' KB';}"
        "if(run)$('s').textContent='stream ended';"
        "}catch(e){$('s').textContent='error: '+e.message;}"
        "};"
        "</script></body>";
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

bool web_cmd_push(const web_cmd_t *c)
{
    if (!s_web_q || c->type == WEB_CMD_NONE) {
        return false;
    }
    return xQueueSend(s_web_q, c, 0) == pdTRUE;
}

bool web_back_target(const char *back, char *out, size_t n)
{
    if (strcmp(back, "/") == 0 || strcmp(back, "/radio") == 0 ||
        strcmp(back, "/presets") == 0 ||
        strcmp(back, "/wifi") == 0 || strcmp(back, "/info") == 0) {
        size_t l = strlen(back);
        if (l < n) {
            memcpy(out, back, l + 1);
            return true;
        }
    }
    return false;
}

static bool parse_int(const char *s, int32_t *out)
{
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || v < -2147483647L || v > 2147483647L) {
        return false;
    }
    *out = (int32_t)v;
    return true;
}

static bool request_is_same_origin(httpd_req_t *req)
{
    char site[32];
    if (httpd_req_get_hdr_value_str(req, "Sec-Fetch-Site", site, sizeof(site)) == ESP_OK) {
        if (strcmp(site, "same-origin") != 0 && strcmp(site, "none") != 0) {
            return false;
        }
    }
    char origin[128];
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) == ESP_OK) {
        char host[64];
        const char *h = strstr(origin, "://");
        if (!h || httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK ||
            strcmp(h + 3, host) != 0) {
            return false;
        }
    }
    return true;
}

esp_err_t http_cmd_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char q[512];
    char val[96];
    char arg[96];
    char back[16] = "";
    char back_url[16] = "";
    web_cmd_t c;
    memset(&c, 0, sizeof(c));

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad query");
        return ESP_FAIL;
    }
    if (!request_is_same_origin(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "forbidden");
        return ESP_FAIL;
    }

    if (httpd_query_key_value(q, "back", val, sizeof(val)) == ESP_OK) {
        url_decode(val);
        if (web_back_target(val, back_url, sizeof(back_url))) {
            snprintf(back, sizeof(back), "%s", back_url);
        }
    }

    if (httpd_query_key_value(q, "tune", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_TUNE_STEP;
        c.a = (strcmp(val, "up") == 0) ? 1 : -1;
    } else if (httpd_query_key_value(q, "freq", val, sizeof(val)) == ESP_OK) {
        char *end = NULL;
        double f = strtod(val, &end);
        if (end == val || *end != '\0' || f <= 0) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad freq");
            return ESP_FAIL;
        }
        bool fm_band = (band_table[s_ui.band_idx].default_mode == RADIO_MODE_FM);
        bool mhz = fm_band || (strchr(val, '.') != NULL);
        double hz = mhz ? f * 1000000.0 : f * 1000.0;
        if (hz > 300000000.0) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad freq");
            return ESP_FAIL;
        }
        c.type = WEB_CMD_TUNE_FREQ;
        c.a = (int32_t)hz;
    } else if (httpd_query_key_value(q, "volume", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_VOLUME;
        if (!parse_int(val, &c.a)) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad volume");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "brightness", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_BRIGHTNESS;
        if (!parse_int(val, &c.a)) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad brightness");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "band", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_BAND;
        if (!parse_int(val, &c.a)) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad band");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "mode", val, sizeof(val)) == ESP_OK) {
        if (strcmp(val, "FM") == 0) {
            c.a = RADIO_MODE_FM;
        } else if (strcmp(val, "LSB") == 0) {
            c.a = RADIO_MODE_LSB;
        } else if (strcmp(val, "USB") == 0) {
            c.a = RADIO_MODE_USB;
        } else {
            c.a = RADIO_MODE_AM;
        }
        c.type = WEB_CMD_MODE;
    } else if (httpd_query_key_value(q, "preset", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_PRESET_TUNE;
        if (!parse_int(val, &c.a)) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad preset");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "save", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_PRESET_SAVE;
    } else if (httpd_query_key_value(q, "del", val, sizeof(val)) == ESP_OK) {
        c.type = WEB_CMD_PRESET_DEL;
        if (!parse_int(val, &c.a)) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad preset");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "radio", val, sizeof(val)) == ESP_OK) {
        int item = -1;
        if (strcmp(val, "lineflt") == 0) {
            /* AMPLFLT (AM power-line filter) toggle: v=0/1 */
            if (httpd_query_key_value(q, "v", arg, sizeof(arg)) != ESP_OK ||
                !parse_int(arg, &c.a)) {
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad value");
                return ESP_FAIL;
            }
            c.type = WEB_CMD_AM_LINE_FLT;
            c.a = (c.a != 0);
        } else if (strcmp(val, "nb") == 0) {
            /* NB toggle (연구용): v=0/1 */
            if (httpd_query_key_value(q, "v", arg, sizeof(arg)) != ESP_OK ||
                !parse_int(arg, &c.a)) {
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad value");
                return ESP_FAIL;
            }
            c.type = WEB_CMD_AM_NB;
            c.a = (c.a != 0);
        } else if (strcmp(val, "nbprobe") == 0) {
            c.type = WEB_CMD_AM_NB_PROBE;
        } else if (strcmp(val, "step") == 0) {
            item = RM_STEP;
        } else if (strcmp(val, "bw") == 0) {
            item = RM_BW;
        } else if (strcmp(val, "bfo") == 0) {
            item = RM_BFO;
        } else if (strcmp(val, "rds") == 0) {
            item = RM_RDS;
        } else if (strcmp(val, "stereo") == 0) {
            item = RM_STEREO;
        } else if (strcmp(val, "deemph") == 0) {
            item = RM_DEEMPH;
        } else if (strcmp(val, "agc") == 0) {
            item = RM_AGC;
        } else if (strcmp(val, "avc") == 0) {
            item = RM_AVC;
        } else if (strcmp(val, "softmute") == 0) {
            item = RM_SOFTMUTE;
        } else if (strcmp(val, "squelch") == 0) {
            item = RM_SQUELCH;
        } else if (strcmp(val, "ats") == 0) {
            item = RM_ATS;
        }
        if (item >= 0) {
            c.type = WEB_CMD_RADIO;
            c.a = item;
            if (httpd_query_key_value(q, "v", arg, sizeof(arg)) != ESP_OK ||
                !parse_int(arg, &c.b)) {
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad value");
                return ESP_FAIL;
            }
            if (item == RM_BFO) {
                if (c.b > BFO_MAX_HZ) { c.b = BFO_MAX_HZ; }
                if (c.b < -BFO_MAX_HZ) { c.b = -BFO_MAX_HZ; }
            } else if (item == RM_BW) {
                if (c.b < 0) { c.b = 0; }
                if (c.b > bw_max()) { c.b = bw_max(); }
            } else if (item == RM_STEP) {
                int max = step_count(mode_slot(s_ui.mode));
                if (c.b < 0) { c.b = 0; }
                if (c.b > max) { c.b = max; }
            }
        }
    } else if (httpd_query_key_value(q, "set", val, sizeof(val)) == ESP_OK) {
        if (strcmp(val, "utc") == 0) {
            c.type = WEB_CMD_UTC;
            if (httpd_query_key_value(q, "v", arg, sizeof(arg)) != ESP_OK ||
                !parse_int(arg, &c.a)) {
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad value");
                return ESP_FAIL;
            }
        } else if (strcmp(val, "time") == 0) {
            if (httpd_query_key_value(q, "v", arg, sizeof(arg)) == ESP_OK) {
                snprintf(c.s1, sizeof(c.s1), "%.*s", (int)sizeof(c.s1) - 1, arg);
                c.type = WEB_CMD_TIME;
            }
        } else if (strcmp(val, "follow") == 0) {
            c.type = WEB_CMD_FOLLOW;
            if (httpd_query_key_value(q, "v", arg, sizeof(arg)) != ESP_OK ||
                !parse_int(arg, &c.a)) {
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad value");
                return ESP_FAIL;
            }
        }
    } else if (httpd_query_key_value(q, "ui", val, sizeof(val)) == ESP_OK) {
        if (strncmp(val, "RM_MOD_", 7) == 0 && val[7] >= 'A' && val[7] <= 'H' &&
            val[8] == '\0') {
            c.type = WEB_CMD_UI_EVENT;
            snprintf(c.s1, sizeof(c.s1), "%.*s", (int)sizeof(c.s1) - 1, val);
        } else {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad ui");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "setui", val, sizeof(val)) == ESP_OK) {
        if (strncmp(val, "ST_MOD_", 7) == 0 && val[7] >= 'A' && val[7] <= 'H' &&
            val[8] == '\0') {
            c.type = WEB_CMD_UI_EVENT;
            snprintf(c.s1, sizeof(c.s1), "%.*s", (int)sizeof(c.s1) - 1, val);
        } else {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad setui");
            return ESP_FAIL;
        }
    } else if (httpd_query_key_value(q, "wifi", val, sizeof(val)) == ESP_OK) {
        if (strcmp(val, "off") == 0) {
            c.type = WEB_CMD_WIFI_OFF;
        } else if (strcmp(val, "ap") == 0) {
            c.type = WEB_CMD_WIFI_AP;
        } else if (strcmp(val, "scan") == 0) {
            c.type = WEB_CMD_WIFI_SCAN;
        } else {
            char ssid[200] = "";
            char pass[256] = "";
            if (httpd_query_key_value(q, "ssid", ssid, sizeof(ssid)) == ESP_OK) {
                url_decode(ssid);
            }
            if (httpd_query_key_value(q, "pass", pass, sizeof(pass)) == ESP_OK) {
                url_decode(pass);
            }
            snprintf(c.s1, sizeof(c.s1), "%s", ssid);
            snprintf(c.s2, sizeof(c.s2), "%s", pass);
            c.type = WEB_CMD_WIFI_STA;
        }
    }

    if (c.type == WEB_CMD_NONE) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "unknown cmd");
        return ESP_FAIL;
    }
    if (!web_cmd_push(&c)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "busy");
        return ESP_FAIL;
    }
    esp_err_t err;
    if (back[0]) {
        httpd_resp_set_status(req, "303 See Other");
        httpd_resp_set_hdr(req, "Location", back);
        httpd_resp_set_type(req, "text/plain");
        err = httpd_resp_send(req, "OK", 2);
    } else {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        err = httpd_resp_sendstr(req, "{\"ok\":true}");
    }
    return err;
}

/* ---------------------------------------------- 2.2.10 weather location API */
static void wxloc_json_esc(char *dst, size_t n, const char *src)
{
    size_t o = 0;
    if (!dst || n == 0) {
        return;
    }
    for (const unsigned char *p = (const unsigned char *)(src ? src : "");
         *p && o + 2 < n; ++p) {
        if (*p == '"' || *p == '\\') {
            dst[o++] = ' ';
        } else if (*p < 0x20) {
            dst[o++] = ' ';
        } else {
            dst[o++] = (char)*p;
        }
    }
    dst[o] = '\0';
}

static esp_err_t http_wxloc_get(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char *out = (char *)malloc(1536);
    if (!out) {
        return ESP_FAIL;
    }
    char loc[64];
    wxloc_json_esc(loc, sizeof(loc), s_weather_location);
    int p = snprintf(out, 1536,
                     "{\"ok\":true,\"auto\":%s,\"loc\":\"%s\",\"max\":10,"
                     "\"list\":[",
                     weather_is_auto() ? "true" : "false", loc);
    int n = weather_loc_count();
    if (n > 10) {
        n = 10;
    }
    for (int i = 0; i < n && p < 1400; ++i) {
        const wx_loc_t *it = weather_loc_at(i);
        if (!it) {
            break;
        }
        char nm[64], lc[64];
        wxloc_json_esc(nm, sizeof(nm), it->name);
        wxloc_json_esc(lc, sizeof(lc), it->loc);
        p += snprintf(out + p, 1536 - (size_t)p,
                      "%s{\"name\":\"%s\",\"loc\":\"%s\"}",
                      i ? "," : "", nm, lc);
    }
    snprintf(out + p, 1536 - (size_t)p, "]}");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t e = httpd_resp_sendstr(req, out);
    free(out);
    return e;
}

static esp_err_t http_wxloc_post(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    if (!request_is_same_origin(req)) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "forbidden");
        return ESP_FAIL;
    }
    char q[384];
    char val[128];
    web_cmd_t c;
    memset(&c, 0, sizeof(c));
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "do", val, sizeof(val)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad query");
        return ESP_FAIL;
    }
    if (strcmp(val, "auto") == 0) {
        c.type = WEB_CMD_WX_AUTO;
    } else if (strcmp(val, "set") == 0) {
        char loc[128] = "";
        if (httpd_query_key_value(q, "loc", loc, sizeof(loc)) == ESP_OK) {
            url_decode(loc);
        }
        snprintf(c.s1, sizeof(c.s1), "%.*s", (int)sizeof(c.s1) - 1, loc);
        c.type = WEB_CMD_WX_SET;
    } else if (strcmp(val, "add") == 0) {
        char loc[128] = "", nm[80] = "";
        if (httpd_query_key_value(q, "loc", loc, sizeof(loc)) == ESP_OK) {
            url_decode(loc);
        }
        if (httpd_query_key_value(q, "name", nm, sizeof(nm)) == ESP_OK) {
            url_decode(nm);
        }
        snprintf(c.s1, sizeof(c.s1), "%.*s", (int)sizeof(c.s1) - 1, loc);
        snprintf(c.s2, sizeof(c.s2), "%.*s", (int)sizeof(c.s2) - 1, nm);
        c.type = WEB_CMD_WX_ADD;
    } else if (strcmp(val, "del") == 0) {
        char iv[16] = "";
        if (httpd_query_key_value(q, "i", iv, sizeof(iv)) != ESP_OK ||
            !parse_int(iv, &c.a) || c.a < 0 || c.a > 10) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad index");
            return ESP_FAIL;
        }
        c.type = WEB_CMD_WX_DEL;
    } else {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad do");
        return ESP_FAIL;
    }
    if (!web_cmd_push(&c)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "busy");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* ------------------------------------------------------------ /flash 파일 */

static const char *ctype_of(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot) {
        return "application/octet-stream";
    }
    if (!strcasecmp(dot, ".html") || !strcasecmp(dot, ".htm")) {
        return "text/html; charset=utf-8";
    }
    if (!strcasecmp(dot, ".css")) {
        return "text/css; charset=utf-8";
    }
    if (!strcasecmp(dot, ".js")) {
        return "application/javascript; charset=utf-8";
    }
    if (!strcasecmp(dot, ".json")) {
        return "application/json";
    }
    if (!strcasecmp(dot, ".png")) {
        return "image/png";
    }
    if (!strcasecmp(dot, ".lua") || !strcasecmp(dot, ".txt") ||
        !strcasecmp(dot, ".md")) {
        return "text/plain; charset=utf-8";
    }
    return "application/octet-stream";
}

/* 웹 파일 관리자에서 감출 파일: 예전 펌웨어가 남긴 wifi.txt 에는
   SSID/비밀번호가 평문이라 목록·다운로드에서 계속 숨긴다. */
static bool web_file_hidden(const char *path)
{
    const char *base = path ? strrchr(path, '/') : NULL;
    base = base ? base + 1 : path;
    return base && strcmp(base, "wifi.txt") == 0;
}

/* ?path= 값을 /flash 기준 상대 경로로 */
static bool files_query_path(httpd_req_t *req, char *out, size_t n)
{
    char q[200];
    char val[160];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) {
        return false;
    }
    if (httpd_query_key_value(q, "path", val, sizeof(val)) != ESP_OK) {
        return false;
    }
    url_decode(val);
    return flashfs_path(val, out, n);
}

static esp_err_t http_files_api_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char full[176];
    if (!files_query_path(req, full, sizeof(full))) {
        snprintf(full, sizeof(full), "/flash");
    }
    if (flashfs_size(full) >= 0) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"not a folder\"}");
    }
    static flashfs_entry_t list[FLASHFS_MAX_ENTRIES];
    char rel[160];
    snprintf(rel, sizeof(rel), "%s", full[6] ? full + 6 : "");
    if (rel[0] == '\0') {
        snprintf(rel, sizeof(rel), "/");
    }
    int n = flashfs_list(rel, list, FLASHFS_MAX_ENTRIES);
    size_t o = 0;
    bool listed = false;
    o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o,
                          "{\"ok\":true,\"path\":\"%s\",\"files\":[", full);
    for (int i = 0; i < n && o < WEB_PAGE_MAX - 200; ++i) {
        if (web_file_hidden(list[i].name)) {
            continue;
        }
        o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o,
                              "%s{\"name\":\"%s\",\"dir\":%s,\"size\":%u}",
                              listed ? "," : "", list[i].name,
                              list[i].dir ? "true" : "false",
                              (unsigned)list[i].size);
        listed = true;
    }
    o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o, "]}");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, o);
}

/* 업로드: 본문을 받는 대로 LittleFS 에 스트리밍한다. */
static esp_err_t http_files_upload_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char full[176];
    if (!files_query_path(req, full, sizeof(full))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    if (req->content_len <= 0 || req->content_len > 256 * 1024) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"size\"}");
    }
    FILE *f = fopen(full, "wb");
    if (!f) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"open\"}");
    }
    char buf[1024];
    int left = req->content_len;
    bool ok = true;
    /* 소켓 타임아웃은 유한하게만 재시도한다: 예전처럼 continue 하면
       httpd 단일 태스크가 이 요청에 붙잡혀 다른 응답이 멈춘다. */
    int timeouts = 0;
    const int max_timeouts = 3;
    const uint32_t deadline = now_ms() + 60000u;
    while (left > 0) {
        int want = left > (int)sizeof(buf) ? (int)sizeof(buf) : left;
        int got = httpd_req_recv(req, buf, want);
        if (got <= 0) {
            if (got == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts <= max_timeouts &&
                (int32_t)(now_ms() - deadline) < 0) {
                continue;
            }
            ok = false;
            break;
        }
        timeouts = 0;
        if (fwrite(buf, 1, (size_t)got, f) != (size_t)got) {
            ok = false;
            break;
        }
        left -= got;
    }
    fclose(f);
    if (!ok) {
        remove(full);
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"write\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t http_files_download_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char full[176];
    if (!files_query_path(req, full, sizeof(full))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "path");
    }
    if (web_file_hidden(full)) {
        /* 예전 펌웨어의 평문 wifi.txt 는 목록에도 내려받기에도 내보내지 않는다 */
        httpd_resp_send_404(req);
        return ESP_OK;
    }
    FILE *f = fopen(full, "rb");
    if (!f) {
        httpd_resp_set_status(req, "404 Not Found");
        return httpd_resp_sendstr(req, "not found");
    }
    const char *base = strrchr(full, '/');
    base = base ? base + 1 : full;
    httpd_resp_set_type(req, ctype_of(base));
    char disp[220];
    snprintf(disp, sizeof(disp), "attachment; filename=\"%s\"", base);
    httpd_resp_set_hdr(req, "Content-Disposition", disp);
    char buf[1024];
    size_t n = 0;
    esp_err_t err = ESP_OK;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        err = httpd_resp_send_chunk(req, buf, n);
        if (err != ESP_OK) {
            break;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return err;
}

static esp_err_t http_files_delete_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char full[176];
    char rel[160];
    if (!files_query_path(req, full, sizeof(full))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    snprintf(rel, sizeof(rel), "%s", full[6] ? full + 6 : "");
    if (rel[0] == '\0' || !flashfs_remove(rel)) {
        httpd_resp_set_status(req, "404 Not Found");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"remove\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* 새 단일 페이지 웹 UI */
esp_err_t http_home_handler(httpd_req_t *req)
{
    /* FoxClover 2.2.1: /app is the same unified SPA as / and /radio. */
    return serve_web_ui(req);
}

/* GET /api/presets — JSON list for the SPA Presets tab.
   POST /api/presets — rename (form body: i=<slot>&n=<name>).
   Recall / save / delete use the existing /api/cmd?preset= / save= / del=. */
esp_err_t http_presets_api_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    if (req->method == HTTP_POST) {
        if (!request_is_same_origin(req)) {
            httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "forbidden");
            return ESP_FAIL;
        }
        char body[192];
        int len = httpd_req_recv(req, body, sizeof(body) - 1);
        bool ok = false;
        if (len > 0) {
            body[len] = '\0';
            char si[8];
            char nm[STORAGE_NAME_LEN];
            form_get(body, "i", si, sizeof(si));
            form_get(body, "n", nm, sizeof(nm));
            int idx = atoi(si);
            if (idx >= 0 && idx < STORAGE_PRESET_SLOTS) {
                snprintf(s_pnames.name[idx], STORAGE_NAME_LEN, "%s", nm);
                storage_save_names(&s_pnames);
                if (s_hmi == HMI_FAV) {
                    fav_side_draw();
                }
                ok = true;
            }
        }
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_sendstr(req, ok ? "{\"ok\":true}"
                                           : "{\"ok\":false,\"error\":\"bad preset\"}");
    }
    size_t o = 0;
    o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o,
                          "{\"ok\":true,\"count\":%u,\"slots\":%d,\"active\":%d,"
                          "\"presets\":[",
                          (unsigned)s_presets.count, STORAGE_PRESET_SLOTS,
                          (int)s_ui.preset_slot);
    bool first = true;
    for (int i = 0; i < s_presets.count && i < STORAGE_PRESET_SLOTS &&
                    o < WEB_PAGE_MAX - 200; ++i) {
        const preset_entry_t *p = &s_presets.slot[i];
        if (!p->freq_hz) {
            continue;
        }
        char f[28];
        fmt_freq_web(p->freq_hz, (radio_mode_t)p->mode, f, sizeof(f));
        char nm[48];
        json_escape(nm, sizeof(nm), s_pnames.name[i]);
        const char *bn = (p->band < band_count) ? band_table[p->band].name : "?";
        char be[48];
        json_escape(be, sizeof(be), bn);
        o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o,
                              "%s{\"i\":%d,\"name\":\"%s\",\"freq\":\"%s\","
                              "\"freq_hz\":%lu,\"band\":\"%s\",\"band_idx\":%u,"
                              "\"mode\":\"%s\",\"active\":%s}",
                              first ? "" : ",", i, nm, f,
                              (unsigned long)p->freq_hz, be, (unsigned)p->band,
                              mode_str((radio_mode_t)p->mode),
                              (s_ui.preset_slot == i) ? "true" : "false");
        first = false;
    }
    o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o, "]}");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, o);
}

/* ------------------------------------------------------ 애드온 API ----- */

/* /flash/addons 에 넣을 수 있는 파일명인지 검사 */
static bool addon_name_ok(const char *name)
{
    size_t n = name ? strlen(name) : 0;
    if (n < 5 || n > 63) {
        return false;
    }
    if (strcasecmp(name + n - 4, ".lua") != 0) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        char c = name[i];
        if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.')) {
            return false;
        }
    }
    return strstr(name, "..") == NULL;
}

/* "x.lua" 또는 "addons/x.lua" → "addons/x.lua" */
static bool addon_rel_from_query(httpd_req_t *req, char *rel, size_t n)
{
    char q[128];
    char file[80] = "";
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "file", file, sizeof(file)) != ESP_OK) {
        return false;
    }
    const char *base = strrchr(file, '/');
    base = base ? base + 1 : file;
    if (!addon_name_ok(base)) {
        return false;
    }
    snprintf(rel, n, "addons/%s", base);
    return true;
}

static esp_err_t http_addons_list_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    /* 애드온은 실행형(app)만 있다: bg/on 은 항상 false 로 내보내
       웹 화면이 목록과 Run 버튼만 보여 주게 한다. */
    static flashfs_entry_t list[FLASHFS_MAX_ENTRIES];
    int n = flashfs_list("addons", list, FLASHFS_MAX_ENTRIES);
    size_t o = 0;
    o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o,
                          "{\"ok\":true,\"running\":%d,\"addons\":[",
                          addons_app_active() ? 1 : 0);
    bool first = true;
    for (int i = 0; i < n && o < WEB_PAGE_MAX - 260; ++i) {
        size_t nl = strlen(list[i].name);
        if (list[i].dir || nl < 5 ||
            strcasecmp(list[i].name + nl - 4, ".lua") != 0) {
            continue;
        }
        char path[64];
        snprintf(path, sizeof(path), "addons/%s", list[i].name);
        char nm[96];
        json_escape(nm, sizeof(nm), list[i].name);
        o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o,
                              "%s{\"file\":\"%s\",\"name\":\"%s\",\"size\":%u,"
                              "\"wifi\":%s,\"bg\":false,"
                              "\"on\":false,\"trusted\":%s}",
                              first ? "" : ",", list[i].name, nm,
                              (unsigned)list[i].size,
                              addons_wants_wifi(path) ? "true" : "false",
                              addons_is_trusted(path) ? "true" : "false");
        first = false;
    }
    o += (size_t)snprintf(page + o, WEB_PAGE_MAX - o, "]}");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page, o);
}

static esp_err_t http_addons_upload_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char q[128];
    char name[80] = "";
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        httpd_query_key_value(q, "name", name, sizeof(name));
    }
    if (!addon_name_ok(name)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"name .lua\"}");
    }
    if (req->content_len <= 0 || req->content_len > ADDON_SCRIPT_MAX) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"size\"}");
    }
    flashfs_mkdir("addons");
    char rel[96];
    char full[176];
    snprintf(rel, sizeof(rel), "addons/%s", name);
    if (!flashfs_path(rel, full, sizeof(full))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    FILE *f = fopen(full, "wb");
    if (!f) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"open\"}");
    }
    char buf[1024];
    int left = req->content_len;
    bool ok = true;
    int timeouts = 0;
    const int max_timeouts = 3;
    const uint32_t deadline = now_ms() + 60000u;
    while (left > 0) {
        int want = left > (int)sizeof(buf) ? (int)sizeof(buf) : left;
        int got = httpd_req_recv(req, buf, want);
        if (got <= 0) {
            if (got == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts <= max_timeouts &&
                (int32_t)(now_ms() - deadline) < 0) {
                continue;
            }
            ok = false;
            break;
        }
        timeouts = 0;
        if (fwrite(buf, 1, (size_t)got, f) != (size_t)got) {
            ok = false;
            break;
        }
        left -= got;
    }
    fclose(f);
    if (!ok) {
        remove(full);
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"write\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t http_addons_delete_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char rel[96];
    if (!addon_rel_from_query(req, rel, sizeof(rel)) || !flashfs_remove(rel)) {
        httpd_resp_set_status(req, "404 Not Found");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"remove\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

static esp_err_t http_addons_run_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char rel[96];
    if (!addon_rel_from_query(req, rel, sizeof(rel))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"file\"}");
    }
    bool ok = ui_req_push(UI_REQ_RUN_ADDON, 0, rel);
    httpd_resp_set_type(req, "application/json");
    if (!ok) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"busy\"}");
    }
    return httpd_resp_sendstr(req, "{\"ok\":true,\"queued\":true}");
}

/* ---------------------------------------------- 파일 탐색기 API ----- */

static bool fs_qkey(httpd_req_t *req, const char *key, char *out, size_t n)
{
    char q[512];
    char v[220];
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK) {
        return false;
    }
    if (httpd_query_key_value(q, key, v, sizeof(v)) != ESP_OK) {
        return false;
    }
    url_decode(v);
    snprintf(out, n, "%s", v);
    return out[0] != '\0';
}

static bool fs_copy_file(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb");
    if (!in) {
        return false;
    }
    FILE *out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    char buf[1024];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    fclose(in);
    fclose(out);
    if (!ok) {
        remove(dst);
    }
    return ok;
}

static bool fs_copy_rec(const char *src, const char *dst, int depth)
{
    if (depth > 4) {
        return false;
    }
    struct stat st;
    if (stat(src, &st) != 0) {
        return false;
    }
    if (!S_ISDIR(st.st_mode)) {
        return fs_copy_file(src, dst);
    }
    mkdir(dst, 0777);
    DIR *d = opendir(src);
    if (!d) {
        return false;
    }
    struct dirent *e;
    bool ok = true;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        char s2[176];
        char d2[176];
        if (snprintf(s2, sizeof(s2), "%s/%s", src, e->d_name) >= (int)sizeof(s2) ||
            snprintf(d2, sizeof(d2), "%s/%s", dst, e->d_name) >= (int)sizeof(d2)) {
            ok = false;
            continue;
        }
        if (!fs_copy_rec(s2, d2, depth + 1)) {
            ok = false;
        }
    }
    closedir(d);
    return ok;
}

/* src/dst 는 /flash 기준. dst 는 대상 폴더. */
static esp_err_t http_files_copy_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char s[220], d[220];
    if (!fs_qkey(req, "src", s, sizeof(s)) || !fs_qkey(req, "dst", d, sizeof(d))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"src/dst\"}");
    }
    char fs[176], fd[176];
    if (!flashfs_path(s, fs, sizeof(fs)) || !flashfs_path(d, fd, sizeof(fd))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    const char *base = strrchr(fs, '/');
    base = base ? base + 1 : fs;
    char target[176];
    if (snprintf(target, sizeof(target), "%s%s%s", fd, fd[0] ? "/" : "", base) >=
        (int)sizeof(target)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"long\"}");
    }
    size_t fl = strlen(fs);
    if (strncmp(target, fs, fl) == 0 && target[fl] == '/') {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"self\"}");
    }
    bool ok = fs_copy_rec(fs, target, 0);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, ok ? "{\"ok\":true}" :
                                    "{\"ok\":false,\"error\":\"copy\"}");
}

static esp_err_t http_files_move_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char s[220], d[220];
    if (!fs_qkey(req, "src", s, sizeof(s)) || !fs_qkey(req, "dst", d, sizeof(d))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"src/dst\"}");
    }
    char fs[176], fd[176];
    if (!flashfs_path(s, fs, sizeof(fs)) || !flashfs_path(d, fd, sizeof(fd))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    const char *base = strrchr(fs, '/');
    base = base ? base + 1 : fs;
    char target[176];
    if (snprintf(target, sizeof(target), "%s%s%s", fd, fd[0] ? "/" : "", base) >=
        (int)sizeof(target)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"long\"}");
    }
    bool ok = flashfs_rename(fs, target);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, ok ? "{\"ok\":true}" :
                                    "{\"ok\":false,\"error\":\"move\"}");
}

static esp_err_t http_files_mkdir_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char p[220];
    if (!fs_qkey(req, "path", p, sizeof(p))) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    char fp[176];
    if (!flashfs_path(p, fp, sizeof(fp)) || fp[0] == '\0') {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"path\"}");
    }
    bool ok = flashfs_mkdir(fp);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, ok ? "{\"ok\":true}" :
                                    "{\"ok\":false,\"error\":\"mkdir\"}");
}

/* /flash/web/ 정적 파일: 업로드한 UI 로 기본 페이지를 대체한다. */
static esp_err_t http_flashweb_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    char rel[160];
    snprintf(rel, sizeof(rel), "web%s", req->uri + 4);
    char full[176];
    if (!flashfs_path(rel, full, sizeof(full))) {
        httpd_resp_send_404(req);
        return ESP_OK;
    }
    if (flashfs_size(rel) < 0) {
        httpd_resp_send_404(req);
        return ESP_OK;
    }
    FILE *f = fopen(full, "rb");
    if (!f) {
        httpd_resp_send_404(req);
        return ESP_OK;
    }
    const char *base = strrchr(full, '/');
    httpd_resp_set_type(req, ctype_of(base ? base + 1 : full));
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[1024];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
            break;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

/* ---------------------------------------------- 2.2.12: 애드온 /addon ---- */
/* 한 줄 소개: 애드온이 mr.web_html() 로 페이지를 올리지 않았을 때 보여 주는
   작은 다크 상태 페이지. */
static const char ADDON_WEB_EMPTY_HTML[] =
    "<!doctype html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>FoxClover add-on</title><style>"
    "html,body{margin:0;height:100%;background:#0B121C;color:#E8EDF5;"
    "font:15px/1.5 system-ui,-apple-system,'Segoe UI',Roboto,sans-serif;"
    "display:flex;align-items:center;justify-content:center;text-align:center}"
    "b{color:#66C973;font-size:18px}p{color:#8A97AB;margin:6px 0 0}"
    "</style></head><body><div><b>No add-on web page active</b>"
    "<p>Run an add-on that calls mr.web_html() on the radio.</p>"
    "</div></body></html>";

/* GET /addon — the running add-on's mr.web_html() page (Basic Auth inherited). */
static esp_err_t http_addon_page_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    size_t len = 0;
    const char *html = addon_web_html_lock(&len);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err;
    if (!html || len == 0) {
        err = httpd_resp_sendstr(req, ADDON_WEB_EMPTY_HTML);
    } else {
        err = httpd_resp_send(req, html, len);
    }
    addon_web_unlock();
    return err;
}

/* GET /addon/data — the running add-on's mr.web_json() buffer. */
static esp_err_t http_addon_data_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    size_t len = 0;
    const char *json = addon_web_json_lock(&len);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err;
    if (!json || len == 0) {
        err = httpd_resp_sendstr(req,
                                 "{\"ok\":false,\"error\":\"no add-on json\"}");
    } else {
        err = httpd_resp_send(req, json, len);
    }
    addon_web_unlock();
    return err;
}

/* POST /addon/cmd — browser -> running add-on message, drained by the Lua
   add-on with mr.web_poll(). JSON or plain text body, max 2048 B, queued
   in the 8-slot PSRAM ring. 413 when the body is empty or too large,
   503 when the 8-slot ring is full. */
static esp_err_t http_addon_cmd_handler(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (req->content_len <= 0 || req->content_len > ADDON_WEB_CMD_MAX) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        return httpd_resp_sendstr(req,
                                  "{\"ok\":false,\"error\":\"size\"}");
    }
    char *buf = (char *)heap_caps_malloc((size_t)req->content_len + 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req,
                                  "{\"ok\":false,\"error\":\"mem\"}");
    }
    int left = req->content_len;
    int got_total = 0;
    bool ok = true;
    int timeouts = 0;
    const uint32_t deadline = now_ms() + 5000u;
    while (left > 0) {
        int got = httpd_req_recv(req, buf + got_total, (size_t)left);
        if (got <= 0) {
            if (got == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts <= 3 &&
                (int32_t)(now_ms() - deadline) < 0) {
                continue;
            }
            ok = false;
            break;
        }
        timeouts = 0;
        got_total += got;
        left -= got;
    }
    if (!ok || got_total <= 0) {
        heap_caps_free(buf);
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req,
                                  "{\"ok\":false,\"error\":\"body\"}");
    }
    buf[got_total] = '\0';
    if (!addon_web_cmd_push(buf, (size_t)got_total)) {
        heap_caps_free(buf);
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req,
                                  "{\"ok\":false,\"error\":\"queue full\"}");
    }
    heap_caps_free(buf);
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* GET /api/settings — 2.2.12: optional external I2S DAC pins (default -1 =
   disabled). EXPERIMENTAL / UNVERIFIED ON HARDWARE: the stock ATS-Mini has
   only the SI4732 analog audio path. */
static esp_err_t http_settings_api_get(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    int b = -1, l = -1, d = -1;
    audio_stream_config_get(&b, &l, &d);
    bool on = (b >= 0 && l >= 0 && d >= 0);
    char out[224];
    int n = snprintf(out, sizeof(out),
                     "{\"ok\":true,\"i2s_enabled\":%s,\"i2s_bclk\":%d,"
                     "\"i2s_lrc\":%d,\"i2s_dout\":%d,\"audio_state\":\"%s\","
                     "\"i2s_verified\":false}",
                     on ? "true" : "false", b, l, d,
                     audio_stream_state_name());
    if (n < 0) {
        n = 0;
    } else if (n >= (int)sizeof(out)) {
        n = (int)sizeof(out) - 1;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, out, (size_t)n);
}

/* POST /api/settings — form body: i2s_bclk=<n>&i2s_lrc=<n>&i2s_dout=<n>
   (-1 disables). Pins are validated against LCD / SI4732 / encoder and saved
   in NVS; a bad pin set is rejected with 400 and nothing changes. */
static esp_err_t http_settings_api_post(httpd_req_t *req)
{
    if (!web_authorized(req)) {
        return web_require_auth(req);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (req->content_len <= 0 || req->content_len > 127) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"bad body\"}");
    }
    char body[128];
    int got = httpd_req_recv(req, body, sizeof(body) - 1);
    if (got <= 0) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"recv\"}");
    }
    body[got] = '\0';
    char vb[16], vl[16], vd[16];
    form_get(body, "i2s_bclk", vb, sizeof(vb));
    form_get(body, "i2s_lrc", vl, sizeof(vl));
    form_get(body, "i2s_dout", vd, sizeof(vd));
    int32_t b = -1, l = -1, d = -1;
    if (!vb[0] || !vl[0] || !vd[0] ||
        !parse_int(vb, &b) || !parse_int(vl, &l) || !parse_int(vd, &d)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req,
                                  "{\"ok\":false,\"error\":\"bad pin value\"}");
    }
    char why[80] = "";
    if (!audio_stream_configure((int)b, (int)l, (int)d, why, sizeof(why))) {
        char out[192];
        int n = snprintf(out, sizeof(out),
                         "{\"ok\":false,\"error\":\"%s\"}", why);
        if (n < 0) {
            n = 0;
        } else if (n >= (int)sizeof(out)) {
            n = (int)sizeof(out) - 1;
        }
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, out, (size_t)n);
    }
    bool on = (b >= 0 && l >= 0 && d >= 0);
    char out[192];
    int n = snprintf(out, sizeof(out),
                     "{\"ok\":true,\"i2s_enabled\":%s,\"i2s_bclk\":%d,"
                     "\"i2s_lrc\":%d,\"i2s_dout\":%d,\"i2s_verified\":false}",
                     on ? "true" : "false", (int)b, (int)l, (int)d);
    if (n < 0) {
        n = 0;
    } else if (n >= (int)sizeof(out)) {
        n = (int)sizeof(out) - 1;
    }
    return httpd_resp_send(req, out, (size_t)n);
}

/* /files — 업로드·목록·내려받기·삭제 (LittleFS /flash) */
void http_start(void)
{
    if (s_http) {
        return;
    }
    if (!s_web_q) {
        s_web_q = xQueueCreate(8, sizeof(web_cmd_t));
    }
    web_auth_init();
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    /* 페이지 버퍼(s_page)가 PSRAM 이므로 핸들러는 8 KB 로 충분하다.
       내부 RAM 4 KB 를 애드온/Lua 쪽에 남겨 둔다. */
    cfg.stack_size = 8192;
    /* 느린 브라우저·큰 업로드에서 5 초(기본값)에 끊기던 것을 늘린다. */
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    cfg.max_uri_handlers = 96;
    esp_err_t err = httpd_start(&s_http, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE("web", "httpd_start failed: %s", esp_err_to_name(err));
        s_http = NULL;
        return;
    }
    httpd_uri_t root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = http_root_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t app_ui = {
        .uri = "/app",
        .method = HTTP_GET,
        .handler = http_home_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addons_list = {
        .uri = "/api/addons",
        .method = HTTP_GET,
        .handler = http_addons_list_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addons_upload = {
        .uri = "/api/addons/upload",
        .method = HTTP_POST,
        .handler = http_addons_upload_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addons_delete = {
        .uri = "/api/addons/delete",
        .method = HTTP_POST,
        .handler = http_addons_delete_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addons_run = {
        .uri = "/api/addons/run",
        .method = HTTP_POST,
        .handler = http_addons_run_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t fs_copy = {
        .uri = "/api/files/copy",
        .method = HTTP_POST,
        .handler = http_files_copy_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t fs_move = {
        .uri = "/api/files/move",
        .method = HTTP_POST,
        .handler = http_files_move_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t fs_mkdir = {
        .uri = "/api/files/mkdir",
        .method = HTTP_POST,
        .handler = http_files_mkdir_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t docs = {
        .uri = "/docs",
        .method = HTTP_GET,
        .handler = http_docs_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t radio = {
        .uri = "/radio",
        .method = HTTP_GET,
        .handler = http_radio_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t status = {
        .uri = "/api/status",
        .method = HTTP_GET,
        .handler = http_status_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t cmd = {
        .uri = "/api/cmd",
        .method = HTTP_GET,
        .handler = http_cmd_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t wifi_api = {
        .uri = "/api/wifi",
        .method = HTTP_GET,
        .handler = http_wifi_api_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t adc_api = {
        .uri = "/api/adc",
        .method = HTTP_GET,
        .handler = http_adc_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t pcm_api = {
        .uri = "/api/stream",
        .method = HTTP_GET,
        .handler = http_pcm_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t listen_page = {
        .uri = "/listen",
        .method = HTTP_GET,
        .handler = http_listen_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t info = {
        .uri = "/info",
        .method = HTTP_GET,
        .handler = http_info_redirect,
        .user_ctx = NULL,
    };
    httpd_uri_t presets = {
        .uri = "/presets",
        .method = HTTP_GET,
        .handler = http_presets_redirect,
        .user_ctx = NULL,
    };
    httpd_uri_t presets_api = {
        .uri = "/api/presets",
        .method = HTTP_GET,
        .handler = http_presets_api_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t presets_api_post = {
        .uri = "/api/presets",
        .method = HTTP_POST,
        .handler = http_presets_api_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t wifi = {
        .uri = "/wifi",
        .method = HTTP_GET,
        .handler = http_wifi_redirect,
        .user_ctx = NULL,
    };
    httpd_uri_t settings = {
        .uri = "/settings",
        .method = HTTP_GET,
        .handler = http_settings_redirect,
        .user_ctx = NULL,
    };
    httpd_uri_t webauth = {
        .uri = "/api/webauth",
        .method = HTTP_POST,
        .handler = http_webauth_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t shot = {
        .uri = "/api/screenshot",
        .method = HTTP_GET,
        .handler = http_screenshot_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t setup = {
        .uri = "/setup",
        .method = HTTP_GET,
        .handler = http_setup_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t setup_api = {
        .uri = "/api/setup",
        .method = HTTP_POST,
        .handler = http_setup_api_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t licenses = {
        .uri = "/licenses",
        .method = HTTP_GET,
        .handler = http_licenses_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t files_page = {
        .uri = "/files",
        .method = HTTP_GET,
        .handler = http_files_redirect,
        .user_ctx = NULL,
    };
    httpd_uri_t files_api = {
        .uri = "/api/files",
        .method = HTTP_GET,
        .handler = http_files_api_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t files_up = {
        .uri = "/api/files/upload",
        .method = HTTP_POST,
        .handler = http_files_upload_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t files_dl = {
        .uri = "/api/files/download",
        .method = HTTP_GET,
        .handler = http_files_download_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t files_del = {
        .uri = "/api/files",
        .method = HTTP_DELETE,
        .handler = http_files_delete_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t flashweb = {
        .uri = "/web/*",
        .method = HTTP_GET,
        .handler = http_flashweb_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addon_page = {
        .uri = "/addon",
        .method = HTTP_GET,
        .handler = http_addon_page_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addon_data = {
        .uri = "/addon/data",
        .method = HTTP_GET,
        .handler = http_addon_data_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t addon_cmd = {
        .uri = "/addon/cmd",
        .method = HTTP_POST,
        .handler = http_addon_cmd_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t settings_api_get = {
        .uri = "/api/settings",
        .method = HTTP_GET,
        .handler = http_settings_api_get,
        .user_ctx = NULL,
    };
    httpd_uri_t settings_api_post = {
        .uri = "/api/settings",
        .method = HTTP_POST,
        .handler = http_settings_api_post,
        .user_ctx = NULL,
    };
    httpd_register_uri_handler(s_http, &webauth);
    httpd_register_uri_handler(s_http, &shot);
    httpd_register_uri_handler(s_http, &setup);
    httpd_register_uri_handler(s_http, &setup_api);
    httpd_register_uri_handler(s_http, &licenses);
    httpd_register_uri_handler(s_http, &files_page);
    httpd_register_uri_handler(s_http, &files_api);
    httpd_register_uri_handler(s_http, &files_up);
    httpd_register_uri_handler(s_http, &files_dl);
    httpd_register_uri_handler(s_http, &files_del);
    httpd_register_uri_handler(s_http, &flashweb);
    httpd_register_uri_handler(s_http, &addon_page);
    httpd_register_uri_handler(s_http, &addon_data);
    httpd_register_uri_handler(s_http, &addon_cmd);
    httpd_register_uri_handler(s_http, &settings_api_get);
    httpd_register_uri_handler(s_http, &settings_api_post);
    httpd_register_uri_handler(s_http, &root);
    httpd_register_uri_handler(s_http, &app_ui);
    httpd_register_uri_handler(s_http, &addons_list);
    httpd_register_uri_handler(s_http, &addons_upload);
    httpd_register_uri_handler(s_http, &addons_delete);
    httpd_register_uri_handler(s_http, &addons_run);
    httpd_register_uri_handler(s_http, &fs_copy);
    httpd_register_uri_handler(s_http, &fs_move);
    httpd_register_uri_handler(s_http, &fs_mkdir);
    httpd_register_uri_handler(s_http, &docs);
    httpd_register_uri_handler(s_http, &radio);
    httpd_uri_t wxloc_get = {
        .uri = "/api/wxloc",
        .method = HTTP_GET,
        .handler = http_wxloc_get,
        .user_ctx = NULL,
    };
    httpd_uri_t wxloc_post = {
        .uri = "/api/wxloc",
        .method = HTTP_POST,
        .handler = http_wxloc_post,
        .user_ctx = NULL,
    };
    httpd_register_uri_handler(s_http, &status);
    httpd_register_uri_handler(s_http, &cmd);
    httpd_register_uri_handler(s_http, &wxloc_get);
    httpd_register_uri_handler(s_http, &wxloc_post);
    httpd_register_uri_handler(s_http, &wifi_api);
    httpd_register_uri_handler(s_http, &adc_api);
    httpd_register_uri_handler(s_http, &pcm_api);
    httpd_register_uri_handler(s_http, &listen_page);
    httpd_register_uri_handler(s_http, &info);
    httpd_register_uri_handler(s_http, &presets);
    httpd_register_uri_handler(s_http, &presets_api);
    httpd_register_uri_handler(s_http, &presets_api_post);
    httpd_register_uri_handler(s_http, &wifi);
    httpd_register_uri_handler(s_http, &settings);
    ui_web_register(s_http);
}

void http_stop(void)
{
    if (s_http) {
        httpd_stop(s_http);
        s_http = NULL;
    }
}

