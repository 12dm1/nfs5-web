// BEST1 (runtime/pu_best.c): "buy best", "sell all" on the parts shop and "install best" on the car setup page, in headless Chrome.
//   node web/tools/best_test.mjs --case shop|cars [--rows 0-8] [--drive <row>] [--port 8460] [--shots <prefix>] [--log <file>]
//        [--server-args "--wasm out/web_best --mod out/mod_best --addons ..."]
// shop: the buttons' states and what they put on the list, money short and enough, accept, install.
// cars: the best parts bought and fitted on the garage's cars --rows, each checked against the dearest part of its kind in nfs5.prt;
//   --drive: a test drive in that row's car at the end.  Two halves of the garage at a time take a minute.
// The career is the test profile NetHost (out/save/SaveData, seed=); lists and parts are read from the game's memory.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8460), CASE = arg('case', 'shop'), SHOTS = arg('shots', ''), sleep = ms => new Promise(r => setTimeout(r, ms));
const file = fs.createWriteStream(arg('log', path.join(ROOT, `out/best_${CASE}_${PORT}.log`))), lines = [];
const say = s => { console.log(s); file.write(`== ${s}\n`); };
let buf = '';
const feed = d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i).trimEnd(); buf = buf.slice(i + 1); lines.push(l); file.write(l + '\n'); if (/TRAP|pageerror/.test(l)) console.log(l.slice(0, 200)); } };
const srv = spawn(process.execPath, [path.join(ROOT, 'web/server.mjs'), '--port', String(PORT), '--cloud', 'off', '--logs', path.join(ROOT, 'out/best_logs'),
  ...arg('server-args', '--wasm out/web_best --mod out/mod_best --addons M:/Games/nfs5-web/out/addon_cars').split(' ').filter(Boolean)], { cwd: ROOT, stdio: ['ignore', 'pipe', 'pipe'] });
srv.stdout.on('data', d => feed(String(d))); srv.stderr.on('data', d => feed(String(d)));
const mark = () => lines.length;
const line = async (re, s = 20, from = 0) => { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(100)) { const l = lines.slice(from).find(l => re.test(l)); if (l) return l; } throw new Error('no log line ' + re); };
await sleep(1000);
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true, args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio'] });
const page = await (await browser.newContext({ viewport: { width: 1280, height: 960 } })).newPage();
page.on('pageerror', e => feed(`pageerror ${e.message}\n`));
const widgets = () => page.evaluate(() => globalThis.nfs5TextFields?.(true) ?? []);
const at = async (x, y) => { const b = await page.locator('canvas').boundingBox(); await page.mouse.move(b.x + x / 640 * b.width - 3, b.y + y / 480 * b.height); await sleep(60); await page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay: 80 }); };
const press = async (cmd, s = 12) => { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(250)) { const w = (await widgets()).find(x => x.cmd === cmd); if (w) { await at(w.x + w.w / 2, w.y + w.h / 2); return; } } throw new Error('no button ' + cmd); };
const shot = async n => { if (SHOTS) await page.screenshot({ path: path.resolve(ROOT, `${SHOTS}_${n}.png`) }); };

