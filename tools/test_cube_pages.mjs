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

// Exercise the selector and local example preview. Looking at another app must
// never request pixels from the cube or write the startup app.
const ui = {};
for (const [,id] of pages.DASHBOARD_PAGE.matchAll(/\bid="([^"]+)"/g)) {
  ui[id] = {classList:{add(){},remove(){}},dataset:{},setAttribute(k,v){this[k]=v;}};
}
let draws = 0, nextPoll;
const noop = () => {};
ui.screen.getContext = () => ({
  save:noop, restore:noop, translate:noop, rotate:noop, scale:noop,
  beginPath:noop, closePath:noop, moveTo:noop, lineTo:noop, arc:noop,
  fill:noop, stroke:noop, fillRect:()=>{draws++;}, strokeRect:noop,
  setLineDash:noop, fillText:noop,
});
const state = {app:3,startup:3,brightness:75,radius:40,navRange:40,map:true,live:false,targets:2,radarColor:0,mapDim:false,clockTheme:0,tz:4,icao:'OMSJ',
  cleaner:{active:false,mode:0,brightness:50,remaining:0}};
const posts = [], passwords = [], cleans = [];
const dashboard = vm.createContext({
  document:{getElementById:id=>ui[id]}, URLSearchParams,
  setTimeout:fn=>{nextPoll=fn;},
  fetch:async (path,options)=>{
    assert.notEqual(path.slice(0,7),'/screen','Dashboard must not stream frames from the cube');
    if(path==='/status')return {ok:true,json:async()=>({...state,cleaner:{...state.cleaner}})};
    if(path.startsWith('/cleaner/')){
      assert.equal(options.headers['X-AeroCube'],'1');
      const body=Object.fromEntries(options.body);
      cleans.push([path,body]);
      state.cleaner=path==='/cleaner/start'
        ? {active:true,mode:Number(body.mode),brightness:Number(body.brightness),remaining:Number(body.minutes)*60||-1}
        : {...state.cleaner,active:false,remaining:0};
      return {ok:true,json:async()=>({message:path==='/cleaner/start'?'Screen cleaner running':'Screen cleaner stopped'})};
    }
    if(path==='/password'){
      assert.equal(options.headers['X-AeroCube'],'1');
      const body=Object.fromEntries(options.body);
      passwords.push(body);
      if(body.current!=='OldKey1234')return {ok:false,text:async()=>'Current password is incorrect'};
      return {ok:true,json:async()=>({message:'Password changed. Sign in again with the new password.'})};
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
assert.ok(draws > 0);
assert.equal(ui.app3['aria-pressed'],'true');
assert.equal(ui.zoomTools.hidden,true);
ui.app1.onclick();
await nextPoll();
assert.equal(ui.mode.textContent,'Example preview');
assert.equal(ui.zoomTools.hidden,false);
assert.equal(ui.radarTools.hidden,true);
assert.equal(ui.range.textContent,'40 NM range');
ui.app2.onclick();
await nextPoll();
assert.equal(ui.mode.textContent,'Example preview');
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

// Screen cleaner: defaults to 15 minutes at 50%, shows a countdown, stops on request.
assert.equal(ui.cleanStart.disabled,false);
assert.equal(ui.cleanStop.disabled,true);
ui.cleanMode.value='0';ui.cleanMinutes.value='15';ui.cleanLevel.value='50';
await ui.cleanStart.onclick();
assert.deepEqual(cleans.at(-1),['/cleaner/start',{mode:'0',minutes:'15',brightness:'50'}]);
assert.equal(ui.cleanStart.disabled,true);
assert.equal(ui.cleanStop.disabled,false);
assert.match(ui.cleanState.textContent,/^Color cycle at 50% · 1[45]:\d\d remaining$/);
assert.match(ui.screenInfo.textContent,/On cube: Screen cleaner/);
ui.cleanMode.value='1';ui.cleanMinutes.value='0';
await ui.cleanStart.onclick();
assert.equal(ui.cleanState.textContent,'Solid white at 50% · continuous, stop when done');
await ui.cleanStop.onclick();
assert.deepEqual(cleans.at(-1),['/cleaner/stop',{}]);
assert.equal(ui.cleanStop.disabled,true);
assert.equal(ui.cleanStart.disabled,false);
assert.equal(ui.cleanState.textContent,'Screen cleaner stopped');

// Admin password form: validated in the page, then sent once with the old key.
const submitPassword=async(current,next,repeat)=>{
  ui.pwCurrent.value=current;ui.pwNew.value=next;ui.pwRepeat.value=repeat;
  ui.passwordForm.reset=()=>{};
  await ui.passwordForm.onsubmit({preventDefault(){},target:ui.passwordForm});
};
await submitPassword('OldKey1234','NewKey5678','Different99');
assert.match(ui.pwState.textContent,/do not match/);
await submitPassword('OldKey1234','short','short');
assert.match(ui.pwState.textContent,/8–20/);
await submitPassword('OldKey1234','bad key!!!','bad key!!!');
assert.match(ui.pwState.textContent,/8–20/);
assert.equal(passwords.length,0,'Invalid input must never reach the cube');
await submitPassword('WrongKey000','NewKey5678','NewKey5678');
assert.equal(ui.pwState.textContent,'Current password is incorrect');
assert.equal(ui.pwSave.disabled,false);
await submitPassword('OldKey1234','NewKey5678','NewKey5678');
assert.deepEqual(passwords.slice(-1),[{current:'OldKey1234',next:'NewKey5678'}]);
assert.match(ui.pwState.textContent,/Password changed/);
assert.equal(ui.pwSave.disabled,true);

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
