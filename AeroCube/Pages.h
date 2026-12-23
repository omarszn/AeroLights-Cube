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
code,.stage,output{overflow-wrap:anywhere}.warn{color:#ffc76a}
.facts{display:grid;grid-template-columns:auto 1fr;gap:9px 16px;margin:0}
.facts dt{color:var(--muted)}.facts dd{margin:0;text-align:right;overflow-wrap:anywhere}
[hidden]{display:none!important}@media(max-width:700px){.grid{grid-template-columns:1fr}main,main.narrow{margin:0 auto;padding:12px}}
</style><script>
const $=id=>document.getElementById(id);
const put=(id,s)=>$(id).textContent=s;
const bytes=n=>n.toLocaleString()+' B';
async function api(path,body){
 const r=await fetch(path,body===undefined?{cache:'no-store'}:{method:'POST',headers:{'X-AeroCube':'1'},body:new URLSearchParams(body)});
 if(!r.ok)throw Error(await r.text()||`HTTP ${r.status}`);
 return r.json();
}
</script></head><body>)AC";

static const char PAIR_PAGE[] PROGMEM = R"AC(
<main class="narrow"><header><h1><span>✈</span> AeroCube · Pair</h1><span class="badge">2 min</span></header>
<section class="card"><h2>Recover without the display</h2>
<span class="warn">This temporary network is open. Only proceed in private. Do not enter any passwords here.</span>
<span>Leave the top untouched. Start pairing and write down the temporary key before touching the cube.</span>
<button id="pair" class="primary">Start pairing</button>
<output id="code" class="stage" aria-live="polite">Waiting for request</output>
<span>Within 30 seconds, press and hold the top for 2 seconds. The cube will restart. Join <b>AeroCube-Recovery</b> using the temporary key and open <b>http://192.168.4.1/</b>.</span>
<small>Only confirm if you can see your new key. No update or configuration is available on this network.</small></section></main>
<script>
$('pair').onclick=async()=>{
 $('pair').disabled=true;
 try{put('code','Temporary key: '+(await api('/pair',{})).message)}
 catch(e){put('code',e.message);$('pair').disabled=false}
};
</script></body></html>)AC";

static const char PORTAL_PAGE[] PROGMEM = R"AC(
<main class="narrow stack"><header><div><h1><span>✈</span> AeroCube</h1><small id="mode">Wi-Fi setup</small></div><span class="badge">2.4 GHz</span></header>
<section class="card"><h2>Maintenance</h2><span id="reason" class="warn" hidden></span>
<div class="pair"><a href="/update" class="btn">Manual update</a><a href="/diagnostics" class="btn">Diagnostics</a></div>
<small>Sign in as admin with the current hotspot key. Use a full browser if the file picker is unavailable.</small></section>
<form class="card" id="join"><h2>Connect to your network</h2>
<label>Discovered networks<select id="networks"><option>Scanning…</option></select></label>
<button id="scan" type="button">Rescan</button>
<label>Network (SSID)<input id="ssid" name="ssid" required maxlength="32" placeholder="Select above or enter manually"></label>
<label>Password<input type="password" name="pass" maxlength="63" autocomplete="new-password" placeholder="Leave blank for open networks"></label>
<label id="newKey" hidden>New device key · save for future logins<input id="key" name="key" type="password" autocomplete="new-password" pattern="[a-zA-Z0-9]{10,14}" maxlength="14" placeholder="10–14 letters or digits"></label>
<button class="primary" id="save" disabled>Save &amp; Reboot</button><output id="msg"></output>
<small>Reconnect to your home network, then visit http://aerocube.local/ and sign in as admin with your device key.</small></form></main>
<script>
api('/portal').then(d=>{
 if(d.recovery){put('mode','Recovery · 10 minute session');put('reason',d.reason);$('reason').hidden=false}
 $('newKey').hidden=!d.paired;$('key').required=d.paired;$('save').disabled=false;
}).catch(e=>put('mode',e.message));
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
<hr><div class="pair"><a class="btn" href="/update">Manual update (.bin)</a><a class="btn" href="/diagnostics">Diagnostics</a></div>
<button class="danger" id="reset">Reset Wi-Fi</button></section>
<section class="card"><h2>Live services</h2><div class="row"><span class="muted">ADS-B · adsb.fi</span><span id="radar"></span></div>
<div class="row"><span class="muted">Weather</span><span id="weather"></span></div>
<small>Feeds refresh while their app is visible. Tap the top to change apps. Hold for 0.8 s to step brightness.</small></section>
</div></div></main>
<script>
let first=true,editing=false,updating=false;
const names=['','MSFS ND ARC','Live ADS-B Radar','Aviation Clock'];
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
 if(id!=='check'&&!confirm(id==='install'?'Overwrite the other firmware slot, install the latest firmware and reboot?':'Forget Wi-Fi and restart in setup mode?'))return;
 try{const d=await api('/'+id,{});put('update',d.message);if(id==='install')updating=true}
 catch(e){put('update',e.message)}
};
poll();
</script></body></html>)AC";

