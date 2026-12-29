// nfs5-web WEB3 development server: page + module + game files, with the COOP/COEP headers SharedArrayBuffer needs.
//   node web/server.mjs [--port 8077] [--data M:/Games/nfs5_clean] [--exe out/PORSCHE.EXE] [--mod out/mod] [--addons out/addon_cars] [--password x]
//                       [--cloud <state folder>|off] [--reports <folder>] [--cloud-quota-mb 2048] [--internal-port <n>] [--wasm out/web] [--net-sim <ms>,<jitter ms>,<stall %>]
// /data-manifest + /data/<path>?b=<first block>&n=<blocks> are what web/src/host/io-worker.ts reads. The game files
// come from the player's own folder and are never part of this repository. The patched EXE (./gen.sh) is served
// as /data/PORSCHE.EXE in place of the folder's own.
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { createOnline } from './online/vnet.mjs';
import { cleanWho } from './online/match.mjs';
import crypto from 'node:crypto';
import { createCloud } from './cloud/cloud.mjs';
import { createReports } from './cloud/reports.mjs';

const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.dirname(HERE);
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const PORT = +arg('port', 8077), DATA = arg('data', 'M:/Games/nfs5_clean'), EXE = arg('exe', path.join(ROOT, 'out/PORSCHE.EXE'));
const DIST = path.resolve(arg('dist', path.join(HERE, 'dist')));
const WASM = path.resolve(arg('wasm', path.join(ROOT, 'out/web')));   // nfs5.wasm + nfs5.json (tests: another build beside it, WEBOUT of web/build.sh)
const PASSWORD = arg('password', '');
const HOST = arg('host', '127.0.0.1');
// --public: the public site (behind nginx): / = the PLAY page, /game = the game, no test endpoints, the file list is
// read once at start, static files answer 304 to a matching ETag
const PUBLIC = process.argv.includes('--public');
// ON1 online: the virtual network's switch at /lan + the NetGather lobby (web/online); --udp <port> also lets PC
// players in over real UDP (dx11z net_entry_host/net_entry_port), --cars the OS1 car ladder for the bots' cars
// CLOUD1 accounts and cloud saves (web/cloud, docs/tasks/CLOUD1-cloud-saves.md): /cloud/..., the state in --cloud (default out/cloud)
const CLOUD_DIR = arg('cloud', path.join(ROOT, 'out/cloud'));
const cloud = CLOUD_DIR === 'off' ? null
  : createCloud({ dir: CLOUD_DIR, secure: PUBLIC, log: s => console.log(s), quotaBytes: +arg('cloud-quota-mb', 2048) * 1048576 });
// BUG1 "Report a bug" on the PLAY page: POST /report, a file each in --reports (default: the cloud folder's reports/)
let build = { m: 0, v: '' };
function buildId() {                    // the first digits of the game module's SHA-256, as the release notes name a build
  try {
    const f = path.join(WASM, 'nfs5.wasm'), m = fs.statSync(f).mtimeMs;
    if (m !== build.m) build = { m, v: crypto.createHash('sha256').update(fs.readFileSync(f)).digest('hex').slice(0, 12) };
  } catch { return ''; }
  return build.v;
}
const reports = createReports({ dir: arg('reports', path.join(CLOUD_DIR === 'off' ? path.join(ROOT, 'out') : CLOUD_DIR, 'reports')),
  log: s => console.log(s), identify: cloud ? req => cloud.identify(req) : null, version: buildId });
const netSim = arg('net-sim', '') && arg('net-sim', '').split(',');   // tests: a real network's delay (vnet.mjs netSim)
const online = createOnline({ dataDir: DATA, carsJson: arg('cars', 'M:/Games/nfspu_nglide/_mod/netserver/cars.json'),
  stateFile: arg('state', ''),
  // the 959, 928, GT2 and GT3 are EA's add-on cars: their models are in a layer that may not be here (ADDONS below)
  haveCar: model => !model || !files.size || files.has(`gamedata/carmodel/${model.toLowerCase()}.crp`),
  udpPort: +arg('udp', 0), logDir: arg('logs', path.join(ROOT, 'out/online')), verbose: process.argv.includes('--net-verbose'),
  identify: cloud ? req => cloud.identify(req) : null, taken: cloud ? name => cloud.taken(name) : null,
  netSim: netSim ? { ms: +netSim[0] || 0, jitter: +netSim[1] || 0, stall: +netSim[2] || 0 } : null });
