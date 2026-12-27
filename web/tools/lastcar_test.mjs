// LASTCAR: the car of quick race and of the online room, with a real game page in headless Chrome (runtime/pu_lastcar.c).
//   node web/tools/lastcar_test.mjs --case demo|plain|old|list|lid [--port 8190] [--log out/lastcar_<case>.log] [--shots out/lc]
// list: the first row with the mouse.  lid: a demo profile made before the lid was in its garage gets it.
// demo: a new profile, Demo mode yes: the tuned 996 Turbo with the GT3 lid; the 959 picked, a race left, the menus again, a reload: the 959.
// plain: a new profile, Demo mode no: a stock 993 Turbo; online the GT1, quick race then the nearest to it, online the GT1 again.
// old: a profile of before (the seed): the first car, picked, raced, and career's garage keeps its own row.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const CASE = arg('case', 'demo'), PORT = +arg('port', 8190), SHOTS = arg('shots', '');
const file = fs.createWriteStream(path.resolve(ROOT, arg('log', `out/lastcar_${CASE}.log`))), t0 = Date.now(), secs = () => ((Date.now() - t0) / 1000).toFixed(1), lines = [];
const say = s => { console.log(`[${secs()}] ${s}`); file.write(`[${secs()}] ## ${s}\n`); }, sleep = ms => new Promise(r => setTimeout(r, ms));
let buf = ''; const feed = d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i).trimEnd(); buf = buf.slice(i + 1); lines.push(l); file.write(`[${secs()}] ${l}\n`); if (/pageerror|TRAP|MESSAGEBOX|\[lastcar\]|\[demo\] the GT3/.test(l)) console.log(`[${secs()}]    ${l.slice(0, 200)}`); } };
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web_hp')), '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3')), '--addons', arg('addons', 'M:/Games/nfs5-web/out/addon_cars'),
  '--logs', path.resolve(ROOT, 'out/online_lastcar_' + CASE)], { stdio: ['ignore', 'pipe', 'pipe'] });
srv.stdout.on('data', feed); srv.stderr.on('data', feed);
const mark = () => lines.length;
async function line(re, s, from = 0) { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(80)) { const i = lines.findIndex((l, k) => k >= from && re.test(l)); if (i >= 0) return lines[i]; } throw new Error(`no line ${re} in ${s} s`); }
await sleep(700);
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true, args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio'] });
const page = await (await browser.newContext({ viewport: { width: 1280, height: 960 } })).newPage();
await page.addInitScript(() => { if (!localStorage.getItem('nfs5.online')) localStorage.setItem('nfs5.online', JSON.stringify({ yes: true, join: false, races: true })); });
page.on('pageerror', e => feed(`pageerror ${e.message}\n`));
const SEED = CASE === 'old' || CASE === 'list' ? '8NetHost.sav,NetHost1.hud,NetHost2.hud,player.lst' : '';
const go = (seed, env = '') => page.goto(`http://127.0.0.1:${PORT}/?log=1&online=1&tag=A&env=${encodeURIComponent('NFS5_ACCOUNT=A,NETTEST_QUITNET=1,PARTS_LOG=1' + env)}&seed=${encodeURIComponent(seed)}`);
const widgets = () => page.evaluate(() => globalThis.nfs5TextFields?.(true) ?? []);
const at = async (x, y) => { const b = await page.locator('canvas').boundingBox(); await page.mouse.move(b.x + x / 640 * b.width - 3, b.y + y / 480 * b.height); await page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay: 60 }); };
const press = async (cmd, s = 10) => { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(250)) { const w = (await widgets()).find(x => x.cmd === cmd); if (w) { await at(w.x + w.w / 2, w.y + w.h / 2); return; } } throw new Error('no button ' + cmd); };
const send = t => page.evaluate(t => globalThis.overlay.send(t), t), shot = async n => { if (SHOTS) await page.screenshot({ path: path.resolve(ROOT, `${SHOTS}_${CASE}_${n}.png`) }); };
/** a button of the game's own window: 701 no, 700 yes */
const answer = async (id, s = 15) => { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(200)) {
  const p = await page.evaluate(id => { const m = new DataView(globalThis.game.memory.buffer), u = a => m.getUint32(a, true), l = u(0x69A05C);
    for (let e = u(l); e < u(l + 4); e += 4) { const d = u(e); if (!d || !m.getUint8(d + 0xd8) || u(d + 0xdc) !== 255) continue; const ch = u(d + 0xd4);
      for (let c = u(ch); c < u(ch + 4); c += 4) { const b = u(c); if (u(b) === 0x5ba108 && u(b + 0xf0) === id) return [m.getInt32(b + 0xdc, true) + m.getInt32(b + 0xd4, true) + m.getFloat32(b + 0xe4, true) / 2, m.getInt32(b + 0xe0, true) + m.getInt32(b + 0xd8, true) + m.getFloat32(b + 0xe8, true) / 2]; } }
    return null; }, id).catch(() => null); if (p) { await at(p[0], p[1]); return; } } throw new Error('no window with ' + id); };
