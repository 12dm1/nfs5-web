// CONN: broken connections against the online server alone (web/online/vnet.mjs + netgather.mjs), no games: the clients speak the
// game's protocol through a WebSocket of their own, so every kind of break can be made exactly.
//   node web/tools/session_test.mjs [--online <folder with vnet.mjs>] [--port 8540] [--only <part of a name>]
// The same file measures the old server (before) and the new one: it prints numbers, it does not judge.
import http from 'node:http'; import net from 'node:net'; import crypto from 'node:crypto'; import path from 'node:path'; import os from 'node:os';
import { pathToFileURL } from 'node:url';
const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const { createOnline } = await import(pathToFileURL(path.resolve(arg('online', 'web/online'), 'vnet.mjs')));
const PORT = +arg('port', 8540), ONLY = arg('only', ''), sleep = ms => new Promise(r => setTimeout(r, ms));
const quiet = console.log; const SAY = (...a) => quiet(...a); const logs = []; console.log = (...a) => logs.push(a.join(' '));
let who = {};                                   // sid cookie -> account, as the site's identify()
function server(stateFile = '') {
  const on = createOnline({ stateFile, dataDir: 'M:/Games/nfs5_clean', carsJson: 'M:/Games/nfspu_nglide/_mod/netserver/cars.json', logDir: path.join(os.tmpdir(), 'conn-session-test'),
    identify: async req => who[req.headers.cookie] || null });
  const socks = new Set();
  const h = http.createServer(); h.on('upgrade', (q, s) => on.upgrade(q, s)); h.on('connection', s => { socks.add(s); s.on('close', () => socks.delete(s)); });
  return new Promise(r => h.listen(PORT, '127.0.0.1', () => r({ on, stop: () => new Promise(z => { on.close(); for (const s of socks) s.destroy(); h.close(z); }) })));
}
// one page: a WebSocket (by hand: a break without a goodbye, a socket that hangs) + the game's link
function page(name, { sid = crypto.randomBytes(16).toString('hex'), cookie = '' } = {}) {
  const p = { name, sid, vip: 0, sock: null, port: 49152, seq: 1, last: 0, unacked: [], app: [], members: new Map(), slot: -1, helloFlag: null, kicked: false, hellos: 0, joined: false, deaf: false, games: new Set(), ctl: [], be: [] };
  p.open = () => new Promise((ok, no) => {
    const s = net.connect(PORT, '127.0.0.1'); p.sock = s; let head = false, buf = Buffer.alloc(0);
    s.on('error', () => {}); s.on('close', () => { if (p.sock === s) p.sock = null; no(new Error('closed')); });
    s.write(`GET /lan?p=1 HTTP/1.1\r\nHost: x\r\nSec-WebSocket-Protocol: nfs5, s${p.sid}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ${crypto.randomBytes(16).toString('base64')}\r\n${cookie ? `Cookie: ${cookie}\r\n` : ''}\r\n`);
    s.on('data', d => { if (p.deaf || p.sock !== s) return; buf = Buffer.concat([buf, d]);
      if (!head) { const i = buf.indexOf('\r\n\r\n'); if (i < 0) return; const st = buf.toString('latin1', 9, 12); if (st !== '101') { no(new Error(st)); return; } head = true; buf = buf.subarray(i + 4); }
      for (;;) { if (buf.length < 2) return; let n = buf[1] & 127, o = 2; if (n === 126) { if (buf.length < 4) return; n = buf.readUInt16BE(2); o = 4; } if (buf.length < o + n) return;
        const op = buf[0] & 15, f = Buffer.from(buf.subarray(o, o + n)); buf = buf.subarray(o + n);
        if (op === 9) p.ws(Buffer.alloc(0), 10); else if (op === 2) { if (f[0] === 0x40) { p.vip = f.readUInt32BE(4); p.helloFlag = f.length > 16 ? f[16] : null; p.hellos++; ok(p); } else p.take(f); } } });
  });
  p.ws = (d, op = 2) => { const s = p.sock; if (!s || p.deaf) return; const n = d.length, m = Buffer.alloc(4); s.write(Buffer.concat([n < 126 ? Buffer.from([0x80 | op, 0x80 | n]) : Buffer.from([0x80 | op, 0xfe, n >> 8, n & 255]), m, d])); };
  p.udp = d => { const f = Buffer.alloc(16); f[0] = 1; f.writeUInt32BE(p.vip, 4); f.writeUInt32BE(0x0a4d0001, 8); f.writeUInt16BE(p.port, 12); f.writeUInt16BE(9442, 14); p.ws(Buffer.concat([f, d])); };
  p.linkFrame = (seq, d) => { const f = Buffer.alloc(7); f[0] = 0x3d; f.writeUInt16BE(p.last, 1); f.writeUInt16BE(seq, 3); f[6] = d.length; p.udp(Buffer.concat([f, d])); };
  p.send = d => { const seq = p.seq++; p.unacked.push([seq, d]); p.linkFrame(seq, d); };
  p.again = () => { for (const [s, d] of p.unacked) p.linkFrame(s, d); };
  p.ack = () => p.linkFrame(0xfffd, Buffer.alloc(0));
  p.msg = (t, a, b) => { const x = Buffer.alloc(b === undefined ? (a === undefined ? 1 : 4) : 8); x[0] = t; if (a !== undefined) x.writeUIntBE(a & 0xffffff, 1, 3); if (b !== undefined) x.writeInt32BE(b | 0, 4); p.send(x); };
  p.take = f => { if (f.readUInt16BE(12) === 9443) { p.ctl.push(f.toString('latin1', 16)); return; } const m = f.subarray(16);
    if (m[0] === 0x61) { p.joined = m.readInt32BE(1 + 0x18) === 1; p.send(Buffer.from([0xff, 0, 0, 0])); return; }
    if (m[0] === 0x4b || m[0] === 0x62) { p.kicked = Date.now(); return; }
    if (m[0] === 0x2a) { p.udp(Buffer.from([0x2a])); return; }
    if (m[0] !== 0x3d) return; const ack = m.readUInt16BE(1), seq = m.readUInt16BE(3), d = m.subarray(7, 7 + m[6]); p.unacked = p.unacked.filter(([s]) => s > ack);
    if (seq === 0xfffe) p.app1(d); else if (seq < 0xfffc) { if (seq === p.last + 1) { p.last = seq; p.app1(d); } p.ack(); } };
  p.app1 = d => { p.app.push(d); const a = d.length >= 4 ? d.readUIntBE(1, 3) : 0;
    if (d[0] === 0xb0) p.members.set(a, d.toString('latin1', 4, d.length - 1)); else if (d[0] === 0xb1) p.members.delete(a); else if (d[0] === 0xb2) { p.slot = a === 0xfffffe ? -2 : a; } else if (d[0] === 0xb4) p.games.add(a); else if (d[0] === 0xb5) p.games.delete(a); else if (d[0] === 0xbe) p.be.push([Date.now(), d]); };
  p.login = async () => { const x = Buffer.alloc(0x89); x[0] = 0x6a; x.writeUInt16BE(9442, 7); x.write('c' + name, 1 + 0x3c, 'latin1'); x.write(name + '~3.5~3.5', 1 + 0x70, 'latin1'); p.port++; p.seq = 1; p.last = 0; p.unacked = []; p.members.clear(); p.slot = -1; p.kicked = false; p.udp(x); await sleep(150); };
  p.alive = setInterval(() => p.ack(), 1000);
  p.cut = () => { const s = p.sock; p.sock = null; s.resetAndDestroy(); };
  p.half = () => { const s = p.sock; p.sock = null; s.pause(); s.removeAllListeners('data'); return s; };     // the server is not told
  p.end = () => { clearInterval(p.alive); if (p.sock) p.sock.destroy(); };
  p.create = mode => { const x = Buffer.alloc(4 + 0x4c); x[0] = 0xb4; x.write('Game~3.2', 4 + 0x14, 'latin1'); p.send(x); p.set(0x14, null, mode); p.set(0x226, 0, 152); p.set(0x255, 0, 1); };
  p.set = (id, slot, v) => { const x = Buffer.alloc(slot === null ? 12 : 16); x[0] = 0xbc; x.writeUInt32LE(id, 4); if (slot === null) x.writeInt32LE(v, 8); else { x.writeUInt32LE(slot, 8); x.writeInt32LE(v, 12); } p.send(x); };
  p.chat = t => { const d = Buffer.alloc(5 + t.length); d[0] = 0xbb; d.writeUIntBE(0xffffff, 1, 3); d.write(t, 4, 'latin1'); p.send(d); };
  p.chats = () => p.app.filter(d => d[0] === 0xbb).map(d => d.toString('latin1', 8, d.length - 1));
  return p;
}
const names = p => [...p.members.values()].filter(n => !/Hans|Klaus|Dieter|Stefan|Jurgen|Werner|Ralf/.test(n)).sort().join(',');
async function until(f, max) { const t = Date.now(); while (Date.now() - t < max) { if (f()) return ((Date.now() - t) / 1000).toFixed(1) + ' s'; await sleep(50); } return `not in ${max / 1000} s`; }
async function two(srv, mode = 1) { const a = page('Alice'), b = page('Bob'); await a.open(); await a.login(); await b.open(); await b.login(); return [a, b]; }
async function room(srv) { const [a, b] = await two(srv); a.create(1); await sleep(200); b.msg(0xb6, [...b.games][0]); await sleep(200); return [a, b]; }
async function race(srv) { const [a, b] = await room(srv); b.set(0x226, b.slot, 152); b.set(0x255, b.slot, 1); await sleep(150); a.msg(0xb3); await sleep(150); a.msg(0xc5); b.msg(0xc5); await sleep(150); if (![...srv.on.netgather.clients.values()].every(c => c.game && c.game.startTick)) throw new Error("the race did not start"); for (const p of [a, b]) p.be1 = setInterval(() => { const d = Buffer.alloc(0x28, 1); d[0] = 0xbe; d[1] = p.slot; p.linkFrame(0xfffe, d); }, 62); return [a, b]; }
const tests = [];
const test = (n, f) => tests.push([n, f]);
const back = async p => { p.deaf = false; await p.open(); p.ack(); p.again(); await sleep(300); };
for (const [where, setup] of [['lobby', two], ['room', room], ['race', race]]) for (const [how, gap] of [['cut', 0.5], ['cut', 10], ['half', 0.5], ['half', 10], ['cut', 25], ['cut', 40]])
  test(`${where}: ${how}, back after ${gap} s`, async (srv, say) => {
    const [a, b] = await setup(srv); const v = b.vip, slot = b.slot, n0 = names(a), h = how === 'half' ? b.half() : (b.cut(), null);
    await sleep(gap * 1000 * 0.9); const mid = names(a); await sleep(gap * 100);
    b.app = []; b.chat('hello'); await back(b);
    say(`address ${v === b.vip ? 'kept' : 'new'}, others saw ${n0} -> ${mid} -> ${names(a)}, the message sent in the break ${a.chats().includes('hello') ? 'arrived' : 'LOST'}, told it is out: ${b.kicked ? 'yes' : 'no'}, on the server: ${[...srv.on.netgather.clients.values()].map(c => `${c.persona}/${c.game ? 'slot ' + c.gameSlot : 'lobby'}`).join(' ')}`);
    h?.destroy();
  });
