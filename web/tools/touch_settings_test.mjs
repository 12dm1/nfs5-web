// CTRL1: the touch screen's settings (controls.ts Touch) in a real race on a made-up phone: real touch events (CDP), the phone's lean by CDP's sensor.
//   node web/tools/touch_settings_test.mjs [--part arrows|tilt] [--port 8980] [--shots <folder>] [--server-args "..."]
// arrows: gas and brake on the left, two buttons to steer, the five buttons more, bigger; then the stick back without a new start.
// tilt: the phone's lean steers; a phone that tells nothing keeps the stick.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8980), PART = arg('part', 'arrows'), SHOTS = arg('shots', '');
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'ignore', 'inherit'] });
await new Promise(r => setTimeout(r, 1000));
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true, args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const ctx = await browser.newContext({ viewport: { width: 844, height: 390 }, hasTouch: true, isMobile: true, deviceScaleFactor: 2 }), page = await ctx.newPage(), cdp = await ctx.newCDPSession(page);
let failed = 0;
page.on('pageerror', e => { console.log('[pageerror] ' + e.message); failed++; });
const check = (ok, what, got) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${got === undefined ? '' : '  ' + JSON.stringify(got)}`); if (!ok) failed++; };
const sleep = ms => page.waitForTimeout(ms);
const until = async (f, ms) => { const t = Date.now(); while (Date.now() - t < ms) { if (await f().catch(() => 0)) return true; await sleep(60); } return false; };
const SET = { arrows: { size: 120, vis: 70, swap: true, steer: 'arrows', horn: true, lights: true, signals: true, map: true }, tilt: { steer: 'tilt' } };
await page.addInitScript(t => { document.hasFocus = () => true; localStorage.setItem('nfs5.controls', JSON.stringify({ v: 1, touch: t })); }, SET[PART]);
const car = () => page.evaluate(() => { const m = new DataView(game.memory.buffer), u = a => m.getUint32(a, true), c = u(0x6CE480 + 4 * u(0x65741C)); if (c < 0x10000) return null;
  return { steer: m.getInt32(c + 0xD94, true), thr: m.getUint8(c + 0xD7C), brk: m.getUint8(c + 0xD7D), lamps: m.getUint8(c + 0xD87), packet: [0, 1, 2, 3].map(i => m.getInt8(0x5E99DC + i)), tick: u(0x606AC4) }; });
const fingers = new Map(), send = type => cdp.send('Input.dispatchTouchEvent', { type, touchPoints: [...fingers].map(([id, [x, y]]) => ({ id, x, y })) });
const centre = id => page.evaluate(i => { const r = document.getElementById(i).getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; }, id);
const down = async (id, at) => { fingers.set(id, at); await send('touchStart'); }, up = async id => { const [x, y] = fingers.get(id); fingers.delete(id); await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: fingers.size ? [{ id, x, y }] : [] }); };      // the one that is let go
const hit = async id => { await down(9, await centre(id)); await sleep(180); await up(9); await sleep(300); };
try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&seed=XXhud1XX.hud,XXhud2XX.hud&env=NFS5_ARGS=${encodeURIComponent('fe=0 nointromovies=1')}`);
  if (!await until(async () => { const c = await car(); return c && c.tick > 0x1c4 + 40 && await page.evaluate(() => !!document.querySelector('#touch.on')); }, 45000)) throw new Error('no race');
  if (PART === 'arrows') {
    const box = id => page.evaluate(i => { const r = document.getElementById(i)?.getBoundingClientRect(); return r && [r.left, r.right, r.width].map(Math.round); }, id), g = await box('gas'), l = await box('tleft'), r = await box('tright');
    check(g[1] < 422 && l[0] > 422 && r[0] > l[1] && Math.abs(g[2] - 19 * 3.9 * 1.2) < 2, 'gas on the left, the two arrows on the right, a fifth bigger', { g, l, r }); check(await page.evaluate(() => getComputedStyle(document.getElementById('touch')).opacity) === '0.7', 'seen through');
    const off = await page.evaluate(() => [...document.querySelectorAll('#touch .t, #touchbar.on')].filter(e => getComputedStyle(e).display !== 'none').map(e => [e.id, e.getBoundingClientRect()]).flatMap(([a, x], i, all) => [...(x.left < 0 || x.right > innerWidth || x.top < 0 || x.bottom > innerHeight ? [a + ' off'] : []), ...all.slice(i + 1).filter(([, y]) => x.left < y.right - 1 && y.left < x.right - 1 && x.top < y.bottom - 1 && y.top < x.bottom - 1).map(([b]) => a + ' over ' + b)])); check(!off.length, 'all on the screen, none over another', off);
    await down(1, await centre('gas')); await sleep(500); check((await car()).thr > 200, 'the gas'); await down(2, await centre('tright')); await sleep(120); const a = (await car()).steer; await sleep(500); const b = (await car()).steer; check(b > 40 && b > a, 'the right arrow turns the wheel like a key does, by and by', [a, b]); await up(2); await sleep(500); check(Math.abs((await car()).steer) < 25, 'let go: straight', (await car()).steer);
    await down(2, await centre('tleft')); await sleep(600); check((await car()).steer < -40, 'the left one');
    const slide = async at => { const [x, y] = fingers.get(2); for (let i = 1; i <= 6; i++) { fingers.set(2, [x + (at[0] - x) * i / 6, y + (at[1] - y) * i / 6]); await send('touchMove'); await sleep(16); } await sleep(700); };
    await slide(await centre('tright')); const over = (await car()).steer, lit = await page.evaluate(() => ['tleft', 'tright'].map(i => document.getElementById(i).classList.contains('down'))); check(over > 40 && !lit[0] && lit[1], 'the same thumb slides to the right one: it steers right', [over, lit]);
    await slide(await centre('tleft')); check((await car()).steer < -40, 'and back', (await car()).steer); check((await car()).thr > 200, 'the gas is still held');
    await up(2); await sleep(700); check(Math.abs((await car()).steer) < 6 && !await page.evaluate(() => !!document.querySelector('#tleft.down, #tright.down')), 'lifted after a slide: straight, no button stays down', (await car()).steer); await up(1);
    const l0 = (await car()).lamps; await hit('tlights'); const l1 = (await car()).lamps; await hit('tlsig'); const l2 = (await car()).lamps; await hit('tlsig'); await hit('trsig'); const l3 = (await car()).lamps;
    check((l0 ^ l1) === 3 && l2 & 8 && !(l1 & 8) && l3 !== l2 && l3 !== l1, 'the lights, the left signal, the right one', [l0, l1, l2, l3]); await down(9, await centre('thorn')); await sleep(200); check((await car()).packet[0] & 2, 'the horn'); await up(9);
    const map = () => page.evaluate(() => { const m = new DataView(game.memory.buffer); return Array.from({ length: 32 }, (_, i) => m.getUint32(0x5E954C + 4 * i, true)).some(v => v >>> 27 & 1); }); await down(9, await centre('tmap')); check(await until(map, 1500), 'the map'); await up(9);
    if (SHOTS) await page.screenshot({ path: path.join(SHOTS, 'ctl_race_touch.png') });
    await down(3, await centre('pause')); await sleep(200); await up(3); check(await until(() => page.evaluate(() => nfs5Focus().mode === 1), 4000), 'the pause'); await sleep(400); await page.tap('#ctl-open'); check((await page.locator('#ctl nav button.on').innerText()).startsWith('Touch screen'), 'its Controls button: the screen\'s page');
    await page.tap('#ctl [data-touch="steer stick"]'); await page.tap('#ctl [data-range=swap]'); await page.tap('#ctl .go'); await sleep(300); await page.keyboard.press('Escape', { delay: 120 }); await until(() => page.evaluate(() => !!document.querySelector('#touch.on')), 5000); await sleep(300); check((await box('gas'))[0] > 422 && !await box('tleft'), 'the race again: the stick, the gas on the right');
    await down(1, [170, 250]); fingers.set(1, [215, 250]); await send('touchMove'); await sleep(400); check((await car()).steer > 60, 'and the stick steers', (await car()).steer); await up(1);
  } else {
    // the page's screen angle in this made-up phone, and the pose of a phone held up and turned by d degrees
    const angle = await page.evaluate(() => screen.orientation.angle), pose = async d => { const s = Math.sin(d * Math.PI / 180), c = Math.cos(d * Math.PI / 180), [x, y] = angle === 90 ? [-c, -s] : angle === 270 ? [c, s] : [s, -c]; await cdp.send('DeviceOrientation.setDeviceOrientationOverride', { alpha: 0, beta: Math.asin(-y) * 180 / Math.PI, gamma: Math.max(-89.99, Math.min(89.99, Math.atan2(x, -1e-4) * 180 / Math.PI)) }); };
    check(await page.evaluate(() => getComputedStyle(document.getElementById('steer')).display !== 'none'), 'a phone that tells nothing: the stick is there');
    const keep = async (d, ms) => { for (let t = 0; t < ms; t += 100) { await pose(d + (t / 100 % 2) * 0.2); await sleep(100); } };
    await down(1, await centre('gas')); await keep(15, 900); const a = (await car()).steer; check(await page.evaluate(() => getComputedStyle(document.getElementById('steer')).display === 'none'), 'it leans: no stick', angle); check(a > 40 && a < 85, '15 degrees to the right: half lock', a); await keep(-40, 900); const b = (await car()).steer; check(b < -100, '40 to the left: full lock', b); await keep(0.5, 900); check(Math.abs((await car()).steer) < 8, 'held level: straight', (await car()).steer); await up(1);
    await sleep(1600); check(await page.evaluate(() => getComputedStyle(document.getElementById('steer')).display !== 'none'), 'the sensor falls silent: the stick is back');
  }
} catch (e) { console.log('FAIL ' + e.message.split('\n')[0]); failed++; }
console.log(failed ? `${failed} FAILED` : 'all passed'); await browser.close(); srv.kill(); process.exit(failed ? 1 : 0);
