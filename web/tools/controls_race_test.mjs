// CTRL1: a race in headless Chrome with a made-up G29 (wheel, three pedals, d-pad), a made-up shifter and the keyboard's own table; the
// gear, the revs and the speed come from the game's memory.
//   node web/tools/controls_race_test.mjs [--part clutch|gate|keys|pad|replay|replay0] [--port 8852] [--server-args "..."] [--log <file>]      (no part: the first three)
// pad: a standard pad with nothing set up, the pause, the window over it, the question for a new wheel. replay: a race driven with the gate and the
// clutch, then its replay: the same way at the same ticks. replay0: the same with the game's own events only, for comparison.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8852), PART = arg('part', ''), part_ = n => PART ? PART === n : !/^(pad|replay)/.test(n), REPLAY = PART.startsWith('replay'), lines = [];
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'pipe', 'inherit'] });
let part = ''; srv.stdout.on('data', d => { part += d; const a = part.split('\n'); part = a.pop(); lines.push(...a); });
await new Promise(r => setTimeout(r, 1000));
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const page = await (await browser.newContext({ viewport: { width: 1280, height: 960 } })).newPage();
let failed = 0;
page.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
const check = (ok, what, got) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${got === undefined ? '' : '  ' + JSON.stringify(got)}`); if (!ok) failed++; };
const sleep = ms => page.waitForTimeout(ms);
const until = async (f, ms, what) => { const t = Date.now(); for (;;) { const v = await f().catch(() => null); if (v) return v; if (Date.now() - t > ms) { if (what) throw new Error('waited in vain: ' + what); return v; } await sleep(50); } };
const W = '046d-c24f#', S = '044f-b660#';
const wheel = { gas: [W + 'a2:1:-1'], brake: [W + 'a5:1:-1'], clutch: [W + 'a1:1:-1'], left: [W + 'a0:0:-1'], right: [W + 'a0:0:1'], hand: [W + 'b1'], up: [W + 'b4'], down: [W + 'b5'], lights: [W + 'b3'], horn: [W + 'b6'], lsig: [W + 'h9l'], cam: [W + 'b7'],
  gr: [S + 'b6'], g1: [S + 'b0'], g2: [S + 'b1'], g3: [S + 'b2'], g4: [S + 'b3'], g5: [S + 'b4'], g6: [S + 'b5'] };
const keyboard = { gas: ['KeyW'], brake: ['KeyS'], left: ['KeyA'], right: ['KeyD'], g1: ['Digit1'], g2: ['Digit2'], g3: ['Digit3'], g4: ['Digit4'], gr: ['Backquote'], clutch: ['ShiftLeft'], pause: ['Escape'], horn: ['KeyH'] };
await page.addInitScript(([wheel, keyboard, pad]) => {
  if (!pad) localStorage.setItem('nfs5.controls', JSON.stringify({ v: 1, wheel, keyboard, opt: { h: true, lock: 30 } }));
  const dev = (id, index, axes, n) => ({ id, index, mapping: '', connected: true, timestamp: 1, axes: Array(axes).fill(0), buttons: Array.from({ length: n }, () => ({ pressed: false, value: 0 })) });
  window.__w = dev('G29 Driving Force Racing Wheel (Vendor: 046d Product: c24f)', 0, 10, 25); window.__s = dev('T500 RS Gear Shift (Vendor: 044f Product: b660)', 1, 0, 13);
  for (const a of [1, 2, 5]) window.__w.axes[a] = 1; window.__w.axes[9] = 3.29;
  window.__p = { ...dev('Xbox 360 Controller (XInput STANDARD GAMEPAD)', 0, 4, 17), mapping: 'standard' };
  navigator.getGamepads = () => pad ? [window.__p, null, null, null] : [window.__w, window.__s, null, null]; document.hasFocus = () => true;
}, [wheel, keyboard, PART === 'pad']);
const axis = (i, v) => page.evaluate(([i, v]) => { __w.axes[i] = v; }, [i, v]);
const gas = v => axis(2, 1 - 2 * v), brake = v => axis(5, 1 - 2 * v), clutch = v => axis(1, 1 - 2 * v);
const btn = (i, on) => page.evaluate(([i, on]) => { __w.buttons[i] = { pressed: on, value: +on }; }, [i, on]);
const tap = async i => { await btn(i, true); await sleep(120); await btn(i, false); await sleep(180); };
const gate = i => page.evaluate(i => __s.buttons.forEach((_, k) => { __s.buttons[k] = { pressed: k === i, value: +(k === i) }; }), i);
/** the player's car. auto: carInfo's gearbox word */
const car = () => page.evaluate(() => { const m = new DataView(game.memory.buffer), u = a => m.getUint32(a, true), f = a => m.getFloat32(a, true), c = u(0x6CE480 + 4 * u(0x65741C)); if (c < 0x10000) return null;
  const v = [0, 4, 8].map(o => f(c + 0x33C + o)); return { gear: m.getInt8(c + 0xD82), rpm: Math.round(f(c + 0xDB4)), max: Math.round(f(u(c + 0x760) + 0x94)), gears: u(u(c + 0x760) + 0x50), kmh: +(Math.hypot(...v) * 3.6).toFixed(1), lamps: m.getUint8(c + 0xD87), hand: m.getUint8(c + 0xD85), horn: m.getUint8(c + 0xD86),
    steer: m.getInt32(c + 0xD94, true), thr: m.getUint8(c + 0xD7C), brk: m.getUint8(c + 0xD7D), tick: u(0x606AC4), auto: u(0x6C300C + 0x580 * u(c + 0x520)) }; });
const manual = on => page.evaluate(on => { const m = new DataView(game.memory.buffer), c = m.getUint32(0x6CE480 + 4 * m.getUint32(0x65741C, true), true); m.setUint32(0x6C300C + 0x580 * m.getUint32(c + 0x520, true), on ? 0 : 1, true); }, on);
const gearIs = (g, ms = 1500) => until(async () => (await car()).gear === g, ms);
const stand = async () => { await gas(0); await clutch(0); await brake(1); await until(async () => (await car()).kmh < 1.5, 15000); await brake(0); };
try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&seed=XXhud1XX.hud,XXhud2XX.hud&env=PADLOG=1,NFS5_ARGS=${encodeURIComponent('fe=0 nointromovies=1' + (REPLAY ? ' car[0].transmission=0' : ''))}`);
  await until(async () => { const c = await car(); return c && c.tick > 0x1c4 + 32 && c.max > 1000; }, 45000, 'the race'); if (!REPLAY) await manual(true);
  console.log('     at the start: ' + JSON.stringify(await car()));
  const mode = () => page.evaluate(() => nfs5Focus().mode), click = async i => { const t = (await page.evaluate(() => nfs5Focus().page.items))[i]; await page.mouse.move((t.x + t.width / 2) * 2, (t.y + t.height / 2) * 2); await sleep(150); await page.mouse.down(); await sleep(150); await page.mouse.up(); };
  if (REPLAY) {
    // every tick the page can catch: where the car is
    await page.evaluate(() => { const m = new DataView(game.memory.buffer), u = a => m.getUint32(a, true), f = a => m.getFloat32(a, true); window.__way = new Map();
      setInterval(() => { const c = u(0x6CE480 + 4 * u(0x65741C)), t = u(0x606AC4); if (c > 0x10000 && t && !__way.has(t)) __way.set(t, [f(c + 0x330), f(c + 0x334), f(c + 0x338), m.getInt8(c + 0xD82), Math.round(f(c + 0xDB4))]); }, 4); });
    const c0 = await car(); check(c0.auto !== 1, 'the race has manual gears from its start', c0.auto);
    if (PART === 'replay') { await gate(0); await gas(1); await sleep(1500); for (const k of [1, 2, 1, 3]) { await clutch(1); await sleep(120); await gate(-1); await sleep(80); await gate(k); await sleep(150); await clutch(0.45); await sleep(250); await clutch(0); await axis(0, k & 1 ? 0.03 : -0.03); await sleep(900); } }
    else { await page.evaluate(() => { const k = JSON.parse(localStorage.getItem('nfs5.controls')); k.opt.h = false; }); await gas(1); await sleep(1500); for (const k of [4, 4, 5, 4]) { await tap(k); await axis(0, k === 5 ? 0.03 : -0.03); await sleep(1000); } }
    const end = await car(); await page.keyboard.press('Escape', { delay: 120 }); await until(async () => await mode() === 1, 4000, 'the pause'); await sleep(500);
    const way = await page.evaluate(() => { const w = [...__way]; __way.clear(); return w; }), last = way.at(-1)[0];
    await click(2); await until(async () => (await page.evaluate(() => nfs5Focus().page?.items.length)) >= 2 && !(await page.evaluate(() => nfs5Focus().page.items[0].command)), 4000, 'the quit page'); await sleep(500); await click(3);        // the top button: view the replay
    await until(() => page.evaluate(() => { const m = new DataView(game.memory.buffer), t = m.getUint32(0x606AC4, true); return m.getUint32(0x657424, true) === 2 && t > 0 && t < 200; }), 15000, 'the replay, from its start'); await page.evaluate(() => __way.clear());
    await until(() => page.evaluate(l => Math.max(0, ...__way.keys()) >= l - 8, last), 30000);
    const again = new Map(await page.evaluate(() => [...__way])), off = way.filter(([t]) => again.has(t)).map(([t, a]) => { const b = again.get(t); return [t, Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]), a[3], b[3]]; });
    const worst = off.reduce((m, x) => x[1] > m[1] ? x : m, [0, 0]), gears = off.filter(x => x[2] !== x[3]).length;
    const dist = Math.hypot(way.at(-1)[1][0] - way[0][1][0], way.at(-1)[1][2] - way[0][1][2]);
    check(off.length > 100 && worst[1] < 1 && gears < off.length * 0.03 && dist > 50, `the replay drives the same way (${off.length} ticks compared, ${dist.toFixed(0)} m)`, { worst, gears, end, last });
    if (worst[1] >= 1) console.log('     ' + off.filter((_, i) => i % Math.ceil(off.length / 24) === 0).map(x => `${x[0]}:${x[1].toFixed(1)}/${x[2]}${x[3]}`).join(' '));
  }
  if (part_('pad')) {
    const p = (i, v) => page.evaluate(([i, v]) => { __p.buttons[i] = { pressed: v > 0.5, value: v }; }, [i, v]), hit = async (i, ms = 120) => { await p(i, 1); await sleep(ms); await p(i, 0); await sleep(200); }; let c;
    await p(7, 1); await sleep(700); c = await car(); check(c.thr > 240 && c.kmh > 3, 'the right trigger: gas', c); await p(7, 0.5); await sleep(300); c = await car(); check(c.thr > 90 && c.thr < 150, 'half of it', c.thr); await p(7, 0);
    await hit(5); check(await gearIs(3), 'RB: 2nd'); await hit(4); check(await gearIs(2), 'LB: 1st'); const l = (await car()).lamps; await hit(12); check((await car()).lamps !== l, 'd-pad up: the lights'); await p(0, 1); await sleep(250); check((await car()).hand, 'A: hand brake'); await p(0, 0);
    await page.evaluate(() => { __p.axes[0] = -0.6; }); await sleep(400); c = await car(); check(c.steer < -20, 'the stick steers', c.steer); await page.evaluate(() => { __p.axes[0] = 0; });
    await page.keyboard.down('ArrowUp'); await sleep(400); check((await car()).thr > 200, 'the keyboard, nothing changed: the game\'s own arrow drives'); await page.keyboard.up('ArrowUp');
    const wheelComes = () => page.evaluate(() => window.dispatchEvent(Object.assign(new Event('gamepadconnected'), { gamepad: __w }))), asks = () => page.locator('#ctl-ask').count();
    await wheelComes(); await sleep(400); check(!await asks(), 'a wheel comes in the race: no question over the road');
    await hit(9); check(await until(async () => await mode() === 1, 4000), 'Start: the pause'); check(await until(asks, 2000), 'now the question'); if (arg('shots', '')) await page.screenshot({ path: path.join(arg('shots', ''), 'ctl_pause.png') });
    await page.locator('#ctl-ask button', { hasText: 'Later' }).click(); await wheelComes(); await sleep(400); check(!await asks(), 'and once only');
    check((await page.locator('#ctl-open').innerText()) === 'Controls (Y)', 'the pause has the button'); await hit(3); check(await until(() => page.locator('#ctl nav button.on').innerText().then(t => t.startsWith('Gamepad')), 2000), 'Y: the window, on the pad\'s page');
    await page.locator('#ctl [data-slot="hand 0"]').click(); await sleep(400); await hit(8); await hit(1); check(await page.locator('#ctl').count() === 0 && await mode() === 1, 'the hand brake on View; B closes the window, the pause stays');
    await sleep(300); await hit(9); check(await until(async () => await mode() === 2, 4000), 'Start: the race again'); await sleep(300); await p(0, 1); await sleep(250); const old = (await car()).hand; await p(0, 0); await p(8, 1); await sleep(250); check(!old && (await car()).hand, 'the hand brake is on its new button'); await p(8, 0);
  }
  if (part_('clutch') || part_('gate') || part_('keys')) {
  await gate(0); check(await gearIs(2), 'H gate: 1st');
  await axis(0, 0.15); await sleep(400); const c = await car(); check(Math.abs(c.steer - 62) < 12, 'half lock from 67 degrees of the wheel', c.steer); await axis(0, 0);
  }
  if (part_('clutch')) {     // down, full gas: revs, no way made; and up again: off it goes
  let c;
  await stand(); await clutch(1); await sleep(1800); const roll = (await car()).kmh;       // the grid is on a slope
  await stand(); await clutch(1); await sleep(300); await gas(1); await sleep(1500); c = await car(); c.roll = roll;
  check(c.rpm > 0.8 * c.max && Math.abs(c.kmh - roll) < 1.5 && c.gear === 2, 'clutch down + full gas: the engine revs, the car stands', c);
  await clutch(0); await sleep(1500); const d = await car(); check(d.kmh > 20, 'clutch up: the car goes', d);
  await stand(); await gas(1); await sleep(1500); check((await car()).kmh > 20, 'the same without the clutch, for comparison', await car());
  await stand(); await clutch(0.5); await gas(1); await sleep(1500); check((await car()).kmh > 3, 'clutch half way: it slips', await car());
  await clutch(0); await sleep(1500);
  }
  if (part_('gate')) {
  let c; await gate(0); await gas(1); await sleep(1200);
  for (const [k, g] of [[1, 3], [2, 4], [3, 5]]) { await gate(-1); await sleep(150); await gate(k); check(await gearIs(g), `H gate: gear ${g - 1}`, (await car()).kmh); await sleep(700); }
  await gate(-1); await sleep(150); await gate(1); check(await gearIs(3), 'H gate: 4th to 2nd at once', await car());
  await gate(-1); check(await gearIs(1, 2500), 'the stick in the middle: neutral');
  await tap(4); check(await gearIs(2), 'paddle up'); await gate(2); await gearIs(4); await tap(5); await sleep(200); const p = (await car()).gear; await gearIs(4, 1500); check(p === 3 || p === 4, 'the gate has the last word over a paddle', p);
  await stand(); await gate(6); check(await gearIs(0), 'reverse'); await gas(1); await sleep(1500); check((await car()).kmh > 5, 'and it drives', await car()); await stand();
  const l0 = (await car()).lamps; await tap(3); const l1 = (await car()).lamps; check((l0 ^ l1) === 3, 'headlights', [l0, l1]);
  await axis(9, 0.714); await sleep(150); await axis(9, 3.29); await sleep(150); check((await car()).lamps & 8, 'the d-pad: left signal');
  await btn(6, true); await btn(1, true); await sleep(300); c = await car(); check(c.horn && c.hand, 'horn and hand brake are held'); await btn(6, false); await btn(1, false); await gate(-1); await sleep(1200);
  }
  if (part_('keys')) {        // the keyboard's own table, the Shift that the game itself takes for a modifier among them
  let c; await gate(-1); await sleep(1200); await page.keyboard.press('Digit1', { delay: 100 }); check(await gearIs(2), 'key 1 = 1st'); await page.keyboard.down('KeyW'); await sleep(1200); c = await car(); check(c.thr > 200 && c.kmh > 10, 'W = gas', c);
  await page.keyboard.down('ShiftLeft'); await sleep(700); c = await car(); check(c.thr > 200 && c.rpm > 0.75 * c.max, 'Shift = clutch, W still the gas', c); await page.keyboard.press('Digit3', { delay: 100 }); check(await gearIs(4), 'key 3 = 3rd'); await page.keyboard.up('ShiftLeft'); await page.keyboard.up('KeyW');
  await page.keyboard.down('ArrowUp'); await sleep(400); check((await car()).thr === 0, 'the arrow is no key any more'); await page.keyboard.up('ArrowUp');
  // an automatic car takes neither
  await manual(false); await stand(); await clutch(1); await gas(1); await sleep(1500); c = await car(); check(c.kmh > 15, 'automatic: the clutch does nothing', c); await gas(0); await clutch(0);
  }
} catch (e) { console.log('FAIL ' + e.message); failed++; }
for (const l of lines) if ((REPLAY ? /TRAP|crash|\[exit\] [^0]/ : /TRAP|crash|\[exit\]/).test(l))      // a race started directly ends the game after its replay
  { console.log(l.slice(0, 200)); failed++; }
if (arg('log', '')) fs.writeFileSync(arg('log', ''), lines.join('\n'));
console.log(failed ? `${failed} FAILED` : 'all passed'); await browser.close(); srv.kill(); process.exit(failed ? 1 : 0);
