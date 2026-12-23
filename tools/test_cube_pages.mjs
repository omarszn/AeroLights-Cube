// Exercise the actual embedded page scripts without a browser or a device.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const source = readFileSync(new URL('../AeroCube/Pages.h', import.meta.url), 'utf8');
const pages = Object.fromEntries([...source.matchAll(/const char (\w+)\[\] PROGMEM = R"AC\((.*?)\)AC";/gs)]
  .map(([,name,html]) => [name,html]));
const scripts = {};
for (const name of ['DASHBOARD_PAGE','PORTAL_PAGE','PAIR_PAGE','UPLOAD_PAGE','DIAGNOSTICS_PAGE']) {
  assert.ok(pages.PAGE_HEAD && pages[name], name);
  const html = pages.PAGE_HEAD + pages[name];
  const ids = [...html.matchAll(/\bid="([^"]+)"/g)].map(m => m[1]);
  assert.equal(new Set(ids).size, ids.length, `Duplicate element ID on ${name}`);
  const js = [...html.matchAll(/<script>(.*?)<\/script>/gs)].map(m => m[1]).join('\n');
  for (const [,id] of js.matchAll(/(?:\$|put|facts)\('([^']+)'/g))
    assert.ok(ids.includes(id), `${name} refers to missing #${id}`);
  scripts[name] = new vm.Script(js, {filename:name});
}
for (const page of [pages.DASHBOARD_PAGE, pages.PORTAL_PAGE]) {
  assert.match(page, /href="\/update"/);
  assert.match(page, /href="\/diagnostics"/);
}
assert.doesNotMatch(pages.PAIR_PAGE, /\/(?:update|join|rollback|diagnostics)/);

const elements = {};
const getElementById = id => elements[id] ??= {};
const sandbox = vm.createContext({
  document:{getElementById},
  fetch:async path => {
    assert.equal(path, '/api/diagnostics');
    return {ok:true, json:async () => ({capacity:2048, recovery:true, busy:false})};
  },
  confirm:() => false,
});
scripts.UPLOAD_PAGE.runInContext(sandbox);
await new Promise(resolve => setImmediate(resolve));
assert.equal(elements.recovery.textContent, 'Restart with saved settings');
for (const [name,size,disabled] of [
  ['unrelated.bin',1500,true], ['AeroCube.ino.bin',100,true],
  ['AeroCube-ESP32.bin',2049,true], ['AeroCube.ino.bin',2048,false],
  ['AeroCube-ESP32.bin',1500,false],
]) {
  elements.file.onchange({target:{files:[{name,size}]}});
  assert.equal(elements.flash.disabled,disabled,name);
}
// Cancelling the confirmation must not even construct an upload request.
elements.flash.onclick();

// Exercise the selector and binary preview. Looking at another app must not
// write the startup app or generate demo traffic on the device.
const ui = {};
for (const [,id] of pages.DASHBOARD_PAGE.matchAll(/\bid="([^"]+)"/g)) {
  ui[id] = {classList:{add(){},remove(){}},dataset:{},setAttribute(k,v){this[k]=v;}};
}
let rendered, nextPoll;
ui.screen.getContext = () => ({
  createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),
  putImageData:image=>{rendered=image.data;},
});
const state = {app:3,startup:3,brightness:75,radius:40,navRange:40,map:true,live:false,targets:2};
const posts = [];
const dashboard = vm.createContext({
  document:{getElementById:id=>ui[id]}, URLSearchParams,
  setTimeout:fn=>{nextPoll=fn;},
  fetch:async (path,options)=>{
    if(path==='/status')return {ok:true,json:async()=>({...state})};
    if(path.startsWith('/screen?')){
      const raw=new Uint8Array(57600);
      raw.set([224,28,3,255]);
      return {ok:true,arrayBuffer:async()=>raw.buffer,headers:{get:()=>path.endsWith('sample=1')?'1':'0'}};
    }
    assert.equal(path,'/control');
    assert.equal(options.headers['X-AeroCube'],'1');
    const body=Object.fromEntries(options.body);
    posts.push(body);
    if(body.zoom)state.radius=body.zoom==='in'?20:40;
    if(body.navZoom)state.navRange=body.navZoom==='in'?20:40;
    if(body.app)state.app=state.startup=Number(body.app);
    return {ok:true,json:async()=>({})};
  },
});
scripts.DASHBOARD_PAGE.runInContext(dashboard);
const settled=()=>new Promise(resolve=>setImmediate(resolve));
await settled();
assert.deepEqual([...rendered.slice(0,16)],[255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255]);
assert.equal(ui.app3['aria-pressed'],'true');
assert.equal(ui.zoomTools.hidden,true);
ui.app1.onclick();
await nextPoll();
assert.equal(ui.mode.textContent,'Sample flight');
assert.equal(ui.zoomTools.hidden,false);
assert.equal(ui.radarTools.hidden,true);
assert.equal(ui.range.textContent,'40 NM range');
ui.app2.onclick();
await nextPoll();
assert.equal(ui.mode.textContent,'Preview');
assert.equal(ui.radarTools.hidden,false);
assert.deepEqual(posts,[]);
await ui.in.onclick();
assert.equal(ui.range.textContent,'20 NM radius');
await ui.out.onclick();
assert.equal(ui.radius.value,40);
ui.apply.onclick();
await settled();
assert.deepEqual(posts,[{zoom:'in'},{zoom:'out'},{app:'2'}]);
assert.equal(ui.apply.disabled,true);
ui.app1.onclick();
await ui.in.onclick();
assert.equal(ui.range.textContent,'20 NM range');
assert.equal(state.radius,40);
assert.equal(state.app,2);
await ui.out.onclick();
assert.deepEqual(posts.slice(-2),[{navZoom:'in'},{navZoom:'out'}]);
assert.throws(()=>vm.runInContext('showPixels(new Uint8Array(42))',dashboard),/Incomplete/);

