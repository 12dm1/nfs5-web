// nfs5-web ON1: the virtual network's switch and the online service in one place.
//
// Every browser tab with the game opens one WebSocket to /lan (web/src/net/lan.ts) and gets a virtual address
// 10.77.1.x. Its frames (big-endian, as nfsu2-web's switch):
//   [0] kind  [1..3] 0  [4..7] source vip  [8..11] destination vip  [12..13] source port  [14..15] destination port
//   [16..] payload
//   kind 1 (NET_KIND_UDP): a datagram. For the entry port (9442) or the server's address it goes to the NetGather
//          server (netgather.mjs, the Internet mode's lobby and races), else to the tab with that address.
//   kind 5 (NET_KIND_LAN_ICMP): an ICMP message; an echo request is answered here, from the address it was sent to.
//   kind 0x40 (to the page only): hello, [4..7] the tab's address, [8..11] the netmask.
//   kind 0x50: the page and match.mjs (ON3, the online overlay), JSON text both ways; no address in it.
// PC players (the PC mod's dx11z with net_entry_host pointing here) reach the same NetGather server over real UDP
// (udpPort), so browsers and PCs share one lobby.
//
// CLOUD1 (docs/tasks/CLOUD1-cloud-saves.md "Online"): a browser signed in to the site plays under its account name, whatever the game's
// profile is called (identify(req): the account of the upgrade's cookie); anyone else plays under the name typed,
// unless that name is an account's (taken(name)), then as "<name>-guest". A join is held (with what follows it from the
// same client) until that is decided. The WebSocket upgrade must come from the site's own pages (Origin), and one
// address may hold at most MAX_TABS_PER_IP connections (MAX_TABS in all).
import crypto from 'node:crypto';
import dgram from 'node:dgram';
import fs from 'node:fs';
import path from 'node:path';
import v8 from 'node:v8';
import { createNetGather } from './netgather.mjs';
import { createMatch } from './match.mjs';
import { createStats } from './stats.mjs';

export const SERVER_VIP = 0x0A4D0001;          // 10.77.0.1 (winsock_web.c NET_SERVER_VIP)
const NETMASK = 0xFFFF0000;
const ENTRY_PORT = 9442;
const CTL_PORT = 9443;              // ON2: text lines between the server and the game's runtime (winsock_web.c online_ctl_*)
const K_UDP = 1, K_ICMP = 5, K_HELLO = 0x40, K_MATCH = 0x50;
const MAX_FRAME = 8192;                // the game's datagrams are at most 1472 bytes + the 16-byte header
// Every open game page holds one connection, single player too; a school, a family or a mobile carrier is one address.
const MAX_TABS = 2000, MAX_TABS_PER_IP = 64;
const MAX_LOGINS = 4;                  // lobby clients of one tab (the game logs in 2..3 times, each from a new port)
// what a tab may send: the driver of a race with 7 bots and 5 police cars ~230 frames a second
const FRAMES_S = 600, FRAMES_SAVED = 6000;
// what waits for a tab that does not read: car states are left out from the first number on (the next one is newer anyway),
// at the second the tab is dropped (a memory of 256 MB for everybody)
const LATE_STATES = 48 * 1024, LATE_MAX = 2 * 1024 * 1024;
const LOG_MAX = 20e6, LOG_FILES = 60;  // bytes of one log file, files kept
// A browser that vanished without closing (phone asleep, network switch) leaves an idle socket nobody notices: the
// server pings every PING_S and drops a tab silent for IDLE_S (browsers answer pings by themselves). Without it the
// dead tabs pile up until their IP hits MAX_TABS_PER_IP (429 for everyone behind that address).
const PING_S = 30, IDLE_S = 95;
// CONN: a page names itself with a random number (the WebSocket subprotocol "s<number>", web/src/net/lan.ts: a header, the address gets into
// nginx's log). When its connection breaks without a goodbye, its
// address and its place in the lobby, room or race stay until the lobby gives the player up (netgather.mjs patience); the page
// that comes back with the same number, signed in to the same account as before, gets both back.
const SID = /(?:^|,)\s*s([0-9a-f]{32})\s*(?:,|$)/, AWAY_PER_IP = 16;
const NAME_MAX = 15;                   // the join's info field: "<persona>~<version>~<version>" in 24 bytes
const ipText = v => `${v >>> 24}.${(v >>> 16) & 255}.${(v >>> 8) & 255}.${v & 255}`;
const ipNum = t => t.split('.').reduce((a, b) => ((a << 8) | (+b & 255)) >>> 0, 0);

