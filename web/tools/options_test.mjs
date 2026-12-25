// OPT1: the Options screen and the keyboard's keys, headless, with a mouse and a keyboard as a player has them:
//   node web/tools/options_test.mjs [--port 8840] [--shots <folder>] [--server-args "..."] [--races 0] [--size 1280x960]
// 1. every tab of the Options screen opens its page (also with quick and double clicks); 2. a key is changed by mouse and one by
// the focus layer (Tab / Enter), an unusable key and Esc leave the old one, a key taken from another action leaves that one empty;
// 3. the keys are there after a reload of the page; 4. a race drives with the new keys and not with the old; 5. "reset defaults", and a
// race drives with the arrows and with the numeric keypad's (NumLock on and off).
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8840), SHOTS = arg('shots', ''), [W, H] = arg('size', '1280x960').split('x').map(Number), RACES = arg('races', '1') !== '0', lines = [];
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'pipe', 'inherit'] });
let part = ''; srv.stdout.on('data', d => { part += d; const a = part.split('\n'); part = a.pop(); lines.push(...a); });
await new Promise(r => setTimeout(r, 1000));
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const page = await (await browser.newContext({ viewport: { width: W, height: H } })).newPage();
page.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
let failed = 0;
const check = (ok, what) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}`); if (!ok) failed++; };
const sleep = ms => page.waitForTimeout(ms);
const items = () => page.evaluate(() => globalThis.nfs5Focus?.().page?.items ?? []);
const until = async (f, ms, what) => { const t = Date.now(); for (;;) { const v = await f(); if (v) return v; if (Date.now() - t > ms) { if (what) throw new Error('waited in vain: ' + what); return v; } await sleep(150); } };
const click = async (x, y) => { const b = await page.locator('canvas').boundingBox(); await page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay: 200 }); };
const on = it => [it.x + it.width / 2, it.y + it.height / 2];
/** a click on the button of a menu command (the focus layer does not list all of them, nfs5TextFields has the others) */
const command = async c => {
  const it = await until(() => page.evaluate(c => { const t = globalThis.nfs5TextFields?.(true).find(x => x.cmd === c && x.w > 0), i = globalThis.nfs5Focus?.().page?.items.find(x => x.command === c);
    return i ? [i.x + i.width / 2, i.y + i.height / 2] : t ? [t.x + t.w / 2, t.y + t.h / 2] : null; }, c), 90000, c);
  await sleep(900); await click(...it); };
const shot = async n => { if (SHOTS) await page.screenshot({ path: path.join(SHOTS, `opt_${n}.png`) }); };
const TABS = { audio: 118, controllers: 215, cameras: 317, graphics: 420, display: 520 };       // where their names are, y 12
const PAGE = { audio: l => l.filter(x => x.kind === 'slider').length === 5, controllers: l => l.filter(x => x.kind === 'binding').length === 10,
  cameras: l => l.filter(x => x.kind === 'button' && x.y >= 188 && x.y < 300).length === 4, graphics: l => l.filter(x => x.kind === 'combo').length === 5, display: l => l.filter(x => x.kind === 'combo').length === 14 };
/** the keys of the controls shown, by the box's y: [type (3 = a key, 0 = none), scan code] */
const keys = () => page.evaluate(() => { const m = new DataView(globalThis.game.memory.buffer), o = {};
  for (const x of nfs5Focus().page.items) if (x.kind === 'binding') { const a = m.getUint32(x.id + 0x144, true); o[x.y] = [m.getUint32(a + 0x14, true), m.getUint32(a + 0x1c, true)]; } return o; });
const GAS = 187, BRAKE = 206, LEFT = 244, UPSHIFT = 282;
const box = async y => (await items()).find(x => x.kind === 'binding' && x.y === y);
const capturing = async () => (await items()).some(x => x.capturing);
const openMenu = async () => { await command('SETNAMETHENBACK'); await until(async () => (await items()).some(x => x.command === 'OPTIONS'), 30000, 'the main menu'); };
const openOptions = async () => { await command('OPTIONS'); await until(async () => (await items()).some(x => x.kind === 'tab'), 30000, 'the Options screen'); await sleep(1500); };
const tab = async t => { await click(TABS[t], 12); const ok = await until(async () => PAGE[t](await items()), 6000); await sleep(1200); return ok; };
const leave = async () => { const n = lines.length; await command('GOBACK'); return until(() => lines.slice(n).some(l => l.includes('[options] left: profile saved')), 15000); };
const byte = a => page.evaluate(a => new DataView(globalThis.game.memory.buffer).getUint8(a), a);
/** the race packet's throttle byte while a key is held */
const gas = async k => { await page.keyboard.down(k); await sleep(700); const v = await byte(0x5E99DE); await page.keyboard.up(k); await sleep(300); return v; };
const race = async () => {
  const single = await until(async () => (await items()).find(x => x.kind === 'button' && x.x === 152 && x.y === 47), 30000, 'singleplayer');
  await sleep(700);
  for (let k = 0; k < 4 && !(await items()).some(x => x.command === 'SETTYPEQUICKRACE'); k++) { await click(...on(single)); await sleep(2500); }   // a click while the menu fades in is lost
  await command('SETTYPEQUICKRACE');
  await until(async () => (await items()).length > 6 && !(await items()).some(x => x.command === 'SETTYPEQUICKRACE'), 30000, 'the quick race page'); await sleep(3000);
  for (let k = 0; k < 5 && await page.evaluate(() => nfs5Focus().page !== null && nfs5Focus().mode === 0); k++) { await click(355, 464); await sleep(3000); }
  await until(() => page.evaluate(() => nfs5Focus().mode === 2), 90000, 'the race'); await sleep(4000);
};
try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&seed=player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud`);
  await openMenu(); await openOptions();
  check((await items()).filter(x => x.kind === 'tab').length === 5, 'five tabs');
  for (const t of ['controllers', 'cameras', 'graphics', 'display', 'audio', 'display', 'controllers', 'audio']) { check(await tab(t), `tab ${t} shows its page`); await sleep(500); await shot(t); }
  for (const t of ['controllers', 'graphics', 'cameras', 'display', 'audio', 'controllers']) { await click(TABS[t], 12); await click(TABS[t], 12); }
  check(await until(async () => PAGE.controllers(await items()), 6000), 'quick double clicks over the tabs end on the last one');

  await sleep(1500);      // the page fades in, a click meanwhile is lost
  const old = await keys();
  check(old[GAS][1] === 0x48 && old[BRAKE][1] === 0x50, 'the arrows to begin with');
  await click(...on(await box(GAS))); check(await until(capturing, 3000), 'a click on a key waits for the new one');
  await page.keyboard.press('Digit5', { delay: 150 }); await sleep(400);
  check(await capturing() && await page.evaluate(() => /cannot be used/.test(document.getElementById('notice')?.textContent ?? '')), 'a digit is not taken, a line says so');
  await page.keyboard.press('Escape', { delay: 150 }); check(await until(async () => !(await capturing()), 3000) && (await keys())[GAS][1] === 0x48, 'Esc keeps the old key');
  check((await items()).some(x => x.kind === 'binding'), 'and stays on the page');
  await click(...on(await box(GAS))); await until(capturing, 3000); await page.keyboard.press('KeyW', { delay: 150 }); await sleep(500);
  check((await keys())[GAS][1] === 0x11, 'gas is W (by mouse)');
  await page.mouse.move(5, 500); await sleep(300);
  for (let k = 0; k < 40; k++) { await page.keyboard.press('Tab', { delay: 60 }); if (await page.evaluate(y => { const f = nfs5Focus(); return f.page.items.find(x => x.id === f.focusId)?.y === y; }, LEFT)) break; }
  await page.keyboard.press('Enter', { delay: 150 }); await until(capturing, 3000); await page.keyboard.press('KeyA', { delay: 150 }); await sleep(500);
  let k = await keys(); if (k[LEFT][1] !== 0x1E) console.log('     keys by row: ' + JSON.stringify(k));
  check(k[LEFT][1] === 0x1E, 'steer left is A (by the focus layer)'); check(k[UPSHIFT][0] === 0, 'shift up, which had A, has none');
  await shot('changed'); check(await leave(), 'leaving the options saves the profile');

  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1`);
  await openMenu(); await openOptions(); await tab('controllers'); k = await keys();
  check(k[GAS]?.[1] === 0x11 && k[LEFT]?.[1] === 0x1E && k[UPSHIFT]?.[0] === 0, 'the keys are there after a reload');
  if (RACES) { await leave(); await race(); const g = [await gas('KeyW'), await gas('ArrowUp'), await gas('Numpad8')];
    check(g[0] > 0 && !g[1] && !g[2], `race: W drives, the arrows do not (${g})`); await shot('race');
    await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1`); await openMenu(); await openOptions(); await tab('controllers'); }
  await command('DEFAULTCONTROLS'); await sleep(700); k = await keys();
  check(k[GAS][1] === 0x48 && k[LEFT][1] === 0x4B && k[UPSHIFT][1] === 0x1E, 'reset defaults: the arrows and A again'); await shot('defaults');
  await click(...on(await box(GAS))); await until(capturing, 3000); await page.keyboard.press('Numpad5', { delay: 150 }); await page.keyboard.press('Numpad9', { delay: 150 }); await sleep(500);
  check((await keys())[GAS][1] === 0x49, 'a key of the numeric keypad can be chosen');
  await command('DEFAULTCONTROLS'); await sleep(700); await leave();
  if (RACES) { await race(); const g = [await gas('ArrowUp'), await gas('Numpad8')];
    await page.evaluate(() => window.dispatchEvent(new KeyboardEvent('keydown', { code: 'Numpad8', key: 'ArrowUp', bubbles: true, cancelable: true }))); await sleep(700); g.push(await byte(0x5E99DE));
    await page.evaluate(() => window.dispatchEvent(new KeyboardEvent('keyup', { code: 'Numpad8', key: 'ArrowUp', bubbles: true, cancelable: true })));
    check(g.every(v => v > 0), `race: the arrow, the keypad's 8, the same with NumLock off drive (${g})`); }
} catch (e) { console.log('FAIL ' + e.message + ' ' + JSON.stringify((await items().catch(() => [])).map(x => x.command ?? x.kind)).slice(0, 300)); await shot('fail'); failed++; }
await browser.close(); srv.kill();
console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed ? 1 : 0);
