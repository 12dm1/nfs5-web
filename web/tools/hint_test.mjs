// HINT1: what a player reads when the game cannot start or its graphics card stops (web/src/cannot.ts), in headless Chrome and Edge.
//   node web/tools/hint_test.mjs [--part fake|real] [--port 8300] [--wasm out/web_hp] [--mod out/mod_on3] [--shots <folder>]
// fake: a browser that lacks one thing or fails at one place, by its user agent.  real: Chrome without its GPU, Edge with the WebAssembly interpreter
// of its enhanced security, the card lost in the menu and Reload, and a start with nothing wrong.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs'; import os from 'node:os'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..'), arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PART = arg('part', 'fake'), PORT = +arg('port', 8300), SHOTS = arg('shots', ''), TMP = fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5-hint-')), ERRORS = path.join(TMP, 'error.log');
let bad = 0; const check = (ok, what) => { console.log(`${ok ? 'PASS' : 'FAIL'}  ${what}`); if (!ok) bad++; }, sleep = ms => new Promise(r => setTimeout(r, ms));
let out = ''; const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web_hp')), '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3')),
  '--addons', arg('addons', 'M:/Games/nfs5-web/out/addon_cars'), '--error-log', ERRORS], { stdio: ['ignore', 'pipe', 'pipe'] });
srv.stdout.on('data', d => { out += d; }); srv.stderr.on('data', d => { out += d; }); for (let i = 0; i < 80 && !/nfs5-web on/.test(out); i++) await sleep(100);
const GPU = ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio'], CHROME = 'C:/Program Files/Google/Chrome/Application/chrome.exe', EDGE = 'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe';
const reports = () => { try { return fs.readFileSync(ERRORS, 'utf8').trim().split('\n').map(l => JSON.parse(l)); } catch { return []; } };
const read = page => page.evaluate(() => { const b = document.getElementById('cannot'); if (!b) return null; const r = b.firstElementChild.getBoundingClientRect(), t = b.querySelector('button').getBoundingClientRect();
  return { title: b.querySelector('h1').textContent, text: [...b.querySelectorAll('p:not(.detail)')].map(p => p.textContent).join(' '), detail: b.querySelector('.detail').textContent, status: document.getElementById('status').textContent,
    fits: r.left >= 0 && r.right <= innerWidth && b.scrollWidth <= innerWidth, press: document.elementFromPoint(t.x + t.width / 2, t.y + t.height / 2) === b.querySelector('button') }; });
