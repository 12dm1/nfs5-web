// UPD1: the "Updates" button of the PLAY page: its lamp, the window, what the browser remembers. No game, only the page.
//   node web/tools/updates_test.mjs [--port 8241] [--wasm <folder>] [--shots <folder>]
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..'), av = process.argv;
const arg = (n, d) => { const i = av.indexOf('--' + n); return i < 0 ? d : av[i + 1]; };
const PORT = +arg('port', 8241), WASM = arg('wasm', ''), SHOTS = arg('shots', ''), KEY = 'nfs5.updates';
let bad = 0, good = 0;
const check = (what, ok, more = '') => { ok ? good++ : bad++; console.log(`${ok ? 'PASS' : 'FAIL'}  ${what}${ok ? '' : '   ' + more}`); };
const srv = spawn(process.execPath, [path.join(ROOT, 'web/server.mjs'), '--port', PORT, '--cloud', 'off', ...(WASM ? ['--wasm', WASM] : [])], { cwd: ROOT, stdio: 'ignore' });
const URL_ = `http://127.0.0.1:${PORT}/play`;
for (let i = 0; i < 100; i++) { try { if ((await fetch(URL_)).ok) break; } catch { /* not up yet */ } await new Promise(r => setTimeout(r, 100)); }
const b = await chromium.launch({ executablePath: arg('chrome', 'C:/Program Files/Google/Chrome/Application/chrome.exe'), headless: true });
try {
  for (const [name, o] of [['desktop', { viewport: { width: 1280, height: 860 } }], ['phone', { viewport: { width: 390, height: 700 }, deviceScaleFactor: 2, hasTouch: true, isMobile: true }], ['phone on its side', { viewport: { width: 844, height: 390 }, hasTouch: true, isMobile: true }]]) {
    const ctx = await b.newContext(o), p = await ctx.newPage(), errors = [];
    p.on('pageerror', e => errors.push(e.message));
    const lamp = q => q.isVisible('#upd-lamp'), kept = () => p.evaluate(k => localStorage.getItem(k), KEY), fresh = () => p.locator('#upd-list li.fresh').count();
    await p.goto(URL_);
    check(`${name}: first visit, the lamp is on`, await lamp(p) && await kept() === null);
    const U = await p.locator('#upd').boundingBox(), M = await p.locator('#mods').boundingBox(), P = await p.locator('#play').boundingBox();
    check(`${name}: the button is the first beside PLAY`, name === 'phone' ? U.y > P.y + P.height && U.x < M.x : U.x === M.x && U.y < M.y && U.x > P.x + P.width, JSON.stringify({ U, M, P }));
    check(`${name}: nothing sticks out`, await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    if (SHOTS) await p.screenshot({ path: path.join(SHOTS, `upd_${name.replace(/ /g, '_')}_page.png`) });
    await p.reload(); check(`${name}: not opened, the next visit has it on too`, await lamp(p));
    const other = await ctx.newPage(); await other.goto(URL_); check(`${name}: a second tab has it on`, await lamp(other));
    await p.bringToFront(); await p.click('#upd');
    check(`${name}: the window opens and the lamp is off`, await p.isVisible('#dlg-upd') && !(await lamp(p)));
    const L = await p.evaluate(() => { const l = document.getElementById('upd-list'), d = document.getElementById('dlg-upd').getBoundingClientRect(), li = [...l.children]; return { n: li.length, hot: li.filter(x => x.className.includes('hot') && x.querySelector('b')).length, star: li.some(x => /^\*|\d{4}-\d\d/.test(x.textContent)), scrolls: l.scrollHeight > l.clientHeight, in: d.top >= 0 && d.bottom <= innerHeight && d.left >= 0 && d.right <= innerWidth, focus: document.activeElement === l }; });
    check(`${name}: entries, some in bold, no dates, inside the screen, the list scrolls`, L.n > 10 && L.hot > 3 && L.hot < L.n && !L.star && L.in && L.scrolls && L.focus, JSON.stringify(L));
    check(`${name}: a newcomer sees no marks`, await fresh() === 0);
    await p.keyboard.press('End'); await p.waitForTimeout(400); check(`${name}: the keyboard scrolls to the last entry`, await p.evaluate(() => { const l = document.getElementById('upd-list'); return l.scrollTop + l.clientHeight >= l.scrollHeight - 2; }));
    await p.waitForTimeout(200); check(`${name}: the other tab's lamp is off as well`, !(await lamp(other)));
    await p.keyboard.press('Escape'); check(`${name}: Escape shuts it`, !(await p.isVisible('#dlg-upd')));
    await p.click('#upd'); await p.mouse.click(3, 3); check(`${name}: a click beside it shuts it`, !(await p.isVisible('#dlg-upd')));
    await p.click('#upd'); const T = await p.locator('#upd-h').boundingBox(); await p.mouse.click(T.x + 2, T.y - 14); check(`${name}: a click on its edge does not`, await p.isVisible('#dlg-upd'));
    await p.click('#dlg-upd [data-close]'); check(`${name}: the cross shuts it`, !(await p.isVisible('#dlg-upd')));
    const top = +(await kept()); await p.reload(); check(`${name}: the next visit has the lamp off`, top >= 1 && !(await lamp(p)));
    // a release later: this browser opened the block before the newest one
    await p.evaluate(([k, v]) => localStorage.setItem(k, v), [KEY, String(top - 1)]); await p.reload();
    check(`${name}: after a release the lamp is on, its entries are marked`, await lamp(p) && await fresh() > 0 && await fresh() < L.n, String(await fresh()));
    await p.click('#upd'); if (SHOTS) { await p.waitForTimeout(200); await p.screenshot({ path: path.join(SHOTS, `upd_${name.replace(/ /g, '_')}.png`) }); }
    await p.keyboard.press('Escape'); await p.evaluate(([k, v]) => localStorage.setItem(k, v), [KEY, 'rubbish']); await p.reload(); check(`${name}: rubbish in the storage is a first visit`, await lamp(p) && await fresh() === 0);
    check(`${name}: no errors on the page`, !errors.length, errors.join(' | '));
    await ctx.close();
  }
  const ctx = await b.newContext(), p = await ctx.newPage(), errors = []; p.on('pageerror', e => errors.push(e.message));
  await p.addInitScript(() => { Object.defineProperty(window, 'localStorage', { get() { throw new DOMException('no', 'SecurityError'); } }); });
  await p.goto(URL_); const on = await p.isVisible('#upd-lamp'); await p.click('#upd');
  check('without a storage: on, off after a click, no errors', on && !(await p.isVisible('#upd-lamp')) && await p.isVisible('#dlg-upd') && !errors.length, errors.join(' | '));
} finally { await b.close(); srv.kill(); }
console.log(`${good} passed, ${bad} failed`);
process.exit(bad ? 1 : 0);
