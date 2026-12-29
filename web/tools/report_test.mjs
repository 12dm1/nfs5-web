// BUG1 "Report a bug" (docs/tasks/BUG1-bug-report.md): the server's checks and limits, then the window on the PLAY page in headless Chrome.
//   node web/tools/report_test.mjs [--port 8231] [--shots <folder>] [--wasm <folder>]      no game is started; reports go to a scratch folder
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import fs from 'node:fs'; import http from 'node:http'; import os from 'node:os'; import path from 'node:path';
import { fileURLToPath } from 'node:url'; import crypto from 'node:crypto'; import zlib from 'node:zlib'; import { createReports } from '../cloud/reports.mjs'; import { checkZip } from '../cloud/zipcheck.mjs';
const HERE = path.dirname(fileURLToPath(import.meta.url)), WEB = path.dirname(HERE), arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8231), TMP = fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5-report-test-')), DIR = path.join(TMP, 'cloud/reports'), SHOTS = arg('shots', ''), WASM = arg('wasm', '');
let bad = 0, n = 0; const check = (name, ok, d = '') => { n++; if (!ok) bad++; console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${ok ? '' : `   (${d})`}`); };
const srv = spawn(process.execPath, [path.join(WEB, 'server.mjs'), '--port', String(PORT), '--cars', '', '--cloud', path.join(TMP, 'cloud'), '--logs', path.join(TMP, 'logs'), ...(WASM ? ['--wasm', WASM] : [])], { cwd: path.dirname(WEB), stdio: ['ignore', 'pipe', 'pipe'] });
let out = ''; srv.stdout.on('data', d => { out += d; }); srv.stderr.on('data', d => { out += d; });
const wait = ms => new Promise(r => setTimeout(r, ms));
for (let i = 0; i < 80 && !/nfs5-web on/.test(out); i++) await wait(100);
const req = (body, headers = {}, method = 'POST') => new Promise(res => { const r = http.request({ host: '127.0.0.1', port: PORT, path: '/report', method, headers }, x => { let b = ''; x.on('data', d => { b += d; }); x.on('end', () => { let j = null; try { j = JSON.parse(b); } catch { /* */ } res({ status: x.statusCode, headers: x.headers, j }); }); }); r.on('error', e => res({ status: e.code, headers: {} })); if (body !== undefined) r.write(body); r.end(); });
const J = (ip = '203.0.113.1', more = {}) => ({ 'Content-Type': 'application/json', 'X-NFS5': '1', 'X-Real-IP': ip, ...more });
const post = (o, ip, more) => req(JSON.stringify(o), J(ip, more)), stored = () => fs.existsSync(DIR) ? fs.readdirSync(DIR).filter(f => f.endsWith('.json')).sort() : [];
const read = id => JSON.parse(fs.readFileSync(path.join(DIR, id + '.json'), 'utf8'));
/** a plain zip (stored) of { name: bytes } */
const mkzip = files => { const L = [], C = []; let off = 0, n = 0; for (const [name, d] of Object.entries(files)) { const nm = Buffer.from(name), crc = zlib.crc32(d) >>> 0, h = Buffer.alloc(30), c = Buffer.alloc(46); n++;
  h.writeUInt32LE(0x04034b50, 0); h.writeUInt16LE(20, 4); h.writeUInt32LE(crc, 14); h.writeUInt32LE(d.length, 18); h.writeUInt32LE(d.length, 22); h.writeUInt16LE(nm.length, 26); L.push(h, nm, d);
  c.writeUInt32LE(0x02014b50, 0); c.writeUInt16LE(20, 6); c.writeUInt32LE(crc, 16); c.writeUInt32LE(d.length, 20); c.writeUInt32LE(d.length, 24); c.writeUInt16LE(nm.length, 28); c.writeUInt32LE(off, 42); C.push(c, nm); off += 30 + nm.length + d.length; }
  const cd = Buffer.concat(C), e = Buffer.alloc(22); e.writeUInt32LE(0x06054b50, 0); e.writeUInt16LE(n, 8); e.writeUInt16LE(n, 10); e.writeUInt32LE(cd.length, 12); e.writeUInt32LE(off, 16); return Buffer.concat([...L, cd, e]); };
const zips = () => fs.readdirSync(DIR).filter(f => f.endsWith('.zip')), b64 = z => z.toString('base64');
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

  // ---- a save with it
  const sav = crypto.randomBytes(150000), good = mkzip({ '8Tester.sav': sav, 'player.lst': Buffer.from('x') });
  const s1 = await post({ text: 'with a save', save: b64(good) }, '203.0.113.20'), s1f = path.join(DIR, `${s1.j?.id}.zip`);
  check('a save is kept beside its report', s1.j?.save === true && fs.readFileSync(s1f).equals(good) && read(s1.j.id).save.profiles === 1 && read(s1.j.id).save.size === good.length, JSON.stringify(s1));
  check('a report without one says so', (await post({ text: 'without a save' }, '203.0.113.20')).j.save === false && zips().length === 1);
  const st = []; for (const v of ['%%%', 7, b64(Buffer.from('not a zip at all, just some text')), b64(good.subarray(0, 9000)), b64(mkzip({ 'notes.txt': sav })), b64(mkzip({ '../8x.sav': sav })), b64(mkzip({ '8Big.sav': crypto.randomBytes(700 << 10) }))]) st.push((await post({ text: 'a bad save', save: v }, '203.0.113.21')).status);
  check('what is no save is refused', st.join() === '400,400,400,400,400,400,413', st.join());
  check('a megabyte and more is refused', (await post({ text: 'huge', save: 'A'.repeat(1100000) }, '203.0.113.21')).status === 413);
  check('a long text does not hide behind a save', (await post({ text: 'x'.repeat(30000), save: b64(good) }, '203.0.113.21')).status === 413);
  check('nothing is left of the refused ones', zips().length === 1 && stored().length === 15 && !fs.readdirSync(DIR).some(f => f.endsWith('.tmp')), `${zips().length} ${stored().length}`);
  { const D2 = path.join(TMP, 'small'), k = createReports({ dir: D2, maxSaves: 200000 }), h = http.createServer((q, w) => { k.handle(q, w); }); await new Promise(z => h.listen(0, '127.0.0.1', z));
    const send = () => fetch(`http://127.0.0.1:${h.address().port}/report`, { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-NFS5': '1' }, body: JSON.stringify({ text: 'hello there', save: b64(good) }) }).then(q => q.json());
    const x = await send(), y = await send(); check('no room for more saves: the report is taken without it', x.save === true && y.save === false && !!y.id && fs.readdirSync(D2).filter(f => f.endsWith('.zip')).length === 1, JSON.stringify([x, y]));
    k.close(); h.close(); const k2 = createReports({ dir: D2, maxSaves: 200000 }), h2 = http.createServer((q, w) => { k2.handle(q, w); }); await new Promise(z => h2.listen(0, '127.0.0.1', z));
    const v = await fetch(`http://127.0.0.1:${h2.address().port}/report`, { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-NFS5': '1' }, body: JSON.stringify({ text: 'after a restart', save: b64(good) }) }).then(q => q.json()); check('a restart counts the saves that are there', !!v.id && v.save === false, JSON.stringify(v)); k2.close(); h2.close(); }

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
    check(`${name}: no save here, no switch for it`, !await page.isVisible('#bug-save-row'));
    const before = stored().length; await page.click('#bug-go'); await page.waitForSelector('#bug-done:not([hidden])', { timeout: 8000 });
    const id = await page.textContent('#bug-id'), got = read(id);
    check(`${name}: sent and kept`, stored().length === before + 1 && got.text.endsWith('second line') && got.contact === 'someone' && got.facts.browser.includes('Chrome') && got.facts.graphics.length > 3 && got.facts.mods === 'all on', JSON.stringify(got).slice(0, 300));
    await page.click('#bug-ok'); await page.click('#bug');
    check(`${name}: the next one starts empty`, await page.isVisible('#bug-form') && await page.inputValue('#bug-text') === '');
    await page.evaluate(async bytes => { const d = await (await (await navigator.storage.getDirectory()).getDirectoryHandle('save', { create: true })).getDirectoryHandle('SaveData', { create: true });
      for (const [n, b] of [['8Tester.sav', new Uint8Array(bytes)], ['player.lst', new Uint8Array(5)]]) { const w = await (await d.getFileHandle(n, { create: true })).createWritable(); await w.write(b); await w.close(); } }, [...sav.subarray(0, 60000)]);
    await page.click('#dlg-bug [data-close]'); await page.click('#bug'); await page.waitForSelector('#bug-save-row:not([hidden])', { timeout: 5000 });
    check(`${name}: a save here: the switch is there and off`, !await page.isChecked('#bug-save') && /1 player from this browser, \d+ KB/.test(await page.textContent('#bug-save-note')), await page.textContent('#bug-save-note'));
    await page.fill('#bug-text', 'left off'); await page.click('#bug-go'); await page.waitForSelector('#bug-done:not([hidden])'); const off = read(await page.textContent('#bug-id'));
    check(`${name}: left off, nothing is attached`, !off.save && !fs.existsSync(path.join(DIR, off.id + '.zip')) && await page.textContent('#bug-saved') === '');
    await page.click('#bug-ok'); await page.click('#bug'); await page.fill('#bug-text', 'club races are missing'); await page.click('#bug-save-row'); await page.waitForTimeout(200);
    check(`${name}: on, it is in the list of what is sent`, await page.isChecked('#bug-save') && (await page.locator('#bug-facts dt').allTextContents()).includes('save'));
    if (SHOTS) await page.screenshot({ path: path.join(SHOTS, `bug_${name}_save.png`) });
    check(`${name}: nothing sticks out of the window`, await page.evaluate(() => { const d = document.getElementById('dlg-bug'); return d.scrollWidth <= d.clientWidth && document.documentElement.scrollWidth <= innerWidth; }));
    await page.click('#bug-go'); await page.waitForSelector('#bug-done:not([hidden])', { timeout: 8000 }); const on = read(await page.textContent('#bug-id')), files = checkZip(fs.readFileSync(path.join(DIR, on.id + '.zip')));
    check(`${name}: on, the very files arrive`, on.save?.profiles === 1 && files.find(f => f.name === '8Tester.sav')?.data.equals(sav.subarray(0, 60000)) && files.length === 2 && /Your save is attached/.test(await page.textContent('#bug-done')), JSON.stringify(on.save));
    await page.click('#bug-ok'); await page.click('#bug'); check(`${name}: the next one starts with the switch off`, !await page.isChecked('#bug-save'));
    if (name === 'desktop') { await page.route('**/report', r => r.abort()); await page.fill('#bug-text', 'the line is away'); await page.click('#bug-go'); await page.waitForFunction(() => document.getElementById('bug-err').textContent);
      check('desktop: no connection is said, the text stays', /Cannot reach the server/.test(await page.textContent('#bug-err')) && await page.inputValue('#bug-text') === 'the line is away'); errors.length = 0; }
    await page.keyboard.press('Escape'); await page.click('#mods'); check(`${name}: the Mods window still opens`, await page.isVisible('#dlg-mods'));
    check(`${name}: no errors on the page`, !errors.length, errors.join(' | '));
    await ctx.close();
  }
  await b.close();
  const list = await new Promise(res => { let s = ''; const c = spawn(process.execPath, [path.join(WEB, 'cloud/reports.mjs'), DIR, '3']); c.stdout.on('data', d => { s += d; }); c.on('exit', () => res(s)); });
  check('the list prints them', /21 reports/.test(list) && /save: \d{8}-\d{4}-[0-9a-f]{6}\.zip, 1 profile, \d+ KB/.test(list) && /club races are missing/.test(list) && /contact: someone/.test(list), list.slice(0, 200));
} catch (e) { check('the test ran to its end', false, e.stack); }
srv.kill(); await wait(300);
fs.rmSync(TMP, { recursive: true, force: true });
console.log(`${n - bad} passed, ${bad} failed`); process.exit(bad ? 1 : 0);
