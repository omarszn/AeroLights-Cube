#pragma once

static const char PAGE_HEAD[] PROGMEM = R"AC(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>AeroCube · MSFS 2024</title>
<style>
:root{color-scheme:dark;--bg:#0d1117;--card:#161b22;--border:#30363d;--text:#e6edf3;--muted:#8b949e;--accent:#2f81f7;--green:#30d158;--red:#f85149}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:14px/1.5 -apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif}
main{max-width:980px;margin:5vh auto;padding:16px}main.narrow{max-width:470px;margin:10vh auto}
header,.row{display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap}
header{margin-bottom:18px}h1{font-size:21px;margin:0;letter-spacing:-.4px}h1 span{color:#58a6ff}
h2{font-size:12px;margin:0 0 6px;letter-spacing:.08em;text-transform:uppercase;color:#c9d1d9}
.grid,.pair{display:grid;grid-template-columns:1fr 1fr;gap:12px;align-items:start}
.card,.stack{display:flex;flex-direction:column;gap:12px;min-width:0}
.card{border:1px solid var(--border);background:var(--card);border-radius:10px;padding:18px}
small,label,.muted{color:var(--muted);font-size:13px}label{display:grid;gap:5px;min-width:0}
input,select,button,.btn{width:100%;min-width:0;border:1px solid var(--border);border-radius:7px;background:var(--bg);color:var(--text);padding:10px;font:inherit}
button,.btn{cursor:pointer;background:#21262d;font-weight:600;text-align:center;color:var(--text);font-size:13px}
button.primary{background:var(--accent);border-color:var(--accent);color:white}button.danger{color:#ff8782}
button:enabled:hover,.btn:hover{border-color:#58a6ff;filter:brightness(1.12)}button:disabled{opacity:.5;cursor:default}
input[type=checkbox]{width:18px;height:18px}input[type=range]{padding:0}input,progress{accent-color:var(--accent)}
progress{width:100%}a{color:#58a6ff;text-decoration:none}output{color:var(--green);overflow-wrap:anywhere}
.badge{font-size:12px;border:1px solid var(--border);border-radius:14px;padding:3px 10px;background:#1f2937;color:#aebaca}
.on{background:#12261a;color:var(--green);border-color:#238636}
.stage{padding:16px;border-radius:8px;border:1px solid var(--border);background:radial-gradient(ellipse at 50% 48%,#1a2333,#0b0f15);font:14px/1.6 monospace;color:#61dcff}
.stage .row{margin-top:10px}.drop{padding:32px 12px;text-align:center;border:1px dashed var(--accent);border-radius:10px;cursor:pointer}
.over{background:#123365}hr{margin:2px 0;border:0;border-top:1px solid var(--border)}
[hidden]{display:none!important}@media(max-width:700px){.grid{grid-template-columns:1fr}main,main.narrow{margin:0 auto;padding:12px}}
</style><script>
const $=id=>document.getElementById(id);
async function api(path,body){
 const r=await fetch(path,body===undefined?{cache:'no-store'}:{method:'POST',headers:{'X-AeroCube':'1'},body:new URLSearchParams(body)});
 if(!r.ok)throw Error(await r.text()||`HTTP ${r.status}`);
 return r.json();
}
</script></head><body>)AC";

static const char PORTAL_PAGE[] PROGMEM = R"AC(
<main class="narrow"><header><div><h1><span>✈</span> AeroCube</h1><small>First flight · Wi-Fi setup</small></div><span class="badge">2.4 GHz</span></header>
<form class="card" id="join"><h2>Connect to your network</h2>
<label>Discovered networks<select id="networks"><option>Scanning…</option></select></label>
<button id="scan" type="button">Rescan</button>
<label>Network (SSID)<input id="ssid" name="ssid" required maxlength="32" placeholder="Select above or enter manually"></label>
<label>Password<input type="password" name="pass" maxlength="63" autocomplete="new-password" placeholder="Leave blank for open networks"></label>
<button class="primary">Save &amp; Reboot</button><output id="msg"></output>
<small>Reconnect to your home network, then visit http://aerocube.local/ and sign in as admin with the key on the display.</small></form></main>
<script>
async function scan(rescan=false){
 $('scan').disabled=true;
 try{
  const d=await api('/scan'+(rescan?'?again=1':''));
  if(d.busy){setTimeout(()=>scan(),900);return}
  const list=$('networks');list.replaceChildren(new Option('Choose a network…',''));
  for(const n of d.networks)list.add(new Option(`${n.ssid}   ${n.rssi} dBm`,n.ssid));
  $('msg').textContent=list.length===1?'No networks found. Rescan or type an SSID.':'';
 }catch(e){$('msg').textContent=e.message}
 $('scan').disabled=false;
}
$('networks').onchange=e=>$('ssid').value=e.target.value;
$('scan').onclick=()=>scan(true);scan();
$('join').onsubmit=async e=>{
 e.preventDefault();
 try{await api('/join',new FormData(e.target));$('msg').textContent='Saved. Rebooting…'}catch(err){$('msg').textContent=err.message}
};
</script></body></html>)AC";

static const char DASHBOARD_PAGE[] PROGMEM = R"AC(
<main><header><div><h1><span>✈</span> AeroCube <small> / MSFS 2024</small></h1>
<small>SmallTV Pro · 240 × 240 · UDP :4211</small></div><div class="row"><span id="appName" class="badge"></span><span class="badge" id="link">Connecting…</span></div></header>
<div class="grid"><div class="stack">
<section class="card"><h2>Flight deck</h2>
<div class="stage"><div id="nav">Waiting for simulator</div>
<div class="row" id="lamps"><span class="badge">NAV</span><span class="badge">BCN</span><span class="badge">STRB</span><span class="badge">TAXI</span></div></div>
<label>Active app · sets startup default<select id="app"><option value="1">MSFS ND ARC</option><option value="2">Live ADS-B Radar</option><option value="3">Aviation Clock</option></select></label>
<label><span class="row">Brightness <output id="level"></output></span><input id="brightness" type="range" min="1" max="100"></label>
<output id="controls"></output></section>
<form id="settings" class="card"><h2>Automation &amp; companion</h2>
<label class="row">Auto-switch clock to ND on MSFS UDP<input id="auto" type="checkbox"></label>
<label>Return to clock after signal loss (seconds · 0 = off)<input id="timeout" name="timeout" type="number" required min="0" max="86400"></label>
<label>AircraftLights host<input name="lights" id="lights" maxlength="64" placeholder="aircraftlights.local"></label>
<a id="companion" hidden target="_blank" rel="noopener">Open AircraftLights ↗</a>
<hr><h2>Radar &amp; clock</h2>
<div class="pair"><label>Latitude<input name="lat" id="lat" type="number" step="any" required min="-90" max="90"></label>
<label>Longitude<input name="lon" id="lon" type="number" step="any" required min="-180" max="180"></label>
<label>Radius (NM)<input name="radius" id="radius" type="number" required min="1" max="250"></label>
<label>UTC offset (hours)<input name="tz" id="tz" type="number" required min="-12" max="14" step=".25"></label></div>
<label>Weather station (ICAO)<input name="icao" id="icao" maxlength="4" pattern="[A-Za-z0-9]{4}" placeholder="Use radar coordinates"></label>
<small>Leave blank for Open-Meteo at the radar center.</small>
<button class="primary" id="save" disabled>Save settings</button><output id="saved"></output></form></div>
<div class="stack"><section class="card"><h2>System &amp; updates</h2>
<div class="row"><span class="muted">Firmware</span><b id="version">—</b></div>
<div class="row"><span class="muted">Local IP</span><span id="ip">—</span></div>
<div class="row"><span class="muted">Startup app</span><span id="startup">—</span></div>
<div class="row"><span class="muted">Time sync</span><span id="ntp">—</span></div>
<hr><h2>GitHub Online Updater</h2><small>)AC" GITHUB_REPO R"AC( · latest release</small>
<button id="check">Check for Updates</button>
<button class="primary" id="install" disabled>Install Latest from GitHub</button>
<progress id="bar" max="100" hidden></progress><output id="update"></output>
<hr><a class="btn" href="/update">Upload firmware (.bin)</a>
<button class="danger" id="reset">Reset Wi-Fi</button></section>
<section class="card"><h2>Live services</h2><div class="row"><span class="muted">ADS-B · adsb.fi</span><span id="radar"></span></div>
<div class="row"><span class="muted">Weather</span><span id="weather"></span></div>
<small>Feeds refresh while their app is visible. Tap the top to change apps. Hold for 0.8 s to step brightness.</small></section>
</div></div></main>
<script>
let first=true,editing=false,updating=false;
const names=['','MSFS ND ARC','Live ADS-B Radar','Aviation Clock'];
const put=(id,s)=>$(id).textContent=s;
function companion(host){$('companion').hidden=!host;$('companion').href='http://'+host+'/'}
async function poll(){
 try{
  const d=await api('/status');
  if(first){
   for(const id of ['lat','lon','radius','timeout','tz','icao','lights'])$(id).value=d[id];
   $('auto').checked=d.auto;companion(d.lights);$('save').disabled=false;first=false;
  }
  put('link',d.live?'MSFS online':'MSFS offline');$('link').classList.toggle('on',d.live);
  put('nav',d.live?`HDG ${String(d.hdg).padStart(3,'0')}   GS ${d.gs} KT   ALT ${d.alt} FT`:'Waiting for simulator');
  [...$('lamps').children].forEach((el,i)=>el.classList.toggle('on',d.live&&!!d.bits[i]));
  put('appName',names[d.app]);put('startup',names[d.startup]);put('ntp',d.synced?'Synchronized':'Waiting for NTP');
  if(!editing){$('app').value=d.app;$('brightness').value=d.brightness;put('level',d.brightness+'%')}
  for(const id of ['ip','version','weather','radar'])put(id,d[id]);
  $('bar').hidden=!d.installing;$('bar').value=d.progress;
  put('update',d.message+(d.installing?' '+d.progress+'%':''));
  $('install').disabled=d.busy||!d.available;$('check').disabled=$('reset').disabled=d.busy;
  if(updating&&!d.busy&&d.progress===100){setTimeout(()=>location.reload(),9000);return}
  updating=d.installing;
 }catch(e){put('link','Disconnected');$('link').classList.remove('on');if(updating){setTimeout(()=>location.reload(),12000);return}}
 setTimeout(poll,updating?450:1800);
}
async function control(id){
 editing=true;
 try{await api('/control',{[id]:$(id).value});put('controls','')}catch(e){put('controls',e.message)}
 finally{editing=false}
}
$('app').onchange=()=>control('app');
$('brightness').oninput=e=>{editing=true;put('level',e.target.value+'%')};
$('brightness').onchange=()=>control('brightness');
$('settings').onsubmit=async e=>{
 e.preventDefault();const body=new FormData(e.target);body.set('auto',$('auto').checked?'1':'0');
 try{await api('/settings',body);put('saved','Settings saved');companion($('lights').value)}catch(err){put('saved',err.message)}
};
for(const id of ['check','install','reset'])$(id).onclick=async()=>{
 if(id!=='check'&&!confirm(id==='install'?'Install the latest firmware and reboot?':'Forget Wi-Fi and restart in setup mode?'))return;
 try{const d=await api('/'+id,{});put('update',d.message);if(id==='install')updating=true}
 catch(e){put('update',e.message)}
};
poll();
</script></body></html>)AC";

static const char UPLOAD_PAGE[] PROGMEM = R"AC(
<main class="narrow"><header><h1><span>✈</span> AeroCube</h1><a href="/">← Dashboard</a></header>
<section class="card"><h2>Local firmware update</h2>
<small>Choose the application image for this ESP32. Never use a merged, bootloader or partition image.</small>
<label class="drop" id="drop">Drop a .bin file or browse<input id="file" type="file" accept=".bin"></label>
<span id="name"></span><progress max="100" value="0" id="progress"></progress>
<button id="flash" class="primary" disabled>Install &amp; Reboot</button><output id="state"></output></section></main>
<script>
let bin;
function select(f){
 bin=f;$('name').textContent=f?`${f.name} · ${f.size} bytes`:'';
 $('flash').disabled=!f||!f.size||!f.name.endsWith('.bin');
}
$('file').onchange=e=>select(e.target.files[0]);
const drop=$('drop');
drop.ondragover=e=>{e.preventDefault();drop.classList.add('over')};
drop.ondragleave=()=>drop.classList.remove('over');
drop.ondrop=e=>{e.preventDefault();drop.classList.remove('over');select(e.dataTransfer.files[0])};
$('flash').onclick=()=>{
 const xhr=new XMLHttpRequest(),data=new FormData();data.append('firmware',bin);
 $('flash').disabled=true;$('state').textContent='Uploading… Do not power off.';
 xhr.open('POST','/update');xhr.setRequestHeader('X-AeroCube','1');xhr.setRequestHeader('X-Size',String(bin.size));
 xhr.upload.onprogress=e=>{if(e.lengthComputable)$('progress').value=100*e.loaded/e.total};
 xhr.onload=()=>{$('state').textContent=xhr.responseText;if(xhr.status===200)setTimeout(()=>location.href='/',12000);else $('flash').disabled=false};
 xhr.onerror=()=>{$('state').textContent='Connection lost. Check the display.';$('flash').disabled=false};
 xhr.send(data);
};
</script></body></html>)AC";
