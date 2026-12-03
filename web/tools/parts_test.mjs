// PARTS1: drives the parts shop / car setup pages and picks list rows by part id (runtime/pu_parts.c logs the highlighted
// row with PARTS_LOG=1: "[parts] row <id> '<name>'").  Like race_look.mjs (a browser profile that stays), steps:
//   node web/tools/parts_test.mjs --port 8131 --profile <dir> --steps "<steps>" [--log <file>] [--server-args "..."]
// steps: a button command, "wait:<s>", "click:<x>:<y>" (menu 640x480), "key:<k>", "down:<k>" / "up:<k>", "SHOT" (the next frame -> out/web/shot_<n>.rgba),
//   "pick:<list>:<id>" clicks three rows of the list and scrolls a step down until the part with that id is highlighted
//   (lists: shop = the shop's upper list, setup = the car setup's inventory list), "expect:<regex>" waits up to 5 s for a
//   log line (else the run fails).
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8131);
const LISTS = {   // rows: first row's y, row height, rows; the scroll-down arrow
  shop: { x: 150, y0: 137, dy: 14, n: 9, down: [350, 255] },
  setup: { x: 150, y0: 295, dy: 14, n: 9, down: [350, 415] },
};
const logFile = arg('log', '') ? fs.createWriteStream(arg('log', '')) : null;
const lines = [];
let waiters = [];
const onLine = (line) => {
  logFile?.write(line + '\n'); lines.push(line);
  if (/\[parts\]|TRAP|pageerror/.test(line)) console.log(line.slice(0, 200));
  waiters = waiters.filter(w => !(w.re.test(line) && (w.res(line), true)));
};
const waitLine = (re, ms) => new Promise(res => { const w = { re, res }; waiters.push(w); setTimeout(() => { waiters = waiters.filter(x => x !== w); res(null); }, ms); });
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), ...arg('server-args', '').split(' ').filter(Boolean)],
  { stdio: ['ignore', 'pipe', 'pipe'] });
let buf = '';
const feed = (d) => { buf += d.toString(); let i; while ((i = buf.indexOf('\n')) >= 0) { onLine(buf.slice(0, i).replace(/\r$/, '')); buf = buf.slice(i + 1); } };
srv.stdout.on('data', feed); srv.stderr.on('data', feed);
await new Promise(r => setTimeout(r, 1000));
const ctx = await chromium.launchPersistentContext(arg('profile', 'out/parts_profile'), {
  executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio'],
  viewport: { width: 1280, height: 960 } });
const page = await ctx.newPage();
page.on('pageerror', e => onLine('[pageerror] ' + e.message));
let ok = true;
const click = async (x, y, delay = 300) => { const b = await page.locator('canvas').boundingBox(); await page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay }); };
try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&env=PARTS_LOG=1${process.env.XENV ?? ""}`);
  const widgets = () => page.evaluate(() => globalThis.nfs5TextFields?.(true) ?? []);
  for (const s of arg('steps', '').split(',').filter(Boolean)) {
    if (s.startsWith('wait:')) { await page.waitForTimeout(+s.slice(5) * 1000); continue; }
    if (s === 'SHOT') { await page.evaluate(() => { globalThis.stats.shotNext = true; }); await page.waitForTimeout(400); continue; }
    if (s.startsWith('down:')) { await page.keyboard.down(s.slice(5)); continue; }
    if (s.startsWith('up:')) { await page.keyboard.up(s.slice(3)); continue; }
    if (s.startsWith('key:')) { await page.keyboard.press(s.slice(4), { delay: 150 }); continue; }
    if (s.startsWith('click:')) { const [x, y] = s.slice(6).split(':').map(Number); await click(x, y); continue; }
    if (s.startsWith('expect:')) {
      const re = new RegExp(s.slice(7));
      if (!lines.some(l => re.test(l)) && !(await waitLine(re, 5000))) { onLine(`[parts_test] FAIL: no log line ${re}`); ok = false; break; }
      onLine(`[parts_test] ok ${re}`); continue;
    }
    if (s.startsWith('pick:')) {
      const [, list, id] = s.split(':'), L = LISTS[list];
      let found = false;
      const lastRow = () => { for (let i = lines.length - 1; i >= 0; i--) if (lines[i].includes('[parts] row ')) return lines[i]; return ''; };
      const want = new RegExp(`row ${id} `);
      for (let k = 0; k < 100 && !found; k++) {       // a row in the list, then one step down (a short press: a held arrow repeats)
        for (let r = 1; r <= 3 && !found; r++) {      // a header pushes the rows by half a step, so one fixed row misses some
          await click(L.x, L.y0 + r * L.dy, 80); await page.waitForTimeout(300);
          found = want.test(lastRow());
        }
        if (!found) { await click(...L.down, 60); await page.waitForTimeout(200); }
      }
      onLine(`[parts_test] pick ${list} ${id}: ${found ? 'ok' : 'FAIL'}`);
      if (!found) { ok = false; break; }
      await page.waitForTimeout(1500);
      continue;
    }
    let w = null;
    for (let t = 0; t < 120 && !w; t++) { w = (await widgets()).find(x => x.cmd === s); if (!w) await page.waitForTimeout(500); }
    if (!w) { onLine(`[parts_test] step ${s}: not on the page`); ok = false; break; }
    const before = JSON.stringify(await widgets());     // as race_look.mjs: click again until the page changes
    for (let k = 0; k < 6; k++) {
      await click(w.x + w.w / 2, w.y + w.h / 2);
      let changed = false;
      for (let t = 0; t < 25 && !changed; t++) { await page.waitForTimeout(400); changed = JSON.stringify(await widgets()) !== before; }
      if (changed) break;
    }
    onLine('[parts_test] clicked ' + s);
    await page.waitForTimeout(800);
  }
} finally {
  await ctx.close().catch(() => {});
  srv.kill();
  logFile?.end();
}
console.log(ok ? '[parts_test] PASS' : '[parts_test] FAIL');
process.exit(ok ? 0 : 1);
