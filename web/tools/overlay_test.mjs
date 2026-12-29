// ON3: the online overlay with real game pages in headless Chrome (docs/tasks/ON3-online-overlay.md).
//   node web/tools/overlay_test.mjs --case first|meet|own|line [--port 8170] [--wasm out/web_hp] [--mod out/mod_on3] [--log out/overlay_<case>.log] [--shots out/ov]
// first: one page, the first question, "No", nothing after a reload.  meet: two pages, one ticks "Join when possible", the other is asked, the server makes
// the room, both get into it, READY, the race runs.  cars, carsbox, carscop: the rule for the room's cars (CARRULE).  own: one makes a private room, the other needs its letters.  line: one is in a race and is told there.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';
import { readEvents } from '../online/stats.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const CASE = arg('case', 'first'), PORT = +arg('port', 8170), SHOTS = arg('shots', '');
const file = fs.createWriteStream(path.resolve(ROOT, arg('log', `out/overlay_${CASE}.log`)));
const LOGS = path.resolve(ROOT, 'out/online_' + [CASE, arg('do', ''), arg('size', '')].filter(Boolean).join('_'));      // the online server's, with what is counted (web/online/stats.mjs)
const counted = () => { try { return readEvents(LOGS, t0); } catch { return []; } };
const t0 = Date.now(), secs = () => ((Date.now() - t0) / 1000).toFixed(1);
const lines = [];
const say = s => { console.log(`[${secs()}] ${s}`); file.write(`[${secs()}] ## ${s}\n`); };
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web_hp')),
  '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3')), '--addons', arg('addons', 'M:/Games/nfs5-web/out/addon_cars'), '--logs', LOGS], { stdio: ['ignore', 'pipe', 'pipe'] });
let buf = '';
const feed = d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i).trimEnd(); buf = buf.slice(i + 1); lines.push(l); file.write(`[${secs()}] ${l}\n`);
  if (/pageerror|TRAP|MESSAGEBOX|page error/.test(l)) console.log(`[${secs()}] !! ${l.slice(0, 300)}`); } };
