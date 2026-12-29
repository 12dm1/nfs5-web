// OPT1: the Options screen and the keyboard's keys, headless, with a mouse and a keyboard as a player has them:
//   node web/tools/options_test.mjs [--part tabs|old|race|all|pad|wheel] [--port 8840] [--shots <folder>] [--server-args "..."] [--size 1280x960]
// tabs: every tab of the Options screen opens its page (also with quick double clicks), the Controls window (CTRL1) comes over the Controllers
// page, keys are changed in it; old: the same, and keys changed in the game before there was that window are taken over; race: the same, a race
// drives with the new keys and not with the old, the pause has the window's button, a reset there counts at once.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8840), SHOTS = arg('shots', ''), [W, H] = arg('size', '1280x960').split('x').map(Number), RACES = arg('part', 'all'), lines = [];
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'pipe', 'inherit'] });
let part = ''; srv.stdout.on('data', d => { part += d; const a = part.split('\n'); part = a.pop(); lines.push(...a); });
await new Promise(r => setTimeout(r, 1000));
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const page = await (await browser.newContext({ viewport: { width: W, height: H } })).newPage();
page.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
let failed = 0;
const check = (ok, what, got) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${ok || got === undefined ? '' : ' ' + JSON.stringify(got)}`); if (!ok) failed++; };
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
/** the Controllers tab: its keys by the box's y, [type (3 = a key, 0 = none), scan code], as long as the game shows them; `put`: other scan codes for some */
const keysTab = async put => { const got = page.evaluate(put => new Promise(done => { const end = performance.now() + 8000, f = () => { const l = nfs5Focus().page?.items.filter(x => x.kind === 'binding') ?? [], m = new DataView(globalThis.game.memory.buffer), o = {};
  if (l.length < 10 && performance.now() < end) { requestAnimationFrame(f); return; }
  for (const x of l) { const a = m.getUint32(x.id + 0x144, true); if (put?.[x.y]) m.setUint32(a + 0x1C, put[x.y], true); o[x.y] = [m.getUint32(a + 0x14, true), m.getUint32(a + 0x1c, true)]; } done(o); }; f(); }), put); await click(TABS.controllers, 12); return got; };
const GAS = 187, BRAKE = 206, LEFT = 244, UPSHIFT = 282;
const box = async y => (await items()).find(x => x.kind === 'binding' && x.y === y);
const win = () => page.evaluate(() => !!document.getElementById('ctl')), shut = async () => { await page.click('#ctl .go'); await sleep(200); }, kept = () => page.evaluate(() => JSON.parse(localStorage.getItem('nfs5.controls') ?? 'null'));
/** the window shut on the Controllers page: the game has gone on to Audio under it; how long its own page of keys was to be seen */
const shutToAudio = async (how = shut) => {
  await sleep(1000);         // who shuts it at once sees the rest of the 0.7 s the game takes
  await page.evaluate(() => { const o = window.__gone = { t: -1 }; let from = 0; const f = () => { if (!document.getElementById('ctl')) { from ||= performance.now(); if (!nfs5Focus().page?.items.some(x => x.kind === 'binding')) { o.t = performance.now() - from; return; } } requestAnimationFrame(f); }; f(); });
  await how(); const ok = await until(async () => PAGE.audio(await items()), 6000), ms = await page.evaluate(() => Math.round(window.__gone.t)); check(ok && ms >= 0 && ms < 100, `the window is shut: Audio is there (${ms} ms)`, ms); await sleep(500); return ok; };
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
if (RACES === 'pad' || RACES === 'wheel') {       // the menus by a standard pad, and by a wheel that is set up: its d-pad (axis 9) and its first two buttons
  const wheel = RACES === 'wheel';
  await page.addInitScript(wheel => {
    const p = window.__p = { id: wheel ? 'G29 (Vendor: 046d Product: c24f)' : 'Xbox 360 Controller (STANDARD GAMEPAD)', index: 0, mapping: wheel ? '' : 'standard', connected: true, timestamp: 1, axes: wheel ? [0, 1, 1, 0, 0, 1, 0, 0, 0, 3.29] : [0, 0, 0, 0], buttons: Array.from({ length: 25 }, () => ({ pressed: false, value: 0 })) };
    if (wheel) localStorage.setItem('nfs5.controls', JSON.stringify({ v: 1, wheel: { gas: ['046d-c24f#a2:1:-1'] } }));
    navigator.getGamepads = () => [p]; document.hasFocus = () => true;
  }, wheel);
  const t0 = Date.now(); page.on('crash', () => console.log(`[the page crashed] after ${((Date.now() - t0) / 1000).toFixed(1)} s`));
  const hit = async (b, ms = 120) => { await page.evaluate(b => { __p.buttons[b] = { pressed: true, value: 1 }; }, b); await sleep(ms); await page.evaluate(b => { __p.buttons[b] = { pressed: false, value: 0 }; }, b); await sleep(250); };
  const dpad = async d => { if (!wheel) return hit({ u: 12, d: 13, l: 14, r: 15 }[d]); await page.evaluate(v => { __p.axes[9] = v; }, { u: -1, r: -0.4286, d: 0.1429, l: 0.7143 }[d]); await sleep(120); await page.evaluate(() => { __p.axes[9] = 3.29; }); await sleep(250); };
  const at = () => page.evaluate(() => { const f = nfs5Focus(), i = f.page?.items.find(x => x.id === f.focusId); return i ? i.command ?? i.kind : ''; });
  try {
    await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&online=0&seed=player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud`); await openMenu(); await sleep(1500);
    const seen = new Set(); for (let k = 0; k < 24 && await at() !== 'OPTIONS'; k++) { await dpad(await at() === 'QUIT' ? 'l' : 'd'); seen.add(await at()); } check(await at() === 'OPTIONS', 'the d-pad walks to Options', [...seen]);
    await hit(0); check(await until(async () => (await items()).some(x => x.kind === 'tab'), 8000), 'A opens it'); await sleep(1500); await hit(1); check(await until(async () => (await items()).some(x => x.command === 'OPTIONS'), 8000), 'B goes back'); await sleep(1200);
    await dpad('d'); await openOptions(); await click(TABS.controllers, 12); check(await until(win, 8000), 'the Controllers page: the window'); await sleep(400); check((await page.locator('#ctl nav button.on').innerText()).startsWith(wheel ? 'Wheel' : 'Gamepad'), 'on the device that is there'); await shutToAudio(() => hit(1)); check(!await win() && (await items()).some(x => x.kind === 'tab'), 'B closes the window and only the window');
    if (!wheel) { const cur = () => page.evaluate(() => { const c = document.getElementById('cursor'); return c ? c.getBoundingClientRect().x : -1; }); void cur; const n = lines.length; await page.evaluate(() => { __p.axes[0] = 1; }); await sleep(500); await page.evaluate(() => { __p.axes[0] = 0; }); await hit(1); check(await until(async () => (await items()).some(x => x.command === 'OPTIONS'), 15000), 'B leaves the options', lines.slice(n).slice(-3)); }
  } catch (e) { console.log('FAIL ' + e.message + ' ' + JSON.stringify((await items().catch(() => [])).map(x => x.command ?? x.kind)).slice(0, 300)); failed++; }
} else try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&seed=player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud`);
  await openMenu(); await openOptions();
  check((await items()).filter(x => x.kind === 'tab').length === 5, 'five tabs');
  for (const t of ['controllers', 'cameras', 'graphics', 'display', 'audio', 'controllers', 'audio']) { check(await tab(t), `tab ${t} shows its page`); if (t === 'controllers') { check(await until(win, 3000), 'the Controls window opens over it'); await shot('controllers'); await shutToAudio(); continue; } await sleep(300); await shot(t); }
  for (const t of ['controllers', 'graphics', 'cameras', 'display', 'audio', 'graphics']) { await click(TABS[t], 12); await click(TABS[t], 12); if (await win()) await shut(); }
  check(await until(async () => PAGE.graphics(await items()), 6000), 'quick double clicks over the tabs end on the last one'); await sleep(1200); check(PAGE.graphics(await items()) && !await win(), 'and it stays there');
  const old = await keysTab(); check(await until(win, 3000), 'the Controllers tab again: the window again'); check(old[GAS][1] === 0x48 && old[BRAKE][1] === 0x50 && !(await kept())?.keyboard, 'the arrows to begin with, nothing taken over');
  await page.locator('#ctl [data-slot="gas 0"]').click(); await page.keyboard.press('KeyW', { delay: 100 }); await page.locator('#ctl [data-slot="left 0"]').click(); await page.keyboard.press('KeyA', { delay: 100 }); await page.locator('#ctl [data-slot="g2 0"]').click(); await page.keyboard.press('Digit2', { delay: 100 });
  let k = (await kept()).keyboard; check(k.gas[0] === 'KeyW' && k.left[0] === 'KeyA' && !k.up && k.g2[0] === 'Digit2', 'gas W, left A (shift up has none now), 2nd gear 2', k); await shot('changed');
  // a player who had changed the keys in the game before there was the window: W and A in the profile, nothing kept by the page
  if (RACES === 'old' || RACES === 'all') {
    await shutToAudio(); await keysTab({ [GAS]: 0x11, [LEFT]: 0x1E }); await until(win, 3000); await sleep(1200); await shutToAudio();
    check(await leave(), 'leaving the options saves the profile'); await page.evaluate(() => localStorage.removeItem('nfs5.controls'));
    await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1`); await openMenu(); await openOptions(); await tab('controllers'); await until(win, 3000); k = (await kept())?.keyboard;
    check(k?.gas[0] === 'KeyW' && k.left[0] === 'KeyA' && k.right[0] === 'ArrowRight', 'the old keys are taken over', k); await shutToAudio(); }
  if (RACES === 'race' || RACES === 'all') {
    if (await win()) await shutToAudio(); await leave(); await race(); const g = [await gas('KeyW'), await gas('ArrowUp'), await gas('Numpad8')]; check(g[0] > 0 && !g[1] && !g[2], `race: W drives, the arrows do not (${g})`); await shot('race');
    await page.keyboard.press('Escape', { delay: 150 }); await page.locator('#ctl-open').waitFor({ state: 'visible', timeout: 5000 }); await shot('pause'); { const b = await page.locator('#ctl-open').boundingBox(); check(b.x < 20 && b.y < 20, 'the button is in the top left corner', b); } await page.click('#ctl-open'); check(await win(), 'the pause has a button for the window'); await page.click('#ctl [data-do=reset]'); await shut();
    check(await page.evaluate(() => nfs5Focus().mode) === 1, 'the race is still paused after it'); await page.keyboard.press('Escape', { delay: 150 }); await until(() => page.evaluate(() => nfs5Focus().mode === 2), 5000, 'the race again'); await sleep(500);
    const h = [await gas('ArrowUp'), await gas('Numpad8'), await gas('KeyW')]; check(h[0] > 0 && h[1] > 0 && !h[2], `after a reset in the pause: the arrow and the keypad's 8 drive, W does not (${h})`); }
} catch (e) { console.log('FAIL ' + e.message + ' ' + JSON.stringify((await items().catch(() => [])).map(x => x.command ?? x.kind)).slice(0, 300)); await shot('fail'); failed++; }
await browser.close(); srv.kill();
console.log(failed ? `${failed} failed` : 'all passed');
process.exit(failed ? 1 : 0);