static const char UPLOAD_PAGE[] PROGMEM = R"AC(
<main><header><div><h1><span>✈</span> AeroCube · Manual update</h1>
<small>SmallTV Pro · classic ESP32</small></div><a href="/">← Home</a></header>
<div class="grid"><section class="card"><h2>Application image</h2>
<span>Use a trusted <b>AeroCube-ESP32.bin</b> or local <b>AeroCube.ino.bin</b>.</span>
<small>Never rename an unrelated image. Do not use an ESP32-S3, merged, bootloader or partition file.</small>
<label class="drop" id="drop">Drop a .bin file or browse<input id="file" type="file" accept=".bin"></label>
<span id="name"></span><span class="warn">Writing here can erase the previous firmware, even if installation fails.</span>
<progress max="100" value="0" id="progress"></progress>
<button id="flash" class="primary" disabled>Install &amp; Reboot</button><output id="state" aria-live="polite"></output></section>
<div class="stack"><section class="card"><h2>This AeroCube</h2>
<div class="stage" id="unit">Reading device…</div>
<dl class="facts"><dt>Running</dt><dd id="running">—</dd><dt>Write target</dt><dd id="slot">—</dd><dt>Capacity</dt><dd id="size">—</dd></dl>
<a class="btn" href="/diagnostics">Hardware diagnostics</a></section>
<section class="card"><h2>Recovery</h2>
<small>The other slot is not a backup. It may contain a different application. Only switch if you know what it contains.</small>
<button id="check" disabled>Check other slot</button><code id="sha"></code>
<button id="rollback" class="danger" hidden>Boot other slot</button><hr>
<button id="recovery" disabled>Reboot to recovery</button><output id="result" aria-live="polite"></output>
</section></div></div></main>
<script>
let bin,device,other,busy=false;
function lock(value){
 busy=value;
 for(const id of ['file','check','rollback','recovery'])$(id).disabled=value;
 $('flash').disabled=value||!bin;
}
function select(f){
 if(busy)return;
 bin=undefined;put('name',f?`${f.name} · ${bytes(f.size)}`:'');
 $('progress').value=0;
 let error='';
 if(f){
  if(!['AeroCube-ESP32.bin','AeroCube.ino.bin'].includes(f.name))error='Select the AeroCube application file.';
  else if(f.size<1024||f.size>device.capacity)error='Image does not fit the available OTA slot.';
  else bin=f;
 }
 put('state',error);$('flash').disabled=!bin;
}
lock(true);
api('/api/diagnostics').then(d=>{
 device=d;put('unit',`v${d.version} · ${d.mode} · ${d.ip}`);
 put('running',d.running);put('slot',d.target);put('size',bytes(d.capacity));
 if(d.recovery)put('recovery','Restart with saved settings');
 if(d.busy){put('state','Updater busy. Reload this page when finished.');return}
 lock(false);
 if(!d.capacity)put('state','No separate OTA slot available.');
}).catch(e=>put('unit',e.message));
$('file').onchange=e=>select(e.target.files[0]);
const drop=$('drop');
drop.ondragover=e=>{e.preventDefault();drop.classList.add('over')};
drop.ondragleave=()=>drop.classList.remove('over');
drop.ondrop=e=>{e.preventDefault();drop.classList.remove('over');select(e.dataTransfer.files[0])};
$('flash').onclick=()=>{
 if(!bin||busy||!confirm(`Write ${bin.name} to ${device.target}? This can destroy the previous image. Keep power connected.`))return;
 const xhr=new XMLHttpRequest(),data=new FormData();data.append('firmware',bin);
 lock(true);$('rollback').hidden=true;put('sha','');put('result','');put('state','Uploading… Do not power off.');
 xhr.open('POST','/update');xhr.setRequestHeader('X-AeroCube','1');xhr.setRequestHeader('X-Size',String(bin.size));
 xhr.upload.onprogress=e=>{if(e.lengthComputable){
  const p=Math.floor(100*e.loaded/e.total);$('progress').value=p;
  put('state',p<100?`Sending ${p}% · keep power connected`:'Waiting for device verification…')
 }};
 xhr.onload=()=>{
  put('state',xhr.responseText||`HTTP ${xhr.status}`);
  if(xhr.status!==200){lock(false);return}
  $('progress').value=100;
  if(device.mode==='Local network')setTimeout(()=>location.href='/',15000);
  else put('state','Installed. Reconnect after reboot and verify the firmware version.');
 };
 xhr.onerror=()=>put('state','Connection lost. Wait for the cube to restart, then verify the running version before retrying.');
 xhr.send(data);
};
$('check').onclick=async()=>{
 lock(true);$('rollback').hidden=true;put('result','Checking application…');put('sha','');
 try{
  other=await api('/fallback');put('sha',`${other.slot} · image SHA-256: ${other.sha}`);
  put('result','Image integrity checked. Origin and hardware compatibility are not verified.');
  $('rollback').hidden=false;
 }catch(e){put('result',e.message)}
 finally{lock(false)}
};
async function restart(path,prompt,body={}){
 if(busy||!confirm(prompt))return;
 lock(true);
 try{put('result',(await api(path,body)).message)}catch(e){put('result',e.message);lock(false)}
}
$('rollback').onclick=()=>restart('/rollback',`Boot ${other.slot}? You may lose access to this dashboard.`,{sha:other.sha});
$('recovery').onclick=()=>restart('/recovery',device.recovery?'Restart normally?':'Restart into AeroCube-Recovery for 10 minutes? Keep your device key handy.');
</script></body></html>)AC";