srv.stdout.on('data', feed); srv.stderr.on('data', feed);
const sleep = ms => new Promise(r => setTimeout(r, ms));
/** the first line from `from` on that matches */
async function line(re, s, from = 0) {
  for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(100)) { const i = lines.findIndex((l, k) => k >= from && re.test(l)); if (i >= 0) return lines[i]; }
  throw new Error(`no line ${re} in ${s} s`);
}
const mark = () => lines.length;
await sleep(800);
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const pages = [];
const SEED = ['8NetHost.sav', 'NetHost1.hud', 'NetHost2.hud', 'player.lst'].join(',');
async function open(tag, env = '', kept = null, seed = SEED) {
  const ctx = await browser.newContext({ viewport: { width: 1280, height: 960 } }), page = await ctx.newPage();
  page.on('websocket', ws => ws.on('framereceived', f => { if (p.onText && typeof f.payload !== 'string') p.onText(f.payload.toString('latin1')); }));
  if (tag === 'A' && arg('do', '') === 'wasd') await page.addInitScript(() => { localStorage.setItem('nfs5.controls', JSON.stringify({ v: 1, preset: 'wasd', keyboard: { gas: ['KeyW', 'ArrowUp'], brake: ['KeyS'], left: ['KeyA'], right: ['KeyD'], g1: ['Digit1'], g2: ['Digit2'], pause: ['Escape'] } })); });
  if (kept) await page.addInitScript(k => { if (!localStorage.getItem('nfs5.online')) localStorage.setItem('nfs5.online', JSON.stringify(k)); }, kept);
  page.on('pageerror', e => feed(`[${tag}] pageerror ${e.message}\n`));
  page.on('console', m => { if (m.type() === 'error') feed(`[${tag}] console ${m.text()}\n`); });
  const go = () => page.goto(`http://127.0.0.1:${PORT}/?log=1&online=1&tag=${tag}&env=${encodeURIComponent(['NFS5_ACCOUNT=' + tag, env].filter(Boolean).join(','))}&seed=${encodeURIComponent(seed)}`);
  const p = { tag, page, ctx, go,
    widgets: () => page.evaluate(() => globalThis.nfs5TextFields?.(true) ?? []),
    at: async (x, y) => { p.busy = true; const b = await page.locator('canvas').boundingBox(); await page.mouse.move(b.x + x / 640 * b.width - 3, b.y + y / 480 * b.height); await page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay: 250 }); await sleep(250); p.busy = false; },
    /** the button with this command */
    press: async (cmd, s = 10) => {
      for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(300)) {
        const w = (await p.widgets()).find(x => x.cmd === cmd);
        if (w) { await p.at(w.x + w.w / 2, w.y + w.h / 2); return; }
      }
      throw new Error(`${tag}: no button ${cmd}`);
    },
    shot: async name => { if (SHOTS) await page.screenshot({ path: path.resolve(ROOT, `${SHOTS}_${name}.png`) }); },
    dump: async why => { const w = await p.widgets(); file.write(`[${secs()}] ## ${tag} ${why}: ${JSON.stringify(w.map(x => [x.cmd || (x.vt >>> 0).toString(16), x.x, x.y, x.w, x.h]))}\n`); return w; },
    /** a button of the game's own window by its string: 30141 yes, 30142 no (runtime/pu_online.c) */
    answer: async (id, s = 10) => {
      for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(200)) {
        const at = await page.evaluate(id => {
          const m = new DataView(globalThis.game.memory.buffer), u = a => m.getUint32(a, true), l = u(0x69A05C);
          for (let e = u(l); e < u(l + 4); e += 4) { const d = u(e); if (!d || !m.getUint8(d + 0xd8) || u(d + 0xdc) !== 255) continue;
            const ch = u(d + 0xd4); for (let c = u(ch); c < u(ch + 4); c += 4) { const b = u(c); if (u(b) === 0x5ba108 && u(b + 0xf0) === id)
              return [m.getInt32(b + 0xdc, true) + m.getInt32(b + 0xd4, true) + m.getFloat32(b + 0xe4, true) / 2, m.getInt32(b + 0xe0, true) + m.getInt32(b + 0xd8, true) + m.getFloat32(b + 0xe8, true) / 2]; } }
          return null; }, id).catch(() => null);
        if (at) { await p.at(at[0], at[1]); return; }
      }
      throw new Error(`${tag}: no window with the button ${id}`);
    },
    /** a button of the message in the overlay: Join, Not now, Cancel */
    msg: async t => { p.busy = true; await page.locator('#overlay .o button', { hasText: t }).click({ timeout: 4000 }); p.busy = false; },
    cmd: text => page.evaluate(t => globalThis.overlay.send(t), text),
    state: () => page.evaluate(() => globalThis.overlay.state()) };
  await go(); pages.push(p);
  return p;
}
const menu = async (p, from = 0) => {
  await line(new RegExp(`^\\[${p.tag}\\].*at other selectname`), 60, from);
  await sleep(700); await p.dump('start');
  await p.at(340, 226); await sleep(400);                 // the first profile of the list
  await p.press(arg('enter', 'SETNAMETHENBACK'));
  await line(new RegExp(`^\\[${p.tag}\\].*at menu gamesetup`), 12, from);
};
let bad = '';
try {
  if (CASE === 'first') {
    const a = await open('A');
    await menu(a); say('main menu');
    await line(/^\[A\].*\[overlay\] window \d+: This game has/, 10); say('the first question is up');
    await sleep(800); await a.dump('question'); await a.shot('question');
    await a.answer(30142); await line(/not interested/, 6); say('"No": he is told once');
    await sleep(1500); await a.shot('bye');
    if (await a.page.locator('#overlay').isVisible()) throw new Error('the overlay is there after No');
    await a.page.keyboard.press('Enter', { delay: 150 });
    const from = mark(); await a.go(); await menu(a, from); await sleep(3000);
    if (lines.slice(from).some(l => /overlay\] window/.test(l))) throw new Error('asked again after a reload');
    say('not asked again after a reload');
  }
  if (CASE === 'meet') {
    const a = await open('A'); await sleep(3000); const b = await open('B');
    await Promise.all([a, b].map(async p => { await menu(p); await line(new RegExp(`^\\[${p.tag}\\].*window \\d+: This game has`), 10); await sleep(700); await p.answer(30141); await line(new RegExp(`^\\[${p.tag}\\].*overlay\\] yes`), 6); }));
    say('both said yes'); await sleep(800);
    await a.page.locator('#overlay').hover(); await sleep(300); await a.shot('overlay');
    const m = mark(); await a.page.locator('#overlay .join').click(); say('A: join when possible');
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    try {
      await line(/^\[B\].*offer \d+: ask/, 8, m); say('B is asked'); await sleep(900); await b.shot('ask'); if (await b.page.evaluate(() => new DataView(globalThis.game.memory.buffer).getUint32(0x69A05C, true) && globalThis.overlay.state().where) !== 'menu') throw new Error('a window is up'); await b.msg('Join');
      await line(/^\[B\].*went ok/, 30, m); say('B has made the room');
      await line(/^\[A\].*offer \d+: found/, 8, m); await sleep(1500); await a.shot('found');
      if (!/Joining in [2-6]\.\.\./.test(await a.page.locator('#overlay .o span').innerText())) throw new Error('no countdown in the message');
      await line(/^\[A\].*offer \d+ \(found\): yes/, 12, m); say('A goes in by the countdown');
      await line(/^\[A\].*went ok/, 30, m); say('A is in the room');
      await line(/starts the race. Choose a car/, 8, m); await sleep(800); await b.shot('room');
      await a.press('READY'); say('A is ready');
      await line(/Everybody is ready/, 8, m); await sleep(500); await b.at(355, 468); await line(/race start/, 8, m); say('B has pressed START RACE');
      await line(/^\[A\].*at net/, 40, m); await line(/^\[B\].*at net/, 40, m); say('both race');
    } finally { clearInterval(wake); }
  }
  if (CASE === 'own') {
    const yes = { yes: true, join: false, races: true };
    const a = await open('A', '', yes); let code = '', codes = 0;
    await sleep(3000); const b = await open('B', '', yes);
    await Promise.all([menu(a), menu(b)]); say('both in the main menu');
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    try {
      const m = mark(); a.onText = t => { const c = /Code: ([A-Z]{2})/.exec(t); if (c) { code = c[1]; codes++; } };
      await a.cmd('go 0'); await line(/^\[A\].*went ok/, 30, m); await line(/told in 10 seconds/, 6, m); say('A: "will be told in 10 seconds"');
      await line(/^\[B\].*offer \d+: ask/, 14, m); say('B is asked after that'); await sleep(900); await b.msg('Not now');
      await line(/^\[B\].*offer \d+ \(ask\): no/, 6, m); say('B: not now');
      await a.at(140, 98); await line(/^\[A\].*at sub settingsmp/i, 10, m); await sleep(1200); await a.at(407, 56); await line(/game #\d+ is private/, 8, m); say('A: private lobby');
      await sleep(500); if (!code) throw new Error('no code in the chat');
      const back = mark(); await a.at(60, 467); await line(/^\[A\].*at room creategame/, 8, back); await sleep(2500); if (codes < 2) throw new Error('the code is not said again after the settings'); await a.shot('private_chat');
      await b.at(152 + 30, 80); await line(/^\[B\].*at lobby/, 30, m); await sleep(2500); await b.dump('lobby'); await b.shot('lobby');
      await b.at(+arg('row', '250:170').split(':')[0], +arg('row', '250:170').split(':')[1]); await sleep(500);
      const j = (await b.widgets()).find(x => x.cmd === 'JOIN'); if (j) await b.at(j.x + j.w / 2, j.y + j.h / 2);
      await line(/^\[B\].*overlay\] private \d+/, 8, m); await sleep(500); await b.shot('code'); say('B is asked for the letters');
      const bad = code === 'AB' ? 'BA' : 'AB'; for (const l of bad) await b.page.keyboard.press('Key' + l, { delay: 60 });
      await line(/does not know the code/, 5, m); await sleep(500);
      if (!/not the code/.test(await b.page.locator('#ov-code p').innerText())) throw new Error('no word about a wrong code');
      for (const l of code) await b.page.keyboard.press('Key' + l, { delay: 60 });
      await line(/ knows the code/, 5, m); await line(/^\[B\].*went ok/, 15, m); say('B is in with the right letters');
    } finally { clearInterval(wake); }
  }
  // CARRULE: the creator's rule for the cars; the other one's list, the car he gets, READY, the race, his own car after the room
  if (CASE === 'cars') {
    const yes = { yes: true, join: false, races: false }, env = 'NETTEST_QUITNET=1';
    const a = await open('A', env, yes); await sleep(3000); const b = await open('B', env, yes);
    await Promise.all([menu(a), menu(b)]); say('both in the main menu');
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 30, 700).catch(() => {}); }, 2000);
    const car = p => p.page.evaluate(() => { const u = new Uint32Array(globalThis.game.memory.buffer), s = u[(u[0x628C70 >> 2] + 0xDC) >> 2]; return [s, u[(0x6C3000 + 0x574 + s * 0x580) >> 2], u[(0x6C3000 + 0x578 + s * 0x580) >> 2]]; });
    const need = (ok, what) => { if (!ok) throw new Error(what); };
    const rule = async (n, re) => { const m = mark(); await a.cmd('rule ' + n); const l = await line(new RegExp(`^\\[B\\].*\\[cars\\] rule ${n}: `), 8, m); await sleep(700); const [, id, ready] = await car(b);
      say(`rule ${n}: ${l.slice(l.indexOf('[cars]') + 7)}; car ${id}, ready ${ready}`); need(!re || re.test(l), `rule ${n}: ${l}`); return [id, ready]; };
    try {
      let m = mark(); await a.cmd('go 0'); await line(/^\[A\].*went ok/, 30, m); const id = /game #(\d+)/.exec(await line(/game #\d+/, 5, m))[1];
      await sleep(800); await a.cmd('car =213'); await sleep(800);
      m = mark(); await b.cmd('go ' + id); await line(/^\[B\].*went ok/, 30, m); await sleep(1000); await b.cmd('car =82'); await sleep(1200); say(`B has car ${(await car(b))[1]}`);
      await a.shot('any'); let r = await rule(4, /: 6 cars/); need([152, 157, 166, 213, 215, 216].includes(r[0]), 'car ' + r[0]); await sleep(1500); await a.shot('similar_a'); await b.shot('similar_b');
      r = await rule(2, /: 1 cars/); need(r[0] === 213, 'car ' + r[0]); r = await rule(10, /: 2 cars/); r = await rule(5); need(r[0] === 82, 'the 356 is not back: ' + r[0]);
      await rule(3); await rule(1, /: 8\d cars/); await rule(6, /: 3 cars/); await b.press('READY'); await sleep(900); need((await car(b))[2], 'B is not ready');
      r = await rule(9, /: 3 cars/); need([213, 215, 216].includes(r[0]) && !r[1], `car ${r[0]}, ready ${r[1]}`); await sleep(1500); await b.shot('group_b'); await a.shot('group_a');
      await a.cmd('car #213'); await sleep(900); need((await car(a))[1] === 213, 'the tuned 959 is in a list without tuning'); await rule(3); await a.cmd('car #213'); await line(/the creator's .*959 .* tuned/, 5); await sleep(1200);
      m = mark(); await a.cmd('rule 2'); await line(/^\[A\].*no row "same car"/, 5, m); say('tuned: ' + lines.filter(l => /^\[B\].*server: cars/.test(l)).at(-1).slice(12)); await a.shot('tuned_a'); await rule(9, /: 3 cars/);
      await b.press('READY'); await sleep(1200); m = mark(); await a.at(355, 468); await line(/race start/, 8, m); await line(/^\[A\].*at net/, 40, m); await line(/^\[B\].*at net/, 40, m); await sleep(1000);
      say('the race runs'); for (const l of lines.slice(m).filter(l => /slot \d.*car|racers:/.test(l)).slice(0, 10)) say(l.slice(0, 160));
      m = mark(); await b.cmd('quit'); await line(/^\[B\].*at room joingame/, 45, m); await sleep(1500); say('B is back in the room: ' + lines.slice(m).filter(l => /^\[B\].*\[cars\] rule/.test(l)).join(' | ').slice(12) + ` car ${(await car(b))[1]}`);
      await b.shot('after_b'); m = mark(); await b.at(60, 467); await line(/^\[B\].*\[cars\] rule 0: /, 10, m); await sleep(1200);
      const l = lines.slice(m).filter(l => /^\[B\].*\[(cars|lastcar)\]/.test(l)).at(-1); say(l.slice(0, 200)); need(/356 1500 Super Cabriolet/.test(l), 'the 356 is not back after the room');
    } finally { clearInterval(wake); }
  }
  // the box itself with the mouse, and the rule after the creator's race
  if (CASE === 'carsbox') {
    const a = await open('A', 'NETTEST_QUITNET=1', { yes: true, join: false, races: false }); await menu(a);
    const wake = setInterval(() => { if (!a.busy) void a.page.mouse.move(600 + Math.random() * 30, 700).catch(() => {}); }, 2000);
    try {
      let m = mark(); await a.cmd('go 0'); await line(/^\[A\].*went ok/, 30, m); await sleep(1000);
      a.busy = true; m = mark(); await a.at(152, 140); a.busy = true; await sleep(900); await a.shot('list'); await a.at(80, +arg('row', '250')); await line(/^\[A\].*-> cars rule/, 5, m); a.busy = false; await sleep(1800); await a.shot('picked');
      const sent = lines.filter(l => /-> cars rule/.test(l)).at(-1); say(sent.slice(sent.indexOf('cars rule')));
      m = mark(); await a.at(355, 468); await line(/^\[A\].*at net/, 45, m); await sleep(1000); await a.cmd('quit'); await line(/^\[A\].*at room creategame/, 45, m); await sleep(3000); await a.shot('back');
      const l = lines.slice(m).filter(l => /-> cars rule|server: cars|\[cars\] rule/.test(l)); for (const x of l) say(x.slice(0, 200)); if (l.some(x => /rule=0/.test(x))) throw new Error('the rule is gone after the race');
    } finally { clearInterval(wake); }
  }
  // police cars under a rule: in a hot pursuit only
  if (CASE === 'carscop') {
    const a = await open('A', 'NETTEST_QUITNET=1', { yes: true, join: false, races: false }); await menu(a);
    const wake = setInterval(() => { if (!a.busy) void a.page.mouse.move(600 + Math.random() * 30, 700).catch(() => {}); }, 2000), mode = async y => { a.busy = true; await a.at(566, 98); a.busy = true; await sleep(900); await a.shot('modes'); await a.at(480, y); a.busy = false; };
    try {
      let m = mark(); await a.cmd('go 0'); await line(/^\[A\].*went ok/, 30, m); await sleep(1000);
      await sleep(5000);                                  // a room of the overlay's sets its own mode for so long (pu_online.c G_SET)
      m = mark(); await a.cmd('rule 8'); say((await line(/^\[A\].*\[cars\] rule 8: 2 cars/, 6, m)).slice(12)); await sleep(700);
      m = mark(); await mode(+arg('row', '142')); say((await line(/^\[A\].*\[cars\] rule 8: 8 cars/, 8, m)).slice(12)); await sleep(500);
      m = mark(); await a.cmd('car =219'); await line(/has car 219/, 5, m); await sleep(1500); await a.shot('cop'); if (lines.slice(m).some(l => /-> cars moved/.test(l))) throw new Error('the police car was taken away');
      m = mark(); await mode(114); say((await line(/^\[A\].*\[cars\] rule 8: 2 cars/, 8, m)).slice(12));
    } finally { clearInterval(wake); }
  }
  if (CASE === 'line') {                                             // --do wasd: his 1 is the first gear (CTRL1): the line has 9 and 0 then
    const wasd = arg('do', '') === 'wasd';
    const a = await open('A', '', { yes: true, join: false, races: true }); await sleep(3000); const b = await open('B', '', { yes: true, join: false, races: true });
    await Promise.all([menu(a), menu(b)]); const m = mark();
    await a.at(233, 56); await sleep(1500); await a.press('SETTYPEQUICKRACE'); await line(/^\[A\].*at menu quickrace/i, 10, m); await sleep(2500); await a.at(355, 468); await sleep(2500); await a.shot('quickrace');
    await line(/^\[A\].*at race/, 40, m); say('A races alone'); await sleep(4000);
    const wake = setInterval(() => { void a.page.keyboard.press('ArrowUp', { delay: 700 }).catch(() => {}); if (!b.busy) void b.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 1500);
    try {
      await b.page.locator('#overlay .join').click(); await line(/^\[A\].*offer \d+: line/, 8, m); await sleep(1000); await a.shot('line'); say('A sees the line');
      const caps = await a.page.evaluate(() => [...document.querySelectorAll('.ov-line kbd')].map(e => e.textContent).join(' ')); say(`its keys: ${caps}`); if (caps !== (wasd ? '9 0' : '1 2')) throw new Error('other keys than expected');
      if (wasd) { const from = lines.length; await a.page.keyboard.press('Digit1', { delay: 100 }); await a.page.keyboard.press('Digit2', { delay: 100 }); await sleep(1500); if (lines.slice(from).some(l => /\(line\): /.test(l)) || !(await a.page.locator('.ov-line').isVisible())) throw new Error('a gear key answered the line'); say('1 and 2 are gears, he races on'); }
      await a.page.keyboard.press(wasd ? 'Digit9' : 'Digit1', { delay: 100 }); await line(/^\[A\].*offer \d+ \(line\): yes/, 4, m);
      await line(/^\[A\].*leaves the race/, 4, m); say('A leaves the race');
      await line(/^\[A\].*went ok/, 45, m); say('A has made the room'); await line(/^\[B\].*offer \d+: found/, 8, m); say('B: race found');
    } finally { clearInterval(wake); }
  }
  if (CASE === 'quiet') {                                            // a second "Not now" is silence, an earlier tick waits for a button
    const a = await open('A', '', { yes: true, join: true, races: true }); await sleep(3000); const b = await open('B', '', { yes: true, join: false, races: true });
    await Promise.all([menu(a), menu(b)]); let hold = false;
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy && !hold) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    try {
      await line(/^\[B\].*offer \d+: ask/, 10); say('B is asked for A'); await sleep(400); await b.msg('Not now'); await line(/^\[B\].*\(ask\): no/, 6);
      let m = mark(); await b.press('SETTYPECAREERMODE'); await line(/^\[B\].*at menu tournament/, 10, m); await sleep(4000); if (lines.slice(m).some(l => /\[B\].*offer/.test(l))) throw new Error('asked again at once');
      m = mark(); await b.at(60, 467); await line(/^\[B\].*at menu gamesetup/, 12, m); say('B is back in the main menu');
      await sleep(600); await b.page.locator('#overlay .join').click(); await line(/^\[A\].*offer \d+: found/, 8, m); await line(/^\[B\].*offer \d+: found/, 6, m); await sleep(1200); await a.shot('cancel'); await a.msg('Cancel'); await line(/^\[A\].*\(found\): no/, 4, m); say('A cancels the countdown');
      await sleep(1500); if (await a.page.locator('#overlay .o').isVisible() || await b.page.locator('#overlay .o').isVisible()) throw new Error('the message is there after Cancel');
      hold = true; await sleep(3500);             // he has left the computer a few seconds before the message (7 s without a move = away)
      m = mark(); await a.page.locator('#overlay .join').click(); await sleep(400); await a.page.locator('#overlay .join').click(); await line(/^\[B\].*offer \d+: found/, 12, m); say('A ticks it again, both are told; B: the mouse stands still');
      await sleep(9000); const st = async () => ({ left: (await b.state()).offer?.left, text: await b.page.locator('#overlay .o span').innerText().catch(() => '') }), l1 = await st(); await sleep(2500); const l2 = await st();
      if (l1.left === undefined && lines.slice(m).some(l => /^\[B\].*\(found\): yes/.test(l))) throw new Error('B went in without a move for 7 seconds');
      if (l1.left !== l2.left || !/Are you here/.test(l2.text)) throw new Error(`the countdown goes on without him: ${JSON.stringify([l1, l2])}`);
      say(`B: the countdown stands at ${l2.left.toFixed(1)} s: "Are you here?"`); await b.shot('here'); hold = false;
      await line(/^\[B\].*\(found\): yes/, 14, m); say('B moved, the countdown went on and he goes in');
    } finally { clearInterval(wake); }
  }
  if (CASE === 'new') {                                              // a new player: the Demo mode question first, then ours
    const a = await open('A', '', null, ''); await line(/^\[A\].*at other selectname/, 60); await sleep(1000);
    if (!(await a.widgets()).some(x => x.cmd === 'CREATEPLAYERDONE')) { await a.press('CREATEPLAYERENTER'); await sleep(1500); }
    await a.page.keyboard.type('Bob', { delay: 150 }); await sleep(400); await a.press('CREATEPLAYERDONE');
    const m = mark(); await sleep(2500); if (lines.slice(m).some(l => /overlay\] window/.test(l))) throw new Error('our question over the Demo mode one');
    await a.answer(701, 15); say('Demo mode: no'); await line(/^\[A\].*window \d+: This game has/, 20, m); say('then the online question');
    await sleep(700); await a.answer(30141); await line(/^\[A\].*overlay\] yes/, 6, m); await sleep(700);
    if (!await a.page.locator('#overlay').isVisible()) throw new Error('no overlay after Yes');
    if ((await a.state()).profile !== 'Bob') throw new Error('the name is ' + (await a.state()).profile); say('the overlay is there, the name is right');
  }
  if (CASE === 'back') {                                            // both leave the race by its menu: the list of the room has every car again
    const yes = { yes: true, join: false, races: true }, pick = arg('pick', '');
    const a = await open('A', 'NETTEST_QUITNET=1', yes); await sleep(3000); const b = await open('B', 'NETTEST_QUITNET=1', yes); await Promise.all([menu(a), menu(b)]);
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    const cars = p => p.page.evaluate(() => { const m = globalThis.game.memory.buffer, u = new Uint32Array(m), b = new Uint8Array(m), I = 0x6C3000;
      const str = a => { let s = ''; for (let i = 0; i < 48 && b[a + i]; i++) s += String.fromCharCode(b[a + i]); return s; };
      return [0, 1, 2, 3, 4, 5, 6, 7].map(i => { const o = I + i * 0x580; return [str(o + 0x534), u[(o + 0x574) >> 2], (u[(o + 0x10) >> 2] >>> 0).toString(16), u[(o + 0x578) >> 2]]; }); });
    const show = async why => { for (const p of [a, b]) { const c = await cars(p); say(`${p.tag} ${why}: ${JSON.stringify(c.slice(0, 3))}`); file.write(JSON.stringify(c) + '\n'); } };
    try {
      let m = mark(); await a.cmd('go 0'); await line(/^\[A\].*went ok/, 30, m); await sleep(500);
      if (pick) { for (const xy of pick.split(',')) { await a.at(...xy.split(':').map(Number)); await sleep(1200); } await a.shot('back_pick'); }
      const id = /game created by A: #(\d+)/.exec(await line(/game created by A/, 5, m))[1];
      await b.cmd('go ' + id); await line(/^\[B\].*went ok/, 30, m); await sleep(2500); await show('before the race');
      await b.press('READY'); await sleep(1500); await a.at(355, 468);
      await Promise.all([line(/^\[A\].*at net/, 50, m), line(/^\[B\].*at net/, 50, m)]); say('both race'); await sleep(+arg('race', 6) * 1000);
      m = mark(); await b.cmd('quit'); await sleep(3000); await a.cmd('quit');
      await line(/ B is back in the menu/, 25, m); await line(/ A is back in the menu/, 25, m); await sleep(3500); await show('after the race'); await a.shot('back_a'); await b.shot('back_b');
      for (const p of [a, b]) { const c = await cars(p); if (c.some(x => !x[0])) bad = `${p.tag}: no car name in slot ${c.findIndex(x => !x[0])}`; }
    } finally { clearInterval(wake); }
  }
  if (CASE === 'garage') {                                          // GAR1: B is READY and goes to another page of the room (settings; the garage is the same to the game): no start without him, he stays where he is, then the race runs
    const yes = { yes: true, join: false, races: true };
    const a = await open('A', 'NETTEST_QUITNET=1', yes); await sleep(2500); const b = await open('B', 'NETTEST_QUITNET=1', { ...yes, join: true }); const m0 = mark(); await Promise.all([menu(a), menu(b)]);
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    try {
      await line(/^\[A\].*offer \d+: ask/, 20, m0); await a.msg('Join'); await line(/^\[A\].*went ok/, 30, m0); await line(/^\[B\].*went ok/, 40, m0); say('both in a room of the server\'s'); await sleep(1500);
      await b.press('READY'); await sleep(1200); let m = mark(); await b.at(100, 100); await line(/^\[B\].*at sub/, 6, m); say('B is in ' + (await b.state()).screen);
      m = mark(); await sleep(500); await a.at(355, 468); await sleep(+arg('stay', 8) * 1000);
      const at = (await b.state()).screen, started = lines.slice(m).some(l => /race start/.test(l)); say(`A pressed START RACE: ${started ? 'a start' : 'no start'}, B is in ${at}`);
      if (started || !/settingsmp/i.test(at)) throw new Error('started without B, or B was moved');
      m = mark(); await b.page.keyboard.press('Escape', { delay: 150 }); await line(/^\[B\].*at room joingame/, 8, m); await sleep(1000);
      const ready = () => b.page.evaluate(() => { const u = new Uint32Array(globalThis.game.memory.buffer); return u[(0x6C3000 + 0x580 + 0x578) >> 2]; });
      say('back in the room, READY is ' + await ready()); if (!await ready()) { await b.press('READY'); await sleep(1200); }
      m = mark(); const t = Date.now(); await a.at(355, 468); await line(/race start/, 8, m); await line(/race running/, 40, m); say(`the race runs after ${((Date.now() - t) / 1000).toFixed(1)} s`);
    } finally { clearInterval(wake); }
  }
  if (CASE === 'twice') {                                           // the server's room races again: --finish (the autopilot to the flag, else both quit), --third <s> (a player comes in that long after the creator left the race), --hide <s> [--show <s>] (the creator is in another tab from that long after the race's end on, and back again)
    const yes = { yes: true, join: false, races: true }, third = +arg('third', -1), finish = process.argv.includes('--finish');
    const a = await open('A', 'NETTEST_QUITNET=1', yes); await sleep(2500); const b = await open('B', 'NETTEST_QUITNET=1', { ...yes, join: true }); await sleep(2500);
    const c = third >= 0 ? await open('C', 'NETTEST_QUITNET=1', yes) : null, all = [a, b, c].filter(Boolean);
    const wake = setInterval(() => { for (const p of all) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    const drive = finish ? setInterval(() => { for (const p of [a, b]) void p.page.evaluate(() => { const m = globalThis.game.memory.buffer, u = new Uint32Array(m), own = u[0x65741C >> 2]; if (own < 16) u[(0x6C3000 + 0x144 + own * 0x580) >> 2] = 1; }).catch(() => {}); }, 1000) : 0;
    try {
      let m = mark(); await Promise.all(all.map(p => menu(p)));
      await line(/^\[A\].*offer \d+: ask|^\[C\].*offer \d+: ask/, 20, m); const asked = lines.slice(m).some(l => /^\[C\].*offer \d+: ask/.test(l)); say('asked: A' + (asked ? ' and C' : '')); await a.msg('Join');
      await line(/^\[A\].*went ok/, 30, m); await line(/^\[B\].*went ok/, 40, m); say('both in the room'); await sleep(1500); await b.press('READY');
      await line(/Everybody is ready/, 12, m); await sleep(500); await a.at(355, 468); await line(/race start/, 8, m); await Promise.all([line(/^\[A\].*at net/, 60, m), line(/^\[B\].*at net/, 60, m)]); say('race 1'); if (c) { await c.cmd('go 99999'); await line(/^\[C\].*went gone/, 40, m); say('C waits in the list of games'); } await sleep(+arg('race', 6) * 1000);
      m = mark(); const hide = +arg('hide', -1), show = +arg('show', -1);
      const tab = h => a.page.evaluate(h => { const g = globalThis; g.__raf ??= g.requestAnimationFrame; g.__held ??= []; g.requestAnimationFrame = h ? f => { g.__held.push(f); return 0; } : g.__raf; if (!h) for (const f of g.__held.splice(0)) g.__raf(f);
        Object.defineProperty(document, 'hidden', { configurable: true, get: () => h }); Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => h ? 'hidden' : 'visible' }); document.dispatchEvent(new Event('visibilitychange')); }, h);
      if (hide >= 0) void line(/ A returning to frontend/, 450, m).then(async () => { await sleep(hide * 1000); await tab(true); say('A goes to another tab'); if (show >= 0) { await sleep(show * 1000); await tab(false); say('A is back in his tab'); } }).catch(e => say(e.message));
      if (finish) { await line(/ B returning to frontend/, 420, m); await line(/ A returning to frontend/, 120, m); }
      else { await b.cmd('quit'); await sleep(3000); await a.cmd('quit'); await line(/ A returning to frontend/, 25, m); }
      say('A has left the race'); const left = Date.now();
      if (c) { await sleep(third * 1000); await c.cmd('go ' + /game #(\d+)/.exec(lines.filter(l => /is the server's/.test(l)).pop())[1]); }
      await line(/ A is back in the menu/, 100, m); const took = (Date.now() - left) / 1000; say(`A is back after ${took.toFixed(1)} s`); await a.shot('twice_a'); await a.dump('back');
      if (c) await line(/^\[C\].*went ok/, 30, m);
      await sleep(3000); m = mark(); for (const p of all.slice(1)) await p.press('READY').catch(e => say(e.message));
      await line(/Everybody is ready/, 40, m); await sleep(500); await a.at(355, 468); await line(/race start/, 10, m); say('race 2');
      if (took > 19) bad = `the creator's page did not open: ${took.toFixed(1)} s`;
    } finally { clearInterval(wake); clearInterval(drive); await a.shot('twice_end'); }
  }
  if (CASE === 'phone') {                                            // --size 393x700|844x390 --do no|ask|line: a touch screen has a button, large windows, the line at the top
    const [w, h] = arg('size', '393x700').split('x').map(Number), act = arg('do', 'ask'), name = (w > h ? 'side_' : 'upright_');
    const ctx = await browser.newContext({ viewport: { width: w, height: h }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 }), p = await ctx.newPage();
    if (act === 'line') await p.addInitScript(() => localStorage.setItem('nfs5.online', JSON.stringify({ yes: true, join: false, races: true })));
    p.on('pageerror', e => feed(`[P] pageerror ${e.message}\n`)); p.on('console', m => { if (m.type() === 'error') feed(`[P] console ${m.text()}\n`); });
    await p.goto(`http://127.0.0.1:${PORT}/?log=1&online=1&tag=P&env=NFS5_ACCOUNT%3DP&seed=${encodeURIComponent(SEED)}`);
    const shot = n => p.screenshot({ path: path.resolve(ROOT, `${SHOTS}_${name}${n}.png`) });
    const tap = async (x, y) => { const b = await p.locator('canvas').boundingBox(); await p.touchscreen.tap(b.x + x / 640 * b.width, b.y + y / 480 * b.height); };
    const seen = q => p.locator(q).isVisible(), need = (ok, what) => { if (!ok) throw new Error(what); };
    /** a finger must hit it, and it must be on the screen and lie over nothing that a finger holds */
    const large = async (q, min = 40) => { const r = await p.locator(q).boundingBox(); need(r && r.height >= min && r.x >= 0 && r.y >= 0 && r.x + r.width <= w && r.y + r.height <= h, `${q} is ${JSON.stringify(r)}`); return r; };
    await line(/^\[P\].*at other selectname/, 60); await sleep(500); const b = act === 'no' ? null : await open('B', '', { yes: true, join: false, races: true });
    await tap(340, 226); await sleep(600); await tap(320, 401); await line(/^\[P\].*at menu gamesetup/, 15); if (b) await menu(b);
    let m = mark();
    if (act !== 'line') {
      await line(/^\[P\].*window of the page: This game has/, 10); await large('#ov-ask button >> nth=0'); await large('#ov-ask button >> nth=1'); await sleep(300); await shot('first'); say('the first question, large');
      need(!await seen('#bar-online'), 'the button is there before he said yes');
      await p.locator('#ov-ask button').nth(act === 'no' ? 1 : 0).tap(); await sleep(500);
    }
    if (act === 'no') {
      need(/turn the online overlay on again/.test(await p.locator('#ov-ask p').innerText()), 'he is not told'); await shot('bye'); await p.locator('#ov-ask button').first().tap(); await sleep(300);
      need(!await seen('#ov-ask') && !await seen('#bar-online') && !await seen('#overlay'), 'something is left after No'); say('No: told once, nothing left');
    } else {
      need(await seen('#bar-online') && !await seen('#overlay'), 'the button and no panel'); await shot('menu');
      await p.locator('#bar-online').tap(); await sleep(300); need(await seen('#overlay'), 'no panel after a tap'); await large('#overlay .join'); await large('#overlay .m button >> nth=1'); await shot('panel');
      await p.locator('#overlay .join').tap(); await sleep(300); need(await p.locator('#bar-online.gold').count() === 1, 'the button is not yellow'); await shot('ticked'); await p.locator('#overlay .join').tap();
      m = mark(); await tap(100, 443); await sleep(700); need(!await seen('#overlay'), 'a tap beside it leaves the panel open'); need(!lines.slice(m).some(l => /^\[P\].*overlay\] at /.test(l)), 'the tap beside it reached the menu'); say('button, panel, checkbox, a tap beside it closes it');
    }
    if (act === 'ask') {
      m = mark(); await p.evaluate(() => globalThis.lan.heard('{"t":"n","game":9,"ready":2,"open":3}')); need(await p.locator('#bar-online').innerText() === '5', 'the number is not ready + open');
      await tap(320, 300); await b.page.locator('#overlay .join').click(); await line(/^\[P\].*offer \d+: ask/, 10, m); need(await p.locator('#bar-online').innerText() === '1', 'the number with one who is ready'); await sleep(500); await large('.ov-line button >> nth=0'); await large('.ov-line button >> nth=1'); await shot('ask'); need(!await seen('#ov-ask') && !await seen('#ov-back'), 'a window instead of the line'); await p.locator('#bar-online').tap(); await sleep(400); await shot('ask_panel'); await p.locator('#bar-online').tap(); await sleep(300);
      const wake = setInterval(() => { if (!b.busy) void b.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
      try { await p.locator('.ov-line button').first().tap(); await line(/^\[P\].*went ok/, 30, m); say('Join: he is in the room'); await line(/^\[P\].*at room/, 10, m); await sleep(500); await shot('room'); need(!await seen('#bar-online'), 'the button is there in a room'); } finally { clearInterval(wake); }
    }
    if (act === 'line') {
      await tap(233, 56); await sleep(1500); const q = (await p.evaluate(() => globalThis.nfs5TextFields?.(true) ?? [])).find(x => x.cmd === 'SETTYPEQUICKRACE');
      await tap(q.x + q.w / 2, q.y + q.h / 2); await line(/^\[P\].*at menu quickrace/i, 10, m); await sleep(2500); await tap(355, 468); await line(/^\[P\].*at race/, 45, m); say('he races'); await sleep(2500);
      const cdp = await ctx.newCDPSession(p), at = async l => { const r = await p.locator(l).boundingBox(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; }, gas = { ...await at('#gas'), id: 1 };
      await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [gas] });
      const hold = setInterval(() => { gas.y += gas.y % 2 ? 1 : -1; void cdp.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [gas] }).catch(() => {}); if (!b.busy) void b.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 1000);
      try {
        await sleep(1200); await b.page.locator('#overlay .join').click(); await line(/^\[P\].*offer \d+: line/, 8, m); await sleep(400); await shot('line');
        const l = await large('.ov-line', 40); for (const c of ['#gas', '#brake', '#hand', '#up', '#downg', '#steer .hint', '#pause', '#reset', '#look', '#cam', '#bar-full']) { const r = await p.locator(c).boundingBox(); if (r) need(r.x >= l.x + l.width || r.x + r.width <= l.x || r.y >= l.y + l.height || r.y + r.height <= l.y, `the line lies over ${c}: ${JSON.stringify([l, r])}`); }
        await large('.ov-line button >> nth=0', 40); clearInterval(hold);
        const j = { ...await at('.ov-line button >> nth=0'), id: 2 }; await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [gas, j] }); await sleep(120); await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [j] });
        await line(/^\[P\].*\(line\): yes/, 4, m); say('Join now with the gas held'); await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
        await line(/^\[P\].*went ok/, 45, m); say('he has made the room');
      } finally { clearInterval(hold); }
    }
  }
  if (CASE === 'small') {                                            // made as small as the phone's button: kept over a start, the message beside it, full size again
    const yes = { yes: true, join: false, races: true }, a = await open('A', '', yes); await sleep(3000); const b = await open('B', '', yes); await Promise.all([menu(a), menu(b)]);
    const see = s => a.page.locator('#overlay ' + s).isVisible(), need = (ok, why) => { if (!ok) throw new Error(why); }, mini = a.page.locator('#overlay .mini'), n = () => mini.innerText();
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    const click = async s => { a.busy = true; await a.page.locator('#overlay ' + s).click({ timeout: 4000 }); await sleep(450); a.busy = false; };
    try {
      await sleep(600); need(await see('.join') && !await see('.mini'), 'it does not start in full size'); await a.shot('small_full');
      await click('.less'); need(await see('.mini') && !await see('.join') && !await see('.m'), 'it is not small'); const r = await mini.boundingBox(); say(`small: ${Math.round(r.width)} x ${Math.round(r.height)}, "${await n()}"`); need(r.width < 90 && r.height < 45, 'too large'); await a.shot('small');
      need(await a.page.evaluate(() => { const e = document.querySelector('#overlay .mini').getBoundingClientRect(); return document.elementFromPoint(e.left - 12, e.top + 8)?.tagName; }) === 'CANVAS', 'something of the overlay lies beside the button');
      let m = mark(); await a.go(); await menu(a, m); await sleep(800); need(await see('.mini') && !await see('.join'), 'not small after a new start'); say('small after a new start');
      m = mark(); await b.page.locator('#overlay .join').click(); await line(/^\[A\].*offer \d+: ask/, 12, m); await sleep(500); need(await see('.o') && await see('.mini') && !await see('.join'), 'no message beside the button'); need(await n() === '1', 'the number: ' + await n()); await a.shot('small_ask'); say('the message is beside it');
      a.busy = true; await a.msg('Not now'); await sleep(400); need(!await see('.o') && await see('.mini'), 'not small after the answer');
      await click('.mini'); need(await see('.join') && !await see('.mini'), 'not full size'); say('full size again'); m = mark(); await click('.join'); await click('.less'); need(await mini.evaluate(e => e.classList.contains('gold')), 'not yellow with "Join when possible"');
      await line(/^\[A\].*offer \d+: found/, 12, m); await sleep(700); need(/Joining in/.test(await a.page.locator('#overlay .o span').innerText()) && await see('.mini'), 'no countdown beside the button'); await a.shot('small_found'); await a.msg('Cancel'); await line(/^\[A\].*\(found\): no/, 4, m); say('the countdown is beside it, Cancel works');
    } finally { clearInterval(wake); }
  }
  if (CASE === 'leave') {                                            // "Not interested" from the panel: told once, no panel, the menus work.  --size: a phone
    const [w, h] = arg('size', '0x0').split('x').map(Number), phone = w > 0;
    const ctx = await browser.newContext(phone ? { viewport: { width: w, height: h }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 } : { viewport: { width: 1280, height: 960 } }), p = await ctx.newPage();
    await p.addInitScript(() => { if (!localStorage.getItem('nfs5.online')) localStorage.setItem('nfs5.online', JSON.stringify({ yes: true, join: false, races: true })); });
    p.on('pageerror', e => feed(`[P] pageerror ${e.message}\n`));
    await p.goto(`http://127.0.0.1:${PORT}/?log=1&online=1&tag=P&env=NFS5_ACCOUNT%3DP&seed=${encodeURIComponent(SEED)}`);
    const click = async (x, y) => { const b = await p.locator('canvas').boundingBox(), X = b.x + x / 640 * b.width, Y = b.y + y / 480 * b.height; if (phone) await p.touchscreen.tap(X, Y); else { await p.mouse.move(X - 3, Y); await p.mouse.click(X, Y, { delay: 60 }); } };
    const hit = async l => phone ? l.tap() : l.click(), gone = async why => { if (await p.locator('#overlay').isVisible() || await p.locator('#bar-online').isVisible()) throw new Error('the overlay is there ' + why); };
    await line(/^\[P\].*at other selectname/, 60); await sleep(600); await click(340, 226); await sleep(600); await click(320, 401); await line(/^\[P\].*at menu gamesetup/, 15); await sleep(800);
    const sub = arg('sub', ''); let m = mark(); if (sub) { await click(233, 56); await sleep(1500); }
    const keep = arg('keep', '');                                     // --keep 1: everything but the "Not interested", to compare
    if (!keep) { if (phone) await hit(p.locator('#bar-online')); else await p.locator('#overlay .c').hover(); await sleep(300);
    await hit(p.locator('#overlay .m button').last()); await sleep(1200); await p.screenshot({ path: path.resolve(ROOT, `${SHOTS}_leave.png`) });
    const st = await p.evaluate(() => globalThis.overlay.state()); say(`told; the game is at ${st.where} ${st.screen}`); await gone('after Not interested');
    if (phone) await hit(p.locator('#ov-ask button').first()); else await click(320, 263);
    await sleep(1200); await gone('after OK'); }
    if (sub) { const q = (await p.evaluate(() => globalThis.nfs5TextFields?.(true) ?? [])).filter(x => x.cmd); file.write(JSON.stringify(q.map(x => [x.cmd, x.x, x.y])) + '\n'); m = mark(); await click(320, 421); await line(/^\[P\].*at menu gamesetup/, 6, m); }
    for (let i = 0; i < 2; i++) { m = mark(); await click(182, 82); await line(/^\[P\].*at lobby|^\[P\].*at other serverlist/, 30, m); await sleep(4000); m = mark(); await click(50, 468); await line(/^\[P\].*at menu gamesetup/, 9, m).catch(async e => { await p.screenshot({ path: path.resolve(ROOT, `${SHOTS}_stuck.png`) }); throw e; }); say('online and Back ' + (i + 1)); await sleep(800); if (!keep) await gone('after Back'); }
  }
  if (CASE === 'career') {                                           // --do evomenu|facmenu|evorace|facrace: only a race of Evolution is left alone
    const act = arg('do', 'evomenu'), evo = act.startsWith('evo');
    const a = await open('A', 'NETTEST_QUITNET=1', { yes: true, join: false, races: true }); await sleep(3000); const b = await open('B', '', { yes: true, join: false, races: true });
    await Promise.all([menu(a), menu(b)]); let drive = null;
    const wake = setInterval(() => { for (const p of [a, b]) if (!p.busy) void p.page.mouse.move(600 + Math.random() * 40, 700).catch(() => {}); }, 2000);
    try {
      let m = mark(); await a.press(evo ? 'SETTYPECAREERMODE' : 'SETTYPEFACTORYDRIVER'); await line(evo ? /^\[A\].*at menu tournament/ : /^\[A\].*at menu missionbrief/, 10, m); await sleep(1500);
      if (!await a.page.locator('#overlay').isVisible()) throw new Error('no overlay in the menu'); say('the overlay is there');
      if (act.endsWith('race')) {
        if (evo) { await a.at(485, 56); await sleep(700); await a.at(380, 86); await sleep(1500); await a.shot('evo'); await a.at(355, 468); await sleep(1500); await a.at(320, 257); } else { await a.at(320, 135); await line(/^\[A\].*at menu factorydriver/, 6, m); await sleep(1500); }
        if (!evo) await a.at(355, 468); await line(evo ? /^\[A\].*at career/ : /^\[A\].*at race/, 45, m); say('A races'); drive = setInterval(() => { void a.page.keyboard.press('ArrowUp', { delay: 500 }).catch(() => {}); }, 1000); await sleep(1500);
      }
      m = mark(); await b.page.locator('#overlay .join').click();
      if (act === 'evorace') {
        await sleep(6000); if (lines.slice(m).some(l => /^\[A\].*offer/.test(l))) throw new Error('told in a race of Evolution'); say('nothing in the race');
        clearInterval(drive); await a.cmd('quit'); await line(/^\[A\].*at menu/, 25, m); say('A is back in the menus');
      }
      if (act === 'facrace') { await line(/^\[A\].*offer \d+: line/, 8, m); say('the line is there'); await sleep(700); await a.shot('facrace'); clearInterval(drive); await a.page.keyboard.press('Digit1', { delay: 100 }); await line(/^\[A\].*\(line\): yes/, 4, m); }
      else { await line(/^\[A\].*offer \d+: ask/, 12, m); say('A is asked'); await sleep(900); await a.shot(act); await a.msg('Join'); }
      await line(/^\[A\].*went /, 50, m); const w = lines.slice(m).find(l => /^\[A\].*went /.test(l)); if (!/went ok/.test(w)) throw new Error(w); say('A is in the room');
    } finally { clearInterval(wake); clearInterval(drive); }
  }
  if (CASE === 'looks') {                                            // pictures: the PLAY page and its Mods window
    const play = await (await browser.newContext({ viewport: { width: 1280, height: 900 } })).newPage();
    await play.goto(`http://127.0.0.1:${PORT}/play.html`); await sleep(1500); await play.screenshot({ path: path.resolve(ROOT, `${SHOTS}_play.png`) });
    await play.locator('#mods').click(); await sleep(400); await play.screenshot({ path: path.resolve(ROOT, `${SHOTS}_mods.png`) });
    await play.locator('#mod-online').uncheck(); await play.locator('#mods-form button[type=submit]').click(); await sleep(300);
    if (await play.evaluate(() => JSON.parse(localStorage.getItem('nfs5.online')).yes) !== false) throw new Error('Mods does not turn the overlay off');
    say('Mods turns the overlay off');
    await play.goto(`http://127.0.0.1:${PORT}/?log=1&online=1&tag=M&seed=${encodeURIComponent(SEED)}`); for (let i = 0; i < 300 && !counted().some(e => e.e === 'start'); i++) await sleep(100);
    if (await play.evaluate(() => JSON.parse(localStorage.getItem('nfs5.online')).note)) throw new Error('the change in Mods is counted at every start');
  }
  if (CASE === 'explore') {                                          // --steps "cmd:go 0,wait:3,DUMP,<button>"
    const a = await open('A', '', { yes: true, join: false, races: true }); await menu(a);
    let n = 0;
    for (const st of arg('steps', '').split(',').filter(Boolean)) {
      if (st.startsWith('cmd:')) await a.cmd(st.slice(4)); else if (st.startsWith('wait:')) await sleep(+st.slice(5) * 1000);
      else if (st === 'DUMP') { const w = await a.dump('dump ' + n++); console.log(JSON.stringify((await a.state()).screen), JSON.stringify(w.filter(x => x.cmd).map(x => [x.cmd, x.x, x.y]))); }
      else if (st.startsWith('at:')) await a.at(...st.slice(3).split(':').map(Number)); else if (st.startsWith('SHOT')) await a.shot(st.slice(5)); else await a.press(st);
    }
  }
  // what was counted on the way
  const WANT = { small: 'start 1,min,offer ask,ans no,join mouse,offer found', first: 'start -1,asked,no,start 0', meet: 'start -1,asked,yes,panel,join mouse,offer ask,ans yes,go,made,offer found,ans yes auto,in offer,race 2', line: 'start 1,offer line,ans yes,made', quiet: 'offer ask,ans no,join mouse,offer found',
    own: 'made,offer ask,ans no,private,code false,code true,in self', leave: arg('keep', '') ? 'start 1' : 'start 1,panel,left panel', looks: 'left mods,start 0',
    phone: { no: 'start -1,asked,no', ask: 'start -1,asked,yes,panel,join touch,offer ask,ans yes,made', line: 'offer line,ans yes,made' }[arg('do', 'ask')], career: 'start 1,offer ' + (arg('do', '') === 'facrace' ? 'line' : 'ask') + ',ans yes,made' }[CASE];
  await sleep(300); const got = counted().map(e => [e.e, e.yes ?? e.k ?? e.a ?? e.by ?? e.from ?? e.via ?? e.ok ?? e.n ?? '', e.a ?? '', e.auto === true && e.e === 'ans' ? 'auto' : ''].filter(x => x !== '').join(' ').replace(/^ans (found|ask|line)/, 'ans'));
  file.write(`[${secs()}] ## counted: ${got.join(', ')}\n`);
  if (WANT) { for (const x of WANT.split(',')) if (!got.some(g => g === x || g.startsWith(x + ' '))) throw new Error(`"${x}" is not counted: ${got.join(', ')}`); say(`counted: ${got.length} events`); }
  if (/"(name|who)"|\d+\.\d+\.\d+\.\d+/.test(JSON.stringify(counted()))) throw new Error('a name or an address is in the counts');
} catch (e) {
  bad = e.message;
  // the game's state at the failure: the profile's name, the open windows, the screens
  for (const p of pages) file.write(`[${secs()}] ## ${p.tag} memory ${JSON.stringify(await p.page.evaluate(() => {
    const m = globalThis.game.memory.buffer, u = new Uint32Array(m), b = new Uint8Array(m), hex = a => (u[a >> 2] >>> 0).toString(16);
    const str = a => { let s = ''; for (let i = 0; i < 40 && b[a + i]; i++) s += String.fromCharCode(b[a + i]); return s; };
    const w = u[0x69A05C >> 2];
    return { name: str(0x691DC8), win: [0x69A050, 0x69A054, 0x69A058, 0x69A05C, 0x69A060, 0x69A064].map(hex), at: w && w < 0x28000000 ? [0, 4, 8, 12].map(o => hex(w + o)) : 0 };
  }).catch(x => x.message))}\n`);
}
say(bad ? `FAIL ${CASE}: ${bad}` : `PASS ${CASE}`);
await browser.close().catch(() => {}); srv.kill(); file.end();
process.exit(bad ? 1 : 0);
