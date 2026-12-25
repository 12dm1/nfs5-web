// BUG1 "Report a bug" (docs/tasks/BUG1-bug-report.md): the server's checks and limits, then the window on the PLAY page in headless Chrome.
//   node web/tools/report_test.mjs [--port 8231] [--shots <folder>]      no game is started; reports go to a scratch folder
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs'; import http from 'node:http'; import os from 'node:os'; import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url)), WEB = path.dirname(HERE), arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8231), TMP = fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5-report-test-')), DIR = path.join(TMP, 'cloud/reports'), SHOTS = arg('shots', '');
let bad = 0, n = 0; const check = (name, ok, d = '') => { n++; if (!ok) bad++; console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${ok ? '' : `   (${d})`}`); };
const srv = spawn(process.execPath, [path.join(WEB, 'server.mjs'), '--port', String(PORT), '--cars', '', '--cloud', path.join(TMP, 'cloud'), '--logs', path.join(TMP, 'logs')], { cwd: path.dirname(WEB), stdio: ['ignore', 'pipe', 'pipe'] });
let out = ''; srv.stdout.on('data', d => { out += d; }); srv.stderr.on('data', d => { out += d; });
const wait = ms => new Promise(r => setTimeout(r, ms));
for (let i = 0; i < 80 && !/nfs5-web on/.test(out); i++) await wait(100);
const req = (body, headers = {}, method = 'POST') => new Promise(res => { const r = http.request({ host: '127.0.0.1', port: PORT, path: '/report', method, headers }, x => { let b = ''; x.on('data', d => { b += d; }); x.on('end', () => { let j = null; try { j = JSON.parse(b); } catch { /* */ } res({ status: x.statusCode, headers: x.headers, j }); }); }); r.on('error', e => res({ status: e.code, headers: {} })); if (body !== undefined) r.write(body); r.end(); });
const J = (ip = '203.0.113.1', more = {}) => ({ 'Content-Type': 'application/json', 'X-NFS5': '1', 'X-Real-IP': ip, ...more });
const post = (o, ip, more) => req(JSON.stringify(o), J(ip, more)), stored = () => fs.existsSync(DIR) ? fs.readdirSync(DIR).filter(f => f.endsWith('.json')).sort() : [];
const read = id => JSON.parse(fs.readFileSync(path.join(DIR, id + '.json'), 'utf8'));
try {
  const a = await post({ text: 'The game stops\r\nafter \u001b[31mrace\u202e 2', contact: 'a\nb', facts: { browser: 'X'.repeat(999), 'Bad Key': '1', __proto__: 'x', gpu: 5 } });
  check('a report is taken', a.status === 200 && /^\d{8}-\d{4}-[0-9a-f]{6}$/.test(a.j?.id), JSON.stringify(a));
  const r = a.j?.id ? read(a.j.id) : {};
  check('its text keeps the lines, loses the control characters', r.text === 'The game stops\nafter  [31mrace  2', JSON.stringify(r.text));
  check('contact on one line, facts cut and named', r.contact === 'a b' && r.facts.browser.length === 300 && !('Bad Key' in r.facts) && r.facts.gpu === '', JSON.stringify(r.facts).slice(0, 80));
  check('the build is noted', /^[0-9a-f]{12}$/.test(r.version), r.version);
  check('no address in the file', !JSON.stringify(r).includes('203.0.113'));
  check('another site is refused', (await post({ text: 'hello world' }, '203.0.113.2', { Origin: 'https://evil.example' })).status === 403);
  check('without the header refused', (await req('{"text":"hello world"}', { 'Content-Type': 'application/json' })).status === 403);
  check('GET is refused', (await req(undefined, {}, 'GET')).status === 405);
  check('a form post is refused', (await req('text=hello', J('203.0.113.2', { 'Content-Type': 'application/x-www-form-urlencoded' }))).status === 415);
  check('broken JSON, arrays, no text', (await req('{', J('203.0.113.3'))).status === 400 && (await req('[]', J('203.0.113.3'))).status === 400 && (await post({ text: ' \n ' }, '203.0.113.3')).status === 400 && (await post({ text: 7 }, '203.0.113.3')).status === 400);
  check('too long a body is refused', (await post({ text: 'x'.repeat(30000) }, '203.0.113.3')).status === 413);
  check('a long text is cut to 4000', read((await post({ text: 'y'.repeat(9000) }, '203.0.113.3')).j.id).text.length === 4000);
  const many = []; for (let i = 0; i < 7; i++) many.push((await post({ text: 'again and again' }, '203.0.113.4')).status);
  check('five an hour from one address', many.join() === '200,200,200,200,200,429,429', many.join());
  const both = await Promise.all(Array.from({ length: 12 }, () => post({ text: 'all at once' }, '203.0.113.5')));
  check('also when they come at once', both.filter(x => x.status === 200).length === 5, both.map(x => x.status).join());
  check('another address still may', (await post({ text: 'hello there' }, '203.0.113.6')).status === 200);
  check('no half files are left', fs.readdirSync(DIR).every(f => f.endsWith('.json')) && stored().length === 13, String(stored().length));
  check('the server lives', !srv.exitCode && (await new Promise(res => http.get({ host: '127.0.0.1', port: PORT, path: '/now.json' }, x => { x.resume(); res(x.statusCode); }))) === 200);

  // ---- the window
  const b = await chromium.launch({ executablePath: arg('chrome', 'C:/Program Files/Google/Chrome/Application/chrome.exe'), headless: true });
  for (const [name, o] of [['desktop', { viewport: { width: 1280, height: 860 } }], ['phone', { viewport: { width: 390, height: 844 }, deviceScaleFactor: 2, hasTouch: true, isMobile: true }]]) {
    const ctx = await b.newContext({ ...o, extraHTTPHeaders: { 'X-Real-IP': name === 'phone' ? '203.0.113.8' : '203.0.113.7' } }), page = await ctx.newPage(), errors = [];
    page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); }); page.on('pageerror', e => errors.push(e.message));
    await page.goto(`http://127.0.0.1:${PORT}/play`); await page.waitForSelector('#acct .link');
    if (SHOTS) await page.screenshot({ path: path.join(SHOTS, `bug_${name}_page.png`) });
    const box = async s => page.locator(s).boundingBox(), P = await box('#play'), M = await box('#mods'), B = await box('#bug');
    check(`${name}: Report a bug is ${name === 'desktop' ? 'under Mods, right of PLAY' : 'beside Mods, under PLAY'}`, name === 'desktop' ? B.x === M.x && B.y > M.y && B.x > P.x + P.width : B.y > P.y + P.height && Math.abs(B.y - M.y) < 60, JSON.stringify({ P, M, B }));
    check(`${name}: nothing sticks out`, await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    await page.click('#bug'); await page.click('#bug-go');
    check(`${name}: an empty one is not sent`, /write what went wrong/.test(await page.textContent('#bug-err')));
    await page.fill('#bug-text', `Test from the ${name}\nsecond line`); await page.click('#dlg-bug [data-close]'); await page.click('#bug');
    check(`${name}: the text survives a Close`, (await page.inputValue('#bug-text')).startsWith('Test from'));
    await page.fill('#bug-contact', 'someone'); await page.click('#dlg-bug summary');
    await page.waitForFunction(() => document.querySelectorAll('#bug-facts dt').length > 5);
    if (SHOTS) await page.screenshot({ path: path.join(SHOTS, `bug_${name}_window.png`) });
    const before = stored().length; await page.click('#bug-go'); await page.waitForSelector('#bug-done:not([hidden])', { timeout: 8000 });
    const id = await page.textContent('#bug-id'), got = read(id);
    check(`${name}: sent and kept`, stored().length === before + 1 && got.text.endsWith('second line') && got.contact === 'someone' && got.facts.browser.includes('Chrome') && got.facts.graphics.length > 3 && got.facts.mods === 'all on', JSON.stringify(got).slice(0, 300));
    await page.click('#bug-ok'); await page.click('#bug');
    check(`${name}: the next one starts empty`, await page.isVisible('#bug-form') && await page.inputValue('#bug-text') === '');
    if (name === 'desktop') { await page.route('**/report', r => r.abort()); await page.fill('#bug-text', 'the line is away'); await page.click('#bug-go'); await page.waitForFunction(() => document.getElementById('bug-err').textContent);
      check('desktop: no connection is said, the text stays', /Cannot reach the server/.test(await page.textContent('#bug-err')) && await page.inputValue('#bug-text') === 'the line is away'); errors.length = 0; }
    await page.keyboard.press('Escape'); await page.click('#mods'); check(`${name}: the Mods window still opens`, await page.isVisible('#dlg-mods'));
    check(`${name}: no errors on the page`, !errors.length, errors.join(' | '));
    await ctx.close();
  }
  await b.close();
  const list = await new Promise(res => { let s = ''; const c = spawn(process.execPath, [path.join(WEB, 'cloud/reports.mjs'), DIR, '3']); c.stdout.on('data', d => { s += d; }); c.on('exit', () => res(s)); });
  check('the list prints them', /15 reports/.test(list) && /Test from the phone/.test(list) && /contact: someone/.test(list), list.slice(0, 200));
} catch (e) { check('the test ran to its end', false, e.stack); }
srv.kill(); await wait(300);
fs.rmSync(TMP, { recursive: true, force: true });
console.log(`${n - bad} passed, ${bad} failed`); process.exit(bad ? 1 : 0);
