// FULL1: F11 is the browser's, the line about it at the start, the HUD size of the Mods window in a race (headless Chrome, a quick race).
//   node web/tools/full_test.mjs [--port 8610] [--wasm out/web] [--mod out/mod_on3] [--shots <folder>] [--hud extra]
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8610), SHOTS = arg('shots', ''), HUD = arg('hud', 'extra');
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web')), '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3'))], { stdio: ['ignore', 'pipe', 'pipe'] });
const lines = []; let buf = '', bad = 0;
const feed = d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { lines.push(buf.slice(0, i).trimEnd()); buf = buf.slice(i + 1); } };
srv.stdout.on('data', feed); srv.stderr.on('data', feed);
const sleep = ms => new Promise(r => setTimeout(r, ms));
const check = (name, ok, more = '') => { console.log(`${ok ? 'PASS' : 'FAIL'} ${name}${ok ? '' : ' ' + more}`); if (!ok) bad++; };
const until = async (f, s) => { for (const end = Date.now() + s * 1000; Date.now() < end; await sleep(100)) if (await f().catch(() => false)) return true; return false; };
await sleep(800);
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const open = async (o, env) => {
  const c = await browser.newContext(o), p = await c.newPage(); p.on('pageerror', e => { lines.push('pageerror ' + e.message); });
  await p.addInitScript(h => { localStorage.setItem('nfs5.online', '{"yes":false,"join":false,"races":false}'); if (h !== 'normal') localStorage.setItem('nfs5.mods', JSON.stringify({ hud: h })); }, HUD);
  await p.goto(`http://127.0.0.1:${PORT}/?log=1&tag=A&env=${encodeURIComponent(env)}`); return p;
};
const u32 = (p, a) => p.evaluate(a => new DataView(globalThis.game.memory.buffer).getUint32(a, true), a);
const hint = p => p.locator('#fullhint.on');
try {
  const phone = await open({ viewport: { width: 740, height: 360 }, screen: { width: 740, height: 360 }, hasTouch: true, isMobile: true }, '');
  await sleep(1500); check('no line on a phone', !await phone.locator('#fullhint').count()); await phone.close();
  const o = { viewport: { width: 1280, height: 720 }, screen: { width: 1920, height: 1080 } };
  const p2 = await open(o, ''); check('the line at the start', await until(() => hint(p2).isVisible(), 4), await p2.locator('#fullhint').count());
  check('its words', await p2.locator('#fullhint').innerText() === 'Press F11 for full screen', await p2.locator('#fullhint').innerText());
  if (SHOTS) { await sleep(500); await p2.screenshot({ path: path.join(SHOTS, 'hint.png') }); }
  await p2.setViewportSize({ width: 1920, height: 1080 }); check('gone in full screen', await until(async () => !await p2.locator('#fullhint').count(), 2)); await p2.close();

  const p = await open(o, 'NETTEST=quickrace,NETTEST_OPP=5,NETTEST_LAPS=2,TIMESCALE=2');
  await p.evaluate(() => { window.took = []; addEventListener('keydown', e => setTimeout(() => window.took.push([e.code, e.defaultPrevented]))); });
  check('a race', await until(async () => await u32(p, 0x5E8AE8) >= 6 && await u32(p, await u32(p, 0x6CE480) + 0xB54) > 40, 75), lines.slice(-3).join(' | '));
  check('the line goes by itself', !await p.locator('#fullhint').count());
  const DIST = 0x657D70, before = await u32(p, DIST), far = await u32(p, 0x6197CC);
  for (let i = 0; i < 3; i++) { await p.keyboard.press('F11', { delay: 120 }); await sleep(250); }
  await p.keyboard.press('F9', { delay: 60 });
  check('F11 leaves the draw distance', await u32(p, DIST) === before, `${before} -> ${await u32(p, DIST)}, ${far}`);
  const took = await p.evaluate(() => window.took);
  check('F11 is left to the browser, F9 is not', took.filter(t => t[0] === 'F11').length === 3 && took.every(t => t[1] === (t[0] !== 'F11')), JSON.stringify(took));
  const h = await u32(p, 0x6C1F04), want = { normal: 0.67, large: 0.85, extra: 1 }[HUD], real = await u32(p, 0x619788);
  check(`the HUD's size: ${HUD}`, Math.abs(h - Math.max(real / Math.max(1, real / 480 * want), 1)) <= 1, `${h} lines of ${real}`);
  if (SHOTS) { await sleep(+arg('wait', 9000)); await p.screenshot({ path: path.join(SHOTS, `race_${HUD}.png`) }); }     // the start's own camera has no HUD
  await p.keyboard.press('Escape', { delay: 120 }); await sleep(1200);
  if (SHOTS) await p.screenshot({ path: path.join(SHOTS, `pause_${HUD}.png`) });
  check('no script errors, no trap', !lines.some(l => /pageerror|TRAP/.test(l)), lines.filter(l => /pageerror|TRAP/.test(l))[0]);
} catch (e) { check('the test', false, e.stack); }
await browser.close(); srv.kill();
console.log(bad ? `${bad} FAILED` : 'ALL PASS');
process.exit(bad ? 1 : 0);
