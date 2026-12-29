// ON1: two games in headless Chrome on one server, through the Internet mode's menus into one race
// (runtime/nettest.c NETTEST=online-host|online-join drives the menus, AI drives the cars).
//   node web/tools/online_test.mjs [--seconds 240] [--port 8079] [--mode 0|1|2|3] [--players 2] [--env K=V,K=V] [--close H:20,J1:40]
//        [--wheel]   CTRL1: the host's player drives with a made-up wheel, an H gate and a clutch; the others must see that car where it is
//        [--late 20] [--hide H:20:1000] [--show H:40] [--env-J2 K=V]   (one game's own settings, + = a space)
// Prints the games' lines prefixed with their tag and ends with PASS when every game got the race start and its
// cars moved on both sides (nettest's monitor lines), FAIL otherwise. The server's own log: out/online/.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const SECONDS = +arg('seconds', 240), PORT = +arg('port', 8079), PLAYERS = +arg('players', 2);
const MODE = arg('mode', ''), EXTRA = arg('env', ''), LAN = arg('lan', '');   // --lan ws://host/lan: another online server
const SEED = arg('seed', ['player.lst', '5îïðïðî.sav', 'îïðïðî1.hud', 'îïðïðî2.hud'].join(','));

const lines = [];
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...process.argv.slice(2).filter(a => a === '--net-verbose'),
  ...arg('server-args', '').split(' ').filter(Boolean)],
  { stdio: ['ignore', 'pipe', 'inherit'] });
