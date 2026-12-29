// The on-screen keyboard and the two buttons at the top (web/src/softkb.ts, touchbar.ts) in headless Chrome, by real touch
// events (CDP: several fingers at once). Parts, one game at a time:
//   profile  an iPhone held sideways, no saves: a tap on the name field opens nothing by itself; the keyboard's button; a wrong
//            name, Backspace held, the right name, Tab and Enter up to "done"; Esc in the menus; the save files. Taps on the
//            buttons send the game nothing. "Full screen" without the browser's API shows the Home Screen line.
//   race     an Android phone: full screen on and off; the keyboard opened with the gas and the stick held, the horn held, Esc
//            to the race menu and back, the gas never let go.
//   pc       a PC with a mouse sees neither buttons nor keyboard; a finger brings the buttons, the mouse takes them away.
//   node web/tools/softkb_test.mjs [--port 8097] [--part profile,race,pc] [--shots <folder>] [--server-args "..."]
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8097), SHOTS = arg('shots', ''), PARTS = arg('part', 'profile,race,pc').split(',');
const sleep = ms => new Promise(r => setTimeout(r, ms));
let gameLog = '', failed = 0;
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'pipe', 'inherit'] });
srv.stdout.on('data', d => { gameLog += d; });
await sleep(1000);
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const check = (name, ok, detail = '') => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${detail === '' ? '' : ': ' + detail}`); if (!ok) failed++; };
const PHONES = {
  iphone: { viewport: { width: 844, height: 340 }, deviceScaleFactor: 3, isMobile: true, hasTouch: true,
    userAgent: 'Mozilla/5.0 (iPhone; CPU iPhone OS 26_1 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.1 Mobile/15E148 Safari/604.1' },
  android: { viewport: { width: 915, height: 412 }, deviceScaleFactor: 2.6, isMobile: true, hasTouch: true,
    userAgent: 'Mozilla/5.0 (Linux; Android 15; Pixel 8) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Mobile Safari/537.36' },
  pc: { viewport: { width: 1280, height: 800 } },
};
async function open(device, query, init) {
  const ctx = await browser.newContext(PHONES[device]), page = await ctx.newPage(), cdp = await ctx.newCDPSession(page), down = new Map();
  page.on('pageerror', e => check('no page error', false, e.message));
  if (init) await page.addInitScript(init);
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&online=0${query}`);
  const touch = (type, touchPoints) => Promise.race([cdp.send('Input.dispatchTouchEvent', { type, touchPoints }), sleep(15000).then(() => { throw new Error(`${type} ${JSON.stringify(touchPoints)}: no answer from the browser`); })]);
  const g = {
    page, ctx,
    async finger(id, x, y) { down.set(id, { x, y, id }); await touch('touchStart', [...down.values()]); },
    // the finger that leaves; the others stay
    async lift(id) { const p = down.get(id); down.delete(id); await touch('touchEnd', down.size ? [p] : []); },
    async tap(x, y, ms = 60) { await g.finger(9, x, y); await sleep(ms); await g.lift(9); await sleep(60); },
    async centre(sel) { const b = await page.locator(sel).boundingBox(); return [b.x + b.width / 2, b.y + b.height / 2]; },
    async button(id) { await g.tap(...await g.centre('#' + id)); await sleep(250); },
    /** a tap on the game's screen, 640x480 */
    async game(x, y) { const b = await page.locator('canvas').boundingBox(); await g.tap(b.x + x / 640 * b.width, b.y + y / 480 * b.height); },
    async key(name, ms) {
      const find = () => page.evaluate(n => { const e = [...document.querySelectorAll('#softkb.on .page.on .k')].find(k => k.dataset.k === n); if (!e) return null; const r = e.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; }, name);
      const at = await find();
      if (!at) throw new Error('no key ' + name);
      await g.tap(at[0], at[1], ms);
    },
    async type(text) { for (const c of text) { if (/[A-Z]/.test(c)) await g.key('Shift'); await g.key(c === ' ' ? 'Space' : c.toLowerCase()); } },
    focus: () => page.evaluate(() => { const f = globalThis.nfs5Focus?.(); return f ? { mode: f.mode, items: f.page?.items.map(i => ({ id: i.id, kind: i.kind, command: i.command, x: i.x, y: i.y, width: i.width, height: i.height })) ?? [], at: f.page?.items.find(i => i.id === f.focusId)?.command } : null; }),
    async until(test, seconds, what) { for (let t = 0; t < seconds * 4; t++) { const f = await g.focus(); if (f && test(f)) return f; await sleep(250); } check(what, false, `not in ${seconds} s; there: ${(await g.focus())?.items.map(i => i.command ?? i.kind).join(' ')}`); throw new Error(what); },
    /** what the game was sent: window messages, key events, the cursor (web/src/input.ts mailbox) */
    sent: () => page.evaluate(async () => { const p = globalThis.game, r = await p.registered(3), m = new Int32Array(p.memory.buffer, r.ptr, 8); return [m[2], m[4], m[5], m[6]].join(' '); }),
    shown: sel => page.evaluate(s => { const e = document.querySelector(s); return !!e && getComputedStyle(e).display !== 'none'; }, sel),
    async shot(name) { if (SHOTS) await page.screenshot({ path: path.join(SHOTS, name + '.png') }); },
  };
  return g;
}
const command = (f, c) => f.items.find(i => i.command === c);

