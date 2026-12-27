// The game in a browser that gives it no storage (web/src/host/storage.ts), docs/tasks/ON3-online-overlay.md "No storage".
//   node web/tools/no_storage_test.mjs [--case private,worker,slow,silent] [--port 8190] [--wasm out/web_hp] [--mod out/mod_on3] [--shots out/ns]
//   node web/tools/no_storage_test.mjs --firefox private|reload [--window]      the installed Firefox with a profile of its own (WebDriver BiDi)
// Headless Chrome, all cases at once: private = every call refused (what Firefox does in a private window): a new player gets to the menus, is told, drives
// a race, and nothing of him is in the browser's storage; worker = refused in the I/O worker only; slow = the first call never answers, the second does: an ordinary game; silent = none does.
// Firefox: private = a real private window; without --window it has no WebGPU, so the game's files open and the page ends with "no WebGPU adapter" in words.
// reload = an ordinary window, the page loaded again and again while the game runs: how long the storage takes.
import { chromium } from 'playwright-core';
import { spawn, execFileSync } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import os from 'node:os';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8190), SHOTS = arg('shots', ''), FF = arg('firefox', ''), T0 = Date.now(), secs = () => ((Date.now() - T0) / 1000).toFixed(1);
const file = fs.createWriteStream(path.resolve(ROOT, arg('log', `out/no_storage${FF ? '_ff_' + FF : ''}.log`))), errors = path.join(os.tmpdir(), `no_storage_${PORT}.log`);
fs.rmSync(errors, { force: true });
const lines = [], sleep = ms => new Promise(r => setTimeout(r, ms));
const say = s => { console.log(`[${secs()}] ${s}`); file.write(`[${secs()}] ## ${s}\n`); };
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--error-log', errors, '--wasm', path.resolve(ROOT, arg('wasm', 'out/web_hp')),
  '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3')), '--addons', arg('addons', 'M:/Games/nfs5-web/out/addon_cars'), '--logs', path.resolve(ROOT, 'out/online_nostorage')], { stdio: ['ignore', 'pipe', 'pipe'] });
let buf = '';
const feed = d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { const l = buf.slice(0, i).trimEnd(); buf = buf.slice(i + 1); lines.push(l); file.write(`[${secs()}] ${l}\n`); } };
srv.stdout.on('data', feed); srv.stderr.on('data', feed);
async function line(re, s, from = 0) {
  for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(50)) { const i = lines.findIndex((l, k) => k >= from && re.test(l)); if (i >= 0) return lines[i]; }
  throw new Error(`no line ${re} in ${s} s`);
}
const url = (tag, more = '') => `http://127.0.0.1:${PORT}/?log=1&online=1&tag=${tag}${more}`;
const check = (ok, what) => { if (!ok) throw new Error(what); };

