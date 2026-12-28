// The PLAY page's "playing now" line with the rooms behind it (NOW2) and the HUD size in the Mods window (FULL1), in headless Chrome.
//   node web/tools/play_test.mjs [--port 8600] [--shots <folder>] [--mod <mod layer, for the added tracks' names>]
// The online server is a made-up one (its /status), next to the page's server.
import { chromium } from 'playwright-core';
import { spawn } from 'node:child_process';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..');
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8600), SHOTS = arg('shots', '');
const room = (id, o) => ({ id, mode: 'quick', racing: false, track: 305, back: false, night: false, priv: false, players: ['Anna'], bots: 0, tournament: null, ...o });
const ROOMS = [
  room(1, { racing: true, track: 8196, night: true, players: ['Manin', 'KOPr', 'fuckyou'] }), room(2, { racing: true, mode: 'pursuit', track: 303, back: true, players: ['<b>x</b>', 'Wiktor'] }),
  room(3, { mode: 'quick+bots', track: 8292, bots: 3 }), room(4, { priv: true, players: ['Secret'] }), room(5, { racing: true, mode: '24h', track: 8211, priv: true, players: ['Hidden', 'Hidden2'] }),
  room(6, { players: [...'abcdefgh'] }) ];
let rooms = ROOMS;
const status = http.createServer((q, r) => r.end(JSON.stringify({ tabs: 1, players: rooms.flatMap(x => x.players.map(name => ({ name, game: x.id }))), games: rooms, events: 0, lastRace: Date.now() - 60e3,
  now: { game: 3, ready: 1, open: rooms.filter(x => !x.racing && !x.priv && x.players.length < 8).length } }))).listen(PORT + 1, '127.0.0.1');
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--cars', '', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web')),
  '--mod', path.resolve(ROOT, arg('mod', 'M:/Games/nfs5-web/out/mod')), '--online-status', `http://127.0.0.1:${PORT + 1}/`], { stdio: 'ignore' });