srv.stdout.on('data', d => { for (const l of d.toString().split('\n')) if (l.trim()) { lines.push(l); console.log(l); } });
await new Promise(r => setTimeout(r, 1000));
const browser = await chromium.launch({
  executablePath: arg('chrome', 'C:/Program Files/Google/Chrome/Application/chrome.exe'), headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'],
});
const games = [], WHEEL = process.argv.includes('--wheel');
// --hide H:20[:1000],...  that many seconds after PASS the game's tab goes to the background: no display frames, document.hidden,
// its timers no more often than every so many ms (0: a tab that can be heard; 1000: a muted one); --show the other way round
const when = (name) => arg(name, '').split(',').filter(Boolean).map(x => ({ tag: x.split(':')[0], s: +x.split(':')[1], ms: +(x.split(':')[2] ?? 0), done: false }));
const HIDE = when('hide'), SHOW = when('show');
async function open(i) {
  const role = i === 0 ? 'online-host' : 'online-join', tag = i === 0 ? 'H' : `J${i}`;
  const env = [`NETTEST=${role}`, ...(WHEEL && i === 0 ? [] : ['NETTEST_AI=1']), `NETTEST_ACCOUNT=${i === 0 ? 'host' : 'joiner' + i}`, `NETTEST_PLAYERS=${PLAYERS}`,
               ...(MODE !== '' ? [`NETTEST_MODE=${MODE}`] : []), ...(EXTRA ? EXTRA.split(',') : []), ...(arg('env-' + tag, '') ? arg('env-' + tag, '').replaceAll('+', ' ').split(',') : [])].join(',');
  const ctx = await browser.newContext({ viewport: { width: 1280, height: 960 } });
  const page = await ctx.newPage();
  page.on('pageerror', e => console.log(`[${tag} pageerror] ${e.message}`));
  page.on('console', m => { if (m.type() === 'error') console.log(`[${tag} console] ${m.text()}`); });
  page.on('response', r => { if (r.status() >= 400) console.log(`[${tag} http ${r.status()}] ${decodeURIComponent(new URL(r.url()).pathname)}`); });
  const url = `http://127.0.0.1:${PORT}/?log=1&tag=${tag}&env=${encodeURIComponent(env)}&seed=${encodeURIComponent(SEED)}${LAN ? '&lan=' + encodeURIComponent(LAN) : ''}`;
  // --hide: Chrome runs the timers of a page in the background once a second unless it can be heard; here on demand
  if (HIDE.length) await page.addInitScript(() => {
    const every = globalThis.setInterval;
    globalThis.setInterval = (f, ms, ...a) => { let last = 0; return every(() => {
      const now = performance.now(); if (globalThis.__timers && now - last < globalThis.__timers) return; last = now; f(...a); }, ms); };
  });
  if (WHEEL && i === 0) await page.addInitScript(() => {
    const W = '046d-c24f#'; localStorage.setItem('nfs5.controls', JSON.stringify({ v: 1, opt: { h: true, lock: 30 }, wheel: { gas: [W + 'b20'], brake: [W + 'b21'], clutch: [W + 'b22'], left: [W + 'a0:0:-1'], right: [W + 'a0:0:1'], g1: [W + 'b1'], g2: [W + 'b2'], g3: [W + 'b3'], g4: [W + 'b4'], lights: [W + 'b5'] } }));
    const w = window.__w = { id: 'G29 Driving Force Racing Wheel (Vendor: 046d Product: c24f)', index: 0, mapping: '', connected: true, timestamp: 1, axes: [0.001, 0], buttons: Array.from({ length: 25 }, () => ({ pressed: false, value: 0 })) };
    navigator.getGamepads = () => [w]; document.hasFocus = () => true; window.__set = (b, v) => { w.buttons[b] = { pressed: v > 0, value: v }; };
  });
  await page.goto(url);
  return { tag, page };
}
for (let i = 0; i < PLAYERS; i++) {
  games.push(await open(i));
  await new Promise(r => setTimeout(r, 3000));         // launches apart (the user's rule for parallel games)
}
// --shot '<regex>': a game's line that matches takes that game's next frame 2 s later (out/web/shot_<frame>.rgba, up to 6);
// --hold <s>: keep the race running that long after PASS (arrests, the end of a pursuit)
const SHOT = arg('shot', ''), HOLD = +arg('hold', 0);
const CLOSE = arg('close', '').split(',').filter(Boolean).map(x => ({ tag: x.split(':')[0], s: +x.split(':')[1], done: false }));
// --late <s>: one more player opens the page that many seconds after PASS and tries to join the game that races (a refusal's
// message window is closed with Enter after 5 s; nettest.c tries again)
const LATE = +arg('late', 0);
let late = null, refused = 0;
let shotsSeen = 0, shots = 0;
const t0 = Date.now();
let verdict = null, passAt = 0;
/** --wheel: the host's car as each game has it (own: the player's own car there), and what the host's player does */
const seen = [];
if (WHEEL) void (async () => {
  const look = (g, own) => g.page.evaluate(own => { const m = new DataView(game.memory.buffer), u = a => m.getUint32(a, true), f = a => m.getFloat32(a, true), me = u(0x65741C), c = u(0x6CE480 + 4 * (own ? me : 1 - me));
    return c > 0x10000 && nfs5Focus().mode === 2 ? { at: Date.now(), tick: u(0x606AC4), p: [f(c + 0x330), f(c + 0x334), f(c + 0x338)], v: Math.hypot(f(c + 0x33C), f(c + 0x340), f(c + 0x344)), gear: m.getInt8(c + 0xD82), lamps: m.getUint8(c + 0xD87) } : null; }, own).catch(() => null);
  const H = games[0], J = games[1], set = (b, v) => H.page.evaluate(([b, v]) => __set(b, v), [b, v]), nap = ms => new Promise(r => setTimeout(r, ms));
  while (!((await look(H, true))?.tick > 0x1c4)) await nap(200);
  await H.page.evaluate(() => { const m = new DataView(game.memory.buffer), c = m.getUint32(0x6CE480 + 4 * m.getUint32(0x65741C, true), true); m.setUint32(0x6C300C + 0x580 * m.getUint32(c + 0x520, true), 0, true); });
  let on = true; void (async () => { while (on) { const [a, b] = await Promise.all([look(H, true), look(J, false)]); if (a && b) seen.push([a, b]); await nap(150); } })();
  await set(1, 1); await nap(300); await set(20, 1); await nap(2200);
  for (const [from, to] of [[1, 2], [2, 3], [3, 2], [2, 3]]) { await set(22, 1); await nap(120); await set(from, 0); await nap(80); await set(to, 1); await nap(150); await set(22, 0.5); await nap(200); await set(22, 0); await nap(1500); }
  await set(5, 1); await nap(150); await set(5, 0); await nap(800); on = false;
  const far = seen.map(([a, b]) => ({ off: Math.hypot(...a.p.map((x, i) => x - b.p[i])), v: a.v, gear: a.gear, a: a.at - b.at })), worst = far.reduce((m, x) => x.off - x.v * 0.35 > m.off - m.v * 0.35 ? x : m, { off: 0, v: 0 }), path = Math.hypot(...seen.at(-1)[0].p.map((x, i) => x - seen[0][0].p[i]));
  const ok = seen.length > 25 && path > 60 && worst.off < 3 + worst.v * 0.35, l = seen.at(-1);
  console.log(`[online_test] the host by wheel: ${seen.length} looks, ${path.toFixed(0)} m, gears ${[...new Set(far.map(x => x.gear))].join(' ')}, from where the other game has it: ${far.map(x => x.off).sort((a, b) => a - b)[far.length >> 1].toFixed(1)} m as a rule, ${Math.max(...far.map(x => x.off)).toFixed(1)} m at most, at up to ${Math.max(...far.map(x => x.v)).toFixed(0)} m/s; lamps ${l[0].lamps} there ${l[1].lamps}: ${ok ? 'ok' : 'FAIL:'}`);
  wheelDone = true;
})().catch(e => console.log('[online_test] FAIL: wheel: ' + e.message));
let wheelDone = !WHEEL;
while (Date.now() - t0 < SECONDS * 1000 && (!verdict || (verdict === 'PASS' && Date.now() - passAt < HOLD * 1000))) {
  await new Promise(r => setTimeout(r, 2000));
  const all = lines.join('\n');
  if (SHOT) {
    const hits = lines.filter(l => new RegExp(SHOT).test(l));
    for (const l of hits.slice(shotsSeen)) {
      const g = [...games, late].find(x => x && l.startsWith(`[${x.tag}]`));
      if (g && shots < 6) { shots++; setTimeout(() => g.page.evaluate(() => { globalThis.stats.shotNext = true; }).catch(() => {}), 2000);
                            console.log(`[online_test] shot from ${g.tag} for: ${l.slice(0, 120)}`); }
    }
    shotsSeen = hits.length;
  }
  // --close H:20,J1:40 - the game's tab closes that many seconds after PASS
  for (const w of CLOSE) if (verdict === 'PASS' && !w.done && Date.now() - passAt > w.s * 1000) {
    w.done = true; console.log(`[online_test] closing the tab of ${w.tag}`);
    await games.find(g => g.tag === w.tag)?.page.close();
  }
  for (const [list, hidden] of [[HIDE, true], [SHOW, false]]) for (const w of list) if (verdict === 'PASS' && !w.done && Date.now() - passAt > w.s * 1000) {
    w.done = true; console.log(`[online_test] the tab of ${w.tag} goes to the ${hidden ? 'background, timers every ' + w.ms + ' ms' : 'front'}`);
    await games.find(g => g.tag === w.tag)?.page.evaluate(([h, ms]) => {
      globalThis.__raf ??= globalThis.requestAnimationFrame; globalThis.__timers = h ? ms : 0; globalThis.__waiting ??= [];
      globalThis.requestAnimationFrame = h ? (f) => { globalThis.__waiting.push(f); return 0; } : globalThis.__raf;
      if (!h) for (const f of globalThis.__waiting.splice(0)) globalThis.__raf(f);
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => h });
      document.dispatchEvent(new Event('visibilitychange'));
    }, [hidden, w.ms]);
  }
  if (LATE && verdict === 'PASS' && !late && Date.now() - passAt > LATE * 1000) late = await open(PLAYERS);
  if (late) {
    const n = lines.filter(l => l.startsWith(`[${late.tag}]`) && /join refused here|\[lobby\] notice/.test(l)).length;
    if (n > refused) { refused = n; setTimeout(() => late.page.keyboard.press('Enter', { delay: 150 }).catch(() => {}), 5000); }
  }
  if (verdict) continue;
  if (/FAIL:/.test(all)) verdict = 'FAIL (a game reported FAIL)';
  const started = games.filter(g => new RegExp(`^\\[${g.tag}\\].*race start received`, 'm').test(all)).length;
  if (started === games.length) {
    // the cars move: the last monitor line of each game shows every car with a slice > 20
    // any such line, not the last one: a game that is back in its menus prints rubbish there
    const ok = games.every(g => [...all.matchAll(new RegExp(`^\\[${g.tag}\\].*car slices(.*)$`, 'gm'))].some(m => {
      const sl = [...m[1].matchAll(/ \d+:(-?\d+)/g)].map(x => +x[1]);
      return sl.length >= games.length && sl.every(v => v > 20);
    }));
    // career (--mode 2): the whole tournament, up to the server's final table
    // + every game counted the last race in its own career (nettest.c career_apply)
    const careerDone = () =>
      games.every(g => new RegExp(`^\\[${g.tag}\\].*career: event \\d+ race (\\d+)/\\1 `, 'm').test(all));
    // hot pursuit (--mode 3, PUR-W): every game judged a wanted racer (or its player is a cop: NETTEST_CAR / NETTEST_CAR_J
    // "cop ...") and the joiners moved the host's cops
    const pursuitDone = () =>
      games.every(g => new RegExp(`^\\[${g.tag}\\].*(PUR3 pursuit: car \\d+ wanted|PUR9 player cop: .* HumanCop)`, 'm').test(all)) &&
      games.filter(g => g.tag !== 'H').every(g => new RegExp(`^\\[${g.tag}\\].*NET2: \\d+ cop packets from the host applied`, 'm').test(all));
    if (ok && (MODE !== '2' || careerDone()) && (MODE !== '3' || pursuitDone()) && wheelDone) { verdict = 'PASS'; passAt = Date.now(); console.log('PASS (holding ' + HOLD + ' s)'); }
  }
}
if (verdict === 'PASS' && lines.some(l => /\bTRAP\b/.test(l))) verdict = 'FAIL (a game crashed)';
console.log(verdict || 'FAIL (timeout)');
await browser.close();
srv.kill();
process.exit(verdict === 'PASS' ? 0 : 1);