// what the browser does with navigator.storage.getDirectory(), put before the page's script and before the worker's
const REFUSE = `navigator.storage.getDirectory = () => Promise.reject(new DOMException('Security error when calling GetDirectory', 'SecurityError'));`;
const SILENT = `navigator.storage.getDirectory = () => new Promise(() => {});`;
const SLOW = `{ const real = navigator.storage.getDirectory.bind(navigator.storage); let n = 0; navigator.storage.getDirectory = () => n++ ? real() : new Promise(() => {}); }`;
const CASES = {
  private: { page: REFUSE, worker: REFUSE, toast: /^Private window or blocked cookies: your progress will not be saved/, log: /the browser's storage: refused, SecurityError/ },
  worker: { page: '', worker: REFUSE, toast: /^Private window or blocked cookies: your progress will not be saved/, log: /storage in the I\/O worker: refused/ },
  slow: { page: SLOW, worker: '', toast: null, log: /has not answered for 15 s, asked again/ },
  silent: { page: SILENT, worker: SILENT, toast: /^The browser's storage does not answer: your progress will not be saved/, log: /the browser's storage: late, no answer in 40 s/ },
};
async function chromeCase(browser, name) {
  const c = CASES[name], ctx = await browser.newContext({ viewport: { width: 1280, height: 960 } }), page = await ctx.newPage(), t = `^\\[${name}\\].*`, at0 = Date.now();
  await page.addInitScript(() => localStorage.setItem('nfs5.online', JSON.stringify({ yes: false })));      // (the overlay's first question was answered: it is only used to leave the race)
  if (c.page) await page.addInitScript(c.page);
  if (c.worker) await ctx.route('**/host/io-worker.js', async r => { const a = await r.fetch(); await r.fulfill({ response: a, body: c.worker + '\n' + await a.text() }); });
  const widgets = () => page.evaluate(() => globalThis.nfs5TextFields?.(true) ?? []);
  const click = async (x, y) => { const b = await page.locator('canvas').boundingBox(); await page.mouse.move(b.x + x / 640 * b.width - 3, b.y + y / 480 * b.height); await page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay: 250 }); };
  const press = async cmd => { for (const end = Date.now() + 12000; Date.now() < end; await sleep(300)) { const w = (await widgets()).find(x => x.cmd === cmd); if (w) { await click(w.x + w.w / 2, w.y + w.h / 2); return; } } throw new Error(`no button ${cmd}`); };
  const answer = async id => { for (const end = Date.now() + 12000; Date.now() < end; await sleep(200)) {
    const p = await page.evaluate(id => { const m = new DataView(globalThis.game.memory.buffer), u = a => m.getUint32(a, true), l = u(0x69A05C);
      for (let e = u(l); e < u(l + 4); e += 4) { const d = u(e); if (!d || !m.getUint8(d + 0xd8) || u(d + 0xdc) !== 255) continue; const ch = u(d + 0xd4);
        for (let c = u(ch); c < u(ch + 4); c += 4) { const b = u(c); if (u(b) === 0x5ba108 && u(b + 0xf0) === id) return [m.getInt32(b + 0xdc, true) + m.getInt32(b + 0xd4, true) + m.getFloat32(b + 0xe4, true) / 2, m.getInt32(b + 0xe0, true) + m.getInt32(b + 0xd8, true) + m.getFloat32(b + 0xe8, true) / 2]; } }
      return null; }, id).catch(() => null); if (p) { await click(p[0], p[1]); return; } } throw new Error('no window with ' + id); };
  await page.goto(url(name));
  await line(new RegExp(t + c.log.source), 60); const said = ((Date.now() - at0) / 1000).toFixed(1);
  await line(new RegExp(t + 'at other selectname'), 90);
  const toast = await page.evaluate(() => { const e = document.getElementById('toast'); return e.classList.contains('on') ? e.textContent : ''; });
  if (SHOTS) await page.screenshot({ path: path.resolve(ROOT, `${SHOTS}_${name}.png`) });
  check(c.toast ? c.toast.test(toast) : !toast, `${name}: the player reads "${toast}"`);
  // a new player, up to the main menu; is he in the browser's storage
  await sleep(900); if (!(await widgets()).some(x => x.cmd === 'CREATEPLAYERDONE')) { await press('CREATEPLAYERENTER'); await sleep(1200); }
  await page.keyboard.type('Bob', { delay: 120 }); await sleep(300); await press('CREATEPLAYERDONE');
  await answer(701); await line(new RegExp(t + 'at menu gamesetup'), 25); await sleep(900);
  if (name === 'private' || name === 'silent') {     // a race with every file from the server and /save in memory, and back
    let m = lines.length; await click(233, 56); await sleep(1300); await press('SETTYPEQUICKRACE'); await line(new RegExp(t + 'at menu quickrace', 'i'), 10, m); await sleep(700);
    m = lines.length; const r0 = Date.now(); await click(355, 468); await line(new RegExp(t + 'at race'), 60, m); const load = ((Date.now() - r0) / 1000).toFixed(1);
    await sleep(12000); if (SHOTS) await page.screenshot({ path: path.resolve(ROOT, `${SHOTS}_${name}_race.png`) });
    const f0 = await page.evaluate(() => globalThis.stats.frames); await sleep(2000); const f1 = await page.evaluate(() => globalThis.stats.frames); check(f1 - f0 > 20, `${name}: ${f1 - f0} frames in 2 s of the race`);
    m = lines.length; await page.evaluate(() => globalThis.overlay.send('quit')); await line(new RegExp(t + 'at menu'), 40, m); say(`${name}: a race (loaded in ${load} s, ${(f1 - f0) / 2} frames/s) and back in the menu`); await sleep(1500);
  }
  const saved = async () => page.evaluate(async () => { const real = Object.getPrototypeOf(navigator.storage).getDirectory; const names = [];
    try { const d = await (await (await real.call(navigator.storage)).getDirectoryHandle('save')).getDirectoryHandle('SaveData'); for await (const [n] of d.entries()) names.push(n); } catch { /* none */ } return names; });
  await sleep(2500); const names = await saved();
  check(c.toast ? !names.some(n => /bob/i.test(n)) : names.some(n => /bob/i.test(n)), `${name}: the browser's save folder has ${JSON.stringify(names)}`);
  check(!lines.some(l => l.startsWith(`[${name}]`) && /TRAP|page error/.test(l)), `${name}: an error in the log`);
  say(`${name}: ok (storage given up or there after ${said} s; told "${toast}"; saved: ${names.join(' ') || 'nothing'})`);
  await ctx.close();
}

