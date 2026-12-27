// TOD2: the night tool end to end in headless Chrome (web/src/nighttool.ts, web/nightlook.mjs, runtime/pu_nlook.c): a night race, the panel's
// sliders into the game's memory and the server's .nlk, a mark with its picture, the saved values back in the next page.
//   node web/tools/night_tool_test.mjs --port 8140 --wasm out/web_hp --mod out/mod_tod --dir <folder for the values and marks> [--track pyr] [--shot <png prefix>]
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8140), DIR = path.resolve(arg('dir', 'out/night_tool_test')), TRACK = arg('track', 'pyr'), SHOT = arg('shot', '');
fs.mkdirSync(DIR, { recursive: true });
let bad = 0;
const check = (what, ok, more = '') => { if (!ok) bad++; console.log(`${ok ? 'PASS' : 'FAIL'}  ${what}${more ? '  (' + more + ')' : ''}`); };
let log = '';
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--wasm', arg('wasm', 'out/web'), '--mod', arg('mod', 'out/mod'), '--cloud', 'off', ...(process.argv.includes('--off') ? [] : ['--tune', DIR])], { stdio: ['ignore', 'pipe', 'pipe'] });
srv.stdout.on('data', d => { log += d; }); srv.stderr.on('data', d => { log += d; });
await new Promise(r => setTimeout(r, 1000));
const br = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });
const page = await (await br.newContext({ viewport: { width: 1280, height: 800 } })).newPage();
page.on('pageerror', e => { bad++; console.log('FAIL  page error ' + e.message); });
const until = async (re, s) => { for (let i = 0; i < s * 5; i++) { if (re.test(log)) return true; await new Promise(r => setTimeout(r, 200)); } return false; };
try {
  await page.goto(`http://127.0.0.1:${PORT}/?log=1&nocloud=1&save=nt${PORT}&env=NETTEST=quickrace,NETTEST_AI=1,NETTEST_OPP=2,NETTEST_PICK=Track1.Track%3D${TRACK};Track1.TimeOfDay%3Dnight`);
  if (process.argv.includes('--off')) {
    await page.waitForTimeout(12000);
    check('no panel without --tune', !(await page.$('#nt')) && !(await page.$('#nt-tab')));
    check('no endpoint without --tune', (await page.request.get(`http://127.0.0.1:${PORT}/night-look`)).status() === 404);
  } else {
    check('the tab is there in the menus', !!(await page.waitForSelector('#nt-tab', { timeout: 40000 })));
    check('the race starts', await until(/race on/, 60));
    await page.waitForTimeout(6000);
    await page.keyboard.press('F9');
    check('F9 opens the panel', await page.isVisible('#nt'));
    const title = await page.textContent('#nt h3'); check('it names the track', /Night tool: \w+/.test(title), title);
    const track = title.split(': ')[1];
    const setSlider = (label, v) => page.evaluate(([label, v]) => { const r = [...document.querySelectorAll('#nt .r')].find(r => r.firstChild.textContent === label); const i = r.querySelector('input'); i.value = v; i.dispatchEvent(new Event('input')); return r.querySelector('.v').textContent; }, [label, String(v)]);
    if (SHOT) await page.screenshot({ path: SHOT + '_panel.png' });
    check('a slider moves', await setSlider('road', 3) === '3');
    await setSlider('away from lamps', 2); await setSlider('sky', 6); await setSlider('thunderstorm', 1); await setSlider('rain', 0.5);
    await page.waitForTimeout(1500);
    if (SHOT) await page.screenshot({ path: SHOT + '_set.png' });
    const f = path.join(DIR, track + '.nlk'), nlk = fs.existsSync(f) ? fs.readFileSync(f, 'utf8') : '';
    check('the values are in the file', /^road 3$/m.test(nlk) && /^car 2$/m.test(nlk) && /^storm 1$/m.test(nlk), nlk.replace(/\n/g, ' | '));
    const before = fs.readdirSync(path.join(DIR, 'marks')).length;
    await page.keyboard.press('F10');
    check('F10 stops the picture', !!(await page.waitForSelector('#nt-still canvas', { timeout: 5000 })));
    const b = await page.locator('#nt-still canvas').boundingBox();
    await page.mouse.click(b.x + b.width * 0.5, b.y + b.height * 0.75);      // the road
    await page.mouse.click(b.x + b.width * 0.12, b.y + b.height * 0.42);     // what stands at the left
    await page.mouse.click(b.x + b.width * 0.5, b.y + b.height * 0.03);      // the mirror or the sky
    await page.click('#nt-still .row button:has-text("too bright")');
    await page.fill('#nt-still input', 'проверка note'); 
    if (SHOT) await page.screenshot({ path: SHOT + '_mark.png' });
    await page.click('#nt-still button.main');
    await page.waitForSelector('#nt-still', { state: 'detached', timeout: 5000 }).catch(() => {});
    const now = fs.readdirSync(path.join(DIR, 'marks'));
    check('the mark is saved with its picture', now.length === before + 2 && now.some(x => x.endsWith('.jpg')), now.join(' '));
    const m = JSON.parse(fs.readFileSync(path.join(DIR, 'marks', now.filter(x => x.endsWith('.json')).sort().pop()), 'utf8'));
    check('it has the camera, the places and the note', m.cam[23] === 1 && m.spots.length === 3 && m.kind === 'too bright' && m.note === 'проверка note' && m.track === track, `car ${m.car.map(Math.round)}`);
    check('the game has the values', m.values.road === 3 && m.values.car === 2, JSON.stringify(m.values));
    await page.evaluate(() => [...document.querySelectorAll('#nt button')].find(b => b.textContent === 'Reset this track').click());
    await page.waitForTimeout(900);
    check('reset takes the file away', !fs.existsSync(f));
    await page.keyboard.press('F9'); check('F9 closes the panel', !(await page.isVisible('#nt')));
  }
  check('no trap in the game', !/TRAP|page error/.test(log));
} catch (e) { bad++; console.log('FAIL  ' + e.message.split('\n')[0]); }
fs.writeFileSync(path.join(DIR, 'log.txt'), log);
await br.close(); srv.kill();
console.log(bad ? `${bad} FAILED` : 'ALL PASS'); process.exit(bad ? 1 : 0);