async function profile() {
  // an iPhone's page has no full screen
  const g = await open('iphone', '', () => { delete Element.prototype.requestFullscreen; Object.defineProperty(Document.prototype, 'fullscreenEnabled', { value: undefined }); });
  check('the buttons are there while the game loads', await g.shown('#touchbar'));
  const c = command(await g.until(f => command(f, 'CREATEPLAYERENTER'), 90, 'the profile page'), 'CREATEPLAYERENTER');
  await sleep(1500);
  await g.game(c.x + c.width / 2, c.y + c.height / 2);
  const f = (await g.until(f => f.items.some(i => i.kind === 'input'), 15, 'the name field')).items.find(i => i.kind === 'input');
  await sleep(700);
  await g.game(f.x + f.width / 2, f.y + f.height / 2); await sleep(500);
  check('a tap on the field opens no keyboard, ours or the phone\'s', !await g.shown('#softkb') && await g.page.evaluate(() => !document.querySelector('input, textarea, [contenteditable]')));
  const before = await g.sent(), active = await g.page.evaluate(() => document.activeElement?.tagName);
  await g.button('bar-keyboard');
  check('its button opens it', await g.shown('#softkb'));
  await g.button('bar-full');
  check('full screen on an iPhone: the Home Screen line', /Home Screen/.test(await g.page.evaluate(() => document.querySelector('#toast.on')?.textContent ?? '')));
  const gap = await g.page.locator('#softkb').boundingBox(); await g.tap(gap.x + gap.width - 1, gap.y + 1);
  check('the game was sent nothing by these taps', await g.sent() === before, before);
  check('the page\'s focus stayed', await g.page.evaluate(() => document.activeElement?.tagName) === active, active);
  const cv = await g.page.locator('canvas').boundingBox(), kb = await g.page.locator('#softkb').boundingBox();
  const bottom = cv.y + (f.y + f.height) / 480 * cv.height;
  check('the field is above the keyboard', bottom <= kb.y && cv.y + f.y / 480 * cv.height > 0, `${bottom.toFixed(0)} of ${kb.y.toFixed(0)}`);
  await g.type('Wrong one'); await g.shot('profile_wrong');
  await g.key('Back', 1500);                          // 400 ms, then one every 70 ms: more than the nine letters
  await g.type('Kbd 7'); await g.shot('profile_typed');
  await g.key('Enter'); await sleep(500);
  for (let k = 0; k < 24 && (await g.focus()).at !== 'CREATEPLAYERDONE'; k++) { await g.key('Tab'); await sleep(120); }
  check('Tab reaches "done"', (await g.focus()).at === 'CREATEPLAYERDONE');
  await g.key('Enter');
  await g.until(f => command(f, 'GOBACK') && f.items.length === 2, 20, 'the question for a new profile');
  await sleep(800); await g.key('Esc');
  const m = command(await g.until(f => command(f, 'OPTIONS') && command(f, 'SETTYPEMULTIPLAYER'), 20, 'the main menu after Esc'), 'OPTIONS');
  await g.button('bar-keyboard');
  check('the button closes it, the picture is back in its place', !await g.shown('#softkb') && await g.page.evaluate(() => document.querySelector('canvas').style.transform === ''));
  await sleep(1500);
  const over = await g.page.evaluate(([x, y]) => { const c = document.querySelector('canvas').getBoundingClientRect(), e = document.elementFromPoint(c.x + x / 640 * c.width, c.y + y / 480 * c.height); return e === document.querySelector('canvas') ? '' : `${e?.tagName}#${e?.id}.${e?.className}`; }, [m.x + m.width / 2, m.y + m.height / 2]);
  if (over) console.log('     over the button OPTIONS lies: ' + over);
  await g.game(m.x + m.width / 2, m.y + m.height / 2);
  await g.until(f => command(f, 'GOBACK') && f.items.length > 4, 20, 'the options'); await sleep(1500);
  await g.button('bar-keyboard'); await g.key('Esc');
  await g.until(f => command(f, 'SETTYPEMULTIPLAYER'), 20, 'Esc goes back to the main menu');
  const files = await g.page.evaluate(async () => {
    const out = [], d = await (await (await navigator.storage.getDirectory()).getDirectoryHandle('save')).getDirectoryHandle('SaveData');
    for await (const [n] of d.entries()) out.push(n);
    return out;
  });
  check('the profile has the name typed', files.includes('8Kbd 7.sav'), files.filter(n => /\.sav$/.test(n)).join(', '));
  await g.ctx.close();
}

