// FPS1: what a race costs, one scene a run: the game thread, the simulation, the page, the GPU (its own clocks), and what the automatic
// measures did. Headless Chrome on the real GPU; the scene's numbers are averages over --secs from --delay after the race's start.
//   node web/tools/race_perf.mjs --name a --scene day|night24|pursuit|online [--track azur] [--role H|J] [--mode 4] [--w 3840 --h 2160]
//        [--hz 60] [--mask 0xF0000] [--page "gpuload=4"] [--env K=V,K=V] [--opp 7] [--secs 15] [--delay 6] [--wasm out/web] [--port 8750]
// --mask: the measured browser's cores (i7-14700KF: 0xFFFF = P, 0xFFF0000 = E); --hz: display frames given to the page at that rate;
// The profile is NetHost of out/save/SaveData (the online tests' one). --shot <file>: the last frame.
// online: two games, the measured one (--role: H made the game and runs its bots, J joined) in a browser of its own, the other one small.
import { chromium } from 'playwright-core';
import { spawn, execFileSync } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.join(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const NAME = arg('name', 'run'), SCENE = arg('scene', 'day'), PORT = +arg('port', 8750), SECS = +arg('secs', 15), DELAY = +arg('delay', 6);
const ONLINE = SCENE === 'online', ROLE = arg('role', 'H'), MODE = arg('mode', '4'), HZ = +arg('hz', 0), MASK = arg('mask', '');
const SEED = 'player.lst,8NetHost.sav,NetHost1.hud,NetHost2.hud';
const EXTRA = arg('env', '').split(',').filter(Boolean), TRACK = arg('track', SCENE === 'night24' ? 'raceway' : 'azur');

const lines = [], t0 = Date.now();
const out = fs.createWriteStream(path.join(ROOT, 'out', `race_perf_${NAME}.log`));
const PERF = path.join(ROOT, 'out', `race_perf_${NAME}.jsonl`); fs.rmSync(PERF, { force: true });
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--perf-log', PERF, ...arg('data-out', fs.existsSync(path.join(ROOT, 'out/mod')) ? '' : 'M:/Games/nfs5-web/out').split(',').filter(Boolean).flatMap(d => ['--mod', d + '/mod', '--addons', d + '/addon_cars', '--music', d + '/save/gamedata/music']), '--dist', path.resolve(arg('dist', path.join(HERE, '../dist'))), '--wasm', arg('wasm', path.join(ROOT, 'out/web'))], { stdio: ['ignore', 'pipe', 'inherit'] });
srv.stdout.on('data', d => { for (const l of d.toString().split('\n')) if (l.trim()) { lines.push([Date.now(), l]); out.write(((Date.now() - t0) / 1000).toFixed(1) + ' ' + l + '\n'); } });
await new Promise(r => setTimeout(r, 800));

const launch = () => chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const browsers = [];
async function open(browser, tag, w, h, env, page_) {
  const page = await (await browser.newContext({ viewport: { width: w, height: h } })).newPage();
  page.on('pageerror', e => lines.push([Date.now(), `[${tag}] [pageerror] ${e.message}`]));
  if (HZ && page_ !== null) await page.addInitScript((hz) => {      // the display's frames at another rate: every callback waits for its turn
    const raf = globalThis.requestAnimationFrame.bind(globalThis); let next = 0, now = 0;      // now: the frame let through, for all its callbacks
    globalThis.requestAnimationFrame = f => { const go = t => {
      if (t !== now) { if (t + 1 < next) return void raf(go); now = t; next = Math.max(next + 1000 / hz, t - 1000 / hz); }
      f(t); }; return raf(go); };
  }, HZ);
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&tag=${tag}&seed=${encodeURIComponent(SEED)}&env=${encodeURIComponent(env.join(','))}${page_ ? '&' + page_ : ''}`);
  return page;
}
const ME = 'M';
const base = ['PERFSTAT=1', 'CUBELOG=1', 'NETTEST_AI=1', 'NETTEST_PROFILE=NetHost', ...EXTRA];
const pageQ = arg('page', '');
let mine;
const measured = async (role) => {
  const env = ONLINE ? [`NETTEST=online-${role === 'H' ? 'host' : 'join'}`, `NETTEST_ACCOUNT=${role === 'H' ? 'hostp' : 'joinp'}`, 'NETTEST_PLAYERS=2', `NETTEST_MODE=${MODE}`,
      'NETTEST_UI=1', `NETTEST_TRACK=${TRACK}`, ...base]
    : ['NETTEST=quickrace', ...(SCENE === 'night24' ? ['NETTEST_24H=1'] : SCENE === 'pursuit' ? ['NETTEST_HP=1'] : []), `NETTEST_OPP=${arg('opp', SCENE === 'pursuit' ? 2 : 7)}`, `NETTEST_PICK=Track1.Track=${TRACK}`, ...base];
  if (MASK) execFileSync('powershell', ['-NoProfile', '-Command', `(Get-Process -Id ${process.pid}).ProcessorAffinity = ${MASK}`]);
  const b = await launch(); browsers.push(b);
  mine = await open(b, ME, +arg('w', 3840), +arg('h', 2160), env, pageQ);
};
const other = async (role) => {
  const env = [`NETTEST=online-${role === 'H' ? 'host' : 'join'}`, `NETTEST_ACCOUNT=${role === 'H' ? 'hostp' : 'joinp'}`, 'NETTEST_PLAYERS=2', `NETTEST_MODE=${MODE}`, 'NETTEST_UI=1',
    'NETTEST_PROFILE=NetHost', `NETTEST_TRACK=${TRACK}`, 'NETTEST_AI=1', 'CUBE=0', 'DRAW_X=1', ...EXTRA.filter(e => e.startsWith('LM_'))];
  const b = await launch(); browsers.push(b);
  await open(b, 'O', 640, 480, env, null);
};
let ok = false;
try {
  if (ONLINE && ROLE === 'J') { await other('H'); await new Promise(r => setTimeout(r, 3000)); }
  await measured(ROLE);
  if (ONLINE && ROLE === 'H') { await new Promise(r => setTimeout(r, 3000)); await other('J'); }
  const AT = new RegExp(`^\\[${ME}\\].*${arg('at', 'interp\\] measured')}`);
  const limit = Date.now() + 240e3;
  let from = 0;
  while (Date.now() < limit && !from) { await new Promise(r => setTimeout(r, 200)); from = lines.find(([, l]) => AT.test(l))?.[0] ?? 0; }
  if (!from) throw new Error('the race never started');
  const a = from + DELAY * 1000, b = a + SECS * 1000 + 600;
  while (Date.now() < b) await new Promise(r => setTimeout(r, 200));
  ok = true;
  const win = lines.filter(([t, l]) => t >= a + 4500 && t <= b && l.startsWith(`[${ME}]`)).map(([, l]) => l);     // each line covers the 5 s before it
  const avg = (re) => { const m = win.map(l => re.exec(l)).filter(Boolean); return m.length ? m[0].slice(1).map((_, i) => m.reduce((s, x) => s + (+x[i + 1]), 0) / m.length) : []; };
  const f = (v, n = 2) => v === undefined || Number.isNaN(v) ? '-' : v.toFixed(n);
  const g = avg(/\[perf game\] ([\d.]+) fps, per frame: work ([\d.]+) ms \(max ([\d.]+)\), wait segment ([\d.]+) ms, wait present ([\d.]+) ms; longest frame ([\d.]+) ms, frames over 25 ms (\d+)/);
  const s = avg(/\[perf sim\] (\d+) steps, ([\d.]+) ms each, (\d+) ms a second/), lp = avg(/most ticks in one pass (\d+)/), pg = avg(/js per frame ([\d.]+) ms/);
  const gp = avg(/\[perf gpu\] \d+x\d+: ([\d.]+) ms a frame \(scene ([\d.]+), cube ([\d.]+), bloom ([\d.]+), present ([\d.]+)\), submit to done ([\d.]+) ms, display frames (\d+)\/s, (\d+)/);
  const size = win.map(l => /\[perf gpu\] (\d+x\d+)/.exec(l)?.[1]).filter(Boolean).pop(), cu = win.filter(l => /\[cube\] \d/.test(l)).map(l => /\[cube\] (\d+) faces every (\d+)/.exec(l)).map(m => m[1] + '/' + m[2]).pop();
  const dr = avg(/last segment (\d+) draws (\d+) verts/);
  console.log(`${NAME.padEnd(22)} ${size} ${f(g[0], 1)} fps | thread ${f(g[1])} ms (seg wait ${f(g[3])}, present wait ${f(g[4])}), longest ${f(g[5], 0)}, >25ms ${f(g[6], 0)} | sim ${f(s[1])} ms x ${f(s[0] / 5, 0)}/s = ${f(s[2], 0)} ms/s, ticks/pass max ${f(lp[0], 0)} | page js ${f(pg[0])} | GPU ${f(gp[0])} (scene ${f(gp[1])} cube ${f(gp[2])} bloom ${f(gp[3])}) done ${f(gp[5], 1)} raf ${f(gp[6], 0)} blocked ${f(gp[7], 0)} | cube ${cu} | ${f(dr[0], 0)} draws ${f(dr[1], 0)} v`);
  const auto = lines.filter(([, l]) => l.startsWith(`[${ME}]`) && /\[draw\] (the|room)|\[carlod\]|\[auto\]|TRAP|pageerror|gpu\] error/.test(l)).map(([t, l]) => `   ${((t - from) / 1000).toFixed(1)} s ${l.slice(0, 200)}`);
  if (auto.length) console.log(auto.slice(-12).join('\n'));
  if (arg('shot', '')) { await mine.screenshot({ path: arg('shot', '') }); }
  // the page's own line about the race (it leaves the race: gpu/perf.ts)
  await mine.goto('about:blank').catch(() => {}); await new Promise(r => setTimeout(r, 700));
  if (fs.existsSync(PERF)) console.log('   ' + fs.readFileSync(PERF, 'utf8').trim());
} catch (e) { console.log(`${NAME} ERROR ${e.message}`); }
for (const b of browsers) await b.close().catch(() => {});
srv.kill(); out.end();
setTimeout(() => process.exit(ok ? 0 : 1), 300);