/** the installed Firefox through WebDriver BiDi */
async function firefox(prefs) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5ff_')), port = PORT + 500;
  fs.writeFileSync(path.join(dir, 'user.js'), ['browser.shell.checkDefaultBrowser:false', 'datareporting.policy.dataSubmissionEnabled:false', 'app.update.enabled:false', 'browser.aboutwelcome.enabled:false', 'media.volume_scale:"0.0"', ...prefs]
    .map(p => { const i = p.indexOf(':'); return `user_pref("${p.slice(0, i)}",${p.slice(i + 1)});`; }).join('\n'));
  const proc = spawn('C:/Program Files/Mozilla Firefox/firefox.exe', [...(process.argv.includes('--window') ? [] : ['--headless']), '--no-remote', '-profile', dir, '--remote-debugging-port', String(port), '--width', '1000', '--height', '800'], { stdio: 'ignore' });
  let ws; for (let i = 0; i < 60 && !ws; i++) { await sleep(500); ws = await new Promise(r => { const w = new WebSocket(`ws://127.0.0.1:${port}/session`); w.onopen = () => r(w); w.onerror = () => r(null); }); }
  check(ws, 'Firefox does not answer');
  let id = 0; const wait = new Map();
  ws.onmessage = e => { const m = JSON.parse(e.data); const w = wait.get(m.id); if (w) { wait.delete(m.id); m.type === 'error' ? w[1](new Error(m.message)) : w[0](m.result); } };
  const call = (method, params = {}) => new Promise((a, b) => { wait.set(++id, [a, b]); ws.send(JSON.stringify({ id, method, params })); });
  await call('session.new', { capabilities: {} });
  const context = (await call('browsingContext.getTree')).contexts[0].context;
  return { goto: u => call('browsingContext.navigate', { context, url: u, wait: 'interactive' }), reload: () => call('browsingContext.reload', { context, wait: 'none' }),
    eval: async x => (await call('script.evaluate', { expression: x, target: { context }, awaitPromise: true })).result?.value,
    shot: async f => fs.writeFileSync(f, Buffer.from((await call('browsingContext.captureScreenshot', { context })).data, 'base64')),
    close: async () => { try { await Promise.race([call('browser.close'), sleep(3000)]); } catch { /* gone */ } await sleep(1500); try { execFileSync('taskkill', ['/PID', String(proc.pid), '/T', '/F'], { stdio: 'ignore' }); } catch { /* ended by itself */ }
      await sleep(500); try { fs.rmSync(dir, { recursive: true, force: true, maxRetries: 5, retryDelay: 500 }); } catch { /* in use */ } } };
}

let bad = '', browser = null, fx = null;
try {
  await sleep(900);
  if (!FF) {
    browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
      args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
    const r = await Promise.allSettled(arg('case', Object.keys(CASES).join(',')).split(',').map(async (n, i) => { await sleep(i * 1500); return chromeCase(browser, n); }));
    for (const x of r) if (x.status === 'rejected') { bad += x.reason.message + '; '; say('FAILED: ' + x.reason.message.slice(0, 300)); }
  } else if (FF === 'private') {
    fx = await firefox(['browser.privatebrowsing.autostart:true']);
    await fx.goto(url('ff')); say((await line(/the browser's storage: refused|page error/, 40)).slice(0, 200));
    if (process.argv.includes('--window')) {
      await line(/^\[ff\].*at other selectname/, 90); const toast = await fx.eval(`document.getElementById('toast').classList.contains('on') ? document.getElementById('toast').textContent : ''`);
      say(`the first menu; the player reads "${toast}"`); if (SHOTS) await sleep(6000), await fx.shot(path.resolve(ROOT, `${SHOTS}_firefox.png`)); check(/^Private window/.test(toast), 'no warning');
    } else {
      say((await line(/\[page error\]/, 60)).slice(0, 200)); await sleep(700); const e = fs.readFileSync(errors, 'utf8').trim(); say('the report: ' + e.slice(0, 260)); check(/no WebGPU adapter/.test(e), 'the report has no words');
    }
  } else {
    fx = await firefox([]); await fx.goto(url('ff'));
    for (let i = 0, m = 0; i < +arg('times', 8); i++) {
      const t = Date.now(); await line(/^\[ff\].*Porsche|^\[ff\] \[\d+\]/, 80, m); const ms = Date.now() - t;
      const odd = lines.slice(m).filter(l => /\[save\]|did not open/.test(l)).map(l => l.slice(0, 160)); say(`load ${i + 1}: the game's first line after ${ms} ms ${odd.join(' | ')}`);
      await sleep([300, 1500, 4000, 9000][i % 4]); m = lines.length; await fx.reload();
    }
  }
} catch (e) { bad = e.message; say('FAILED: ' + e.message.slice(0, 400)); }
await fx?.close(); await browser?.close(); srv.kill(); fs.rmSync(errors, { force: true });
say(bad ? 'FAIL' : 'PASS'); setTimeout(() => process.exit(bad ? 1 : 0), 300);