async function race() {
  gameLog = '';
  const g = await open('android', `&seed=XXhud1XX.hud,XXhud2XX.hud&env=PADLOG=1,NFS5_ARGS=${encodeURIComponent('fe=0 nointromovies=1')}`);
  await g.until(f => f.mode === 2, 90, 'the race');
  for (let t = 0; t < 40 && !await g.shown('#touch'); t++) await sleep(250);
  await sleep(3000);
  await g.button('bar-full');
  check('full screen', await g.page.evaluate(() => !!document.fullscreenElement && document.querySelector('#bar-full').classList.contains('lit')));
  const held = () => g.page.evaluate(() => document.querySelector('#gas').classList.contains('down') && document.querySelector('#steer').classList.contains('active'));
  await g.finger(1, ...await g.centre('#gas'));
  const s = await g.page.locator('#steer').boundingBox(); await g.finger(2, s.x + s.width / 2, s.y + s.height * 0.8);
  await sleep(1500);
  await g.button('bar-keyboard');
  check('the keyboard opens with the gas and the stick held', await g.shown('#softkb') && await held());
  const hit = await g.page.evaluate(() => { const k = document.querySelector('#softkb').getBoundingClientRect(); return ['gas', 'brake', 'hand', 'up', 'downg', 'pause', 'cam', 'look', 'reset', 'bar-keyboard'].filter(i => { const r = document.getElementById(i).getBoundingClientRect(); return r.left < k.right && r.right > k.left && r.top < k.bottom && r.bottom > k.top; }); });
  check('it covers none of the driving buttons', !hit.length, hit.join(' '));
  await g.key('h', 700); await g.key('l'); await g.shot('race_keyboard');
  check('still held after the horn and the lights', await held());
  await g.key('Esc');
  await g.until(f => f.mode === 1, 10, 'Esc opens the race menu'); await sleep(700); await g.shot('race_menu');
  await g.lift(1); await g.lift(2);
  await g.key('Esc');
  await g.until(f => f.mode === 2, 10, 'Esc goes back to the race');
  await g.button('bar-keyboard'); await g.button('bar-full');
  check('full screen off, the keyboard closed', !await g.shown('#softkb') && await g.page.evaluate(() => !document.fullscreenElement));
  await sleep(1000);
  const packets = [...gameLog.matchAll(/\[pad\] packet (\S+) (\S+) (\S+) (\S+)/g)].map(m => m.slice(1).map(v => parseInt(v, 16))), gas = packets.map(p => p[2] !== 0), a = gas.indexOf(true), b = gas.lastIndexOf(true);
  check('the game read the gas all the time', a >= 0 && !gas.slice(a, b).includes(false), `${b - a + 1} of ${packets.length} packets, throttle ${packets[a]?.[2]}`);
  await g.ctx.close();
}

async function pc() {
  const g = await open('pc', '');
  await g.until(f => command(f, 'CREATEPLAYERENTER'), 90, 'the profile page');
  await g.page.mouse.move(500, 400); await g.page.mouse.move(600, 420);
  check('a PC with a mouse: no buttons, no keyboard', !await g.shown('#touchbar') && !await g.shown('#softkb'));
  await g.tap(20, 400);
  check('a finger on its screen brings the buttons', await g.shown('#touchbar'));
  await sleep(1200); await g.page.mouse.move(640, 430); await g.page.mouse.move(650, 440);
  check('the mouse takes them away', !await g.shown('#touchbar'));
  await g.ctx.close();
}

for (const part of PARTS) {
  console.log('--- ' + part);
  try { await ({ profile, race, pc })[part](); } catch (e) { check(part, false, e.message.split('\n')[0]); }
  await sleep(500);
}
if (/TRAP/.test(gameLog)) check('no trap', false);
console.log(failed ? `FAIL: ${failed}` : 'PASS');
await browser.close(); srv.kill();
process.exit(failed ? 1 : 0);