/** the race's own car (the setup block of slot 0: its name) */
const raceCar = () => page.evaluate(() => { const b = new Uint8Array(globalThis.game.memory.buffer); let s = ''; for (let i = 0; i < 48 && b[0x6C3000 + 0x534 + i]; i++) s += String.fromCharCode(b[0x6C3000 + 0x534 + i]); return s; });
/** the online room's own car: id and colour as the others get them */
const roomCar = () => page.evaluate(() => { const u = new Uint32Array(globalThis.game.memory.buffer), I = 0x6C3000; return [u[(I + 0x574) >> 2], (u[(I + 0x10) >> 2] >>> 0).toString(16)]; });
const want = (l, re, what) => { if (!re.test(l)) throw new Error(`${what}: ${l}`); };
const newPlayer = async (name, demo) => {
  await line(/at other selectname/, 60); await sleep(900); if (!(await widgets()).some(x => x.cmd === 'CREATEPLAYERDONE')) { await press('CREATEPLAYERENTER'); await sleep(1200); }
  await page.keyboard.type(name, { delay: 120 }); await sleep(300); await press('CREATEPLAYERDONE'); await answer(demo ? 700 : 701); await line(/at menu gamesetup/, 25); say(`profile ${name}, demo mode ${demo ? 'yes' : 'no'}`); await sleep(900);
};
const quick = async () => { const m = mark(); await at(233, 56); await sleep(1300); await press('SETTYPEQUICKRACE'); await line(/at menu quickrace/i, 10, m); await sleep(700); return line(/\[lastcar\].*type 0: row/, 5, m); };
const home = async () => { for (let i = 0; i < 6; i++) { if ((await page.evaluate(() => globalThis.overlay.state())).screen === 'gamesetup') return; await at(60, 467); await sleep(1500); } throw new Error('no way back to the main menu'); };
const race = async () => { const m = mark(); await at(355, 468); await line(/at race/, 45, m); await sleep(1500); const car = await raceCar(); say(`races a ${car}`); await sleep(1500); if (SHOTS) { await page.keyboard.press('KeyC', { delay: 120 }); await sleep(700); await shot('race'); await page.keyboard.press('KeyC', { delay: 120 }); await sleep(700); await shot('race2'); } await send('quit'); await line(/at menu/, 30, m); await sleep(1500); return car; };
const pick = async want => { const m = mark(); await send('car ' + want); await line(/\[lastcar\] '.*' has car/, 6, m); return lines.slice(m).filter(l => /has car/.test(l)).at(-1); };
let bad = '';
try {
  await go(SEED, CASE === 'lid' ? ',LAST_CAR=0,DEMO_NO_LID=1' : '');
  if (CASE === 'demo') {
    await newPlayer('Demo', true); let l = await quick(); want(l, /996.*of the garage.*demo's car 166/, 'the first car of a demo profile'); await line(/\[demo\] the GT3 lid/, 1); say('the tuned 996 Turbo'); await shot('996');
    await pick('#213'); await sleep(900); await shot('959'); want(await race(), /959/, 'the race\'s car'); await home(); l = await quick(); want(l, /959.*last car 213/, 'after the race'); say('the 959 after a race and the main menu');
    const m = mark(); await go(''); await line(/at other selectname/, 60, m); await sleep(900); await at(340, 226); await sleep(400); await press('SETNAMETHENBACK'); await line(/at menu gamesetup/, 15, m); await sleep(800); l = await quick(); want(l, /959.*last car 213/, 'after a reload'); say('the 959 after a new start');
  }
  if (CASE === 'wing') { await newPlayer('Demo', true); await quick(); await sleep(900); await shot('menu'); await race(); }
  if (CASE === 'plain') {
    await newPlayer('Plain', false); let l = await quick(); want(l, /993.*first car 157/, 'the first car'); say('a stock 993 Turbo'); await shot('993'); await home();
    let m = mark(); await send('go 0'); await line(/went ok/, 40, m); await sleep(1500); want(await line(/type 3: row/, 3, m), /993/, 'online'); await pick('#170'); await sleep(800); m = mark(); await send('car paint ff12ab34'); await line(/has car 170, of the list, colour ff12ab34/, 4, m); await shot('room'); say('online the GT1 in a mixed colour');
    await home(); l = await quick(); want(l, /last car 170, the nearest to it/, 'quick race'); say('quick race: ' + /'[^']*[^)]*\)/.exec(l.split(' of ')[1])?.[0]); await shot('nearest'); await race(); await home();
    m = mark(); await send('go 0'); await line(/went ok/, 40, m); await sleep(1200); want(lines.slice(m).filter(x => /type 3: row/.test(x)).at(-1), /GT1.*last car 170\)/, 'online again'); await sleep(1200); const c = await roomCar(); if (c[0] !== 170 || c[1] !== 'ff12ab34') throw new Error('online again: ' + c); await shot('again'); say('online the GT1 again, in its colour');
  }
  if (CASE === 'list') {
    const m0 = mark(); await line(/at other selectname/, 60); await sleep(900); await at(340, 226); await sleep(400); await press('SETNAMETHENBACK'); await line(/at menu gamesetup/, 15, m0); await sleep(900); await quick();
    let m = mark(); await at(306, 56); await sleep(900); await at(180, 109); let l = await line(/has car/, 6, m); say('the list\'s first row by the mouse: ' + l.slice(l.indexOf('has car'))); await shot('first');
    const id = +/has car (\d+)/.exec(l)[1]; if (id === 157) throw new Error('the click did not pick the first row');
    await home(); l = await quick(); want(l, new RegExp(`row 0 of .*last car ${id}\\)`), 'the first row again'); await race(); await home(); l = await quick(); want(l, new RegExp(`row 0 of .*last car ${id}\\)`), 'the first row after a race'); say('it is there after a race');
  }
  if (CASE === 'lid') {                       // made as before 2026-12-27
    await newPlayer('Demo', true); await sleep(2500); say('a demo profile of before'); if (lines.some(l => /\[lastcar\] '|the GT3 lid added/.test(l))) throw new Error('it has the lid already');
    const m = mark(); await go(''); await line(/at other selectname/, 60, m); await sleep(900); await at(340, 226); await sleep(400); await press('SETNAMETHENBACK'); await line(/at menu gamesetup/, 15, m); await sleep(900);
    const l = await quick(); want(l, /996.*of the garage.*demo's car 166/, 'the first car'); if (lines.slice(m).filter(x => /has the GT3 lid now/.test(x)).length !== 1) throw new Error('the lid was not added once'); say('its 996 Turbo has the lid now'); await sleep(900); await shot('lid');
    await pick('#213'); await sleep(1500); const m2 = mark(); await go(''); await line(/at other selectname/, 60, m2); await sleep(900); await at(340, 226); await sleep(400); await press('SETNAMETHENBACK'); await line(/at menu gamesetup/, 15, m2); await sleep(900);
    want(await quick(), /959.*last car 213/, 'the 959 after a new start'); await pick('#166'); const n = await page.evaluate(() => globalThis.overlay.send('car parts')); await line(/\[lastcar\] parts:.* 732/, 3, m2); say('the lid is still there when he took another car at once and started again'); want(await race(), /911 Turbo/, 'the race\'s car');
  }
  if (CASE === 'old') {
    const m0 = mark(); await line(/at other selectname/, 60); await sleep(900); await at(340, 226); await sleep(400); await press('SETNAMETHENBACK'); await line(/at menu gamesetup/, 15, m0); await sleep(900);
    let l = await quick(); say(l.slice(l.indexOf('[lastcar]'))); await pick('#214'); want(await race(), /928/, 'the race\'s car'); await home(); l = await quick(); want(l, /928/, 'after the race'); await home();
    const m = mark(); await press('SETTYPECAREERMODE'); await line(/at menu tournament/, 12, m); await sleep(1500); await home(); l = await quick(); want(l, /928/, 'after Evolution'); if (!lines.slice(m).some(x => /career: the garage is at row/.test(x))) throw new Error('career keeps our row'); say('the 928 after Evolution');
  }
} catch (e) { bad = e.message; await shot('bad').catch(() => {}); }
say(bad ? `FAIL ${CASE}: ${bad}` : `PASS ${CASE}`);
await browser.close().catch(() => {}); srv.kill(); file.end(); process.exit(bad ? 1 : 0);