/** the game's memory: the open page's lists, the car, its parts, the spare ones, and every part it could take */
const state = () => page.evaluate(({ shop, setup }) => {
  const m = new DataView(globalThis.game.memory.buffer), u = a => m.getUint32(a, true), h = a => m.getInt16(a, true);
  const str = a => { let s = ''; for (let c; (c = m.getUint8(a++)); ) s += String.fromCharCode(c); return s; };
  const vec = v => { const o = []; if (v) for (let e = u(v); e < u(v + 4); e += 4) o.push(u(e)); return o; };
  const part = p => ({ id: h(p), cat: h(p + 0x26), kind: str(p + 0x28), price: m.getInt32(p + 0x5c, true), looks: h(p + 0x26) === 6 || h(p + 0x26) === 10 || h(p + 0x8c) > 0 });
  const own = shop ? u(u(shop + 0x284) + 0x24) : 0, row = own ? u(own + 0x18) : -1, car = setup ? u(setup + 0x284) : own ? u(u(u(0x691df8)) + 4 * row) : 0;
  const offers = []; for (let i = 0; car && i < h(car + 0x332); i++) offers.push(m.getUint16(car + 0x334 + 2 * i, true));
  const table = []; for (let i = 0; i < u(0x628f80); i++) { const r = u(0x628f84) + i * 0x168; if (offers.includes(h(r)) && h(r + 0x46) <= u(0x5db764)) table.push(part(r)); }
  return { cash: m.getInt32(0x691d90, true), own, rows: own ? u(own + 0x14) : 0, row, table, spares: vec(u(0x69a0ec)).map(part), fitted: car ? vec(u(car + 0x758)).map(part) : [],
    list: shop ? vec(u(u(shop + 0x288) + 0x24)).map(e => ({ buy: m.getUint8(e + 4), ...part(u(e)) })) : [] };
}, { shop: shopPage, setup: setupPage });
const poke = (a, v) => page.evaluate(([a, v]) => new DataView(globalThis.game.memory.buffer).setInt32(a, v, true), [a, v]);
let shopPage = 0, setupPage = 0, own = 0;
const last = re => { const l = lines.filter(l => re.test(l)).at(-1); return l ? parseInt(re.exec(l)[1], 16) : 0; };
const buttons = async () => (await widgets()).map(w => w.cmd).filter(Boolean);
const has = async (what, yes, no) => { const b = await buttons(); for (const y of yes) if (!b.includes(y)) throw new Error(`${what}: no ${y} in ${b}`); for (const n of no) if (b.includes(n)) throw new Error(`${what}: ${n} is there`); };
const eq = (what, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) throw new Error(`${what}: ${JSON.stringify(a)}, expected ${JSON.stringify(b)}`); };
const ok = (what, v) => { if (!v) throw new Error(what); };
const until = async (what, f, s = 6) => { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(80)) { const v = await f(); if (v) return v; } throw new Error('not in time: ' + what); };
const BEST = 'BUYBESTCALLBACK', ALL = 'SELLALLCALLBACK', BUY = 'BUYPARTCALLBACK', SELL = 'SELLPARTCALLBACK', FIT = 'INSTALLBESTPARTS';
/** the garage's sub-pages by their buttons (no callback on them): a click may fall into a transition, so again until the page is there */
const go = async (x, y, re) => { const m = mark(); for (let i = 0; i < 6; i++) { await at(x, y); try { await line(re, 1.8, m); await sleep(450); return; } catch { /* again */ } } throw new Error('no page ' + re); };
const back = async () => { const m = mark(); await at(60, 467); await line(/page closed/, 5, m); await until('the garage', async () => (await buttons()).includes('GOTOQUICKFIX')); await sleep(500); };
const shop = async () => { await go(530, 120, /\[parts\] shop page [0-9a-f]+$/); shopPage = last(/\] shop page ([0-9a-f]+)$/); setupPage = 0; await sleep(300); own = (await state()).own; };
const setup = async () => { await go(490, 99, /\[parts\] setup page [0-9a-f]+$/); setupPage = last(/\] setup page ([0-9a-f]+)$/); shopPage = 0; await sleep(300); };
const clickIf = async cmd => { const w = (await widgets()).find(x => x.cmd === cmd); if (!w) return false; await at(w.x + w.w / 2, w.y + w.h / 2); return true; };
/** the keyboard's and the gamepad's focus: one button at the place of "buy" and one at "sell", the ones on the screen */
const focus = async (what, y, xs, want) => { const items = await page.evaluate(() => globalThis.nfs5Focus?.().page?.items ?? []), c = lines.filter(l => /\[best\] \w+ \w+: controls/.test(l)).at(-1).split('controls ')[1].split(' ').map(x => parseInt(x, 16));
  eq(what, xs.map(x => items.filter(i => Math.abs(i.x - x) < 3 && Math.abs(i.y - y) < 3).map(i => c.indexOf(i.id))), want.map(x => [x])); };