let bad = 0;
const check = (name, ok, more = '') => { console.log(`${ok ? 'PASS' : 'FAIL'} ${name}${ok ? '' : ' ' + more}`); if (!ok) bad++; };
const sleep = ms => new Promise(r => setTimeout(r, ms));
const until = async (f, ms = 5000) => { for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await f()) return true; return false; };
await sleep(800);
const browser = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true });
const URL_ = `http://127.0.0.1:${PORT}/play`;
const open = async o => { const c = await browser.newContext(o), p = await c.newPage(); p.errors = []; p.on('pageerror', e => p.errors.push(String(e))); await p.goto(URL_); await p.locator('#now').waitFor({ state: 'visible' }); return p; };
const shown = (p, id) => p.locator(`#${id}-list`).isVisible();
const text = async (p, id) => (await p.locator(`#${id}-list`).innerText()).replace(/\s+/g, ' ').trim();
const over = async (p, id) => { const b = await p.locator('#' + id).boundingBox(); await p.mouse.move(b.x + b.width / 2, b.y + b.height / 2); };
try {
  await Promise.all([
    (async () => {
      const p = await open({ viewport: { width: 1280, height: 900 } });
      check('mouse: nothing shown before', !await shown(p, 'now-race') && !await shown(p, 'now-open'));
      await over(p, 'now-race');
      check('mouse: the races open', await until(() => shown(p, 'now-race')));
      const r = await text(p, 'now-race');
      check('the races: track, night, mode, players', /Empire City \(night\) Race Manin, KOPr, A player/.test(r) && /Côte d'Azur, reversed Hot Pursuit <b>x<\/b>, Wiktor/.test(r), r);
      check('a private race: how many, nothing else', /Private room 2 players/.test(r) && !/Hidden|Le Mans/.test(r), r);
      if (SHOTS) await p.screenshot({ path: path.join(SHOTS, 'now_race.png') });
      const b = await p.locator('#now-race-list').boundingBox(); await p.mouse.move(b.x + b.width / 2, b.y + 20);
      check('mouse: the list stays while the mouse is on it', await shown(p, 'now-race'));
      await over(p, 'now-open'); await sleep(100);
      const o = await text(p, 'now-open');
      check('mouse: the open rooms, the other list goes', await shown(p, 'now-open') && !await shown(p, 'now-race'));
      check('the open rooms: with bots; no private and no full one', /Nurburgring Race with bots Anna \+ 3 bots/.test(o) && !/Secret|Private|a, b/.test(o), o);
      await p.mouse.move(5, 5); await sleep(100);
      check('mouse: away, all closed', !await shown(p, 'now-open'));
      await p.locator('#mods').focus();
      for (let i = 0; i < 12 && !await p.evaluate(() => document.activeElement.querySelector?.('#now-open')); i++) await p.keyboard.press('Tab');
      check('keyboard: Tab opens a list', await until(() => shown(p, 'now-open'), 1000));
      await p.keyboard.press('Escape'); check('keyboard: Escape closes it', !await shown(p, 'now-open'));
      check('no script errors', !p.errors.length, p.errors.join(' | '));
    })(),
    (async () => {
      const p = await open({ viewport: { width: 360, height: 740 }, hasTouch: true, isMobile: true });
      for (const id of ['now-open', 'now-race']) {
        await p.locator('#' + id).tap(); check(`finger: ${id} opens`, await until(() => shown(p, id), 1500));
        const b = await p.locator(`#${id}-list`).boundingBox(); check(`finger: ${id} is on the screen`, b && b.x >= 0 && b.x + b.width <= 360, JSON.stringify(b));
      }
      if (SHOTS) await p.screenshot({ path: path.join(SHOTS, 'now_phone.png') });
      await p.locator('#now-play').tap(); await sleep(100); check('finger: elsewhere closes', !await shown(p, 'now-race'));
    })(),
    (async () => {
      const p = await open({ viewport: { width: 1280, height: 900 } });
      const kept = () => p.evaluate(() => localStorage.getItem('nfs5.mods'));
      const set = async f => { await p.locator('#mods').click(); await f(); await p.locator('#mods-form button[type=submit]').click(); await p.locator('#dlg-mods').waitFor({ state: 'hidden' }); };
      await p.locator('#mods').click(); check('HUD size: Normal at first', await p.locator('#mod-hud').inputValue() === 'normal');
      if (SHOTS) await p.locator('#dlg-mods').screenshot({ path: path.join(SHOTS, 'mods.png') });
      await p.keyboard.press('Escape');
      await set(() => p.locator('#mod-hud').selectOption('extra')); check('HUD size: kept', await kept() === '{"hud":"extra"}', await kept());
      await set(() => p.locator('#mod-paint').uncheck()); check('HUD size: a switch leaves it', await kept() === '{"paint":false,"hud":"extra"}', await kept());
      check('HUD size: is no mod that is off', await p.locator('#mods-n').innerText() === '1 off');
      await p.reload(); await p.locator('#mods').click(); check('HUD size: there after a reload', await p.locator('#mod-hud').inputValue() === 'extra'); await p.keyboard.press('Escape');
      await set(async () => { await p.locator('#mod-hud').selectOption('normal'); await p.locator('#mod-paint').check(); }); check('HUD size: Normal is nothing kept', await kept() === null, await kept());
      check('no script errors', !p.errors.length, p.errors.join(' | '));
    })(),
  ]);
  rooms = []; await sleep(10500);                                   // the page's server asks the online one every 10 s
  const p = await open({ viewport: { width: 1280, height: 900 } });
  await over(p, 'now-race'); await sleep(300);
  check('no rooms: no list', !await shown(p, 'now-race') && !await p.locator('#now .has').count());
} catch (e) { check('the test', false, e.stack); }
await browser.close(); srv.kill(); status.close();
console.log(bad ? `${bad} FAILED` : 'ALL PASS');
process.exit(bad ? 1 : 0);
