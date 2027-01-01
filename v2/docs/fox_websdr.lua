-- @name WebSDR
-- @wifi
-- @hold
-- FoxClover WebSDR (fox_websdr.lua) — FoxClover 2.2.12+
--
-- The radio becomes a tiny web SDR dashboard for your phone / PC:
--   * GET /addon serves the page below (mr.web_html), Basic Auth inherited
--   * the page polls the existing /api/status (RSSI/SNR/freq/band/mode)
--     and drives /api/cmd (freq, band, mode, tune +/-)
--   * 60 fps canvas RSSI waterfall, live RSSI/SNR meters, frequency, band
--     and mode buttons, and a "Listen on KiwiSDR" button tuned to the
--     current frequency (?f=<kHz><mode>)
-- On the radio screen: the crisp http://<ip>/addon URL + live RSSI / freq.
--
-- Controls: Turn dial  = switch between [REFRESH] and [EXIT]
--           Click      = run highlighted button ([EXIT] closes add-on)
--           Long press = DOES NOT EXIT (-- @hold test: shows HOLD count!)
--
-- KiwiSDR host: any KiwiSDR address (http://host:8073). It can also be
-- changed right in the page (saved in the browser's localStorage).
-- Default: a public KiwiSDR in Tokyo; edit if it is offline.

local KIWI_HOST = "http://gnss.proxy.kiwisdr.com:8073"

local PAGE = [==[<!doctype html>
<html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#0B121C">
<title>FoxClover WebSDR</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#0B121C;color:#E8EDF5;font:14px/1.5 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
.wrap{max-width:940px;margin:0 auto;padding:12px 12px 28px}
header{display:flex;align-items:center;gap:10px;margin-bottom:8px}
.brand{font-size:20px;font-weight:800;color:#BAACF0;letter-spacing:-.3px}
.brand i{font-style:normal;color:#66C973}
.chip{margin-left:auto;font-size:11px;font-weight:700;border:1px solid #243347;border-radius:999px;padding:3px 10px;color:#8A97AB;white-space:nowrap}
.chip.on{color:#66C973;border-color:#28563a}
.chip.bad{color:#FF7A7A}
.card{background:#142030;border:1px solid #243347;border-radius:14px;padding:10px 12px;margin-bottom:10px}
.freq{font-size:34px;font-weight:800;letter-spacing:-.5px;line-height:1.15}
.meta{color:#8A97AB;margin-top:2px}
.meters{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:8px}
.meter label{display:flex;justify-content:space-between;font-size:12px;color:#8A97AB}
.meter b{color:#E8EDF5}
.bar{height:8px;background:#1B2A3D;border-radius:999px;overflow:hidden;margin-top:3px}
.bar i{display:block;height:100%;width:0;background:#66C973;border-radius:999px;transition:width .15s}
#sb{background:#5FA8E8}
canvas{display:block;width:100%;height:auto;border-radius:14px;border:1px solid #243347;background:#0B121C}
.row{display:flex;gap:8px;margin:8px 0;flex-wrap:wrap}
input,button,.kbtn{font:inherit;border-radius:10px;border:1px solid #243347;background:#101B29;color:#E8EDF5;padding:8px 10px}
input{flex:1;min-width:130px}
button{cursor:pointer;font-weight:700}
button.on{background:rgba(102,201,115,.16);border-color:#66C973;color:#66C973}
.kbtn{background:rgba(186,172,240,.16);border-color:#BAACF0;color:#BAACF0;text-decoration:none;font-weight:700;display:inline-flex;align-items:center}
.hint{color:#8A97AB;font-size:12px;margin:4px 0 0}
</style></head><body>
<div class="wrap">
<header><span class="brand">Fox<i>Clover</i> WebSDR</span><span class="chip" id="st">connecting...</span></header>
<div class="card">
<div class="freq" id="freq">--</div>
<div class="meta"><span id="band">--</span> &middot; <span id="mode">--</span> &middot; <span id="stn">--</span></div>
<div class="meters">
<div class="meter"><label><span>RSSI</span><b><span id="rssi">0</span> dB&micro;V</b></label><div class="bar"><i id="rb"></i></div></div>
<div class="meter"><label><span>SNR</span><b><span id="snr">0</span> dB</b></label><div class="bar"><i id="sb"></i></div></div>
</div>
</div>
<canvas id="wf" width="900" height="360"></canvas>
<p class="hint">60 fps RSSI waterfall &middot; live /api/status every 250 ms &middot; controls use /api/cmd</p>
<div class="row">
<input id="fin" inputmode="decimal" placeholder="frequency (e.g. 9.750 or 9750)">
<button onclick="setFreq()">Tune</button>
<button onclick="step(-1)">-</button>
<button onclick="step(1)">+</button>
</div>
<div class="row" id="modes">
<button data-m="AM">AM</button><button data-m="LSB">LSB</button><button data-m="USB">USB</button><button data-m="FM">FM</button>
</div>
<div class="row" id="bands"></div>
<div class="row">
<input id="kh" placeholder="KiwiSDR host (http://host:8073)">
<a id="kiwi" class="kbtn" target="_blank" rel="noopener" href="https://rx.kiwisdr.com/">Listen on KiwiSDR &#8599;</a>
</div>
<p class="hint" id="khint">KiwiSDR host can be edited above.</p>
</div>
<div id="closed" style="display:none;position:fixed;inset:0;background:rgba(11,18,28,.94);color:#E8EDF5;align-items:center;justify-content:center;text-align:center;padding:24px">
<div><div style="font-size:22px;font-weight:800;color:#BAACF0;margin-bottom:8px">WebSDR Closed</div>
<div style="color:#8A97AB;font-size:14px">The add-on exited on the radio. Start WebSDR again to resume.</div></div></div>
<script>
'use strict';
var $=function(id){return document.getElementById(id);};
var KIWI_DEFAULT='__KIWI_DEFAULT__';
var cv=$('wf'), ctx=cv.getContext('2d'), W=cv.width, H=cv.height;
var COL=new ImageData(1,H), col32=new Uint32Array(COL.data.buffer);
var LUT=new Uint32Array(256);
for(var li=0;li<256;li++){
  var t=li/255, r,g,b;
  if(t<0.25){var k=t/0.25; r=11+40*k; g=18+70*k; b=34+100*k;}
  else if(t<0.5){var k2=(t-0.25)/0.25; r=51+30*k2; g=88+90*k2; b=134+40*k2;}
  else if(t<0.75){var k3=(t-0.5)/0.25; r=81+90*k3; g=178+35*k3; b=174-50*k3;}
  else {var k4=(t-0.75)/0.25; r=171+84*k4; g=213+40*k4; b=124+130*k4;}
  LUT[li]=(255<<24)|((b|0)<<16)|((g|0)<<8)|(r|0);
}
var rssi=0, snr=0, s=null, sm=0.18;
function frame(){
  ctx.drawImage(cv,0,0,W,H,-1,0,W,H);
  var target=Math.max(0.02,Math.min(1,(rssi/63)*0.72+(snr/63)*0.28));
  sm+=(target-sm)*0.12;
  var c=H/2, w=H*0.16, cur=sm;
  for(var y=0;y<H;y++){
    var d=(y-c)/w, g=Math.exp(-0.5*d*d), n=Math.random();
    var v=cur*(0.62*g+0.30*n)+(n>0.985?0.22*cur:0);
    var i=(v*255)|0; if(i>255)i=255;
    col32[y]=LUT[i];
  }
  ctx.putImageData(COL,W-1,0);
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
function J(u,o){return fetch(u,Object.assign({cache:'no-store'},o||{})).then(function(r){return r.json();});}
function cmd(q){fetch('/api/cmd?'+q,{cache:'no-store'}).catch(function(){}); setTimeout(poll,120);}
function step(d){cmd('tune='+(d>0?'up':'down'));}
function setMode(m){cmd('mode='+m);}
function setFreq(){var v=$('fin').value.trim(); if(v) cmd('freq='+encodeURIComponent(v));}
function drawBands(st){
  var el=$('bands'); if(!st.bands) return;
  if(el.dataset.n!=st.bands.length){
    el.innerHTML=''; el.dataset.n=st.bands.length;
    st.bands.forEach(function(nm,i){
      var b=document.createElement('button'); b.textContent=nm;
      b.onclick=function(){cmd('band='+i);}; el.appendChild(b);
    });
  }
  Array.prototype.forEach.call(el.children,function(b,i){b.classList.toggle('on',i===st.band_idx);});
}
function kiwiLink(st){
  var host=($('kh').value.trim()||KIWI_DEFAULT).replace(/\/+$/,'');
  var hz=st.freq_hz||0, hint=$('khint');
  if(hz<10000||hz>30000000){
    $('kiwi').href='https://rx.kiwisdr.com/';
    hint.textContent='KiwiSDR covers 10 kHz - 30 MHz; this band is out of range - opens the public KiwiSDR list.';
    return;
  }
  var khz=(hz/1000).toFixed(2).replace(/\.?0+$/,'');
  var m=({AM:'am',LSB:'lsb',USB:'usb'})[st.mode]||'am';
  $('kiwi').href=host+'/?f='+khz+m;
  hint.textContent='Opens KiwiSDR at '+khz+' kHz ('+m.toUpperCase()+'). Edit the host above if it is offline.';
}
var alive=true;
function checkAlive(){
  if(!alive) return;
  J('/addon/data').then(function(d){
    if(d&&d.ok===false){
      alive=false;
      $('closed').style.display='flex';
      $('st').textContent='closed';
      $('st').className='chip bad';
    }
  }).catch(function(){});
}
function poll(){
  if(!alive) return;
  return J('/api/status').then(function(st){
    s=st; rssi=st.rssi||0; snr=st.snr||0;
    $('freq').textContent=st.freq||'--';
    $('band').textContent=st.band||'--';
    $('mode').textContent=(st.mode||'--')+(st.stereo?' stereo':'');
    $('stn').textContent=st.station||'no station info';
    $('rssi').textContent=rssi; $('snr').textContent=snr;
    $('rb').style.width=Math.max(0,Math.min(100,rssi*100/63))+'%';
    $('sb').style.width=Math.max(0,Math.min(100,snr*100/63))+'%';
    document.querySelectorAll('#modes button').forEach(function(b){b.classList.toggle('on',b.dataset.m===st.mode);});
    drawBands(st);
    if(document.activeElement!==$('fin')){
      $('fin').value=(st.mode==='FM'?((st.freq_hz||0)/1000000).toFixed(2):((st.freq_hz||0)/1000).toFixed(0));
    }
    kiwiLink(st);
    $('st').textContent=st.radio?('live '+(st.clock||'')):'radio not ready';
    $('st').className='chip '+(st.radio?'on':'');
  }).catch(function(){
    $('st').textContent='offline';
    $('st').className='chip bad';
  });
}
try{$('kh').value=localStorage.getItem('fcKiwiHost')||KIWI_DEFAULT;}catch(e){$('kh').value=KIWI_DEFAULT;}
$('kh').addEventListener('change',function(){
  try{localStorage.setItem('fcKiwiHost',$('kh').value.trim());}catch(e){}
  if(s) kiwiLink(s);
});
document.querySelectorAll('#modes button').forEach(function(b){b.onclick=function(){setMode(b.dataset.m);};});
$('fin').addEventListener('keydown',function(e){if(e.key==='Enter'){e.preventDefault();setFreq();}});
poll(); checkAlive(); setInterval(poll,250); setInterval(checkAlive,1500);
</script></body></html>]==]

local W = 320
local BG     = mr.rgb(11, 18, 28)
local CARD   = mr.rgb(20, 32, 48)
local LINE   = mr.rgb(36, 51, 71)
local FOX    = mr.rgb(186, 172, 240)
local CLOVER = mr.rgb(102, 201, 115)
local TEXT   = mr.rgb(234, 242, 250)
local MUTED  = mr.rgb(132, 152, 178)
local GOLD   = mr.rgb(255, 214, 102)
local BLUE   = mr.rgb(95, 168, 232)
local TRACK  = mr.rgb(27, 42, 61)

local function build_html()
  return (PAGE:gsub("__KIWI_DEFAULT__", KIWI_HOST))
end

local function fmt_hz(hz, mode)
  if mode == "FM" then
    return string.format("%d.%02d MHz", hz // 1000000, (hz // 10000) % 100)
  end
  if hz >= 1000000 then
    return string.format("%d.%03d MHz", hz // 1000000, (hz // 1000) % 1000)
  end
  return string.format("%d kHz", hz // 1000)
end

local function bar(x, y, w, pct)
  mr.rect(x, y, w, 8, TRACK, 4)
  local fw = math.floor(w * math.max(0, math.min(100, pct)) / 100)
  if fw > 0 then mr.rect(x, y, fw, 8, CLOVER, 4) end
end

local function right_text(y, str, color, size, bg)
  local tw = mr.text_w(str, size)
  mr.text(W - 10 - tw, y, str, color, size, bg)
end

local function btn(x, y, w, h, label, active, accent)
  mr.rect(x, y, w, h, active and accent or TRACK, 4)
  local tw = mr.text_w(label, 8)
  local fg = active and BG or MUTED
  mr.text(x + (w - tw) // 2, y + 4, label, fg, 8, active and accent or TRACK)
end

local function draw(url, sel, holds, hold_until)
  local hz = mr.get_freq()
  local _, mode = mr.get_mode()
  local band = mr.get_band_name() or "?"
  local rssi = mr.get_rssi() or 0
  local snr  = mr.get_snr() or 0
  local now  = mr.millis()

  mr.clear(BG)
  mr.rect(0, 0, W, 20, CARD)
  mr.text(8, 5, "FOXCLOVER WEBSDR", FOX, 8, CARD)
  right_text(5, url and "LIVE" or "NO WIFI", url and CLOVER or GOLD, 8, CARD)

  if url then
    mr.text(10, 26, url, CLOVER, 15, BG)
    mr.text(10, 44, "Phone/PC browser: /addon  |  @hold ON", MUTED, 8, BG)
  else
    mr.text(10, 26, "Wi-Fi connecting...", GOLD, 15, BG)
    mr.text(10, 44, "http://<radio-ip>/addon appears when ready", MUTED, 8, BG)
  end
  mr.rect(10, 58, 300, 1, LINE)

  mr.text(10, 64, fmt_hz(hz, mode), TEXT, 26, BG)
  mr.text(10, 96, band .. "  |  " .. mode, FOX, 15, BG)

  mr.text(10, 118, "RSSI " .. tostring(rssi) .. " dBuV", MUTED, 8, BG)
  bar(118, 119, 90, rssi * 100 / 63)
  mr.text(218, 118, "SNR " .. tostring(snr) .. " dB", MUTED, 8, BG)
  bar(270, 119, 40, snr * 100 / 63)

  if now < hold_until then
    mr.text(10, 132, "HOLD #" .. tostring(holds) .. " received! (stays open)", GOLD, 8, BG)
  else
    mr.text(10, 132, "Turn: select  Click: OK  Hold: test", MUTED, 8, BG)
  end
  btn(10,  147, 145, 18, "REFRESH", sel == 0, CLOVER)
  btn(165, 147, 145, 18, "EXIT",    sel == 1, mr.rgb(255, 110, 110))
end

local function register_web()
  local ok, why = mr.web_html(build_html())
  if not ok then
    mr.toast("WEB ERR: " .. tostring(why))
    mr.sleep(1200)
  end
  if mr.web_json then
    mr.web_json({ active = true, name = "WebSDR" })
  end
end

function main()
  register_web()
  local url = mr.web_url()
  local sel = 0           -- 0 = REFRESH, 1 = EXIT
  local holds = 0
  local hold_until = 0

  while true do
    draw(url, sel, holds, hold_until)
    mr.flush()

    while true do
      local ev = mr.poll_input()
      if not ev then break end
      if ev == "left" or ev == "right" then
        sel = 1 - sel
      elseif ev == "long" then
        holds = holds + 1
        hold_until = mr.millis() + 2500   -- -- @hold proves it does NOT exit!
      elseif ev == "click" then
        if sel == 1 then
          mr.exit()                       -- manual exit button
        else
          register_web()
          url = mr.web_url()
        end
      end
    end

    mr.sleep(120)
    url = mr.web_url()
  end
end
