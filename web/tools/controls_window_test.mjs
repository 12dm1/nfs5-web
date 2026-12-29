// CTRL1: the Controls window (web/src/controls-window.ts) on the PLAY page in headless Chrome with made-up devices: keys, a pad, a wheel's set-up.
//   node web/tools/controls_window_test.mjs [--port 8860] [--shots <folder>] [--server-args "..."]
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8860), SHOTS = arg('shots', '');
// --part account: two devices of one account (the server's accounts in a folder of their own); --part touch: the touch screen's page; no part: the rest
const PART = arg('part', ''), TMP = PART === 'account' ? fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5-ctl-')) : '';
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...(TMP ? ['--cloud', TMP] : []), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'ignore', 'inherit'] });
await new Promise(r => setTimeout(r, 1000));
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true, args: ['--enable-unsafe-webgpu', '--mute-audio'] });
const page = await (await browser.newContext({ viewport: { width: 1280, height: 820 } })).newPage(); page.setDefaultTimeout(5000);
let failed = 0;
page.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
const check = (ok, what, got) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${ok || got === undefined ? '' : '  ' + JSON.stringify(got)}`); if (!ok) failed++; };
const sleep = ms => page.waitForTimeout(ms), shot = async n => { if (SHOTS) await page.screenshot({ path: path.join(SHOTS, `ctl_${n}.png`) }); };
await page.addInitScript(() => {
  const dev = (id, index, axes, n, mapping = '') => ({ id, index, mapping, connected: true, timestamp: 1, axes: Array(axes).fill(0), buttons: Array.from({ length: n }, () => ({ pressed: false, value: 0 })) });
  window.__p = dev('Xbox 360 Controller (XInput STANDARD GAMEPAD)', 0, 4, 17, 'standard'); window.__w = dev('G29 Driving Force Racing Wheel (Vendor: 046d Product: c24f)', 1, 10, 25); window.__s = dev('T500 RS Gear Shift (Vendor: 044f Product: b660)', 2, 0, 13);
  window.__on = []; navigator.getGamepads = () => window.__on.map(k => window[k]); document.hasFocus = () => true;
});
const kept = () => page.evaluate(() => JSON.parse(localStorage.getItem('nfs5.controls') ?? 'null'));
const slot = (id, i = 0) => page.locator(`#ctl [data-slot="${id} ${i}"]`), text = s => page.locator(s).innerText(), foot = () => text('#ctl footer [role=status]');
const button = async (d, i, ms = 90) => { await page.evaluate(([d, i]) => { window[d].buttons[i] = { pressed: true, value: 1 }; }, [d, i]); await sleep(ms); await page.evaluate(([d, i]) => { window[d].buttons[i] = { pressed: false, value: 0 }; }, [d, i]); await sleep(60); };
const sweep = async (ax, vals) => { for (const v of vals) { await page.evaluate(([a, v]) => { __w.axes[a] = v; }, [ax, v]); await sleep(40); } };
if (PART === 'account') {
  const URL_ = `http://127.0.0.1:${PORT}/play`, A = page, B = await (await browser.newContext({ viewport: { width: 1280, height: 820 } })).newPage(); B.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
  const until = async f => { for (let i = 0; i < 60; i++) { if (await f().catch(() => 0)) return true; await sleep(100); } return false; }, keysOf = p => p.evaluate(() => JSON.parse(localStorage.getItem('nfs5.controls') ?? 'null'));
  const cloud = p => p.evaluate(() => fetch('/cloud/controls').then(r => r.json())), call = (p, what) => p.evaluate(w => fetch('/cloud/' + w, { method: 'POST', headers: { 'X-NFS5': '1', 'Content-Type': 'application/json' }, body: JSON.stringify({ user: 'Tester1', password: 'a test password 1', device: 'x' }) }).then(r => r.status), what);
  try {
    await A.goto(URL_); await A.click('#controls'); await A.click('#ctl [data-preset=wasd]'); await A.click('#ctl .go'); check(await call(A, 'register') === 200, 'an account'); await A.reload();
    check(await until(async () => (await cloud(A)).kept?.preset === 'wasd'), 'signed in: the keys chosen before go to the account');
    await B.goto(URL_); check(!(await keysOf(B)) && await call(B, 'login') === 200, 'another device, nothing chosen there'); await B.reload(); check(await until(async () => (await keysOf(B))?.keyboard?.gas[0] === 'KeyW'), 'it gets them');
    await B.click('#controls'); await B.click('#ctl [data-slot="horn 0"]'); await B.keyboard.press('KeyJ'); check(await until(async () => (await cloud(A)).kept?.keyboard.horn[0] === 'KeyJ'), 'a key changed there goes to the account by itself'); await B.click('#ctl .go');
    await A.evaluate(() => { const k = JSON.parse(localStorage.getItem('nfs5.controls')); k.opt.lock = 44; localStorage.setItem('nfs5.controls', JSON.stringify(k)); }); await A.reload(); check(await until(async () => { const k = await keysOf(A), c = (await cloud(A)).kept; return k.keyboard.horn[0] === 'KeyJ' && k.opt.lock === 44 && c.opt.lock === 44; }), 'the first one changed an option meanwhile: it has both, the account too');
    await A.click('#controls'); await sleep(200); await A.click('#ctl [data-slot="cam 0"]'); await A.keyboard.press('KeyV'); await B.click('#controls'); await B.click('#ctl [data-slot="reset 0"]'); await B.keyboard.press('KeyG'); await sleep(4000); const k = (await cloud(A)).kept.keyboard; check(k.cam[0] === 'KeyV' || k.reset[0] === 'KeyG', 'both change at once: no error', [k.cam, k.reset]); await A.reload(); await sleep(1500); check(JSON.stringify((await keysOf(A)).keyboard) === JSON.stringify((await cloud(A)).kept.keyboard), 'and after a reload this device has what the account has');
  } catch (e) { console.log('FAIL ' + e.message.split('\n')[0]); failed++; }
} else if (PART === 'touch') {
  try {
    const P = await (await browser.newContext({ viewport: { width: 844, height: 390 }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 })).newPage(); P.setDefaultTimeout(5000); P.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
    await P.goto(`http://127.0.0.1:${PORT}/play`); await P.tap('#controls'); check((await P.locator('#ctl nav button.on').innerText()).startsWith('Touch screen'), 'a phone begins with its screen'); const keysOf = () => P.evaluate(() => JSON.parse(localStorage.getItem('nfs5.controls') ?? 'null'));
    for (const t of ['steer arrows', 'horn', 'lights', 'signals', 'map']) await P.tap(`#ctl [data-touch="${t}"]`); let k = (await keysOf()).touch; check(k.steer === 'arrows' && k.horn && k.lights && k.signals && k.map, 'two buttons to steer, five more', k); check(await P.locator('#ctl .phone b').count() === 16, 'the picture has them all', await P.locator('#ctl .phone b').count());
    await P.locator('#ctl [data-range=size]').evaluate(e => { e.value = 130; e.dispatchEvent(new Event('input', { bubbles: true })); }); await P.locator('#ctl [data-range=swap]').tap(); k = (await keysOf()).touch; check(k.size === 130 && k.swap, 'bigger, the sides changed', k);
    const out = await P.evaluate(() => { const f = document.querySelector('#ctl .phone').getBoundingClientRect(); return [...document.querySelectorAll('#ctl .phone b')].filter(e => { const r = e.getBoundingClientRect(); return r.left < f.left || r.right > f.right || r.top < f.top || r.bottom > f.bottom; }).map(e => e.textContent); }); check(!out.length, 'nothing of it leaves the picture', out);
    if (SHOTS) { await P.locator('#ctl .phone').scrollIntoViewIfNeeded(); await P.screenshot({ path: path.join(SHOTS, 'ctl_touch.png') }); }
    await P.tap('#ctl [data-touch="steer tilt"]'); check((await keysOf()).touch.steer === 'tilt', 'tilt'); await P.tap('#ctl [data-do=reset]'); k = (await keysOf()).touch; check(k.steer === 'stick' && k.size === 100 && !k.swap && !k.horn, 'reset', k); await P.tap('#ctl [data-dev=keyboard]'); check(await P.locator('#ctl [data-slot="gas 0"]').count() === 1, 'the other pages are there too');
  } catch (e) { console.log('FAIL ' + e.message.split('\n')[0]); failed++; }
} else try {
  // --part wheel: only the wheel's set-up
  await page.goto(`http://127.0.0.1:${PORT}${arg('page', '/play')}`); await page.click('#controls');
  check(await page.locator('#ctl').isVisible() && (await text('#ctl nav button.on')).startsWith('Keyboard'), 'the PLAY page opens it, on the keyboard'); await shot('keys');
  const fits = await page.evaluate(() => { const b = document.querySelector('#ctl .b'); return [b.scrollHeight, b.clientHeight, b.scrollWidth, b.clientWidth]; }); check(fits[0] <= fits[1] && fits[2] <= fits[3], 'the keyboard\'s lists fit in 1280 x 820', fits);
  check(await page.evaluate(() => [...document.querySelectorAll('#ctl .r > span')].filter(e => e.scrollWidth > e.clientWidth).length) === 0, 'no name is cut');
  await slot('gas').click(); await page.keyboard.press('KeyW'); let k = await kept(); check(k.keyboard.gas[0] === 'KeyW' && !k.keyboard.lsig && /Left signal/.test(await foot()), 'W to the gas, the left signal has none', await foot());
  await page.click('#ctl [data-do=undo]'); k = await kept(); check((await slot('gas').innerText()) === '↑' && (await slot('lsig').innerText()) === 'W', 'Undo');
  await slot('g1').click(); await page.keyboard.press('Digit1'); await slot('clutch').click(); await page.keyboard.press('ShiftLeft'); k = await kept(); check(k.keyboard.g1[0] === 'Digit1' && k.keyboard.clutch[0] === 'ShiftLeft' && k.keyboard.gas[0] === 'ArrowUp', '1st gear and the clutch on keys', k.keyboard);
  await slot('horn').click(); await page.keyboard.press('Escape'); k = await kept(); check(k.keyboard.horn?.[0] === 'Escape' && !k.keyboard.pause, 'Esc is a key like others while the box waits', k.keyboard.horn); await page.click('#ctl [data-do=undo]');
  await page.click('#ctl [data-preset=wasd]'); check((await slot('gas').innerText()) === 'W' && (await slot('gas', 1).innerText()) === '↑', 'WASD'); await page.click('#ctl [data-do=reset]'); check((await slot('gas').innerText()) === '↑' && (await kept()).keyboard.gas[0] === 'ArrowUp', 'reset: the arrows');
  // the pad
  await page.evaluate(() => { __on = ['__p']; }); await sleep(150); await page.click('#ctl [data-dev=pad]'); check((await text('#ctl nav button.on')).includes('Xbox 360 Controller'), 'the pad has its name'); await shot('pad');
  await slot('lf').click(); await sleep(350); await button('__p', 8); k = await kept(); check(k.pad.lf[0] === 'b8' && k.pad.gas[0] === 'b7', 'a button for “Look forward”, the others stay', k.pad); await slot('hud').count(); await page.click('#ctl [data-do=more]'); check(await slot('hud').isVisible(), 'the second page'); await page.click('#ctl [data-do=more]');
  await page.evaluate(() => { __p.buttons[5] = { pressed: true, value: 1 }; }); await sleep(100); check((await page.locator('#ctl .r.lit').innerText()).startsWith('Shift up') && await page.locator('#ctl [data-pic=b5].lit').count() === 1, 'RB held: “Shift up” lights up'); await page.evaluate(() => { __p.buttons[5] = { pressed: false, value: 0 }; });
  await page.locator('#ctl nav button.on').focus(); await button('__p', 13); const f1 = await page.evaluate(() => document.activeElement?.outerHTML.slice(0, 60)); await button('__p', 13); const f2 = await page.evaluate(() => document.activeElement?.outerHTML.slice(0, 60)); check(f1 !== f2 && /slot|opt/.test(f1 + f2), 'the d-pad walks through the window', [f1, f2]);
  await button('__p', 1); check(await page.locator('#ctl').count() === 0, 'B closes it');
  // the wheel's set-up: axes that say 0 until they move, pedals that rest at 1
  await page.evaluate(() => { __on = ['__w', '__s']; }); await page.click('#controls'); await sleep(150); check((await text('#ctl nav button.on')).includes('G29') && (await text('#ctl nav button.on')).includes('T500'), 'the wheel and the shifter have their names'); await page.click('#ctl [data-do=setup]');
  const title = () => text('#ctl .setup h3'), at = async (t, w) => { for (let i = 0; i < 40 && !(await title()).includes(t); i++) await sleep(50); check((await title()).includes(t), w ?? `step: ${t}`, await title()); await sleep(/left|right|gas|brake|clutch/.test(t) ? 380 : 40); };
  await at('left'); await shot('setup'); await sweep(0, [-0.05, -0.15, -0.25, -0.15, -0.05, 0]); await at('right'); await sweep(0, [0.05, 0.2, 0.3, 0.15, 0.05, 0]);
  await at('gas'); await sweep(2, [0.97, 0.3, -0.5, -1]); await sleep(700); await sweep(2, [0, 1]);      // held down for a while: its way back is no new pedal
  await at('brake'); await sweep(5, [0.97, 0.3, -0.5, -1, 0, 1]); await at('clutch'); await sweep(1, [0.97, 0.3, -0.5, -1, 0, 1]);
  await at('How'); await shot('shifter'); await page.click('#ctl [data-shifter=h]');
  for (const [i, t] of ['1st', '2nd', '3rd', '4th', '5th', '6th', 'reverse'].entries()) { await at(t); await button('__s', i); }
  for (let i = 0; i < 20 && !(await title()).includes('Ready'); i++) await sleep(50); await shot('ready'); k = await kept();
  const S = '044f-b660#', W = '046d-c24f#'; check(JSON.stringify(k.wheel) === JSON.stringify({ left: [W + 'a0:0:-1', ''], right: [W + 'a0:0:1', ''], gas: [W + 'a2:1:-1', ''], brake: [W + 'a5:1:-1', ''], clutch: [W + 'a1:1:-1', ''], ...Object.fromEntries(['g1', 'g2', 'g3', 'g4', 'g5', 'g6', 'gr'].map((g, i) => [g, [`${S}b${i}`, '']])) }), 'the set-up is kept as it was done', k.wheel);
  check(k.opt.h && Math.abs(k.opt.lock - 30) < 3, 'an H gate; full lock as far as it was turned', k.opt);
  await page.click('#ctl [data-do=lists]'); await slot('horn').click(); await sleep(350); await button('__w', 6); await sleep(100); check((await kept()).wheel.horn[0] === W + 'b6', 'the horn on a button of the wheel'); await page.evaluate(() => { __w.axes[2] = -0.5; __w.axes[0] = -0.15; }); await sleep(120);
  const m = await page.evaluate(() => ['gas', 'steer'].map(i => parseFloat(document.querySelector(`#ctl [data-meter=${i}]`).style.width))); check(Math.abs(m[0] - 75) < 2 && Math.abs(m[1] - 25) < 3, 'the bars follow the pedal and the wheel', m); await shot('wheel');
  const cut = await page.evaluate(() => [...document.querySelectorAll('#ctl button')].filter(e => e.scrollWidth > e.clientWidth + 1).map(e => e.innerText)); check(!cut.length, 'no button\'s words are cut', cut);
  await page.click('#ctl .go'); await page.reload(); await page.click('#controls'); check((await kept()).wheel.g6[0] === S + 'b5', 'after a reload it is still there'); await page.keyboard.press('Escape'); check(await page.locator('#ctl').count() === 0, 'Esc closes it');
  await page.setViewportSize({ width: 844, height: 390 }); await page.click('#controls'); const wide = await page.evaluate(() => document.querySelector('#ctl .b').scrollWidth - document.querySelector('#ctl .b').clientWidth); check(wide <= 0, 'on a phone nothing sticks out sideways', wide); await shot('phone');
} catch (e) { console.log('FAIL ' + e.message.split('\n')[0]); failed++; await shot('fail'); }
console.log(failed ? `${failed} FAILED` : 'all passed'); await browser.close(); srv.kill(); if (TMP) fs.rmSync(TMP, { recursive: true, force: true }); process.exit(failed ? 1 : 0);