test('lobby: half, never back: how long the double stays', async (srv, say) => { const [a, b] = await two(srv); const h = b.half(); say(`the dead player stays ${await until(() => !/Bob/.test(names(a)), 60000)}, its socket is counted ${await until(() => srv.on.status().tabs === 1, 100000)} more`); h.destroy(); });
test('lobby: the page logs in again after a break (double)', async (srv, say) => { const [a, b] = await two(srv); const h = b.half(); await sleep(4000); b.sid = crypto.randomBytes(16).toString('hex'); await b.open(); await b.login(); say(`list: ${names(a)}`); h.destroy(); });
test('race: the tab is closed (goodbye)', async (srv, say) => { const [a, b] = await race(srv); b.ws(Buffer.from([3, 0xe9]), 8); say(`out after ${await until(() => !/Bob/.test(names(a)), 60000)}`); });
test('the server restarts', async (srv, say) => { const [a, b] = await race(srv); await srv.stop(); await sleep(1000); Object.assign(srv, await server()); await a.open(); await b.open(); a.ack(); b.ack(); say(`the game hears that its place is gone after ${await until(() => a.kicked, 5000)}`); });
test('a planned restart with the state kept', async (srv, say) => {
  const [a, b] = await race(srv); if (!srv.on.save) { say('no such thing here'); return; }
  const f = path.join(os.tmpdir(), 'conn-session-test', 'state.bin'), v = b.vip; const bots = srv.on.netgather.games.values().next().value.members.length;
  await srv.stop(); Object.assign(srv, await server(f)); await srv.stop();                       // an empty one first: no file
  const s1 = await server(f), [c, d] = await (async () => { a.end(); b.end(); clearInterval(a.be1); clearInterval(b.be1); return race(s1); })(), vd = d.vip;
  s1.on.save(); await s1.stop(); d.app = []; d.chat('during'); await sleep(1000); Object.assign(srv, await server(f)); await back(c); await back(d); await sleep(1500);
  say(`address ${vd === d.vip ? 'kept' : 'new'}, told out: ${c.kicked || d.kicked ? 'yes' : 'no'}, names ${names(c)}, message ${c.chats().includes('during') ? 'arrived' : 'LOST'}, members ${srv.on.netgather.games.values().next().value.members.length} of ${bots}, car states in the last second ${c.be.filter(x => x[0] > Date.now() - 1000 && x[1][1] === d.slot).length}`);
  c.msg(0xb7, -2, -1); d.msg(0xb7, -2, -1); await sleep(200); say(`race over: ${!srv.on.netgather.games.values().next().value.racing}`); });
