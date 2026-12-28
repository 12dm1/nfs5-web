// ERR2: what the site learns from a "Script error." (web/src/errtrace.ts), in headless Chrome that calls itself Safari on an iPhone, and as Chrome.
//   node web/tools/script_error_test.mjs [--port 8340] [--wasm out/web_hp] [--mod out/mod_on3]
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs'; import os from 'node:os'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..'), arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8340), TMP = fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5-scripterr-')), ERRORS = path.join(TMP, 'error.log'), URL0 = `http://127.0.0.1:${PORT}`;
let bad = 0; const check = (ok, what) => { console.log(`${ok ? 'PASS' : 'FAIL'}  ${what}`); if (!ok) bad++; }, sleep = ms => new Promise(r => setTimeout(r, ms));
let out = ''; const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web_hp')), '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3')),
  '--addons', arg('addons', 'M:/Games/nfs5-web/out/addon_cars'), '--error-log', ERRORS], { stdio: ['ignore', 'pipe', 'pipe'] });
srv.stdout.on('data', d => { out += d; }); srv.stderr.on('data', d => { out += d; }); for (let i = 0; i < 80 && !/nfs5-web on/.test(out); i++) await sleep(100);
const lines = () => { try { return fs.readFileSync(ERRORS, 'utf8').trim().split('\n').filter(Boolean).map(l => JSON.parse(l)); } catch { return []; } }, reports = () => lines().filter(r => r.kind !== 'after'), afters = () => lines().filter(r => r.kind === 'after');
const next = async (n, s = 4) => { for (const t = Date.now(); Date.now() - t < s * 1000 && reports().length <= n; await sleep(50)); return reports()[n]; };
const IPHONE = 'Mozilla/5.0 (iPhone; CPU iPhone OS 26_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Mobile/15E148 Safari/604.1';
// a script of another site, as an extension or the app around the page would bring it: the browser hides its exceptions
const THEIRS = { '/load.js': 'throw new TypeError("their secret");', '/tap.js': 'window.addEventListener("their-tap", function theirTap() { null.theirField; });' };
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true, args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio'] });
async function open(ua) {
  const ctx = await browser.newContext({ viewport: { width: 844, height: 390 }, bypassCSP: true, ...(ua ? { userAgent: ua } : {}) }), page = await ctx.newPage();
  await page.route('http://theirs.test/**', r => r.fulfill({ contentType: 'text/javascript', headers: { 'Cross-Origin-Resource-Policy': 'cross-origin' }, body: THEIRS[new URL(r.request().url()).pathname] ?? '' }));
  await page.goto(`${URL0}/game?online=0`).catch(() => page.goto(`${URL0}/?online=0`));
  for (let i = 0; i < 300 && !(await page.evaluate(() => (globalThis.stats?.frames ?? 0) > 60).catch(() => false)); i++) await sleep(100);
  return { ctx, page, frames: () => page.evaluate(() => globalThis.stats?.frames ?? 0), theirs: f => page.evaluate(f => new Promise(res => { const s = document.createElement('script'); s.src = 'http://theirs.test' + f; s.onload = s.onerror = () => res(0); document.head.append(s); }), f) };
}
try {
  const [a, b] = await Promise.all([open(IPHONE), open('')]);
  check(await a.frames() > 60 && await b.frames() > 60, `the game runs as an iPhone and as Chrome (${await a.frames()}, ${await b.frames()} frames)`);
  check(reports().length === 0, `a normal start sends nothing (${reports().length})`);
  let n = reports().length, r;
  // 1: a listener of our own page
  await a.page.evaluate(() => { window.addEventListener('ours', function ourListener() { throw new RangeError('ours broke'); }); setTimeout(() => window.dispatchEvent(new Event('ours')), 0); });
  r = await next(n++); check(r?.kind === 'exception' && /RangeError: ours broke/.test(r.msg) && /ourListener/.test(r.msg) && /^in ours; Safari; foreign scripts: none/.test(r.more), `our own exception: ${r?.msg?.slice(0, 90)} | ${r?.more}`);
  // 2: a listener of a foreign script: without the wrapper it is "Script error." (4), with it the text and the stack are there
  await a.theirs('/tap.js'); await a.page.mouse.click(5, 5); await a.page.evaluate(() => { setTimeout(() => window.dispatchEvent(new Event('their-tap')), 0); });
  r = await next(n++); check(r && /theirField/.test(r.msg) && /theirTap/.test(r.msg) && /in their-tap/.test(r.more) && /other site 1/.test(r.more) && /player: \w+ \d+ ms before/.test(r.more), `a foreign listener: ${r?.msg?.slice(0, 130)} | ${r?.more}`);
  // 3: a foreign script that breaks outside of any callback: nothing to catch, and the report says so
  await a.theirs('/load.js');
  r = await next(n++); check(r?.msg === 'Script error.' && /^not in a callback of the page/.test(r.more) && /other site 2/.test(r.more), `a foreign script at its load: ${r?.msg} | ${r?.more}`);
  // 4: did it hurt
  for (let i = 0; i < 70 && !afters().length; i++) await sleep(100);
  const f = +/^(\d+) frames in the 5 s/.exec(afters()[0]?.msg)?.[1]; check(f > 50, `5 s later: ${afters()[0]?.msg}`);
  await sleep(900); check(afters().length === 1 && reports().length === n, 'one such line for a page, not one for each error');
  // 5: a listener taken away is away, one added twice runs once
  const c = await a.page.evaluate(() => { let n = 0; const l = () => { n++; }; const go = () => window.dispatchEvent(new Event('cnt')); window.addEventListener('cnt', l); window.addEventListener('cnt', l); go(); window.removeEventListener('cnt', l); go(); window.addEventListener('cnt', l, { once: true }); go(); go(); return n; });
  check(c === 2, `listeners are added once and taken away (${c} of 2 calls)`);
  // 6: Chrome is as it was
  check(await b.page.evaluate(() => /native code/.test(String(setTimeout)) && /native code/.test(String(EventTarget.prototype.addEventListener))), 'nothing is wrapped in Chrome');
  check(await a.page.evaluate(() => !/native code/.test(String(EventTarget.prototype.addEventListener))), 'and it is wrapped on the iPhone');
  n = reports().length; await b.theirs('/load.js'); r = await next(n++); check(r?.msg === 'Script error.' && /^foreign scripts: other site 1/.test(r.more), `Chrome: ${r?.msg} | ${r?.more}`);
  await b.theirs('/tap.js'); await b.page.evaluate(() => { setTimeout(() => window.dispatchEvent(new Event('their-tap')), 0); }); r = await next(n++); check(r?.msg === 'Script error.', `the same foreign listener in Chrome, not wrapped, is hidden: ${r?.msg}`);
  await b.page.evaluate(() => { setTimeout(function late() { throw new Error('in Chrome'); }, 0); }); r = await next(n++); check(/Error: in Chrome/.test(r?.msg) && /late/.test(r?.msg), `Chrome, our own: ${r?.msg?.slice(0, 80)}`);
  const f0 = await a.frames(); await sleep(1000); check(await a.frames() - f0 > 10, 'the game still draws after all of it');
} catch (e) { check(false, String(e?.stack ?? e).slice(0, 400)); }
await browser.close(); srv.kill(); console.log(bad ? `${bad} FAILED` : 'ALL PASS'); process.exitCode = bad ? 1 : 0;