// A copy of the game without the menu music (GameData/Music is optional at install time): this folder takes its place.
const MUSIC = arg('music', path.join(ROOT, 'out/save/gamedata/music'));
const MOD = arg('mod', path.join(ROOT, 'out/mod'));
// FPS1: --perf-log <file>: the pages send one line per race about their machine (web/src/gpu/perf.ts RaceReport: frame rate, GPU name,
// core count, picture size, track; no player, address or id), kept in this file. Without it nothing is asked for and /perf is not there
const PERF_LOG = arg('perf-log', '');
// ERR1: --error-log <file>: the page sends uncaught exceptions, unhandled rejections and GPU device-lost events here automatically (no
// player action needed). Each line: timestamp, error kind, message, adapter, system, gfx profile, stage. No player name or account.
const ERROR_LOG = arg('error-log', '');
// TOD2: --tune <folder>: the night tool (web/src/nighttool.ts) on every game page of this server, its values and marks kept there. Never on
// the public site: without it the page has no tool and /night-look, /night-mark are not there (and deploy/push-web.sh does not send its module)
const NIGHT = arg('tune', '') ? (await import('./nightlook.mjs')).createNightLook(path.resolve(arg('tune', ''))) : null;
let errorBytes = 0; try { if (ERROR_LOG) errorBytes = fs.statSync(ERROR_LOG).size; } catch { /* new */ }
const ERROR_KEYS = { kind: 's', hint: 's', msg: 's', more: 's', state: 's', adapter: 's', os: 's', gfx: 's', size: 's', stage: 's', frames: 'n', secs: 'n', track: 's', up: 's' };
function errorLine(text) {
  let j; try { j = JSON.parse(text); } catch { return null; }
  if (!j || j.v !== 1) return null;
  const o = { t: new Date().toISOString().slice(0, 19) };
  for (const [k, t] of Object.entries(ERROR_KEYS)) {
    const v = j[k];
    if (t === 'n' && Number.isFinite(v)) o[k] = v;
    else if (t === 's' && typeof v === 'string') o[k] = v.replace(/[^\w .,;()\/:@+#<>=-]/g, '').slice(0, k === 'state' || k === 'msg' ? 400 : k === 'more' ? 300 : 200);
  }
  return JSON.stringify(o) + '\n';
}
let perfBytes = 0; try { if (PERF_LOG) perfBytes = fs.statSync(PERF_LOG).size; } catch { /* new */ }
const PERF_KEYS = { track: 's', role: 's', cars: 'n', s: 'n', fps: 'n', low: 'n', thread: 'n', gpu: 'n', page: 'n', hz: 'n', size: 's', scale: 'n', short: 'b', cube: 's', steps: 'n',
                    adapter: 's', cores: 'n', mem: 'n', os: 's', gfx: 's', hours: 'b' };
function perfLine(text) {
  let j; try { j = JSON.parse(text); } catch { return null; }
  if (!j || j.v !== 1) return null;
  const o = { t: new Date().toISOString().slice(0, 16) };
  for (const [k, t] of Object.entries(PERF_KEYS)) {
    const v = j[k];
    if (t === 'n' && Number.isFinite(v)) o[k] = v;
    else if (t === 'b' && typeof v === 'boolean') o[k] = v;
    else if (t === 's' && typeof v === 'string') o[k] = v.replace(/[^\w .,()\/@+-]/g, '').slice(0, 60);
  }
  return JSON.stringify(o) + '\n';
}
// NOW1 (the /now.json route below)
const here = new Map();
// tests (CONN): a planned restart on Windows, where a process gets no SIGTERM: <state file>.stop appears, the server saves and ends
if (arg('state', '')) setInterval(() => { const f = arg('state', '') + '.stop'; if (fs.existsSync(f)) { fs.unlinkSync(f); online.save(); setTimeout(() => process.exit(0), 100); } }, 100);
const ONLINE_STATUS = arg('online-status', '');
let onlineCache = { t: 0, v: null };
async function onlineStatus() {
  if (Date.now() - onlineCache.t < 10e3) return onlineCache.v;
  let v = null;
  try { v = ONLINE_STATUS ? await (await fetch(ONLINE_STATUS, { signal: AbortSignal.timeout(1500) })).json() : online.status(); } catch { v = null; }
  onlineCache = { t: Date.now(), v };
  return v;
}
// NOW2: the rooms behind the two numbers, for the PLAY page: who, which track, which mode. The track comes as the id of its name: 300..315 are
// the game's own, 20 on its CAPS, 40 and 60 on the short ones; the added tracks' are in the mod layer (nfs5ext.names, the same steps)
const STOCK_TRACKS = ['Normandie', 'Schwarzwald', 'Corsica', "C\xf4te d'Azur", 'Pyr\xe9n\xe9es', 'Alps', 'Auvergne', 'Autobahn', 'Monte Carlo Circuit 1', 'Zone Industrielle',
  'Normandie', 'Skid Pad', 'Monte Carlo Circuit 2', 'Monte Carlo Circuit 3', 'Monte Carlo Circuit 4', 'Monte Carlo Circuit 5'];
let addedTracks = null;
function trackName(id) {
  if (typeof id !== 'number') return null;
  if (id >= 300 && id < 380) return STOCK_TRACKS[(id - 300) % 20] ?? null;
  if (!addedTracks) {
    addedTracks = new Map();
    try {
      for (const l of fs.readFileSync(dataPath('FEData/Data/nfs5ext.names'), 'latin1').split('\n')) { const [n, name] = l.split('\t'); if (/^\d+$/.test(n) && name) addedTracks.set(+n, name.trim()); }
    } catch { /* no added tracks */ }
  }
  for (const step of [0, 20, 40, 60]) if (addedTracks.has(id - step)) return addedTracks.get(id - step);
  return null;
}
/** a private room says neither who is in it nor where it goes */
const roomInfo = g => ({ racing: !!g.racing, mode: g.mode, n: g.players.length, bots: g.bots || 0,
  ...(g.priv ? { priv: true } : { players: g.players.map(cleanWho), track: trackName(g.track), night: !!g.night, back: !!g.back }) });
async function nowInfo() {
  const now = Date.now();
  for (const [k, t] of here) if (now - t > 150e3) here.delete(k);
  const o = await onlineStatus();
  // online = signed in to the online lobby (every game page opens the /lan socket at its start, so tabs != online players)
  // ready, open: ON3, who has "Join when possible" on and the rooms one can get into (web/online/match.mjs numbers); racing: online races going on
  return { playing: here.size, online: o ? (o.players?.length ?? 0) : null, ready: o?.now?.ready ?? null, open: o?.now?.open ?? null,
           racing: o?.games ? o.games.filter(g => g.racing).length : null,
           rooms: o?.games ? o.games.filter(g => g.racing || !g.priv && g.players.length < 8).slice(0, 20).map(roomInfo) : [],
           lastRace: o && o.lastRace ? Math.max(0, Math.round((now - o.lastRace) / 1000)) : null };
}
// EA's official add-on cars (928 GTS, 959, 911 GT2, 911 GT3: their files as the packages install them, with the 928
// package's nfs5.car), a layer over the mod layer; a folder of the player's own, never in git
const ADDONS = arg('addons', path.join(ROOT, 'out/addon_cars'));
const BLOCK = 1 << 20, MAX_RUN = 16;
const TYPES = { '.txt': 'text/plain; charset=utf-8', '.xml': 'application/xml', '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm', '.json': 'application/json', '.map': 'application/json', '.jpg': 'image/jpeg', '.png': 'image/png' };

// The game's file list: the folder, the optional music, the mod layer (tools/make_mod_layer.py) over them, in any letter case.
let files = new Map();
function listFiles() {
  files = new Map();
  const walk = (dir, rel, top) => {
    for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
      const p = rel ? rel + '/' + e.name : e.name, full = path.join(dir, e.name);
      if (e.isDirectory()) { if (!files.has(p.toLowerCase())) files.set(p.toLowerCase(), { p, d: 1 }); walk(full, files.get(p.toLowerCase()).p, top); }
      else if (e.isFile()) {
        if (!rel && top && e.name.toLowerCase() === 'porsche.exe') continue;
        const old = files.get(p.toLowerCase()), st = fs.statSync(full);
        files.set(p.toLowerCase(), { p: old ? old.p : p, s: st.size, m: Math.floor(st.mtimeMs / 1000), full });
      }
    }
  };
  walk(DATA, '', true);
  if (fs.existsSync(MUSIC) && !files.has('gamedata/music')) { files.set('gamedata/music', { p: 'GameData/Music', d: 1 }); walk(MUSIC, 'GameData/Music'); }
  if (fs.existsSync(MOD)) walk(MOD, '');
  if (fs.existsSync(ADDONS)) walk(ADDONS, '');
  const st = fs.statSync(EXE);
  files.set('porsche.exe', { p: 'PORSCHE.EXE', s: st.size, m: Math.floor(st.mtimeMs / 1000), full: EXE });
  return [...files.values()].map(({ p, d, s, m }) => d ? { p, d } : { p, s, m });
}
const manifestNow = () => JSON.stringify({ files: listFiles(), blocks: { url: '/data/', size: BLOCK, max: MAX_RUN } });
const readBuild = () => { try { return fs.readFileSync(path.join(DIST, 'build.txt'), 'utf8').trim(); } catch { return ''; } };
const buildOnce = readBuild(), pageBuild = () => PUBLIC ? buildOnce : readBuild();
const manifestOnce = PUBLIC ? manifestNow() : '';
const manifest = () => PUBLIC ? manifestOnce : manifestNow();

// Security headers of the pages and scripts (docs/tasks/CLOUD1-cloud-saves.md "Pages"): nothing from other sites, no framing, wasm allowed,
// the WebSocket to this host only. Built per request for the host's wss:// (the Host header, checked to be a host name).
function pageHeaders(req) {
  const host = /^[A-Za-z0-9.-]+(:\d+)?$/.test(req.headers.host || '') ? req.headers.host : '';
  const ws = host ? ` wss://${host} ws://${host}` : '';
  return {
    'Content-Security-Policy': "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self' 'unsafe-inline'; " +
      `img-src 'self' data:; connect-src 'self'${ws}; worker-src 'self'; media-src 'self' blob:; object-src 'none'; ` +
      "base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
    'X-Frame-Options': 'DENY',
    'X-Content-Type-Options': 'nosniff',
    'Referrer-Policy': 'same-origin',
    ...(PUBLIC ? { 'Strict-Transport-Security': 'max-age=31536000' } : {}),
  };
}
const streamTo = (res, stream) => { stream.on('error', () => res.destroy()); stream.pipe(res); };

function sendFile(res, file, type, extra = {}, req = null) {
  if (PUBLIC && req) {
    let st; try { st = fs.statSync(file); } catch { res.writeHead(404); res.end('not found'); return; }
    const tag = `"${st.size.toString(36)}-${Math.floor(st.mtimeMs).toString(36)}"`;
    if (req.headers['if-none-match'] === tag) { res.writeHead(304, { ETag: tag, ...extra }); res.end(); return; }
    extra = { ...extra, ETag: tag };
  }
  fs.readFile(file, (err, b) => {
    if (err) { res.writeHead(404); res.end('not found'); return; }
    res.writeHead(200, { 'Content-Type': type, 'Content-Length': b.length, ...extra });
    res.end(b);
  });
}
function dataPath(rel) {
  if (!files.size) listFiles();
  return files.get(rel.toLowerCase())?.full ?? null;
}
function authorized(req) {
  if (!PASSWORD) return true;
  const a = req.headers.authorization || '';
  return a.startsWith('Basic ') && Buffer.from(a.slice(6), 'base64').toString().split(':').slice(1).join(':') === PASSWORD;
}
const nonNegInt = v => /^\d{1,9}$/.test(v ?? '') ? +v : null;

const server = http.createServer((req, res) => {
  // one bad request must never take the site down: anything thrown is that request's 400/500 (the 2026-11-23 audit:
  // a bad %-escape, a negative block or a Range past the end killed the process)
  try { handle(req, res); }
  catch (e) {
    console.log(`[http] ${req.method} ${String(req.url).slice(0, 200)}: ${e && e.message}`);
    if (!res.headersSent) { res.writeHead(e instanceof URIError ? 400 : 500); res.end(); } else res.destroy();
  }
});
server.requestTimeout = 60e3;
server.headersTimeout = 30e3;
function handle(req, res) {
  res.setHeader('Cross-Origin-Opener-Policy', 'same-origin');
  res.setHeader('Cross-Origin-Embedder-Policy', 'require-corp');
  res.setHeader('Cross-Origin-Resource-Policy', 'same-origin');
  if (!authorized(req)) { res.writeHead(401, { 'WWW-Authenticate': 'Basic realm="nfs5"' }); res.end(); return; }
  const u = new URL(req.url, 'http://x');
  const p = decodeURIComponent(u.pathname);
  if (cloud && p.startsWith('/cloud/')) {
    cloud.handle(req, res, u).catch(e => { console.log(`[cloud] ${e && e.stack || e}`); if (!res.headersSent) { res.writeHead(500); res.end(); } else res.destroy(); });
    return;
  }
  if (p === '/report') {
    reports.handle(req, res).catch(e => { console.log(`[reports] ${e && e.stack || e}`); if (!res.headersSent) { res.writeHead(500); res.end(); } else res.destroy(); });
    return;
  }
  // NOW1: "playing now" on the PLAY page. An open game page says it is here once a minute (a random id, nothing else kept);
  // /now.json: shown game pages seen in the last 150 s, players signed in to the online lobby and the last online race (the online server's /status:
  // --online-status on the site, else this server's own)
  if (p === '/here' && req.method === 'POST') {
    let b = '';
    req.on('data', d => { if (b.length < 64) b += d; });
    req.on('end', () => {
      const id = b.trim();
      if (/^[a-z0-9]{8,32}$/.test(id) && (here.size < 50000 || here.has(id))) here.set(id, Date.now());
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify({ v: pageBuild() }));   // (main.ts: a new version?)
    });
    return;
  }
  if (PERF_LOG && p === '/perf' && req.method === 'POST') {
    let b = '';
    req.on('data', d => { if (b.length < 2048) b += d; });
    req.on('end', () => {
      const l = b.length < 2048 ? perfLine(b) : null;
      if (l && perfBytes < 20e6) { perfBytes += l.length; fs.appendFile(PERF_LOG, l, () => {}); }
      res.writeHead(204, { 'Cache-Control': 'no-store' }); res.end();
    });
    return;
  }
  if (ERROR_LOG && p === '/error' && req.method === 'POST') {
    let b = '';
    req.on('data', d => { if (b.length < 4096) b += d; });
    req.on('end', () => {
      const l = b.length < 4096 ? errorLine(b) : null;
      if (l && errorBytes < 20e6) { errorBytes += l.length; fs.appendFile(ERROR_LOG, l, () => {}); }
      res.writeHead(204, { 'Cache-Control': 'no-store' }); res.end();
    });
    return;
  }
  if (NIGHT && NIGHT.is(p)) { NIGHT.handle(p, req, res); return; }
  if (p === '/now.json') {
    nowInfo().then(v => { res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify(v)); },
                   () => { res.writeHead(500); res.end(); });
    return;
  }
  // whether this is a development server (the page takes its test parameters, env= save= seed= log= lan=, only from one)
  if (p === '/test-dev.json') { res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify({ dev: !PUBLIC, perf: !!PERF_LOG, errors: !!ERROR_LOG, tune: !!NIGHT })); return; }
  if (p === '/data-manifest') { res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-cache' }); res.end(manifest()); return; }
  if (p.startsWith('/data/')) {
    const full = dataPath(p.slice(6));
    if (!full) { res.writeHead(403); res.end(); return; }
    let st; try { st = fs.statSync(full); } catch { res.writeHead(404); res.end(); return; }
    if (u.searchParams.has('b')) {
      const first = nonNegInt(u.searchParams.get('b')), n = Math.min(nonNegInt(u.searchParams.get('n')) || 1, MAX_RUN);
      if (first === null) { res.writeHead(400); res.end(); return; }
      const start = first * BLOCK, end = Math.min(st.size, start + n * BLOCK);
      res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'Content-Length': Math.max(0, end - start) });
      if (end > start) streamTo(res, fs.createReadStream(full, { start, end: end - 1 })); else res.end();
      return;
    }
    const range = /^bytes=(\d{1,15})-(\d{0,15})$/.exec(req.headers.range || '');
    if (range) {
      const start = +range[1], end = range[2] ? Math.min(+range[2], st.size - 1) : st.size - 1;
      if (start > end || start >= st.size) { res.writeHead(416, { 'Content-Range': `bytes */${st.size}` }); res.end(); return; }
      res.writeHead(206, { 'Content-Type': 'application/octet-stream', 'Content-Length': end - start + 1, 'Content-Range': `bytes ${start}-${end}/${st.size}` });
      streamTo(res, fs.createReadStream(full, { start, end }));
      return;
    }
    res.writeHead(200, { 'Content-Type': 'application/octet-stream', 'Content-Length': st.size });
    streamTo(res, fs.createReadStream(full));
    return;
  }
  if (p === '/nfs5.wasm' || p === '/nfs5.json') { const f = path.join(WASM, p.slice(1)); sendFile(res, f, TYPES[path.extname(f)], { 'Cache-Control': 'no-cache' }, req); return; }
  if (PUBLIC && p.startsWith('/test-')) { res.writeHead(404); res.end(); return; }      // (after /test-dev.json)
  // POST /test-log: the autotest page's lines (tools/ drive headless Chrome)
  if (p === '/test-log' && req.method === 'POST') { let s = ''; req.on('data', d => s += d); req.on('end', () => { process.stdout.write(s); res.end(); }); return; }
  // GET /test-seed/<name>: a save file of the native test folder (out/save/SaveData), for a test's first start
  if (p.startsWith('/test-seed/')) { sendFile(res, path.join(ROOT, 'out/save/SaveData', path.basename(p)), 'application/octet-stream'); return; }
  // POST /test-shot/<frame>: a frame's raw RGBA, for the text comparisons (no screenshots to look at)
  if (p.startsWith('/test-shot/') && req.method === 'POST') { const f = fs.createWriteStream(path.join(ROOT, 'out/web', 'shot_' + (+p.slice(11)) + '.rgba')); req.pipe(f); req.on('end', () => res.end()); return; }
  // the public site: / = the PLAY page, /game = the game; a development server: / and /game = the game, /play = the PLAY page
  const rel = PUBLIC ? (p === '/' ? 'play.html' : p === '/game' ? 'index.html' : p.slice(1))
    : (p === '/' || p === '/game' ? 'index.html' : p === '/play' ? 'play.html' : p.slice(1));
  const full = path.resolve(DIST, rel);
  if (full !== DIST && !full.startsWith(DIST + path.sep)) { res.writeHead(403); res.end(); return; }
  sendFile(res, full, TYPES[path.extname(full)] || 'application/octet-stream', { 'Cache-Control': 'no-cache', ...pageHeaders(req) }, req);
}
server.on('upgrade', (req, socket) => {
  socket.on('error', () => socket.destroy());
  let p;
  try { p = new URL(req.url, 'http://x').pathname; } catch { socket.destroy(); return; }
  if (p !== '/lan' || !authorized(req)) { socket.destroy(); return; }
  online.upgrade(req, socket);
}).listen(PORT, HOST, () => console.log(`nfs5-web on http://${HOST}:${PORT}/ (data: ${DATA})`));

// The online server's questions (web/online/standalone.mjs --accounts http://127.0.0.1:<this port>): whose cookie this
// is (the player's online name) and whether a name is an account's (a guest may not play under one). On the loopback
// only, on a port of its own that nginx never serves; nothing here answers more than the public /cloud/ API would.
const INTERNAL = +arg('internal-port', 0);
if (cloud && INTERNAL) http.createServer((req, res) => {
  let u;
  try { u = new URL(req.url, 'http://x'); } catch { res.writeHead(400); res.end(); return; }
  const json = v => { res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify(v)); };
  if (u.pathname === '/whoami') cloud.identify(req).then(user => json({ user }), () => json({ user: null }));
  else if (u.pathname === '/taken') json({ taken: cloud.taken(u.searchParams.get('u') || '') });
  else { res.writeHead(404); res.end(); }
}).listen(INTERNAL, '127.0.0.1', () => console.log(`[cloud] internal answers for the online server on 127.0.0.1:${INTERNAL}`));
