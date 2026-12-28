// nfs5-web ON1: the online server alone (no game files served): the virtual network's switch at /lan and the NetGather
// lobby, for a public host behind nginx (wss://<host>/lan -> http://127.0.0.1:<port>/lan).
//   node web/online/standalone.mjs [--port 9450] [--host 127.0.0.1] [--data <dir with FEData/Data/nfs5.car + nfs5.trn>]
//                                  [--cars cars.json] [--udp <port for PC players>] [--logs <dir>]
//                                  [--accounts http://127.0.0.1:<web server's --internal-port>] [--origin https://<site>]
// --accounts (CLOUD1): a signed-in player plays under the account's name, and a guest may not use an account's name
// (vnet.mjs); --origin: the site whose pages may connect (behind nginx the Host header is the loopback's).
// The page connects to it with ?lan=wss://<host>/lan (web/src/net/lan.ts). GET /status: players and games as JSON.
// nfs5.car / nfs5.trn are the player's own game data: copy them to the host, never into the repository.
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createOnline } from './vnet.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 9450), HOST = arg('host', '127.0.0.1');
const ACCOUNTS = arg('accounts', '');
// the web server's answers, a name's for a minute (a lookup that fails: a guest, and the name stays as typed)
const takenCache = new Map();
async function taken(name) {
  const k = name.toLowerCase(), c = takenCache.get(k);
  if (c && Date.now() - c.t < 60e3) return c.v;
  const r = await fetch(`${ACCOUNTS}/taken?u=${encodeURIComponent(name)}`, { signal: AbortSignal.timeout(1500) });
  const v = r.ok && (await r.json()).taken === true;
  if (takenCache.size > 5000) takenCache.clear();
  takenCache.set(k, { v, t: Date.now() });
  return v;
}
async function identify(req) {
  if (!req.headers.cookie) return null;
  const r = await fetch(`${ACCOUNTS}/whoami`, { headers: { cookie: req.headers.cookie }, signal: AbortSignal.timeout(1500) });
  return r.ok ? (await r.json()).user ?? null : null;
}
const online = createOnline({ dataDir: arg('data', ''), carsJson: arg('cars', ''), udpPort: +arg('udp', 0),
  stateFile: path.join(arg('logs', path.join(HERE, '../../out/online')), 'state.bin'),
  logDir: arg('logs', path.join(HERE, '../../out/online')), verbose: process.argv.includes('--net-verbose'),
  identify: ACCOUNTS ? identify : null, taken: ACCOUNTS ? taken : null,
  origins: process.argv.flatMap((a, i) => a === '--origin' ? [process.argv[i + 1]] : []) });

// CONN: a restart (systemctl restart sends SIGTERM) keeps the lobby and the races: the next process reads them
for (const s of ['SIGTERM', 'SIGINT']) process.on(s, () => { try { online.save(); } catch (e) { console.log(`[online] state not kept: ${e.stack}`); } process.exit(0); });

// NOW1: the last online race's time survives a restart (the PLAY page's "last online race")
const LAST_RACE = path.join(arg('logs', path.join(HERE, '../../out/online')), 'last_race.txt');
let lastRace = 0;
try { lastRace = +fs.readFileSync(LAST_RACE, 'utf8') || 0; } catch {}
if (lastRace && online.setLastRace) online.setLastRace(lastRace);

http.createServer((req, res) => {
  const p = new URL(req.url, 'http://x').pathname;
  if (p === '/status' && online.status) {
    res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-cache', 'Access-Control-Allow-Origin': '*' });
    const s = online.status();
    if (s.lastRace > lastRace) { lastRace = s.lastRace; fs.promises.writeFile(LAST_RACE, String(lastRace)).catch(() => {}); }
    res.end(JSON.stringify(s));
    return;
  }
  // SAY1: a line of the operator in the rooms' chat (deploy/say.sh): only from this machine itself, never through nginx (it has no way here, and
  // what comes through it carries X-Real-IP)
  if (p === '/say' && req.method === 'POST') {
    const own = ['127.0.0.1', '::1', '::ffff:127.0.0.1'].includes(req.socket.remoteAddress) && !req.headers['x-real-ip'] && !req.headers['x-forwarded-for'];
    let b = '';
    req.on('data', d => { if (b.length <= 200) b += d; });
    req.on('end', () => {
      const text = b.trim(), ok = own && /^[\x20-\x7e]{1,120}$/.test(text), n = ok ? online.say(text) : 0;
      if (ok) console.log(`[online] say to ${n}: ${text}`);
      res.writeHead(own ? ok ? 200 : 400 : 403, { 'Content-Type': 'application/json' }); res.end(JSON.stringify({ told: n }));
    });
    return;
  }
  res.writeHead(404); res.end();
}).on('upgrade', (req, socket) => {
  socket.on('error', () => socket.destroy());
  let p;
  try { p = new URL(req.url, 'http://x').pathname; } catch { socket.destroy(); return; }
  if (p !== '/lan') { socket.destroy(); return; }
  online.upgrade(req, socket);
}).listen(PORT, HOST, () => console.log(`[online] standalone server on http://${HOST}:${PORT} (/lan, /status)`));