/** the typed name as the lobby shows it: printable, no '~' (the info field's separator), NAME_MAX at most */
export const cleanName = s => String(s).replace(/[\x00-\x1f\x7f~]/g, '').slice(0, NAME_MAX).trim() || 'Player';
/** the address a connection came from: nginx's X-Real-IP on the loopback, else the socket's; null for a loopback
 *  connection nginx did not name (a test, or an nginx without the header: then no per-address limit, never one
 *  limit for everybody) */
function peerAddress(req) {
  const a = (req.socket && req.socket.remoteAddress || '').replace(/^::ffff:/, '');
  const loop = a === '127.0.0.1' || a === '::1';
  const real = req.headers['x-real-ip'];
  if (loop) return typeof real === 'string' && real ? real : null;
  return a || null;
}

export function createOnline({ dataDir, carsJson, udpPort = 0, logDir, verbose = false, identify = null, taken = null, origins = [], netSim = null, stateFile = '', haveCar = () => true } = {}) {
  fs.mkdirSync(logDir, { recursive: true });
  const logFile = path.join(logDir, `online-${new Date().toISOString().replace(/[:.]/g, '-')}.log`);
  // a full disk costs the log, not the server; after LOG_MAX bytes a new file, the oldest go
  let file = null, logged = 0, part = 0;
  function openLog() {
    try { for (const f of fs.readdirSync(logDir).filter(x => /^online-.*\.log$/.test(x)).sort().slice(0, 1 - LOG_FILES)) fs.unlinkSync(path.join(logDir, f)); } catch {}
    const f = file = fs.createWriteStream(part ? logFile.replace(/\.log$/, `.${String(part).padStart(3, '0')}.log`) : logFile, { flags: 'a' });
    f.on('error', e => { if (file === f) file = null; console.error('[online] no log file: ' + e.message); });
    logged = 0; part++;
  }
  openLog();
  const logStream = { write(t) { if (!file) return; if (logged > LOG_MAX) { file.end(); openLog(); } logged += t.length; file.write(t); } };
  const t0 = Date.now();
  const log = line => {
    const text = `[${((Date.now() - t0) / 1000).toFixed(3).padStart(9)}] ${line}`;
    if (!verbose && /^\s{4}/.test(line)) { logStream.write(text + '\n'); return; }
    console.log('[online] ' + text); logStream.write(text + '\n');
  };
  const tabs = new Map();          // vip -> connection
  const perIp = new Map();         // address -> open connections
  const sessions = new Map();      // sid -> the tab (with a connection, or away)
  let nextHost = 1;
  let udp = null;

  function frame(kind, src, dst, sport, dport, payload) {
    const f = Buffer.alloc(16 + payload.length);
    f[0] = kind; f.writeUInt32BE(src >>> 0, 4); f.writeUInt32BE(dst >>> 0, 8);
    f.writeUInt16BE(sport, 12); f.writeUInt16BE(dport, 14); payload.copy(f, 16);
    return f;
  }
  // ---- CLOUD1 names: the decision per client key ("ip:port"), and the datagrams held while it is made
  const decided = new Map(), held = new Map();
  function joinTyped(msg) {
    if (msg[0] !== 0x6a || msg.length < 1 + 0x88) return null;
    const b = msg.subarray(1 + 0x70, 1 + 0x70 + 0x18), z = b.indexOf(0);
    return (z < 0 ? b : b.subarray(0, z)).toString('latin1').split('~')[0];
  }
  async function decide(rinfo, typed) {
    const name = cleanName(typed);
    if (rinfo.tab && rinfo.tab.account) return rinfo.tab.account;
    if (taken && await taken(name)) return `${name.slice(0, NAME_MAX - 6)}-guest`;
    return name;
  }
  function toLobby(key, rinfo, msg) {
    const q = held.get(key);
    if (q) { if (q.length < 64) q.push([rinfo, msg]); return; }
    const typed = identify || taken ? joinTyped(msg) : null;
    if (typed !== null) {
      const d = decided.get(key);
      if (!d || d.typed !== typed || d.tab !== rinfo.tab) {
        held.set(key, [[rinfo, msg]]);
        void decide(rinfo, typed).catch(() => cleanName(typed)).then(name => {
          if (decided.size > 20000) decided.clear();
          decided.set(key, { typed, tab: rinfo.tab, name });
          if (name !== cleanName(typed)) log(`  name: "${cleanName(typed)}" plays as "${name}"${rinfo.tab && rinfo.tab.account ? ' (signed in)' : ' (a guest under an account\'s name)'}`);
          const list = held.get(key) || [];
          held.delete(key);
          for (const [r, m] of list) toLobby(key, r, m);
        });
        return;
      }
    }
    if (msg[0] === 0x6a && rinfo.tab && !ng.clients.has(key)) {
      const mine = `${ipText(rinfo.tab.vip)}:`;
      let n = 0;
      for (const k of ng.clients.keys()) if (k.startsWith(mine)) n++;
      if (n >= MAX_LOGINS) return;
    }
    if (rinfo.tab && !rinfo.tab.open) return;           // it closed while its name was looked up
    ng.datagram(key, rinfo, msg);
  }

  // ON3: who would like to race. A name that is an account's stays its owner's here, too (decide)
  const stats = createStats({ dir: logDir, log });
  const match = createMatch({
    stat: ev => stats.write(ev),
    tabs: () => tabs.values(), games: { get: id => ng.games.get(id), values: () => ng.games.values() }, humans: g => ng.humans(g), log,
    say: (g, text) => ng.gameChat(g, text), sayTo: (g, c, text) => ng.chatTo(g, c, text), ctl: (c, text) => ng.ctl(c, text), ready: (g, c) => ng.readyOf(g, c), changed: g => ng.broadcastGame(g),
    send: (t, v) => { if (t.socket) t.send(frame(K_MATCH, SERVER_VIP, t.vip, 0, 0, Buffer.from(JSON.stringify(v), 'utf8'))); },
  });
  function onMatch(tab, payload) {
    let v; try { v = JSON.parse(payload.toString('utf8')); } catch { return; }
    if (v && v.t === 'me' && !tab.account) {
      const typed = cleanName(v.name || '');
      if (tab.typed !== typed) { tab.typed = typed; tab.nameNow = typed; void decide({ tab }, typed).then(n => { if (tab.typed === typed) { tab.nameNow = n; if (tab.m) tab.m.name = n; } }, () => {}); }
      v.name = tab.nameNow;
    }
    ng.whole(() => match.message(tab, v));
  }
  const ng = createNetGather({
    log, verbose, match, haveCar,
    personaFor(key, typed) { const d = decided.get(key); return d && d.typed === typed ? d.name : cleanName(typed); },
    carFile: dataDir ? path.join(dataDir, 'FEData', 'Data', 'nfs5.car') : '',
    carsJson: carsJson || '',
    // the career tournaments left the online modes (user 2026-12-25); their code stays for the tests and for a co-op career
    trnFile: dataDir && process.env.NFS5_ONLINE_CAREER === '1' ? path.join(dataDir, 'FEData', 'Data', 'nfs5.trn') : '',
    ctlSend(rinfo, text) {
      const t = rinfo && rinfo.tab;
      if (!t || !t.open) return;
      const f = frame(K_UDP, SERVER_VIP, t.vip, CTL_PORT, CTL_PORT, Buffer.from(text, 'latin1'));
      if (t.socket) t.send(f); else if (t.kept.length < 32) t.kept.push(f);      // nobody sends a control line twice
    },
    closeTab(rinfo, why) { if (rinfo && rinfo.tab && rinfo.tab.close) rinfo.tab.close(why); },
    transmit(rinfo, pkt) {
      if (rinfo.tab && rinfo.tab.late() > LATE_STATES && pkt.length > 8 && pkt[3] === 0xff && pkt[4] === 0xfe) { rinfo.tab.left++; return; }
      if (rinfo.tab) { if (rinfo.tab.open) rinfo.tab.send(frame(K_UDP, rinfo.serverIp, rinfo.tab.vip, rinfo.serverPort, rinfo.port, pkt)); }
      else if (udp) udp.send(pkt, rinfo.port, rinfo.address);
    },
  });
  const timer = setInterval(() => {
    ng.tick();
    try { ng.whole(() => match.tick()); } catch (e) { if (!matchFault) log(`error in the matching: ${e && e.stack || e}`); matchFault = true; }
    for (const tab of [...tabs.values()]) if (!tab.socket && !clientsOf(tab).length) tab.close('did not come back');
  }, 1000);
  let matchFault = false;
  const clientsOf = tab => [...ng.clients.values()].filter(c => c.rinfo && c.rinfo.tab === tab);
  const sweep = setInterval(() => {
    const now = Date.now();
    for (const tab of [...tabs.values()]) {
      if (tab.socket && now - tab.heard > IDLE_S * 1000) tab.close('silent');
      else tab.ping();
    }
  }, PING_S * 1000);
  if (sweep.unref) sweep.unref();

  function onFrame(tab, b) {
    if (b.length < 16) return;
    const t = performance.now();
    tab.n = Math.min(FRAMES_SAVED, tab.n + (t - tab.nt) * FRAMES_S / 1000) - 1; tab.nt = t;
    if (tab.n < 0) { tab.close('flood'); return; }
    const kind = b[0], dst = b.readUInt32BE(8), sport = b.readUInt16BE(12), dport = b.readUInt16BE(14);
    const payload = b.subarray(16);
    if (kind === K_UDP) {
      if (dport === CTL_PORT) {
        const c = [...ng.clients.values()].find(x => x.rinfo && x.rinfo.tab === tab);
        if (c) ng.control(c, payload.toString('latin1'));
        return;
      }
      if (dport === ENTRY_PORT || dst === SERVER_VIP) {
        toLobby(`${ipText(tab.vip)}:${sport}`, { address: ipText(tab.vip), port: sport, tab, serverIp: dst, serverPort: dport }, payload);
        return;
      }
      // nothing goes from tab to tab: the races run through the server, LAN and IP play are not in the browser's menus
      return;
    }
    if (kind === K_MATCH) { if (payload.length <= 600) onMatch(tab, payload); return; }
    if (kind === K_ICMP && payload.length <= 1100 && payload.length >= 8 && payload[0] === 8) {     // echo request -> echo reply
      const r = Buffer.from(payload);
      r[0] = 0; r[2] = 0; r[3] = 0;
      let sum = 0;
      for (let i = 0; i + 1 < r.length; i += 2) sum += r.readUInt16BE(i);
      if (r.length & 1) sum += r[r.length - 1] << 8;
      while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
      r.writeUInt16BE(~sum & 0xffff, 2);
      tab.send(frame(K_ICMP, dst, tab.vip, 0, 0, r));
    }
  }

  // ---- a minimal WebSocket server (RFC 6455: binary frames, ping, close) ----
  /** the page's origin: none (not a browser), this host's, or one of `origins` (the site's, behind nginx) */
  function originOk(req) {
    const o = req.headers.origin;
    if (o === undefined) return true;
    let host;
    try { host = new URL(o).host; } catch { return false; }
    return host === req.headers.host || origins.some(x => { try { return new URL(x).host === host; } catch { return false; } });
  }
  function upgrade(req, socket) {
    // a refusal is an answer, not a dropped connection (behind nginx a drop is a 502 and a line in its error log)
    const refuse = status => socket.end(`HTTP/1.1 ${status}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
    if (!req.headers['sec-websocket-key']) { refuse('400 Bad Request'); return; }
    if (!originOk(req)) { refuse('403 Forbidden'); return; }
    const addr = peerAddress(req);
    if (tabs.size >= MAX_TABS) { refuse('503 Service Unavailable'); return; }
    if (addr && (perIp.get(addr) || 0) >= MAX_TABS_PER_IP) { refuse('429 Too Many Requests'); return; }
    if (addr) perIp.set(addr, (perIp.get(addr) || 0) + 1);
    let released = false;
    const release = () => {
      if (released || !addr) return;
      released = true;
      const n = (perIp.get(addr) || 1) - 1;
      if (n > 0) perIp.set(addr, n); else perIp.delete(addr);
    };
    socket.on('close', release);
    const sid = (SID.exec(req.headers['sec-websocket-protocol'] || '') || [])[1] || null;
    if (!identify) { accept(req, socket, null, release, addr, sid); return; }
    let done = false;
    const go = account => { if (done) return; done = true; if (socket.destroyed) { release(); return; } accept(req, socket, account, release, addr, sid); };
    setTimeout(() => go(null), 2000);
    Promise.resolve().then(() => identify(req)).then(a => go(typeof a === 'string' && a ? a : null), () => go(null));
  }
  function accept(req, socket, account, release, addr, sid) {
    const key = req.headers['sec-websocket-key'];
    const accept = crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
    socket.write('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n' +
                 `Sec-WebSocket-Accept: ${accept}\r\n${/(?:^|,)\s*nfs5\s*(?:,|$)/.test(req.headers['sec-websocket-protocol'] || '') ? 'Sec-WebSocket-Protocol: nfs5\r\n' : ''}\r\n`);
    socket.setNoDelay(true);
    const known = sid ? sessions.get(sid) : null;
    // the number alone is not enough for a signed-in player's place; a number that is taken by somebody else is no session
    const back = known && known.account === account ? known : null;
    const version = (/[?&]v=([\w.-]{1,24})/.exec(req.url || '') || [])[1] || '';
    const proto = +((/[?&]p=(\d{1,4})/.exec(req.url || '') || [])[1] || 0);         // the page's online format (web/src/net/lan.ts LAN_PROTO)
    const tab = back || newTab(account, known ? null : sid);
    tab.version = version; tab.proto = proto;
    if (back && tab.socket) { const old = tab.socket; tab.socket = null; old.destroy(); }        // the server had not noticed the break
    tab.socket = socket; tab.addr = addr; tab.heard = Date.now();
    log(back ? `tab ${ipText(tab.vip)} is back after ${tab.awayAt ? ((Date.now() - tab.awayAt) / 1000).toFixed(1) + ' s' : 'a break the server did not see'}`
             : `tab ${ipText(tab.vip)} connected${account ? ` (signed in as ${account})` : ''}${version ? `, page ${version} format ${proto}` : ''} (${tabs.size} tabs)`);
    tab.awayAt = 0;
    tab.send(frame(K_HELLO, tab.vip, NETMASK, 0, 0, Buffer.from([back ? 1 : 0])));
    for (const f of tab.kept.splice(0)) tab.send(f);
    if (back) for (const c of clientsOf(tab)) ng.resumed(c);
    read(tab, socket, release);
  }
  function newTab(account, sid, old = 0) {
    const next = () => (0x0A4D0100 + 1 + (nextHost++ - 1) % 0xFEFE) >>> 0;     // 10.77.1.1 .. 10.77.255.254, then again from the start
    let vip = old || next();
    while (!old && tabs.has(vip)) vip = next();
    const tab = {
      vip, proto: 0, version: '', open: true, socket: null, account, sid, addr: null, heard: Date.now(), awayAt: 0, kept: [],
      since: Date.now(), n: FRAMES_SAVED, nt: performance.now(), left: 0, rtt: [], pinged: 0, silent: 0,
      late() { return this.socket ? this.socket.writableLength : 0; },
      ping() { if (this.socket) { this.pinged = performance.now(); this.socket.write(Buffer.from([0x89, 0])); } },
      send(data) {                                     // away: lost, as a datagram is; the game's link sends what matters again
        if (!this.socket) return;
        if (this.socket.writableLength > LATE_MAX) { const s = this.socket; this.away('does not read'); s.destroy(); return; }
        const n = data.length;
        const h = n < 126 ? Buffer.from([0x82, n]) : n < 65536 ? Buffer.from([0x82, 126, n >> 8, n & 255]) : null;
        if (!h) return;
        this.socket.write(Buffer.concat([h, data]));
      },
      close(why) {                                     // for good: the player leaves the lobby and the race
        if (!this.open) return;
        this.open = false; tabs.delete(this.vip); if (this.sid) sessions.delete(this.sid);
        for (const key of [...ng.clients.keys()]) if (key.startsWith(ipText(this.vip) + ':')) ng.drop(key);
        for (const key of [...decided.keys()]) if (key.startsWith(ipText(this.vip) + ':')) decided.delete(key);
        // what a player's connection was like: for how long, the way there and back (the pings' answers), the longest silence
        const r = this.rtt.slice().sort((a, b) => a - b);
        log(`tab ${ipText(this.vip)} gone (${why}); ${tabs.size} tabs; ${Math.round((Date.now() - this.since) / 1000)} s${r.length ? `, round trip ${r[r.length >> 1]} ms, worst ${r[r.length - 1]}` : ''}, longest silence ${(this.silent / 1000).toFixed(1)} s${this.left ? `, ${this.left} car states left out` : ''}`);
        const s = this.socket; this.socket = null; if (s) s.destroy();
      },
      away(why) {                                      // the connection is gone, the player may come back
        const n = this.addr ? [...tabs.values()].filter(t => !t.socket && t.addr === this.addr).length : 0;
        if (!this.sid || !clientsOf(this).length || n >= AWAY_PER_IP) { this.close(why); return; }
        this.socket = null; this.awayAt = Date.now();
        log(`tab ${ipText(this.vip)} away (${why})`);
      },
    };
    // tests only (server.mjs --net-sim <ms>[,<jitter ms>[,<stall %>]]): the way to a tab takes that long, in order as TCP
    // keeps it; a stall is a lost segment that holds everything behind it for 250 ms
    if (netSim) {
      const now = tab.send, queue = [];
      let ready = 0;
      tab.send = data => {
        const t = performance.now();
        ready = Math.max(ready, t + netSim.ms + Math.random() * netSim.jitter + (Math.random() * 100 < netSim.stall ? 250 : 0));
        queue.push(data);
        setTimeout(() => now.call(tab, queue.shift()), ready - t);
      };
    }
    tabs.set(tab.vip, tab);
    if (sid) sessions.set(sid, tab);
    return tab;
  }
  function read(tab, socket, release) {
    let buf = Buffer.alloc(0);
    // a connection this tab does not have any more says nothing for it
    const lost = (why, final) => { release(); socket.destroy(); if (tab.socket !== socket) return; if (final) tab.close(why); else tab.away(why); };
    socket.on('data', d => {
      if (tab.socket !== socket) return;
      const now = Date.now();
      if (now - tab.heard > tab.silent) tab.silent = now - tab.heard;
      tab.heard = now;
      buf = buf.length ? Buffer.concat([buf, d]) : d;
      for (;;) {
        if (buf.length < 2) return;
        const op = buf[0] & 15, masked = buf[1] & 128;
        let n = buf[1] & 127, off = 2;
        if (n === 126) { if (buf.length < 4) return; n = buf.readUInt16BE(2); off = 4; }
        else if (n === 127) { if (buf.length < 10) return; n = Number(buf.readBigUInt64BE(2)); off = 10; }
        if (n > MAX_FRAME) { lost('frame too big', true); return; }
        const mask = masked ? buf.subarray(off, off + 4) : null;
        if (masked) off += 4;
        if (buf.length < off + n) return;
        const p = Buffer.from(buf.subarray(off, off + n));
        if (mask) for (let i = 0; i < n; i++) p[i] ^= mask[i & 3];
        buf = buf.subarray(off + n);
        if (!tab.open) return;
        if (op === 2) { try { onFrame(tab, p); } catch (e) { log(`error in a frame of ${ipText(tab.vip)}: ${e && e.stack || e}`); } }
        // a goodbye (the page was closed or left: 1001) is final, 4000 is lan.ts giving up a connection that has gone silent
        else if (op === 8) { socket.write(Buffer.from([0x88, 0])); lost(p.length >= 2 ? `closed, code ${p.readUInt16BE(0)}` : 'closed', !(p.length >= 2 && p.readUInt16BE(0) === 4000)); return; }
        else if (op === 10) { if (tab.pinged) { tab.rtt.push(Math.round(performance.now() - tab.pinged)); if (tab.rtt.length > 200) tab.rtt.shift(); tab.pinged = 0; } }
        else if (op === 9 && p.length <= 125) socket.write(Buffer.concat([Buffer.from([0x8a, p.length]), p]));
      }
    });
    socket.on('close', () => lost('socket closed'));
    socket.on('error', e => lost(e.code || e.message));
  }

  if (udpPort) {
    udp = dgram.createSocket('udp4');
    udp.on('message', (msg, rinfo) => toLobby(`${rinfo.address}:${rinfo.port}`, { address: rinfo.address, port: rinfo.port }, msg));
    udp.on('error', e => log(`UDP error: ${e.message}`));
    udp.bind(udpPort, '0.0.0.0', () => log(`PC players: UDP on 0.0.0.0:${udpPort}`));
  }
  // CONN: a planned restart: the process before left its players here (save, on SIGTERM); their pages come back within moments
  function save() {
    const list = [...tabs.values()].filter(t => t.sid && clientsOf(t).length).map(({ vip, sid, account, addr, kept }) => ({ vip, sid, account, addr, kept }));
    const data = v8.serialize({ at: Date.now(), nextHost, tabs: list, decided: [...decided].map(([k, d]) => [k, { typed: d.typed, name: d.name, vip: d.tab ? d.tab.vip : 0 }]), lobby: ng.dump() });
    fs.writeFileSync(stateFile, data, { mode: 0o600 });
    log(`state kept for the next server: ${list.length} tabs, ${data.length} bytes`);
  }
  if (stateFile && fs.existsSync(stateFile)) try {
    const d = v8.deserialize(fs.readFileSync(stateFile));
    fs.unlinkSync(stateFile);
    if (Date.now() - d.at < 60000) {
      nextHost = d.nextHost;
      for (const t of d.tabs) { const tab = newTab(t.account, t.sid, t.vip); tab.addr = t.addr; tab.kept = t.kept; tab.awayAt = Date.now(); }
      for (const [k, x] of d.decided) if (tabs.has(x.vip)) decided.set(k, { typed: x.typed, name: x.name, tab: tabs.get(x.vip) });
      ng.load(d.lobby, vip => tabs.get(vip) || { vip, open: false });
    }
  } catch (e) { log(`the state of the server before is not usable: ${e.message}`); }
  log(`online service up, log ${logFile}`);
  return { upgrade, save, netgather: ng, status: () => ({ tabs: tabs.size, ...ng.status(), now: match.numbers() }), setLastRace: t => ng.setLastRace(t), tabs, close() { clearInterval(timer); clearInterval(sweep); if (udp) udp.close(); }, log };
}
export { ipText, ipNum };