const kindOf = p => p.cat + '/' + p.kind;
/** the dearest part of each kind the car can take, looks left out: what "best" should come to, found without the module's own scores */
const dearest = s => { const o = {}; for (const p of s.table) if (!p.looks && !(o[kindOf(p)]?.price >= p.price)) o[kindOf(p)] = p; return o; };
let bad = '';
try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&online=0&nocloud=1&env=${encodeURIComponent('PARTS_LOG=1')}&seed=${encodeURIComponent('8NetHost.sav,NetHost1.hud,NetHost2.hud,player.lst')}`);
  await line(/at other selectname/, 60); await sleep(900); await at(340, 226); await sleep(400); await press('SETNAMETHENBACK'); await line(/at menu gamesetup/, 15); await sleep(900); await press('SETTYPECAREERMODE'); await line(/at menu tournament/, 15); await sleep(900);
  for (let i = 0; i < 6 && !(await buttons()).includes('GOTOQUICKFIX'); i++) { await at(170, 77); await sleep(1300); }
  await shop();
  if (CASE === 'shop') {
    let s = await state(); const cash0 = s.cash, spares0 = s.spares.length; eq('the list at first', s.list, []);
    await has('nothing chosen', [BEST, ALL], [BUY, SELL]); await focus('focus, nothing chosen', 263, [48, 151], [0, 1]); await shot('none');
    await press(BEST); s = await until('the list to buy', async () => { const s = await state(); return s.list.length && s; });
    ok('only parts to buy', s.list.every(e => e.buy)); ok('no looks', s.list.every(e => !e.looks)); eq('one of a kind', new Set(s.list.map(kindOf)).size, s.list.length);
    const want = dearest(s); ok('the dearest of its kind', s.list.every(e => want[kindOf(e)].price === e.price)); say(`buy best: ${s.list.length} parts`); const bought = s.list.length;
    await sleep(300); await has('once', [ALL], [BEST]); await at(100, 268); await sleep(300); eq('a second press', (await state()).list.length, bought); await shot('buy');
    await press(ALL); s = await until('the list to sell', async () => { const s = await state(); return s.list.length > bought && s; }); eq('sell all', s.list.filter(e => !e.buy).length, spares0); say(`sell all: ${spares0} parts`);
    await sleep(300); await has('both once', [], [BEST, ALL]);
    await press('CLEARLISTCALLBACK'); await until('an empty list', async () => !(await state()).list.length);
    await at(200, 139); await sleep(500); await at(200, 175); await line(/\[parts\] row \d/, 5); await sleep(300); await has('a part chosen', [BUY], [BEST, ALL]); await focus('focus, a part chosen', 263, [48], [3]); await shot('part');
    await press(BUY); s = await until('one part', async () => { const s = await state(); return s.list.length && s; }); eq('the plain "buy"', s.list.length, 1); await at(200, 139); await sleep(400); await has('the group\'s header', [BEST, ALL], [BUY, SELL]);
    await press('CLEARLISTCALLBACK'); await sleep(300); say('a chosen part has the plain buttons');
    await poke(0x691d90, 5000); await press(BEST); await sleep(600); eq('too little money', (await state()).list, []); await shot('poor'); await at(325, 263); await sleep(500); say('5000: the message, nothing on the list');
    await press(ALL); await sleep(400); await press(BEST); s = await until('sold for the new ones', async () => { const s = await state(); return s.list.some(e => e.buy) && s; }); eq('all of them', s.list.filter(e => e.buy).length, bought); say('5000 and all spare parts for sale: enough');
    await press('CLEARLISTCALLBACK'); await sleep(300); await poke(0x691d90, cash0); await press(BEST); await until('the list', async () => (await state()).list.length === bought);
    await at(307, 421); s = await until('the parts', async () => { const s = await state(); return s.spares.length === spares0 + bought && s; }); say(`accepted, ${cash0 - s.cash} paid`); await sleep(300); await has('bought, not fitted', [ALL], [BEST]);
    await back(); await setup(); await has('to fit', [FIT], []); await focus('focus on the setup page', 422, [151], [2]); await shot('setup'); await at(150, 336); await sleep(400); await press('INSTALLPART'); await until('one part by hand', async () => (await state()).fitted.some(p => p.id === 55)); say('the plain "install part" works');
    await press(FIT); await sleep(600); await has('fitted', [], [FIT]); await shot('fitted'); s = await state();
    const w2 = dearest(s); ok('every best one is on the car', Object.keys(w2).every(k => s.fitted.some(p => kindOf(p) === k && p.price >= w2[k].price))); eq('the engine first', s.fitted[0].kind, 'Engine'); say('install best: ' + s.fitted.map(p => p.id).join(' '));
    await back(); await shop(); await has('nothing better left', [ALL], [BEST]);
  }
  if (CASE === 'cars') {
    const [from, to] = arg('rows', '0-99').split('-').map(Number), n = (await state()).rows, odd = [];
    for (let r = from; r <= Math.min(to, n - 1); r++) {        // a car at a time: two cars of a model would share a spare part
      await poke(own + 0x18, r); await poke(0x691d90, 3000000); await sleep(350); const b = await state(); eq('the row', b.row, r); let bought = 0;
      if (await clickIf(BEST)) { let t = Date.now();             // the row's car is loaded just now: a click in that time is lost, so again (a second press adds nothing)
        bought = (await until('the list', async () => { const s = await state(); if (!s.list.length && Date.now() - t > 1500) { t = Date.now(); await clickIf(BEST); } return s.list.length && s; }, 9)).list.length; await sleep(150); await at(307, 421); await until('the parts', async () => !(await state()).list.length); }
      const paid = 3000000 - (await state()).cash;
      await back(); await setup(); const a = await state(); const did = await clickIf(FIT); await sleep(450); const s = await state(), w = dearest(s);
      if ((await buttons()).includes(FIT)) throw new Error(`row ${r}: still something to install`);
      if (s.fitted.length + s.spares.length > a.fitted.length + a.spares.length) throw new Error(`row ${r}: more parts than before`);
      eq(`row ${r}: one of a kind`, new Set(s.fitted.map(kindOf)).size, s.fitted.length);
      for (const k of Object.keys(w)) { const p = s.fitted.find(p => kindOf(p) === k); if (!p || p.price < w[k].price) odd.push(`row ${r} ${k}: fitted ${p?.id} (${p?.price}), the dearest ${w[k].id} (${w[k].price})`); }
      const e = s.fitted.findIndex(p => p.kind === 'Engine'); if (did && e > 0) throw new Error(`row ${r}: the engine is at ${e}`);
      eq(`row ${r}: looks`, s.fitted.filter(p => p.looks).map(p => p.id).sort(), a.fitted.filter(p => p.looks).map(p => p.id).sort());
      say(`row ${r}: ${a.table.length} parts offered, ${bought} bought for ${paid}, ${did ? 'fitted' : 'nothing to fit'}: ${a.fitted.length} -> ${s.fitted.length} parts, spares ${a.spares.length} -> ${s.spares.length}`);
      if (r === +arg('drive', -1)) { const m = mark(); await press('TESTDRIVECHECK'); await line(/at menu testdrive/, 8, m); await sleep(900); await at(321, 339); await line(/at race/, 45, m); await sleep(4000); await shot('drive'); say('a test drive'); break; }
      await back(); if (r < Math.min(to, n - 1)) await shop();
    }
    say(odd.length ? 'not the dearest:\n  ' + odd.join('\n  ') : 'every kind: the dearest');
  }
  if (lines.some(l => /TRAP|pageerror/.test(l))) throw new Error('a trap in the log');
} catch (e) { bad = e.message; await shot('bad').catch(() => {}); }
say(bad ? `FAIL ${CASE}: ${bad}` : `PASS ${CASE}`);
await browser.close().catch(() => {}); srv.kill(); file.end(); process.exit(bad ? 1 : 0);
