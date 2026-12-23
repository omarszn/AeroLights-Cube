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
