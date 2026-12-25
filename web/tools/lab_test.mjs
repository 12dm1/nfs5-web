// lab_test.mjs: online_test.mjs with a network of its own for every game and actions on a time line. Copied into <lab>/web/tools/ (mk: cp).
//   node web/tools/lab_test.mjs --port 8500 --mode 0..4 --players 2 --seconds 200 --hold 40 --env K=V,.. --env-J1 K=V+with+spaces
//        --server-args "..." --timed <file> --separate --net "J1:70 20 1 0" --do "<tag>@<when>=<action>;..."
//   <tag>  H, J1, J2 .. or S (the server) or * (every game)
//   <when> P+20 = seconds after PASS; T+30 = after the test's start; /regex/+2 = that long after the first line of the log that matches
//   <action> freeze 5 | cut | dead 10 | half 10 | refuse 10  (tools/netproxy.mjs)   net <ms> <jitter> <loss %> <kbps> (each way)
//          up ... | down ... (one way)   hide <timer ms> | show | close | reload | key Enter | text <words> | shot
//          restart | stop | start (S only)
//   --net  the same "net" from the beginning, per game: "J1:70 20 1 0;H:20 5 0 0"
//   --separate  a browser process of its own per game (CPU limits); its pid is printed
// The log is as online_test's (S\net2\tools\*.py read it); --timed writes the same lines with the seconds since the start in front.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { makeProxy } from './netproxy.mjs';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; }, has = n => process.argv.includes('--' + n);
const SECONDS = +arg('seconds', 200), PORT = +arg('port', 8500), PLAYERS = +arg('players', 2), MODE = arg('mode', ''), EXTRA = arg('env', ''), HOLD = +arg('hold', 0);
const SEED = arg('seed', 'player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud'), OPEN_GAP = +arg('gap', 3000);
const T0 = Date.now(), lines = [], timed = arg('timed', '') ? fs.createWriteStream(arg('timed', '')) : null;
const say = l => { lines.push(l); console.log(l); if (timed) timed.write(((Date.now() - T0) / 1000).toFixed(2).padStart(8) + ' ' + l + '\n'); };
let srv = null;
function startServer() {
  srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--mod', 'M:/Games/nfs5-web/out/mod', '--addons', 'M:/Games/nfs5-web/out/addon_cars',
    '--music', 'M:/Games/nfs5-web/out/save/gamedata/music', '--wasm', path.join(HERE, '../../out/web_hp'), ...arg('server-args', '').split(' ').filter(Boolean)], { stdio: ['ignore', 'pipe', 'inherit'] });
  let part = '';
  srv.stdout.on('data', d => { part += d; const a = part.split('\n'); part = a.pop(); for (const l of a) if (l.trim()) say(l.replace(/\r$/, '')); });
}
startServer();
await new Promise(r => setTimeout(r, 1000));
const launch = () => chromium.launch({ executablePath: arg('chrome', 'C:/Program Files/Google/Chrome/Application/chrome.exe'), headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
let shared = has('separate') ? null : await launch();
const browsers = shared ? [shared] : [], games = [];
async function open(i) {
  const role = i === 0 ? 'online-host' : 'online-join', tag = i === 0 ? 'H' : `J${i}`;
  const env = [`NETTEST=${role}`, 'NETTEST_AI=1', `NETTEST_ACCOUNT=${i === 0 ? 'host' : 'joiner' + i}`, `NETTEST_PLAYERS=${PLAYERS}`, 'NETTEST_UI=1', 'NETTEST_PROFILE=NetHost',
    ...(MODE !== '' ? [`NETTEST_MODE=${MODE}`] : []), ...(EXTRA ? EXTRA.split(',') : []), ...(arg('env-' + tag, '') ? arg('env-' + tag, '').replaceAll('+', ' ').split(',') : [])].join(',');
  let b = shared; if (!b) { b = await launch(); browsers.push(b); }
  const proxy = await makeProxy(PORT);
  const m = arg('net', '').split(';').find(x => x.startsWith(tag + ':')); if (m) proxy.net(...m.split(':')[1].trim().split(/\s+/).map(Number));
  const ctx = await b.newContext({ viewport: { width: 1280, height: 960 }, bypassCSP: true });
  const page = await ctx.newPage();
  page.on('pageerror', e => say(`[${tag} pageerror] ${e.message}`));
  page.on('console', x => { if (x.type() === 'error') say(`[${tag} console] ${x.text()}`); });
  const url = `http://127.0.0.1:${PORT}/?log=1&nocloud=1&tag=${tag}&env=${encodeURIComponent(env)}&seed=${encodeURIComponent(SEED)}&lan=${encodeURIComponent(`ws://127.0.0.1:${proxy.port}/lan`)}`;
  if (/hide/.test(arg('do', ''))) await page.addInitScript(() => { const every = globalThis.setInterval;
    globalThis.setInterval = (f, ms, ...a) => { let last = 0; return every(() => { const now = performance.now(); if (globalThis.__timers && now - last < globalThis.__timers) return; last = now; f(...a); }, ms); }; });
  await page.goto(url);
  say(`[lab] ${tag} opened, proxy ${proxy.port}`);
  return { tag, page, proxy, ctx };
}
const acts = arg('do', '').split(';').map(x => x.trim()).filter(Boolean).map(x => {
  const m = /^(\S+?)@(P|T|\/.*?\/)\+?([\d.]*)=(.*)$/.exec(x); if (!m) throw new Error('bad --do ' + x);
  return { tag: m[1], base: m[2], after: +m[3] || 0, what: m[4].trim(), done: false, text: x }; });
async function act(a) {
  say(`[lab] ACTION ${a.tag} ${a.what}`);
  const [cmd, ...r] = a.what.split(/\s+/), n = r.map(Number);
  if (a.tag === 'S') { if (cmd !== 'start') { srv.kill(); await new Promise(z => srv.on('exit', z)); } if (cmd !== 'stop') { await new Promise(z => setTimeout(z, 1000 * (n[0] || 0))); startServer(); } return; }
  for (const g of games) if (a.tag === '*' || g.tag === a.tag) {
    if (['net', 'freeze', 'cut', 'dead', 'half', 'refuse'].includes(cmd)) g.proxy[cmd](...n);
    else if (cmd === 'up' || cmd === 'down') g.proxy.set({ [cmd]: { ms: n[0] || 0, jitter: n[1] || 0, loss: n[2] || 0, kbps: n[3] || 0 } });
    else if (cmd === 'close') await g.page.close();
    else if (cmd === 'reload') await g.page.reload();
    else if (cmd === 'key') await g.page.keyboard.press(r[0], { delay: 150 });
    else if (cmd === 'text') await g.page.keyboard.type(r.join(' '), { delay: 60 });
    else if (cmd === 'shot') await g.page.screenshot({ path: `${arg('timed', 'lab')}.${g.tag}.${((Date.now() - T0) / 1000).toFixed(0)}.png` }).catch(e => say('[lab] no shot ' + e.message));
    else if (cmd === 'hide' || cmd === 'show') await g.page.evaluate(([h, ms]) => {
      globalThis.__raf ??= globalThis.requestAnimationFrame; globalThis.__timers = h ? ms : 0; globalThis.__waiting ??= [];
      globalThis.requestAnimationFrame = h ? f => { globalThis.__waiting.push(f); return 0; } : globalThis.__raf;
      if (!h) for (const f of globalThis.__waiting.splice(0)) globalThis.__raf(f);
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => h }); document.dispatchEvent(new Event('visibilitychange')); }, [cmd === 'hide', n[0] || 0]);
    else say('[lab] unknown action ' + cmd);
  }
}
const seen = new Map(); let passAt = 0, scanned = 0;
const tick = setInterval(() => {
  for (; scanned < lines.length; scanned++) for (const a of acts) if (a.base[0] === '/' && !seen.has(a) && !lines[scanned].startsWith('[lab]') && new RegExp(a.base.slice(1, -1)).test(lines[scanned])) seen.set(a, Date.now());
  for (const a of acts) { if (a.done) continue;
    const from = a.base === 'T' ? T0 : a.base === 'P' ? passAt : seen.get(a);
    if (from && Date.now() - from >= a.after * 1000) { a.done = true; void act(a).catch(e => say('[lab] action failed: ' + e.message)); } }
}, 100);
for (let i = 0; i < PLAYERS; i++) { games.push(await open(i)); await new Promise(r => setTimeout(r, OPEN_GAP)); }
let verdict = null;
while (Date.now() - T0 < SECONDS * 1000 && !(verdict && Date.now() - passAt > HOLD * 1000)) {
  await new Promise(r => setTimeout(r, 1000));
  if (verdict) continue;
  const all = lines.join('\n');
  if (games.every(g => new RegExp(`^\\[${g.tag}\\].*race start received`, 'm').test(all)) &&
      games.every(g => [...all.matchAll(new RegExp(`^\\[${g.tag}\\].*car slices(.*)$`, 'gm'))].some(m => { const sl = [...m[1].matchAll(/ \d+:(-?\d+)/g)].map(x => +x[1]); return sl.length >= games.length && sl.every(v => v > 20); }))) {
    verdict = 'RACING'; passAt = Date.now(); say(`PASS (the race runs on every PC; holding ${HOLD} s)`); }
}
clearInterval(tick);
for (const g of games) say(`[lab] ${g.tag} network: ${JSON.stringify(g.proxy.stats)}`);
if (lines.some(l => /\bTRAP\b/.test(l))) say('[lab] A GAME CRASHED (TRAP)');
if (!verdict) say('FAIL (timeout: no race)');
for (const b of browsers) await b.close().catch(() => {});
for (const g of games) g.proxy.close();
srv.kill(); timed?.end(); setTimeout(() => process.exit(verdict ? 0 : 1), 300);