test('car states in a second', async (srv, say) => { const [a, b] = await race(srv); for (let i = 0; i < 4; i++) { await sleep(1000); say(`${a.be.filter(x => x[0] > Date.now() - 1000 && x[1][1] === b.slot).length} of B, ${a.be.filter(x => x[0] > Date.now() - 1000 && x[1][1] === 0xff).length} from the server`); } });
test('somebody else with the same number', async (srv, say) => {
  who = { s1: 'Alice', s2: 'Mallory' }; const a = page('Alice', { cookie: 's1' }), g = page('Guest'); await a.open(); await a.login(); await g.open(); await g.login();
  const m = page('Mallory', { sid: a.sid, cookie: 's2' }), n = page('Nobody', { sid: a.sid }); await m.open(); await n.open(); await sleep(200);
  say(`Alice ${a.sock ? 'stays connected' : 'is thrown out'}, another account gets ${m.vip === a.vip ? 'HER ADDRESS' : 'its own address'}, no account ${n.vip === a.vip ? 'HER ADDRESS' : 'its own address'}`);
  const y = page('Alice', { sid: a.sid, cookie: 's1' }); await y.open(); await sleep(100); say(`the same number and account: ${y.vip === a.vip ? 'the place moves over' : 'an address of its own'}, the old one ${a.sock ? 'stays connected' : 'is closed'}`); who = {}; [m, n, y, g].forEach(p => p.end()); });
test('a page that opens and drops 40 connections', async (srv, say) => { for (let i = 0; i < 40; i++) { const p = page('P' + i); await p.open(); if (i % 2) await p.login(); p.cut(); p.end(); } await sleep(300); say(`tabs kept: ${srv.on.status().tabs}, players: ${srv.on.status().players.length}`); });
for (const [n, f] of tests) { if (!n.includes(ONLY)) continue;
  const srv = await server(), out = []; const all = [];
  try { await f(srv, t => out.push(t)); } catch (e) { out.push('FAILED ' + e.stack.split('\n').slice(0, 2).join(' ')); }
  SAY(`${n}: ${out.join('; ')}`); await srv.stop(); await sleep(50); }
process.exit(0);