static const char DIAGNOSTICS_PAGE[] PROGMEM = R"AC(
<main><header><h1><span>✈</span> AeroCube · Diagnostics</h1><div class="row"><a href="/update">Manual update</a><a href="/">Home</a></div></header>
<div class="grid"><section class="card"><h2>Hardware &amp; startup</h2>
<div id="unit" class="stage">Reading device…</div><dl id="facts" class="facts"></dl>
<small>Framebuffer allocation does not confirm that the display or its wiring works. In recovery, display and touch initialization are skipped.</small>
<button id="refresh">Refresh readings</button><output id="error" aria-live="polite"></output></section>
<section class="card"><h2>Flash partitions</h2><dl id="slots" class="facts"></dl>
<div class="stage" id="ota"></div><small>Offsets are hexadecimal. Sizes are bytes. This is the device's current partition layout, not the build profile.</small>
</section></div></main>
<script>
function facts(id,pairs){
 const el=$(id);el.replaceChildren();
 for(const [k,v] of pairs){
  const key=document.createElement('dt'),value=document.createElement('dd');
  key.textContent=k;value.textContent=v;el.append(key,value);
 }
}
async function refresh(){
 $('refresh').disabled=true;
 try{
  const d=await api('/api/diagnostics');
  put('unit',`v${d.version} · ${d.mode} · ${d.ip}`);
  facts('facts',[['Chip',`${d.chip} · rev ${d.revision}`],['Flash',bytes(d.flash)],['Free heap',bytes(d.heap)],
   ['Largest block',bytes(d.largest)],['PSRAM free / total',`${bytes(d.freePsram)} / ${bytes(d.psram)}`],
   ['Reset',d.reset],['Uptime',`${d.uptime} s`],['Startup',d.boot],['Early faults',d.crashes],['Display',d.display],
   ['Touch',d.pin===undefined?'Unavailable':`GPIO ${d.pin} · ${d.touch} / baseline ${d.baseline}`]]);
  facts('slots',d.partitions.map(p=>[p.label,`0x${p.address.toString(16)} · ${bytes(p.size)}`]));
  put('ota',`Running: ${d.running} · OTA target: ${d.target} · ${bytes(d.capacity)}`);put('error',d.reason);
 }catch(e){put('error',e.message)}
 finally{$('refresh').disabled=false}
}
$('refresh').onclick=refresh;refresh();
</script></body></html>)AC";