const diag={},pad={pin:32,touch:1624,baseline:1626,sensitivity:1,threshold:1560,low:1520,taps:1,holds:0};
let monitor;
const diagnostics=vm.createContext({
  document:{getElementById:id=>diag[id]??={replaceChildren(){},append(){}},createElement:()=>({})},
  URLSearchParams,setTimeout:fn=>{monitor=fn;},
  fetch:async(path,options)=>{
    if(path==='/control'){
      assert.equal(options.headers['X-AeroCube'],'1');
      pad.sensitivity=Number(options.body.get('sensitivity'));
    }else assert.ok(['/api/diagnostics','/api/diagnostics?pad=1'].includes(path));
    return {ok:true,json:async()=>({...pad,partitions:[],flash:1,heap:1,largest:1,freePsram:0,psram:0,capacity:1})};
  }
});
scripts.DIAGNOSTICS_PAGE.runInContext(diagnostics);
await settled();
assert.equal(diag.pad.hidden,false);
assert.match(diag.readings.textContent,/Taps 1 · Holds 0/);
pad.pressed=true;pad.touch=1510;
await monitor();
assert.equal(diag.contact.textContent,'Pressed');
diag.sensitivity.value='2';
await diag.sensitivity.onchange({target:diag.sensitivity});
assert.equal(pad.sensitivity,2);
assert.equal(diag.padError.textContent,'Sensitivity saved');

const mapSource=readFileSync(new URL('../AeroCube/MapTiles.h',import.meta.url),'utf8');
const rasterize=vm.runInNewContext(mapSource.split('R"MAP(')[1].split(')MAP"')[0]+'\nradarMap',{TextDecoder});
await assert.rejects(rasterize({},89,0,1,()=>{}),/coverage/);
const rgba=new Uint8ClampedArray(200*200*4);
rgba.set([0,0,0,255,85,85,85,255,170,170,170,255,255,255,255,255]);
const canvas={getContext:()=>({fillRect(){},getImageData:()=>({data:rgba})})};
const requests=[];
const packed=await rasterize(canvas,0,179.99,40,async path=>{
  requests.push(path);
  return {ok:true,json:async()=>({tiles:['https://tiles.openfreemap.org/{z}/{x}/{y}.pbf']}),arrayBuffer:async()=>new ArrayBuffer(0)};
});
assert.equal(packed.length,10000);
assert.equal(packed[0],0b11100100);
assert.ok(requests.some(url=>url.includes('/0/'))); // longitude wrap