const wait = async (page, s) => { for (const t = Date.now(); Date.now() - t < s * 1000; await sleep(100)) { const h = await read(page).catch(() => null); if (h) return h; } return null; };
const shot = async (page, n) => { if (SHOTS) { fs.mkdirSync(SHOTS, { recursive: true }); await page.screenshot({ path: path.join(SHOTS, n + '.png') }); } };
/** the window is there, says it, fits the screen, its button can be pressed, the server got the hint's id */
const said = async (page, name, id, title, text, s = 15) => {
  const h = await wait(page, s); await shot(page, name.replace(/\W+/g, '_')); await sleep(300);
  const r = reports().at(-1);
  check(h && title.test(h.title) && text.test(h.text) && !h.status && h.fits && h.press && r?.hint === id, `${name}: ${h ? `"${h.title}" ${h.text.slice(0, 110)}...` : 'no window'} [${r?.hint}]${h && !h.fits ? ' DOES NOT FIT' : ''}`);
  return h;
};
const W10 = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64)', KIT = 'AppleWebKit/537.36 (KHTML, like Gecko)', PHONE = { width: 390, height: 844 };
const noWasm = () => { WebAssembly.validate = () => false; }, noGpu = () => { Object.defineProperty(Navigator.prototype, 'gpu', { get: () => undefined }); }, noCard = () => { GPU.prototype.requestAdapter = async () => null; };
const FAKE = [
  ['old Chrome', 'old', /too old/, /Update the browser/, { ua: `${W10} ${KIT} Chrome/116.0.0.0 Safari/537.36`, init: noWasm }],
  ['old Mac Chrome', 'old', /too old/, /Update the browser.*macOS 12/s, { ua: 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36', init: noWasm }],
  ['Windows 7 Firefox', 'old', /too old/, /Windows 10 or newer/, { ua: 'Mozilla/5.0 (Windows NT 6.1; Win64; x64; rv:109.0) Gecko/20100101 Firefox/115.0', init: noWasm }],
  ['iPhone', 'old', /too old/, /iOS 26/, { ua: 'Mozilla/5.0 (iPhone; CPU iPhone OS 16_5 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/16.5 Mobile/15E148 Safari/604.1', init: noWasm, size: PHONE }],
  ['Mac Safari', 'nogpu', /cannot draw/, /Safari 26/, { ua: 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.5 Safari/605.1.15', init: noGpu }],
  ['in-app browser', 'window', /in this window/, /not inside another app/, { ua: `Mozilla/5.0 (Linux; Android 14; wv) ${KIT} Version/4.0 Chrome/159.0.0.0 Mobile Safari/537.36`, init: () => { Object.defineProperty(globalThis, 'crossOriginIsolated', { value: false }); }, size: PHONE }],
  ['Linux Firefox', 'nogpu', /cannot draw/, /Firefox on Linux/, { ua: 'Mozilla/5.0 (X11; Linux x86_64; rv:162.0) Gecko/20100101 Firefox/162.0', init: noGpu }],
  ['Mac Firefox', 'nogpu', /cannot draw/, /Intel processor.*Chrome.*macOS 12/s, { ua: 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10.15; rv:162.0) Gecko/20100101 Firefox/162.0', init: noGpu }],
  ['Windows no card', 'adapter', /no graphics card/, /chrome:\/\/settings\/system.*driver.*DirectX 12/, { ua: `${W10} ${KIT} Chrome/159.0.0.0 Safari/537.36`, init: noCard }],
  ['Opera no card', 'adapter', /no graphics card/, /opera:\/\/settings\/system/, { ua: `${W10} ${KIT} Chrome/158.0.0.0 Safari/537.36 OPR/142.0.0.0`, init: noCard }],
  ['Android no card', 'adapter', /no graphics card/, /Android 12/, { ua: `Mozilla/5.0 (Linux; Android 10; K) ${KIT} Chrome/159.0.0.0 Mobile Safari/537.36`, init: noCard, size: { width: 780, height: 360 } }],
  ['Edge interpreter', 'strict', /enhanced security/, /for this site/, { ua: `${W10} ${KIT} Chrome/159.0.0.0 Safari/537.36 Edg/159.0.0.0`, init: () => { WebAssembly.compileStreaming = async () => { throw new WebAssembly.CompileError('WebAssembly.compileStreaming(): Compiling function #9520:"guest_main_thread" failed: exnref not supported by the Wasm interpreter @+18698046'); }; } }],
  ['Edge strict at once', 'strict', /Edge.*security/, /for this site/, { ua: `${W10} ${KIT} Chrome/159.0.0.0 Safari/537.36 Edg/159.0.0.0`, init: noWasm }],
  ['Chrome strict', 'strict', /security setting/, /another browser/, { ua: `${W10} ${KIT} Chrome/159.0.0.0 Safari/537.36`, init: noWasm }],
  ['no memory', 'memory', /memory/, /Close other tabs/, { init: () => { WebAssembly.Memory = class { constructor() { throw new RangeError('WebAssembly.Memory(): could not allocate memory'); } }; } }],
  ['broken download', 'net', /broke off/, /connection/, { cut: true }],
  ['a proxy answers', 'net', /broke off/, /connection/, { proxy: true }],
  ['card does not start', 'gpu', /did not start/, /driver/, { init: () => { GPUAdapter.prototype.requestDevice = async () => { throw new DOMException("Failed to execute 'requestDevice' on 'GPUAdapter': DynamicLib.Open: dxil.dll Windows Error: 87", 'OperationError'); }; }, s: 40 }],
  ['anything else', 'other', /did not start/, /Report a bug/, { init: () => { const f = fetch; globalThis.fetch = (u, o) => String(u).includes('nfs5.json') ? Promise.reject(new Error('something new')) : f(u, o); } }],
];
try {
  if (PART === 'fake') {
    const browser = await chromium.launch({ executablePath: CHROME, headless: true, args: GPU });
    for (const [name, id, title, text, o] of FAKE) {
      const ctx = await browser.newContext({ viewport: o.size ?? { width: 1280, height: 800 }, ...(o.ua ? { userAgent: o.ua } : {}) }), page = await ctx.newPage();
      if (o.init) await page.addInitScript(o.init); if (o.cut) await page.route('**/nfs5.wasm', r => r.abort('connectionreset')); if (o.proxy) await page.route('**/nfs5.wasm', r => r.fulfill({ status: 502, body: 'x' }));
      await page.goto(`http://127.0.0.1:${PORT}/game`).catch(() => page.goto(`http://127.0.0.1:${PORT}/`)); await said(page, name, id, title, text, o.s); await ctx.close();
    }
    await browser.close();
  } else {
    const none = await chromium.launch({ executablePath: CHROME, headless: true, args: ['--disable-gpu', '--mute-audio'] }), p0 = await none.newPage(); await p0.goto(`http://127.0.0.1:${PORT}/game`); await said(p0, 'real Chrome without a GPU', 'adapter', /no graphics card/, /graphics acceleration/); await none.close();
    if (fs.existsSync(EDGE)) {
      const edge = await chromium.launch({ executablePath: EDGE, headless: true, args: [...GPU, '--js-flags=--wasm-jitless'] }), p1 = await edge.newPage(); await p1.goto(`http://127.0.0.1:${PORT}/game`);
      const h = await wait(p1, 25); console.log(`      Edge ${edge.version()} with the interpreter: ${h ? `"${h.title}" (${h.detail})` : 'the game started, no interpreter in this Edge'}`); if (h) check(reports().at(-1).hint === 'strict' && /Edge/.test(h.title), `real Edge with the interpreter: ${reports().at(-1).hint}`); await shot(p1, 'real_edge'); await edge.close();
    }
    const n = reports().length, chrome = await chromium.launch({ executablePath: CHROME, headless: true, args: GPU }), page = await (await chrome.newContext({ viewport: { width: 1280, height: 800 } })).newPage();
    await page.addInitScript(() => { const r = GPUAdapter.prototype.requestDevice; GPUAdapter.prototype.requestDevice = async function () { return globalThis.dev = await r.apply(this, arguments); }; localStorage.setItem('nfs5.online', JSON.stringify({ yes: false })); });
    await page.goto(`http://127.0.0.1:${PORT}/game`); const menu = async () => { for (let i = 0; i < 300; i++) { if (await page.evaluate(() => (globalThis.stats?.frames ?? 0) > 300 && !!globalThis.nfs5Focus?.().page).catch(() => false)) return true; await sleep(100); } return false; };
    check(await menu() && !await read(page) && reports().length === n, 'a start with nothing wrong: the menu, no window, no report');
    await page.evaluate(() => globalThis.dev.destroy()); await said(page, 'the card lost in the menu', 'lost', /stopped answering/, /Reload the page.*driver/);
    await page.mouse.move(400, 400); check(await page.evaluate(() => getComputedStyle(document.querySelector('#cannot button')).cursor === 'pointer'), 'the mouse can be seen over it');
    await page.keyboard.press('Enter'); await sleep(500); check(await menu() && !await read(page), 'Enter on Reload: the game starts again'); await chrome.close();
  }
} catch (e) { check(false, e.message); }
srv.kill(); await sleep(200); fs.rmSync(TMP, { recursive: true, force: true }); console.log(bad ? `${PART}: ${bad} FAILED` : `${PART}: all passed`); process.exit(bad ? 1 : 0);
