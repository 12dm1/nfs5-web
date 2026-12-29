// The Internet mode's entry server: EA NetGather session host + the game's lobby protocol, after the PC mod's
// N1 server (M:/Games/nfspu_nglide/_mod/netserver/server.js; protocol notes in _mod/docs/findings/
// N1-internet-entry-server.md). Transport-free: the caller hands in datagrams and sends what comes out, so one
// lobby serves browsers (virtual network over a WebSocket, web/online/vnet.mjs) and PC players (real UDP).
//
//   const ng = createNetGather({ transmit(rinfo, buf), log, carFile, carsJson, verbose, personaFor(key, typed) })
//   personaFor: the name a client plays under (CLOUD1: a signed-in browser's account name; vnet.mjs decides it)
//   ng.datagram(key, rinfo, buf)   a datagram from a client; key identifies the client's socket
//   ng.tick()                      once a second: keepalives, resends, timeouts
import fs from 'node:fs';
import { loadTournaments, onlineEvents, createTournament } from './tournament.mjs';
import { allowed, ruleLine, ruleText, RULES } from './carrules.mjs';

export function createNetGather({ transmit, ctlSend = () => {}, log = console.log, carFile = '', carsJson = '', trnFile = '', verbose = false,
                                  personaFor = (key, typed) => typed, closeTab = () => {},
                                  haveCar = () => true,        // (model): the players' games have its files; a bot in another car keeps everybody from READY
                                  match = null } = {}) {       // ON3 (match.mjs): told of rooms and who comes in, asked about private ones
// ON2 career tournaments (tournament.mjs): the events that can run online
const EVENTS = onlineEvents(loadTournaments(trnFile));
if (EVENTS.length) log(`career tournaments: ${EVENTS.length} events for online (${trnFile})`);
function hexdump(buf, max = 512) {
  const lines = [];
  const n = Math.min(buf.length, max);
  for (let off = 0; off < n; off += 16) {
    const chunk = buf.subarray(off, Math.min(off + 16, n));
    const hex = [...chunk].map(b => b.toString(16).padStart(2, '0')).join(' ');
    const ascii = [...chunk].map(b => (b >= 0x20 && b < 0x7f ? String.fromCharCode(b) : '.')).join('');
    lines.push(`    ${off.toString(16).padStart(4, '0')}  ${hex.padEnd(47)}  ${ascii}`);
  }
  if (n < buf.length) lines.push(`    ... ${buf.length - n} more bytes`);
  return lines.join('\n');
}
function cstr(buf, off, len) {
  const s = buf.subarray(off, off + len);
  const z = s.indexOf(0);
  return (z >= 0 ? s.subarray(0, z) : s).toString('latin1');
}
function typeName(t) {
  const c = String.fromCharCode(t);
  return /[ -~]/.test(c) ? `'${c}' 0x${t.toString(16)}` : `0x${t.toString(16)}`;
}

const MAX_SLOTS = 8;         // players of one game
const MAX_CLIENTS = 400;     // connections to the server (the client ignores the number in the join answer, 00588A80 'a')
const clients = new Map();   // "ip:port" -> { slot, account, persona, lastSeen, rinfo }
function freeSlot() {
  const used = new Set([...clients.values()].map(c => c.slot));
  for (let s = 0; s < MAX_CLIENTS; s++) if (!used.has(s)) return s;
  return -1;
}
// A message that breaks the server's code (a short or garbled one) costs its sender that message, not everybody the server.
let faults = 0;
function guarded(what, f) {
  try { return f(); } catch (e) {
    if (++faults <= 50 || faults % 1000 === 0) log(`error ${faults} in ${what}: ${e && e.stack ? e.stack.split('\n').slice(0, 3).join(' | ') : e}`);
    return undefined;
  }
}

function send(rinfo, type, payload) {
  const pkt = Buffer.concat([Buffer.from([type]), payload || Buffer.alloc(0)]);
  transmit(rinfo, pkt);
  if (verbose) log(`UDP -> ${rinfo.address}:${rinfo.port} ${typeName(type)} ${pkt.length} bytes\n${hexdump(pkt)}`);
}

// ---- reliable link (llpacket) ----
const SEQ_WRAP = 0xfffc;           // valid sequence numbers 0..0xFFFB
const SEQ_ACK = 0xfffd, SEQ_UNRELIABLE = 0xfffe, SEQ_CLOSE = 0xffff;
const nextSeq = s => (s + 1) % SEQ_WRAP;
const RESEND = 64, UNACKED_MAX = 20000, UNACKED_MS = 60000;      // a number alone is no reason early: the others make the messages, not who waits for them
function seqDiff(a, b) { return (a - b + SEQ_WRAP) % SEQ_WRAP; }   // a - b in the ring

function linkOf(c) {
  if (!c.link) c.link = { recvLast: 0, sendNext: 1, channel: 0, unacked: [], sent: 0, setup: null, connected: false };
  return c.link;
}
function frame(l, seq, data) {
  const f = Buffer.alloc(6 + data.length);
  f.writeUInt16BE(l.recvLast, 0);
  f.writeUInt16BE(seq, 2);
  f[4] = l.channel;
  f[5] = data.length;
  data.copy(f, 6);
  return f;
}
function sendLinkRaw(c, f, quiet) {
  const pkt = Buffer.concat([Buffer.from([0x3d]), f]);
  transmit(c.rinfo, pkt);
  if (!quiet && verbose) log(`LINK -> ${c.account} ack=${f.readUInt16BE(0)} seq=${f.readUInt16BE(2)} len=${f[5]}
${hexdump(pkt)}`);
}
function sendAck(c, quiet = true) { sendLinkRaw(c, frame(linkOf(c), SEQ_ACK, Buffer.alloc(0)), quiet); }
// Reliable application data to a client (resent until acknowledged).
// CHAT1 (2026-12-25): a chat line took 20-30 s in a room with bots. A join sends its players hundreds of setup records, one
// message each; the browser's socket holds 64 datagrams, the rest of the burst was lost and came again once a second, 64 at a
// time, and the chat line waited behind them all. Now (1) setup records made by one datagram go out packed, as many as fit in a
// message (004B4B80 walks through them), and (2) at most WINDOW messages are on their way to a client, the next ones follow its
// acknowledgement (its link answers at the latest after half a second).
const WINDOW = 40, PACK_MAX = 236;     // bytes of records; the game's own picture messages have 232 + 8
let depth = 0;                         // inside datagram() / tick() ...: they flush at their end
const packing = new Set();
function sendReliable(c, data, quiet = false) {
  if (c.bot) return;                   // a bot has no connection
  const l = linkOf(c);
  if (data[0] === 0xbc && data.length > 4 && data.length - 4 <= PACK_MAX && data.readUIntBE(1, 3) === 0) {
    if (l.setup && l.setup.size + data.length - 4 > PACK_MAX) flushSetup(c);
    if (!l.setup) { l.setup = { size: 0, parts: [] }; packing.add(c); if (!depth) queueMicrotask(flushAll); }
    l.setup.parts.push(data.subarray(4)); l.setup.size += data.length - 4;
    return;
  }
  flushSetup(c);                       // the order stays
  pushReliable(c, data, quiet);
}
function pushReliable(c, data, quiet = false) {
  const l = linkOf(c), seq = l.sendNext;
  l.sendNext = nextSeq(seq);
  l.unacked.push({ seq, data, sentAt: 0, at: Date.now() });
  pump(c, quiet);
}
/** the next waiting messages, as far as the window goes (unacked[0..sent) are on their way) */
function pump(c, quiet = true) {
  const l = c.link;
  while (l.sent < WINDOW && l.sent < l.unacked.length) { const u = l.unacked[l.sent++]; u.sentAt = Date.now(); sendLinkRaw(c, frame(l, u.seq, u.data), quiet); }
}
function flushSetup(c) {
  const l = c.link;
  if (!l || !l.setup) return;
  const parts = l.setup.parts; l.setup = null; packing.delete(c);
  pushReliable(c, Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), ...parts]), true);
}
function flushAll() { for (const c of [...packing]) flushSetup(c); }
/** a call from outside: what it made leaves at its end */
function whole(f) { depth++; try { return f(); } finally { if (--depth === 0) flushAll(); } }
function sendUnreliable(c, data) { if (c.bot) return; sendLinkRaw(c, frame(linkOf(c), SEQ_UNRELIABLE, data), true); }
// ---- what one client may send (SERVER track 2026-12-25): the real game stays far below (a race's build ~60 records in 0.2 s,
// its driver picture 30 messages), a flood of car records stopped the server for everybody
const RATE = { menu: [40, 200], chat: [2, 10], car: [2, 8] };      // messages a second, saved up at most; car: changes that move the bots at once
function within(c, what) {
  const [rate, most] = RATE[what], now = Date.now(), b = (c.rate ||= {})[what] ||= { n: most, t: now };
  b.n = Math.min(most, b.n + Math.max(0, now - b.t) * rate / 1000); b.t = now;
  if (b.n < 1) return false;
  b.n--; return true;
}
function refused(c, what) { c.refused = (c.refused || 0) + 1; if (c.refused <= 5 || c.refused % 1000 === 0) log(`  refused (${c.refused}) from ${c.account}: ${what}`); }
function deliver(c, data, reliable, seq) {
  if (c.flooded) return;
  if (data.length && data[0] >= 0xb0 && data[0] !== 0xbe && data[0] !== 0xc3 && !within(c, 'menu')) {
    c.flooded = true; log(`  ${c.account} (${c.persona}) floods the server: its connection is closed`);
    setTimeout(() => closeTab(c.rinfo, 'flood'), 0);
    return;
  }
  if (verbose && data.length && data[0] >= 0xb0) log(`APP <- ${c.account} ${reliable ? `seq ${seq}` : 'unreliable'} ${data.length} bytes
${hexdump(data)}`);
  if (data.length) guarded(`message 0x${data[0].toString(16)} of ${c.account}`, () => onAppMessage(c, data));
}
function onLink(c, msg) {
  const f = msg.subarray(1);
  if (f.length < 6) { log(`  link: short frame ${f.length}`); return; }
  const l = linkOf(c);
  const ack = f.readUInt16BE(0), seq = f.readUInt16BE(2), chan = f[4], len = f[5];
  if (6 + len > f.length) { log(`  link: bad length ${len}/${f.length - 6}`); return; }
  l.channel = chan;
  if (!l.connected) { l.connected = true; log(`  link: ${c.account} connected (channel ${chan})`); }
  if (ack < SEQ_WRAP) {
    let n = 0;                                  // in order: what is acknowledged is at the front
    while (n < l.unacked.length && seqDiff(ack, l.unacked[n].seq) < SEQ_WRAP / 2) n++;
    if (n) { l.unacked.splice(0, n); l.sent = Math.max(0, l.sent - n); pump(c); if (verbose) log(`    link: ${c.account} acked up to ${ack}`); }
  }
  if (seq === SEQ_CLOSE && len === 0) { log(`  link: ${c.account} closed the link`); sendAck(c); return; }
  if (seq === SEQ_ACK) { sendAck(c); return; }
  const data = f.subarray(6, 6 + len);
  if (seq === SEQ_UNRELIABLE) { deliver(c, data, false); return; }
  if (seq < SEQ_WRAP) {
    const records = [{ seq, data }];
    let off = 6 + len;
    while (off + 2 <= f.length) {                // piggybacked resends
      const rlen = f[off], delta = f[off + 1];
      if (off + 2 + rlen > f.length) break;
      records.push({ seq: (seq - delta + SEQ_WRAP) % SEQ_WRAP, data: f.subarray(off + 2, off + 2 + rlen) });
      off += 2 + rlen;
    }
    records.sort((a, b) => seqDiff(a.seq, l.recvLast) - seqDiff(b.seq, l.recvLast));
    for (const r of records) {
      if (r.seq === nextSeq(l.recvLast)) { l.recvLast = r.seq; deliver(c, r.data, true, r.seq); }
    }
  }
  sendAck(c);
}
// ---- connection layer (netgathr CONMAN) ----
// 0xFF "hello" (0055B550): [FF][session password\0][name\0][info\0]. The
// receiver marks the peer identified. The game's connection callback
// (00491010) then requires a first connection's name to start with 'p'
// (primary/entry server; 's' = ordinary server, 'c' = client) and checks
// info = "<persona>~<version>~<version>" against "3.5" (0048A700).
const SERVER_PERSONA = 'Server';
const VERSION = '3.5';
function helloFor(c) {
  const name = `p${c.entryAddr}.${c.entryPort}.NfsNet`;
  return Buffer.concat([Buffer.from([0xff, 0x00]), Buffer.from(name + '\0', 'latin1'),
                        Buffer.from(`${SERVER_PERSONA}~${VERSION}~${VERSION}\0`, 'latin1')]);
}
// The client's join (0055CED0) sends the hello and then waits 5 s for a
// control message [FE][result] (0055CEA0 stores the result): the host
// (0055B6D0) answers 1 = accepted, 2 = wrong session password.
// ---- lobby protocol (host 00491010 / client 0048F060) ----
// Message built by 0048C870: [u8 type][u24 BE a][u32 BE b][string\0], every
// field after the type optional (a/b omitted when 0x80000000, no string when
// null). Types seen in the client handler:
//   B0 a=member id, string=persona   member joined the lobby
//   B1 a=member id                    member left
//   B2 a=your id, string=game name    you are in game ...
//   B3 b=...                          race start
//   B8/B9 a=game id, b=flags, string  game list entry
//   BB a=from, b=to, string           chat line
//   C6 a=state                        0x0E = logged in (else: error, disconnect)
const MSG_NONE = 0x80000000;
function lobbyMsg(type, a = MSG_NONE, b = MSG_NONE, text = null) {
  const parts = [Buffer.from([type])];
  if (a !== MSG_NONE) { const x = Buffer.alloc(3); x.writeUIntBE(a & 0xffffff, 0, 3); parts.push(x); }
  if (b !== MSG_NONE) { const x = Buffer.alloc(4); x.writeInt32BE(b | 0, 0); parts.push(x); }
  if (text !== null) parts.push(Buffer.from(text.slice(0, 240) + '\0', 'latin1'));   // a link frame has one length byte (frame())
  return Buffer.concat(parts);
}
let nextMemberId = 1;
function lobbyMembers() { return [...clients.values()].filter(x => x.inLobby && !x.game); }
function enterLobby(c) {
  sendReliable(c, lobbyMsg(0xc6, 0x0e));                                  // logged in
  c.inLobby = true;
  lobbyArrive(c);
  // Server selection screen (serverlist.lay, Comms.ServerList = list +258):
  // one B8 record per game server: a = id, b = high16 flags | low16 players,
  // text = "a.b.c.d" of the NfsNet host. The client ICMP-pings the address
  // (0048C6E0 -> 0055DA10; a row is shown once the ping answers) and
  // "enter..." joins that host over UDP (udpip.lay).
  for (const s of GAME_SERVERS) sendReliable(c, serverEntry(s, c));
  broadcastServerInfo();
  for (const h of chatHistory) {        // what the newcomer missed (the client resolves names by member id)
    const here = lobbyMembers().includes(h.from) && h.from.memberId === h.fromId;
    sendReliable(c, here ? lobbyMsg(0xbb, h.fromId, -1, h.text) : lobbyMsg(0xbb, c.memberId, -1, `[${h.name}] ${h.text}`));
  }
  log(`  lobby: ${c.account} (${c.persona}) entered as member ${c.memberId}; ${lobbyMembers().length} in lobby`);
}
// A player appears in the lobby (00490860 on login, 004925A0 back from a game):
// a fresh member id, B0 of the player to everyone in the lobby *including the
// player*, B0 of every other lobby member to the player, then the game list
// (B4 entries, 0048BAA0).
function lobbyArrive(c) {
  c.memberId = nextMemberId++;
  const others = lobbyMembers().filter(m => m !== c);
  const me = lobbyMsg(0xb0, c.memberId, MSG_NONE, c.persona);
  sendReliable(c, me);
  for (const m of others) sendReliable(m, me);
  for (const m of others) sendReliable(c, lobbyMsg(0xb0, m.memberId, MSG_NONE, m.persona));
  if (oldPage(c)) { sendReliable(c, reloadEntry()); lobbyLine(c, RELOAD_TEXT); c.askedAt = Date.now(); return; }
  for (const g of games.values()) if (g.host) sendReliable(c, gameEntry(g));
}
// A player moves from the lobby into a game (004924D0): B1 of the player to the
// whole lobby including the player, then B1 of every remaining member to the
// player, so the client's player list is empty before the game's B2/B0 arrive.
function lobbyDepart(c) {
  const others = lobbyMembers().filter(m => m !== c);
  const me = lobbyMsg(0xb1, c.memberId);
  sendReliable(c, me);
  for (const m of others) sendReliable(m, me);
  for (const m of others) sendReliable(c, lobbyMsg(0xb1, m.memberId));
}
// One server row. Its address is the one the client reached us at (a browser's virtual address, or this machine's
// real one for a PC player): the client pings it and then logs in to it (ENTER on serverlist).
const GAME_SERVERS = [{ id: 1 }];
// B8 server entry: b = games << 16 | players (the host's +158 / +154 counters, 00490927)
function serverEntry(s, c) {
  const players = [...clients.values()].filter(x => x.inLobby).length;
  return lobbyMsg(0xb8, s.id, ((games.size & 0xffff) << 16) | (players & 0xffff), s.address || c.entryAddr);
}
function broadcastServerInfo() {
  const all = [...clients.values()].filter(x => x.inLobby);
  for (const sv of GAME_SERVERS) for (const m of all) sendReliable(m, serverEntry(sv, m));
}
// Setup record 0x14 = COMMSPOSITIONAL. With the wrapper's race_modes=1 the
// value is the race mode instead of the netcode mode (stock: 0 input exchange,
// 1 positional).
// ---- PvE bots ------------------------------------------------------------
// A bot is a member of the game with no connection. Every client then treats
// it as an ordinary remote player: it gets a slot, a car index of its own
// (004B4E7B walks the member list against the participant mask) and its car
// state arrives as BE packets with its slot inside - which the host sends.
const BOT_NAMES = ['Hans', 'Klaus', 'Dieter', 'Stefan', 'Jurgen', 'Werner', 'Ralf'];
let nextBotId = 1;
const isBot = m => m.bot === true;
const humans = g => g.members.filter(m => !m.bot);
function botsWanted(g) { return (g.raceMode === RACE_MODE_PVE || g.raceMode === RACE_MODE_CAREER || g.raceMode === RACE_MODE_PURSUIT || g.raceMode === RACE_MODE_24H) && !g.racing && g.host; }
// PvE, career tournaments and 24 hours: every free slot; hot pursuit (PC NET2 / web PUR-W): racers up to 3, a player in a police
// car is none (HPNET1: two police players had one racer to chase, three had none) - every client adds the same 5 cops at
// the race build (runtime/ext/pur_net_pursuit.cpp) and one of the players' games drives them
function botsTarget(g) {
  const free = MAX_SLOTS - humans(g).length;
  return g.raceMode === RACE_MODE_PURSUIT ? Math.min(free, Math.max(0, 3 - humans(g).filter(m => !isPolice(g, m)).length)) : free;
}
// ---- setup records (BC) and who gets them --------------------------------
// A member is `away` from the race start until its own menu is up again (its READY record, sent by the create and the
// join screen when they open). Meanwhile it is told nothing of the others' menus: 004B4B80 writes a record into the
// running race at once (HPNET1: the creator back in his menu switched the pursuit off for everybody still racing); it
// gets everything stored when it is back (welcomeBack).
const inMenu = m => !m.bot && !m.away;
function sendSetup(g, bytes, to = inMenu) {
  const msg = Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), bytes]);
  for (const m of g.members) if (to(m)) sendReliable(m, msg);
}
function storeSetup(g, id, slot, bytes) {
  const key = slot === null ? `${id}` : `${id}:${slot}`;
  g.setup.set(key, { key, slot, bytes });
}
function setupValue(id, slot, value) {
  const bytes = Buffer.alloc(12);
  bytes.writeUInt32LE(id, 0); bytes.writeUInt32LE(slot, 4); bytes.writeInt32LE(value, 8);
  return bytes;
}
// A slot whose member left: its records go, and the clients forget its READY and car, which would count for whoever sits
// there next (the creator could start before a newcomer in a bot's old slot was ready).
function clearSlot(g, slot) {
  for (const [k, r] of g.setup) if (r.slot === slot) g.setup.delete(k);
  sendSetup(g, Buffer.concat([setupValue(SETUP_READY, slot, 0), setupValue(SETUP_CAR, slot, 0)]));
}
// The bots drive what the host set up for itself until they pick their own cars.
function cloneSetup(g, fromSlot, toSlot) {
  for (const r of [...g.setup.values()]) {
    if (r.slot !== fromSlot || r.bytes.length < 12) continue;
    const bytes = Buffer.from(r.bytes), id = bytes.readUInt32LE(0);
    if (id === SETUP_READY || id === SETUP_LOADING) continue;
    bytes.writeUInt32LE(toSlot, 4);
    storeSetup(g, id, toSlot, bytes);
    sendSetup(g, bytes);
  }
}
// What a client sends per slot (seen on the wire): the car it drives, its
// colour and the ready flag. Everything else stays at the game's defaults.
const SETUP_CAR = 0x226, SETUP_COLOUR = 0x225, SETUP_READY = 0x255, SETUP_LOADING = 0x256;
// 0x247: a car's place on the start grid, 0 in front (00410580); the creator's race build sends it for every car (004B4DA0).
const SETUP_GRID = 0x247;
// 0x141 is the car's display name for a slot: [id][index][string padded to 4].
// The player list shows this, not the car id, so a bot needs it too.
// Record table of 004B4B80 (entries {id, address, name} at 005D1E40):
//   0x13D .FILENAME  - the car model the race loads; this is what makes the
//                      car appear, the id alone does not
//   0x141 .FEMULTIPLAYERCARNAME - the name the player list shows
//   0x226 .FEMULTIPLAYERCARID   - the car id of the slot
const SETUP_CARNAME = 0x141, SETUP_FILENAME = 0x13d;
// nfs5.car: 0x670 per record, +0 id, +2 name, +1F4 kind (0 racer, 1 traffic, 2 cop).
const carNames = new Map();
try {
  const data = fs.readFileSync(carFile);
  for (let o = 0; o + 0x670 <= data.length; o += 0x670) {
    const id = data.readUInt16LE(o), end = data.indexOf(0, o + 2);
    const mEnd = data.indexOf(0, o + 0x7f);
    // +3E6 the number of factory colours, +3EC their table: 16 bytes each, body, trim, second trim, 0 (ARGB, big-endian)
    const colours = [];
    for (let k = 0; k < Math.min(data.readInt16LE(o + 0x3e6), 19); k++) colours.push(data.readInt32BE(o + 0x3ec + 16 * k));
    carNames.set(id, { name: data.toString('latin1', o + 2, end < 0 ? o + 2 : end),
                       model: data.toString('latin1', o + 0x7f, mEnd < 0 ? o + 0x7f : mEnd),
                       kind: data.readInt16LE(o + 0x1f4), colours, family: cstr(data, o + 0x115, 50), sold: data.readInt16LE(o + 0x204) });
  }
  log(`car table: ${carNames.size} cars`);
} catch (e) { log(`car table: ${e.message}`); }
function setupString(g, id, slot, text) {
  const body = Buffer.from(text + '\0', 'latin1');
  const pad = Buffer.alloc(Math.ceil(body.length / 4) * 4);
  body.copy(pad);
  const bytes = Buffer.concat([Buffer.alloc(8), pad]);
  bytes.writeUInt32LE(id, 0); bytes.writeUInt32LE(slot, 4);
  storeSetup(g, id, slot, bytes);
  sendSetup(g, bytes);
}
// cars.json: every racer of nfs5.car with the OS1 performance index
// (sqrt(hp per tonne * top speed)), stock and fully tuned, sorted by stock.
let carLadder = [];
try {
  carLadder = JSON.parse(fs.readFileSync(carsJson, 'utf8'));
  log(`car ladder: ${carLadder.length} cars ${carLadder[0].stock}..${carLadder[carLadder.length - 1].stock}`);
} catch (e) { log(`car ladder: ${e.message}`); }
// CARRULE: the racers of the online list (004F3E40: +204h = 3 are the used cars tuned before the sale) for carrules.mjs
const ruleCars = carLadder.filter(c => (c2 => c2 && c2.kind === 0 && c2.sold !== 3)(carNames.get(c.id)))
  .map(c => ({ id: c.id, name: carNames.get(c.id).name, kind: carNames.get(c.id).family, stock: c.stock, tuned: c.tuned }));
function carIndexOf(id) { const c = carLadder.find(x => x.id === id); return c ? c.stock : null; }
// The police cars are not in the ladder: the racer each one is built on (Cop 930, 356 B, 993 Turbo; plain and German).
const POLICE_AS = new Map([[131, 209], [211, 209], [217, 113], [218, 113], [219, 157], [220, 157]]);
function carOf(g, m) {
  const r = g.setup.get(`${SETUP_CAR}:${m.gameSlot}`);
  return r && r.bytes.length >= 12 ? r.bytes.readInt32LE(8) : null;
}
const isPolice = (g, m) => { const c = carNames.get(carOf(g, m)); return !!c && c.kind === 2; };
// The start grid of a hot pursuit, a place for every car of g.order: the racers in front, the players in police cars behind
// them, as in single player. The creator's game throws dice for it, so the police could stand ahead of those they chase
// (HPNET1). null = the creator's places stay.
function startGrid(g) {
  if (g.raceMode !== RACE_MODE_PURSUIT) return null;
  const cars = g.order.map((m, i) => ({ i, at: (isPolice(g, m) ? 1 : 0) + Math.random() })), places = [];
  cars.sort((a, b) => a.at - b.at).forEach((c, place) => { places[c.i] = place; });
  return places;
}
// The bots get the cars closest to what the players drive (the OS1 "similar"
// choice, one car per name, the players' own cars left out).
function assignBotCars(g) {
  const bots = g.members.filter(isBot);
  if (bots.length && g.tournament) {          // the event's own opponents, in slot order
    const opp = g.tournament.def.opponents;
    bots.sort((a, b) => a.gameSlot - b.gameSlot).forEach((b, i) => { const o = opp[i % opp.length]; if (o && b.carId !== o.car) setBotCar(g, b, o.car); });
    return;
  }
  if (!bots.length || !carLadder.length) return;
  const mine = humans(g).map(m => carOf(g, m)).filter(id => id !== null);
  let values = mine.map(carIndexOf).filter(v => v !== null);
  // only police players: cars they can keep up with (HPNET1: they were left with the slowest cars or the police car itself)
  if (!values.length) values = mine.map(id => carIndexOf(POLICE_AS.get(id))).filter(v => v !== null);
  const ref = values.length ? values.reduce((a, b) => a + b, 0) / values.length : null;
  if (ref === null) return;
  const seen = new Set(), pool = [], only = botCars(g);
  for (const c of carLadder) {
    if ((!only && mine.includes(c.id)) || (only && !only.has(c.id)) || seen.has(c.name) || !haveCar(carNames.get(c.id)?.model || '')) continue;
    seen.add(c.name); pool.push(c);
  }
  // a rule for the room's cars (CARRULE): the players' own cars come last, and a short list is gone through again
  if (only && pool.length) {
    pool.sort((a, b) => mine.includes(a.id) - mine.includes(b.id) || Math.abs(a.stock - ref) - Math.abs(b.stock - ref));
    let changed = 0;
    bots.forEach((b, i) => { const c = pool[i % pool.length]; if (b.carId !== c.id) { setBotCar(g, b, c.id); ++changed; } });
    if (changed) log(`  game #${g.id}: bot cars by the room's rule: ${bots.map(b => carNames.get(b.carId)?.name).join(', ')}`);
    return;
  }
  pool.sort((a, b) => Math.abs(a.stock - ref) - Math.abs(b.stock - ref));
  // Stable: the nearest cars in ladder order, so nothing is re-sent while the
  // players are still choosing.
  const picked = pool.slice(0, bots.length).sort((a, b) => a.stock - b.stock);
  let changed = 0;
  bots.forEach((b, i) => { if (picked[i] && b.carId !== picked[i].id) { setBotCar(g, b, picked[i].id); ++changed; } });
  if (changed) log(`  game #${g.id}: bot cars around ${ref.toFixed(0)}: ${picked.map(c => c.name).join(', ')}`);
}
// ---- CARRULE: which cars the room allows (carrules.mjs; the creator's box, runtime/pu_carrule.c) ----
// g.cars = { rule, ref: the creator's car { id, ix, stock }, at: the last change, say: when the chat is told, line }
function ruleRef(g) {                       // a police car stands for the racer it is built on
  const { id, ix, stock } = g.cars.ref, as = POLICE_AS.get(id);
  return as || stock ? { id: as || id, ix: carIndexOf(as || id) || ix, stock: true } : { id, ix, stock };      // the server's own table for a car without tuning
}
const ruleFor = (g, own) => (g.cars && ruleCars.length ? allowed(g.cars.rule, ruleRef(g), ruleCars, own) : null);
const botCars = g => { const a = ruleFor(g, false); return a ? new Set(Array.isArray(a.ids) ? a.ids : ruleCars.map(c => c.id)) : null; };
function tellCars(g, m) {
  if (g.cars && !isBot(m) && !m.away && m.rinfo) ctlSend(m.rinfo, ruleLine(g.cars.rule, ruleFor(g, m === g.host), g.raceMode === RACE_MODE_PURSUIT));
}
function rulesChanged(g) {
  if (!g.cars) return;
  const line = ruleLine(g.cars.rule, ruleFor(g, false), g.raceMode === RACE_MODE_PURSUIT);
  if (line === g.cars.line) return;
  const first = !g.cars.line && !g.cars.rule;
  g.cars.line = line;
  if (first) return;
  g.cars.at = Date.now(); g.cars.say = Date.now() + 1200;      // the creator may go through the rows
  for (const m of humans(g)) tellCars(g, m);
  syncBots(g);
}
function carsControl(c, g, text) {
  const moved = /^cars moved (\d{1,5})$/.exec(text);          // a player's game had to take another car
  if (moved) {
    if (g && !g.waiting && g.cars && within(c, 'chat')) chatTo(g, c, `Your car is not allowed in this room. You have the ${carNames.get(+moved[1])?.name || 'nearest one'} now.`);
    return true;
  }
  const m = /^cars rule=(\d{1,2}) id=(\d{1,5}) ix=(\d{1,4}(?:\.\d+)?) stock=([01])$/.exec(text);
  if (!m) return false;
  if (!g || g.host !== c || g.waiting || +m[1] >= RULES) return true;
  g.cars = { at: 0, say: 0, line: '', ...g.cars, rule: +m[1], ref: { id: +m[2], ix: +m[3], stock: m[4] === '1' } };
  log(`  game #${g.id}: cars: rule ${g.cars.rule}, the creator's ${carNames.get(+m[2])?.name || m[2]} ${m[3]}${m[4] === '1' ? '' : ' tuned'}`);
  rulesChanged(g);
  return true;
}
function sayCars(g, now) {
  if (!g.cars || !g.cars.say || now < g.cars.say) return;
  g.cars.say = 0;
  if (!g.racing) gameChat(g, ruleText(g.cars.rule, carNames.get(ruleRef(g).id)?.name || 'car of its creator', ruleFor(g, false)));
}
function setBotCar(g, b, carId) {
  b.carId = carId;
  setupRecord(g, SETUP_CAR, b.gameSlot, carId);
  const c = carNames.get(carId);
  if (c) {
    setupString(g, SETUP_CARNAME, b.gameSlot, c.name);
    setupString(g, SETUP_FILENAME, b.gameSlot, c.model);
  }
  setupRecord(g, SETUP_COLOUR, b.gameSlot, botColour(b, c));
}
// One of the car's factory colours, as the single player's similar opponents have; the clients take the trim and the
// interior that go with it from the same table (runtime/pu_net.c).
function botColour(b, c) {
  if (!c || !c.colours.length) return BOT_COLOURS[b.gameSlot % BOT_COLOURS.length];
  return c.colours[(b.gameSlot * 5 + b.carId) % c.colours.length];
}
const DEFAULT_BOT_CAR = 102;
const BOT_COLOURS = [-1, -16777216, -65536, -16776961, -16744448, -256, -23296, -8388480];
function hostSetup(g, id) {
  const r = g.host && g.setup.get(`${id}:${g.host.gameSlot}`);
  return r && r.bytes.length >= 12 ? r.bytes.readInt32LE(8) : null;
}
function setupRecord(g, id, slot, value) {
  const bytes = setupValue(id, slot, value);
  storeSetup(g, id, slot, bytes);
  sendSetup(g, bytes);
}
function addBot(g, slot) {
  const b = { bot: true, account: `bot${nextBotId++}`, persona: BOT_NAMES[slot % BOT_NAMES.length],
              game: g, gameSlot: slot, ready: false, raceGone: false, gotInput: false, pingValue: 0,
              carId: g.host && !isPolice(g, g.host) && hostSetup(g, SETUP_CAR) || DEFAULT_BOT_CAR };
  g.members.push(b);
  for (const m of g.members) sendReliable(m, lobbyMsg(0xb0, slot, MSG_NONE, b.persona));
  if (g.host) cloneSetup(g, g.host.gameSlot, slot);
  setBotCar(g, b, b.carId);
  setupRecord(g, SETUP_READY, slot, 1);
  return b;
}
function removeBot(g, b) {
  g.members = g.members.filter(m => m !== b);
  for (const m of g.members) sendReliable(m, lobbyMsg(0xb1, b.gameSlot));
  clearSlot(g, b.gameSlot);
}
// 004B4E7B hands out car indices in member-list order, and the loading screen
// reads the local player's car before the whole field is built - so a human
// announced after the bots gets a high index and reads a car that is not there
// yet. The bots are stateless, so they are re-announced after every human.
function rebuildBots(g) {
  for (const b of g.members.filter(isBot)) removeBot(g, b);
  syncBots(g);
}
// Bots take the free slots in order: 004B4E7B hands out car indices densely in
// member order, and the per-slot setup records are indexed by slot, so the two
// only line up when the members sit in slots 0..n without a gap.
function syncBots(g) {
  if (g.racing) return;                // never touch the field of a running race
  const before = g.members.filter(isBot).length;
  if (!botsWanted(g)) {
    for (const b of g.members.filter(isBot)) removeBot(g, b);
  } else {
    const used = new Set(g.members.map(m => m.gameSlot));
    for (const x of g.members.filter(isBot).slice(botsTarget(g))) removeBot(g, x);
    for (let slot = 0; slot < MAX_SLOTS && g.members.length < MAX_SLOTS && g.members.filter(isBot).length < botsTarget(g); ++slot) {
      if (used.has(slot)) continue;
      addBot(g, slot); used.add(slot);
    }
  }
  const after = g.members.filter(isBot).length;
  if (after) assignBotCars(g);
  if (after !== before) {
    log(`  game #${g.id}: ${after} bots (${humans(g).length} players)`);
    broadcastGame(g);
  }
}
const NO_TIME = 0x400000;        // a "finish time" of B7 from here on is none (18 hours): see runtime/ext/pur_net_pursuit.cpp
const RACING_TEXT = 'Race in progress. Please wait a moment and join!';
// Two pages of different deploys in one race do not understand each other's car, police or pursuit messages. The page says
// its format number when it connects; a page from before it says none (0).
const formatOf = c => (c.rinfo.tab && c.rinfo.tab.proto) || 0;
const OLD_PAGE = 'The game was updated. Please reload the page (F5) to join.';
// The format of this server's own pages (web/src/net/lan.ts LAN_PROTO, raised together). User 2026-12-25: a page left open over a deploy
// has to be reloaded before it plays online. Nothing on the server can reload it, so its list of games is one line that asks for it, the
// chat says it again, and it neither creates nor joins. A PC in the lobby (no tab) is not meant.
const FORMAT = 2;
const oldPage = c => !!c.rinfo.tab && formatOf(c) < FORMAT;
const RELOAD_NAME = 'New version: reload page', RELOAD_TEXT = 'The game was updated. Please reload the page (F5) to play online.', RELOAD_EVERY = 20000;
function reloadEntry() {
  const rec = Buffer.alloc(0x4c); rec.write(`${RELOAD_NAME}~${VERSION}`, 0x14, 'latin1'); rec[0x35] = 0;
  return Buffer.concat([Buffer.from([0xb4]), u24(0xfffff0), rec]);
}
const OLD_CREATOR = 'The creator of this game plays an older version. Please choose another game.';
const RACE_MODE_PVE = 1;
const RACE_MODE_CAREER = 2;
const RACE_MODE_PURSUIT = 3;
const RACE_MODE_24H = 4;         // LM2: the 10-minute endurance with day and night (runtime/pu_lemans.c)
const SETUP_RACE_MODE = 0x14;
const SETUP_TIME_OF_DAY = 0x1f;   // the row of Track1.TimeOfDay: 0 day, 1 night (runtime/pu_daytime.c)
const RACE_MODES = ['PvP', 'PvE', 'career', 'hot pursuit', '24 hours'];
const CHAT_HISTORY = 10;
const chatHistory = [];                 // { from, fromId, name, text } of lobby "to all" lines
const cp1251 = new TextDecoder('windows-1251');
function showText(t) { return cp1251.decode(Buffer.from(t, 'latin1')); }
function leaveLobby(c) {
  if (!c.inLobby) return;
  const inGame = !!c.game;
  leaveGame(c, false);
  c.inLobby = false;
  if (!inGame) for (const m of lobbyMembers()) sendReliable(m, lobbyMsg(0xb1, c.memberId));
  broadcastServerInfo();
  log(`  lobby: ${c.account} left; ${lobbyMembers().length} in lobby`);
}
function onAppMessage(c, data) {
  if (data[0] === 0xff) {
    const parts = data.subarray(1).toString('latin1').split('\0');
    log(`  hello from ${c.account}: password="${parts[0]}" name="${parts[1]}" info="${parts[2]}"`);
    if (!c.helloSent) {
      c.helloSent = true;
      sendReliable(c, Buffer.from([0xfe, 0x01]));   // join accepted
      enterLobby(c);
    }
    return;
  }
  const type = data[0];
  if (!c.inLobby) return;                // a game made before the hello stayed in the list for ever (leaveLobby skips such a client)
  if (type !== 0xc3) c.activeAt = Date.now();
  if (type < 0xb0) { onInputRecord(c, data); return; }
  switch (type) {
    case 0xbb: {                      // chat: [BB][u24 to][text\0]; to = 0xFFFFFF all, 0xFFFFFE system
      const to = data.readUIntBE(1, 3);
      const text = cstr(data, 4, data.length - 4);
      if (to === 0xfffffe) { if (verbose) log(`    chat <- ${c.account} to system: "${showText(text)}"`); return; }    // the client's own console noise (file names)
      if (!within(c, 'chat')) { refused(c, 'chat too fast'); return; }
      log(`  chat <- ${c.account} to ${to === 0xffffff ? 'all' : to}: "${showText(text)}"`);
      // Client display (004C24F0): to == -1 -> "<from>: text", to == own id ->
      // whisper, else "<from> whispers to <to>"; names resolved by member id.
      const all = to === 0xffffff;
      if (c.game && all && text.startsWith('/') && chatCommand(c, text.trim())) return;
      if (c.game) {
        const line = lobbyMsg(0xbb, c.gameSlot, all ? -1 : to, text);
        for (const m of c.game.members) if (all || m.gameSlot === to || m === c) sendReliable(m, line);
        return;
      }
      const line = lobbyMsg(0xbb, c.memberId, all ? -1 : to, text);
      for (const m of lobbyMembers()) if (all || m.memberId === to || m === c) sendReliable(m, line);
      if (all) {
        chatHistory.push({ from: c, fromId: c.memberId, name: c.persona, text });
        if (chatHistory.length > CHAT_HISTORY) chatHistory.shift();
      }
      return;
    }
    case 0xb4: {                      // create / update game: [B4][u24 0][session record 0x4C]
      if (data.length < 4 + 0x4c) return;           // a short record would break every list it is in (gameEntry)
      const rec = data.subarray(4, 4 + 0x4c);
      const info = cstr(rec, 0x14, 0x34);           // "name~flags" as the client typed it
      if (c.game && c.game.host === c) {            // settings changed (00491010: FUN_0048BA70)
        const g = c.game;
        g.info = info; g.name = info.split('~')[0]; g.record = Buffer.from(rec);
        log(`  game #${g.id} updated by ${c.account}: "${info}"`);
        const upd = Buffer.concat([Buffer.from([0xb4]), u24(g.id), rec]);
        for (const m of g.members) sendReliable(m, upd);
        broadcastGame(g);
        return;
      }
      if (oldPage(c)) { refuseJoin(c, null, RELOAD_TEXT); return; }
      const game = { id: nextGameId++, host: c, name: info.split('~')[0], info, record: Buffer.from(rec), members: [],
                     setup: new Map() };
      games.set(game.id, game);
      log(`  game created by ${c.account}: #${game.id} "${game.name}"`);
      sendReliable(c, Buffer.concat([Buffer.from([0xb4]), u24(game.id), rec]));   // creator hosts it (0048B9B0)
      if (match) match.created(c, game);
      joinGame(c, game);
      broadcastServerInfo();
      return;
    }
    case 0xb6: {                      // join game: [B6][u24 game id]
      const g = games.get(data.readUIntBE(1, 3));
      if (oldPage(c)) { refuseJoin(c, null, RELOAD_TEXT); return; }
      if (!g) { log(`  join game: unknown id`); refuseJoin(c, null, 'This game is over.'); return; }
      if (g.racing) { refuseJoin(c, g, RACING_TEXT); return; }
      if (g.host && formatOf(c) !== formatOf(g.host)) { refuseJoin(c, g, formatOf(c) < formatOf(g.host) ? OLD_PAGE : OLD_CREATOR); return; }
      if (humans(g).length >= MAX_SLOTS) { refuseJoin(c, g, 'This game is full.'); return; }
      const no = match && match.refusal(c, g);
      if (no) { refuseJoin(c, g, no); return; }
      joinGame(c, g);
      return;
    }
    case 0xba: {                      // leave game
      leaveGame(c);
      return;
    }
    case 0xbc: {                      // setup records (004B4B80): relay to the whole game (0048C050) and remember
      const g = c.game;
      if (!g) return;
      if (g.waiting) { sendReliable(c, data); return; }
      if (g.racing && !c.raceGone) { raceRecords(c, g, data); return; }
      let records = parseSetup(data, 4).filter(r => mayWrite(c, g, r));
      if (c.arriving) {               // its join screen is up
        c.arriving = 0;
        if (!g.host) { kick(c, g, CLOSED_TEXT); return; }
      }
      if (c.away) {                   // back from a race, its menu is opening (0050B810 / 0050A4F0)
        if (!c.menuAt) c.menuAt = Date.now();
        // The create screen starts with MODE row 1 and has the player's own MODE again 2 s later: not the game's MODE
        // meanwhile (the bots came and went, a tournament or a pursuit was off for everybody).
        const held = records.filter(r => r.key === String(SETUP_RACE_MODE) && r.bytes.length >= 8);
        if (held.length) { c.heldMode = held[held.length - 1]; records = records.filter(r => !held.includes(r)); }
        if (records.some(r => r.slot === c.gameSlot && r.bytes.readUInt32LE(0) === SETUP_READY)) {
          if (c.heldMode) { records.push(c.heldMode); c.heldMode = null; }
          welcomeBack(c, g);
          // the creator's page empties its own car's name when it opens (00509024) and, the car being the same, does not write it again
          const name = c === g.host && (records.find(r => r.key === `${SETUP_CARNAME}:${c.gameSlot}`) || g.setup.get(`${SETUP_CARNAME}:${c.gameSlot}`));
          if (name) sendReliable(c, Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), name.bytes]));
          if (c.game !== g) return;   // its creator is gone: it went to the lobby
        }
      }
      if (!records.length) return;
      sendSetup(g, Buffer.concat(records.map(r => r.bytes)));
      for (const r of records) {
        const had = g.setup.get(r.key);
        g.setup.set(r.key, r);
        // The host's car is what the bots drive until they pick their own.
        if (r.slot !== null && r.bytes.length >= 12 && r.bytes.readUInt32LE(0) === SETUP_CAR && !g.racing) {
          const id = r.bytes.readInt32LE(8);
          const other = r.slot === c.gameSlot && c.carId !== id;
          if (other) {
            c.carId = id;
            log(`  game #${g.id}: ${c.account} (slot ${r.slot}) drives ${id} ${carNames.get(id)?.name || '?'}`);
            // READY is refused to everybody while a member has a car that is not in the others' game (0050A300)
            if (id > 0 && carNames.size && !carNames.has(id)) gameChat(g, `${c.persona} has a car the others do not have, nobody can get ready: please pick another one`);
          }
          // the bots' cars, in a hot pursuit (a police car or not) also how many they are. Against the stored record, not carId:
          // a car picked while others still raced is stored only
          if (other || !had || !had.bytes.equals(r.bytes)) { if (within(c, 'car')) syncBots(g); else g.botsDue = true; }     // else: tick()
        }
        if (r.key === String(SETUP_TIME_OF_DAY) && !(had && had.bytes.equals(r.bytes))) broadcastGame(g);
        if (r.key === String(SETUP_RACE_MODE) && r.bytes.length >= 8) {
          const v = r.bytes.readUInt32LE(4);
          if (g.raceMode !== v) {
            g.raceMode = v;
            log(`  game #${g.id}: race mode -> ${RACE_MODES[v] || v}`);
            careerMode(g);
            rulesChanged(g);           // police cars are for a pursuit only
            syncBots(g);
            broadcastGame(g);
          }
        }
      }
      return;
    }
    case 0xbd: {                      // start/end barrier toggle: relay to everyone incl. the sender (0048C0F0)
      const g = c.game;
      if (!g || !g.racing || c.raceGone) return;   // who left walks through the barriers still to come: not the furthest one
      for (const m of g.members) sendReliable(m, data);
      // "Wait to go high1/high2/low1/low2": two waves, bit = slot in the first
      // and slot + 8 in the second. Each bot toggles as often in a wave as the
      // player who is furthest: nothing to recount when a player leaves during
      // the loading (HPNET1: the others' next barrier waited for the bots forever).
      const wave = data.readUIntBE(1, 3) - c.gameSlot;
      if (wave !== 0 && wave !== 8) return;
      if (!c.toggles) c.toggles = { 0: 0, 8: 0 };
      if (++c.toggles[wave] <= g.toggles[wave]) return;
      g.toggles[wave] = c.toggles[wave];
      for (const b of g.members.filter(isBot)) for (const m of g.members) sendReliable(m, lobbyMsg(0xbd, b.gameSlot + wave));
      return;
    }
    case 0xbe: {                      // car state: to the others only, unreliable (0048C170). Never echo it:
      // the client copies BE[8..11] into the member's +0x48 (race time), which
      // would overwrite its own finish time from B7.
      // It speaks for its sender's car or a bot's, or (bit 7 of the slot byte) for a police car or a pursuit's state.
      const g = c.game;
      if (!g || data.length < 12 || data.length > 64) return;
      const of = data[1] < 0x80 && data[1] !== c.gameSlot ? g.members.find(m => m.gameSlot === data[1]) : null;
      if (data[1] < 0x80 && data[1] !== c.gameSlot && !(of && of.bot)) return;
      // CONN: the bots, the police and their states come from the driver only (one that was away goes on until it is told)
      if (g.driver && g.driver !== c && data[1] !== c.gameSlot && data[1] !== (0xc0 | c.gameSlot)) return;
      for (const m of g.members) if (m !== c && m.away && !m.raceGone) sendUnreliable(m, data);     // who is in the race
      return;
    }
    case 0xbf: case 0xc0: case 0xc1: case 0xc2: {   // relay to the others (0048C0F0)
      if (!c.game || !c.game.racing || !fileOk(c, data)) return;
      for (const m of c.game.members) if (m !== c) sendReliable(m, data);
      return;
    }
    case 0xc3: {                      // ping (00491661 / 0048C1D0): [C3][u24 id][i32 own rtt]
      // The client asks about one member (lobby: member id, game: slot) at most once
      // a second and reports its own last round-trip time (its +148). The host
      // stores that value and answers the *sender only* with the asked member's
      // value; the client takes now - request time as its new rtt (00490600).
      const id = data.readUIntBE(1, 3), value = data.readInt32BE(4);
      c.pingValue = value;
      const t = c.game ? c.game.members.find(m => m.gameSlot === id) : lobbyMembers().find(m => m.memberId === id);
      if (t) sendReliable(c, lobbyMsg(0xc3, id, t.pingValue || 0), true);
      return;
    }
    case 0xc5: {                      // race start (0048BFB0): C5 0,tick to the game once, then the input frames flow
      const g = c.game;
      if (!g || !g.racing) return;
      c.ready = true;
      if (!g.startTick) {
        g.startTick = Date.now() & 0xffffffff;
        for (const m of g.members) sendReliable(m, lobbyMsg(0xc5, 0, g.startTick));
        log(`  game #${g.id}: race running`);
      }
      startFramesIfReady(g);
      return;
    }
    case 0xb7: {                      // [B7][u24 a][i32 b], host side 004929B0 -> 0048C220:
      // a = -2 "Returning to frontend" (player is out of the race), a = -1
      // "Leaving game", a >= 0 finish: a = race time, b = best lap (1/64 s).
      // The host relays B7 slot,a to the game; when every racer is out
      // (a = -2) the race is over and the game is back in its setup screen.
      const a = (data.readUIntBE(1, 3) << 8) >> 8, b = data.readInt32BE(4);
      const g = c.game;
      if (!g) return;
      for (const m of g.members) sendReliable(m, lobbyMsg(0xb7, c.gameSlot, a));
      if (a === -2) {
        c.raceGone = true; c.goneAt = Date.now();
        log(`  game #${g.id}: ${c.account} returning to frontend`);
        raceOver(g);
      } else if (a === -1) {
        log(`  game #${g.id}: ${c.account} leaving the race`);
      } else if (a >= NO_TIME) {      // HPNET1 (runtime/ext/pur_net_pursuit.cpp): the end of a pursuit that is no finish time
        log(`  game #${g.id}: ${c.account} ${a >= 0x700000 ? 'lost as police' : a >= 0x600000 ? 'won as police' : a >= 0x500000 ? 'did not finish' : 'was arrested'}`);
      } else {
        log(`  game #${g.id}: ${c.account} finished in ${fmtTime(a)} (best lap ${fmtTime(b)})`);
        c.finishTime = a;               // ON2: a player's own finish time is the one that counts (tournaments)
      }
      return;
    }
    case 0xb3: {                      // race start pressed by the host (00491010 -> 0048BF10)
      const g = c.game;
      if (!g || g.host !== c) return;
      const late = humans(g).filter(m => m !== c && m.away);
      if (late.length) {
        const names = late.map(m => m.persona).join(', '), now = Date.now(), wait = Math.ceil((GO_ON_MS - (now - (c.backAt || 0))) / 1000);
        if (wait > 0 || !g.insist || now - g.insist > 60000) {
          g.insist = wait > 0 ? 0 : now;
          chatTo(g, c, `Please wait, still in the last race: ${names}${wait > 0 ? '' : ' - or press START again to go on without'}`);
          return;
        }
        g.insist = 0;
        for (const m of late) detach(m, g, `"${g.name}" went on without you.`);
      }
      if (humans(g).some(m => m.arriving)) { chatTo(g, c, 'A player is just coming in, please wait'); return; }
      startRace(g);
      return;
    }
    case 0xb1: {                      // EJECT on the create screen: the host puts a player out (as 0048BDA0 for them)
      const g = c.game, slot = data.readUIntBE(1, 3);
      if (!g || g.host !== c || c.away) return;                 // the creator in its menu; others may still race
      const m = g.members.find(x => x.gameSlot === slot && x !== c && !x.bot);
      if (!m) return;
      if (m.away || m.arriving) { detach(m, g, `The creator of "${g.name}" removed you from the game.`); return; }
      log(`  game #${g.id}: ${c.account} ejects ${m.account}`);
      const name = g.name;
      leaveGame(m);
      lobbyLine(m, `The creator of "${name}" removed you from the game.`);
      return;
    }
    default: {
      const a = data.length >= 4 ? data.readUIntBE(1, 3) : null;
      const b = data.length >= 8 ? data.readInt32BE(4) : null;
      const text = data.length > 8 ? cstr(data, 8, data.length - 8) : '';
      log(`  lobby <- ${c.account}: type 0x${type.toString(16)} a=${a} b=${b} text="${text}" (not handled yet)`);
    }
  }
}
// [BF][slot][u16 file][u32 size] data, [C0][slot][u16 file][u32 place] data: a buffer of the size the sender says, then copies to
// its end without a look at the size
const FILE_MAX = 65536, FILES = 8;
function fileOk(c, data) {
  if (data[0] >= 0xc1) return data.length >= 72;                    // sound (5 x 14 bytes)
  if (data.length < 8 || data[1] !== c.gameSlot) { refused(c, 'a file of another player'); return false; }
  const id = data.readUInt16LE(2), size = data.readUInt32LE(4), files = c.files ||= new Map();
  if (data[0] === 0xbf && !files.has(id)) {
    if (size > FILE_MAX || files.size >= FILES) { refused(c, `a file of ${size} bytes`); return false; }
    files.set(id, { size, got: 0 });
  }
  const f = files.get(id);
  if (!f || f.got + data.length - 8 > f.size + 8) { refused(c, 'more of a file than it has'); return false; }
  f.got += data.length - 8;
  return true;
}
// ---- race (0048B6B0): C4 clock every second, then the input-exchange frame
// ring: 8 slots x 3 bytes per frame; a player's frame input arrives as a raw
// record (first byte < 0xB0, 0048A2C0 -> 0048C2B0: 3 bytes into its slot);
// the host advances the ring 16x/s (copying the previous frame, absent
// players get 08 00 1F) and sends each player the frames it has not seen
// yet, reliably, up to 32x/s.
function startRace(g) {
  if (g.racing) return;
  g.toggles = { 0: 0, 8: 0 };
  // Last chance to pick the bots' cars: by now every player has chosen one.
  g.loadMax = 0;
  assignBotCars(g);
  for (const b of g.members.filter(isBot)) setupRecord(g, SETUP_READY, b.gameSlot, 1);
  g.racing = true; g.startTick = 0; g.raceAt = Date.now(); g.insist = 0;
  // one result, of a race of the tournament only: another MODE, or one left over from an earlier race, is none (MODES-1)
  g.resultDue = g.raceMode === RACE_MODE_CAREER && !!g.tournament && !g.tournament.done;
  g.frames = [Buffer.from([8,0,0x1f, 8,0,0x1f, 8,0,0x1f, 8,0,0x1f, 8,0,0x1f, 8,0,0x1f, 8,0,0x1f, 8,0,0x1f])];
  for (const m of g.members) { g.frames[0][m.gameSlot * 3] = 0; g.frames[0][m.gameSlot * 3 + 2] = 0; }
  for (const m of g.members) {
    m.ready = false; m.raceGone = false; m.gotInput = false; m.toggles = null; m.menuAt = 0; m.heldMode = null;
    m.away = !m.bot; m.files = null; m.activeAt = Date.now(); m.arriving = 0;
    // READY is asked again after the race: the one of before it is not the answer
    if (!m.bot && m !== g.host) storeSetup(g, SETUP_READY, m.gameSlot, setupValue(SETUP_READY, m.gameSlot, 0));
  }
  g.order = g.members.slice();         // the car numbers of this race: 004B4E7B counts the members in their order
  g.grid = startGrid(g);
  const tick = Date.now() & 0xffffffff;
  for (const m of g.members) sendReliable(m, lobbyMsg(0xb3, 0, tick));
  g.driver = null; g.awayMask = undefined;
  runTimers(g);
  if (g.resultDue) g.tournament.enter(g.members.map(m => ({ slot: m.gameSlot, name: m.persona, bot: isBot(m) })));
  for (const m of g.members) m.finishTime = undefined;
  lastRaceAt = Date.now();
  log(`  game #${g.id}: race start`);
  if (match) match.raced(g);
  broadcastGame(g);                    // the lobby's list: "racing"
}
// The game writes a setup record straight into its tables (004B4B80: address = table + index * 580h, no check): a record with
// another index is a write anywhere in the other players' games. The creator speaks for the game and any slot, a joiner for
// itself: its slot in the menus, its car number in the race build (checked with real logs: it never sends anything else).
function mayWrite(c, g, r) {
  const id = r.bytes.readUInt32LE(0), host = g.host === c, race = g.racing && !c.raceGone;
  let why = '';
  if (id >= 0x300 || (id >= 0x14e && id < 0x21e)) why = 'unknown';                    // 14E..21D: a call through a table by the value
  else if (r.bytes.length > 300) why = 'too long';
  else if (r.slot === null) { if (!host) why = 'only the creator\'s'; }
  else if (r.slot >= MAX_SLOTS) why = 'no such slot';
  else if (!host && r.slot !== (race ? g.order.indexOf(c) : c.gameSlot)) why = 'another player\'s';
  if (why) refused(c, `setup record ${id.toString(16)}[${r.slot}] ${why}`);
  return !why;
}
function runTimers(g) {
  startClock(g);
  g.watch = setInterval(() => { if (g.startTick) guarded('raceWatch', () => raceWatch(g)); }, 500);
}
// Setup records of a player in the race. The race build sends every car again under its place in the member list, not
// its slot: they go to those who race with it and are not the lobby's records of that slot.
function raceRecords(c, g, data) {
  const racing = m => m.away && !m.raceGone, records = parseSetup(data, 4).filter(r => mayWrite(c, g, r)), bytes = Buffer.concat(records.map(r => r.bytes));
  if (!records.length) return;
  if (g.grid) {
    let at = 0;
    for (const r of records) {
      if (r.bytes.readUInt32LE(0) === SETUP_GRID && r.slot < g.grid.length) bytes.writeInt32LE(g.grid[r.slot], at + 8);
      at += r.bytes.length;
    }
  }
  sendSetup(g, bytes, racing);
  // Loading progress (1..9): the loading screen shows every participant, so the bots move along with the fastest player.
  for (const r of records) {
    if (r.slot === null || r.bytes.length < 12 || r.bytes.readUInt32LE(0) !== SETUP_LOADING) continue;
    const v = r.bytes.readInt32LE(8);
    if (v <= g.loadMax) continue;
    g.loadMax = v;
    g.order.forEach((b, i) => { if (b.bot) sendSetup(g, setupValue(SETUP_LOADING, i, v), racing); });
  }
}
// A player the others go on without (away from the keyboard in the race, hanging in the loading): out of the game for them, while
// its own game drives on alone; when its menu is up it goes to the lobby with the reason (welcomeBack, as with a creator who left).
function startClock(g) {
  g.clock = setInterval(() => {
    const t = Date.now() & 0xffffffff;
    for (const m of g.members) sendUnreliable(m, lobbyMsg(0xc4, 0, t));
  }, 1000);
}
function detach(m, g, text) {
  log(`  game #${g.id}: goes on without ${m.account}: ${text}`);
  const alone = { ...g, host: null, racing: g.racing && !m.raceGone, clock: null, frameTimer: null, watch: null, members: [m], setup: new Map(), closedText: text, tournament: null,
    frames: (g.frames || []).slice(), grid: null, toggles: m.toggles ? { ...m.toggles } : { 0: 0, 8: 0 } };                 // it may still come out of its loading
  if (alone.racing) startClock(alone);
  g.members = g.members.filter(x => x !== m);
  for (const x of g.members) { sendReliable(x, lobbyMsg(0xb1, m.gameSlot)); sendReliable(m, lobbyMsg(0xb1, x.gameSlot)); }
  clearSlot(g, m.gameSlot);
  if (g.host === m) { g.host = null; for (const x of lobbyMembers()) sendReliable(x, lobbyMsg(0xb5, g.id)); }     // as leaveGame
  m.game = alone; m.away = true; m.arriving = 0; m.goneAt = Date.now();
  raceOver(g);
  if (games.get(g.id) === g && g.host) { broadcastGame(g); syncBots(g); }
}
// The start barrier waits for everybody (0048CDF0, no limit but ESC). Who is behind the others and has sent nothing for
// STUCK_MS hangs: the others start without it. Long, because a slow connection may still be fetching the track.
// NOBODY_MS: nobody in the room moves; HANGS_MS: one without the others is given up, its game says "Connection lost" when it can.
const STUCK_MS = 150000, NOBODY_MS = 300000, HANGS_MS = 900000, MENU_MS = 20000, GO_ON_MS = 45000;       // GO_ON_MS: the creator back in the menu, before START can leave somebody behind
function loadingWatch(g, now) {
  if (!g.racing || g.startTick) return;
  const done = m => m.toggles ? m.toggles[0] + m.toggles[8] : 0, people = humans(g).filter(m => !m.raceGone), first = Math.max(...people.map(done));
  for (const m of people) if (done(m) < first && now - m.activeAt > STUCK_MS && people.length > 1) detach(m, g, 'Your game did not finish loading, the others have started.');
  // STUCK1: nobody is ahead (often one is left, the others have gone) and nobody moves: this race does not start any more, the room goes
  if (people.length && people.every(m => m.game === g && now - m.activeAt > NOBODY_MS)) for (const m of people) detach(m, g, 'The race did not start, the game is closed.');
}
// The last player went back to the menu: the race is over.
function raceOver(g) {
  if (!g.racing || !humans(g).every(m => m.raceGone)) return;
  stopRace(g);
  log(`  game #${g.id}: race over`);
  if (!g.host) { removeGame(g); return; }
  if (g.result) { const text = g.result; g.result = null; careerRace(g, text); }
  syncBots(g);
  broadcastGame(g);
}
// A player's menu is up again after a race: everything the others set meanwhile, READY only of those who are back.
function welcomeBack(c, g) {
  c.away = false; c.menuAt = 0; c.backAt = Date.now();
  if (!g.host) { kick(c, g, g.closedText || CLOSED_TEXT); raceOver(g); return; }
  const list = [];
  for (const r of g.setup.values()) {
    if (r.slot === c.gameSlot || (r.slot === null && c === g.host)) continue;
    const m = r.slot === null ? null : g.members.find(x => x.gameSlot === r.slot);
    if (m && m.away && r.bytes.readUInt32LE(0) === SETUP_READY) list.push(setupValue(SETUP_READY, r.slot, 0));
    else list.push(r.bytes);
  }
  for (const b of list) sendReliable(c, Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), b]));
  tellCars(g, c);
  log(`  game #${g.id}: ${c.account} is back in the menu (${list.length} records)`);
}
// Host tick 0048B6B0: the ring advances only after C5 and once every racer
// still in the race has sent at least one input record (cc1 & ~gone == racers);
// in positional mode the clients never send records, so no frames flow at all.
// Each tick completes the current frame (gone racers: 08 00 1F), copies it
// into the next one (own byte0 &= 7) and sends the completed frames. The
// client queues two inputs per frame in a 128-entry ring (00415E80) and
// aborts the race (B7 -2) when it overflows, so frames must not run ahead.
function startFramesIfReady(g) {
  if (!g.racing || g.frameTimer || !g.startTick) return;
  if (!g.members.every(m => m.raceGone || m.gotInput)) return;
  g.frameTimer = setInterval(() => {
    const done = g.frames[g.frames.length - 1];
    for (const m of g.members) if (m.raceGone) { done[m.gameSlot*3] = 8; done[m.gameSlot*3+1] = 0; done[m.gameSlot*3+2] = 0x1f; }
    const next = Buffer.from(done);
    for (const m of g.members) next[m.gameSlot * 3] &= 7;
    g.frames.push(next);
    if (g.frames.length > 128) g.frames.shift();
    for (const m of g.members) if (!m.raceGone) sendReliable(m, done, true);
  }, 1000 / 16);
  log(`  game #${g.id}: input records from all racers, frame exchange started`);
}
function fmtTime(t) {                // 1/64 s -> m:ss.hh (as 004929B0 prints it)
  if (t < 0) return String(t);
  const s = t >> 6;
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}.${String(Math.floor(((t & 63) * 100) / 64)).padStart(2, '0')}`;
}
function stopTimers(g) {
  if (g.clock) clearInterval(g.clock);
  if (g.frameTimer) clearInterval(g.frameTimer);
  if (g.watch) clearInterval(g.watch);
  g.clock = g.frameTimer = g.watch = null; g.racing = false; g.loadMax = 0;
}
function stopRace(g) {
  // B7 slot,-2 for every bot as well: without it the clients keep showing them
  // as racing (the -2 clears the slot's participant bit, 0048C220).
  for (const b of g.members.filter(isBot)) {
    b.raceGone = true;
    for (const m of g.members) sendReliable(m, lobbyMsg(0xb7, b.gameSlot, -2));
  }
  stopTimers(g);
  // Back in the setup screen the bots have to be ready again, or the host
  // cannot start the next race.
  // The frontend clears a slot's car when the multiplayer screen comes back, so
  // every bot announces itself again: car, name, colour and ready.
  for (const b of g.members.filter(isBot)) {
    b.raceGone = false;
    setBotCar(g, b, b.carId);
    setupRecord(g, SETUP_READY, b.gameSlot, 1);
  }
}
function onInputRecord(c, data) {          // raw 3-byte input for the current frame
  const g = c.game;
  if (!g || !g.racing || !g.frames.length) return;
  const f = g.frames[g.frames.length - 1];
  data.copy(f, c.gameSlot * 3, 0, Math.min(3, data.length));
  if (!c.gotInput) { c.gotInput = true; startFramesIfReady(g); }
}
function u24(v) { const x = Buffer.alloc(3); x.writeUIntBE(v & 0xffffff, 0, 3); return x; }
let nextGameId = 100;   // ids 1..99 are the server-list entries
const games = new Map();
// B8 game entry (0048C360): a = game id, b = flags<<16 | players, text = name (<= 63)
function gameEntry(g) {             // 0048BAA0: [B4][u24 id][0x4C record], players (LE) at record +0x48
  const rec = Buffer.from(g.record);
  // 004B9E36 refuses to join a game whose +48 is >= 8 ("Sorry, that game is
  // full"), and a joining player takes a bot's place, so only humans count.
  rec.writeUInt32LE(humans(g).length, 0x48);
  // +0x35 (the name field's +21, Comms.Positional at creation) is the MODE column's row: the race mode as it is now
  // (a stored old "positional" value was out of the 3-row table: "THIS IS A BUG")
  rec[0x35] = g.raceMode >= 0 && g.raceMode < RACE_MODES.length ? g.raceMode : 0;
  // +0x37 (unused by the game): 1 = a race runs; the browser's list says so and JOIN tells to wait (runtime/pu_lobby.c)
  // ON3: 2 = a private lobby, its code is asked for (runtime/pu_online.c)
  rec[0x37] = (g.racing ? 1 : 0) | (g.m && g.m.priv ? 2 : 0);
  // +0x36 (unused by the game, too): the time of day behind the track's name, 1 day, 2 night, 0 unknown (runtime/pu_daytime.c)
  const time = g.setup.get(String(SETUP_TIME_OF_DAY));
  rec[0x36] = time && time.bytes.length >= 8 && time.bytes.readUInt32LE(4) < 2 ? 1 + time.bytes.readUInt32LE(4) : 0;
  return Buffer.concat([Buffer.from([0xb4]), u24(g.id), rec]);
}

// ---- ON2: career tournaments. MODE "career" picks the event (the game's name may carry "#<id>", else the first
// online event), its opponents drive the bots, the creator's runtime gets each race's track and laps over the control
// line and reports the finishing order; points, money and the table come from tournament.mjs, the table goes to chat.
// The client names a line by the member it is from, an unknown one gets the first name of its list (004BBB60): a bot is
// given, else a player, with "[server]" in front of the text; the browser game shows that in place of the name.
function serverLine(g, m, text) {
  const from = g.members.find(isBot) || g.host || m;
  return lobbyMsg(0xbb, from.gameSlot, -1, `[server] ${text}`);           // the browser game shows no other name (pu_online_chat)
}
function gameChat(g, text) {
  for (const m of g.members) sendReliable(m, serverLine(g, m, text));
}
// Chat commands in a game's chat (the line itself is not shown to the others): the tournament without a menu of its own.
function chatTo(g, m, text) { sendReliable(m, serverLine(g, m, text)); }
// SAY1: the operator's line (standalone.mjs POST /say) in the chat of every room that is not racing; how many players it goes to. In the menus
// and the lobby the page's own bar tells of a new version (web/src/update.ts)
function say(text) {
  let n = 0;
  for (const g of games.values()) if (!g.racing && humans(g).length) { gameChat(g, text); n += humans(g).length; }
  return n;
}
// ... and to a player in the lobby: the browser shows it in the game's message window (runtime/pu_lobby.c), a PC in the chat
function lobbyLine(c, text) {
  if (!c.inLobby || c.game) return;
  sendReliable(c, lobbyMsg(0xbb, c.memberId, -1, `[server] ${text}`));
  ctlSend(c.rinfo, `notice ${text}`);
}
function chatCommand(c, text) {
  if (!EVENTS.length) return false;         // no tournaments online: a line like any other
  const g = c.game, [cmd, arg] = text.split(/\s+/);
  const T = g.tournament;
  switch (cmd.toLowerCase()) {
    case '/help':
      chatTo(g, c, 'Commands: /events [page], /event <id> (creator, MODE = career, before race 1), /table');
      return true;
    case '/events': {
      const page = Math.max(1, +arg || 1), per = 6, n = Math.ceil(EVENTS.length / per);
      chatTo(g, c, `Tournaments (page ${Math.min(page, n)}/${n}):`);
      for (const t of EVENTS.slice((page - 1) * per, page * per))
        chatTo(g, c, `#${t.id} ${t.title.replace(/^.*?: /, `${t.groupName}: `)}${t.fee ? `, fee ${t.fee} DM` : ''}`);
      return true;
    }
    case '/event': {
      const def = EVENTS.find(t => t.id === +arg);
      if (g.host !== c) chatTo(g, c, 'Only the creator of the game picks the tournament');
      else if (g.raceMode !== RACE_MODE_CAREER) chatTo(g, c, 'Set MODE to "Career tournament" first');
      else if (T && T.entrants.size && !T.done) chatTo(g, c, `Tournament #${T.def.id} has started (race ${T.race + 1}/${T.def.races.length})`);
      else if (!def) chatTo(g, c, `No tournament #${arg} (see /events)`);
      else {
        g.tournament = createTournament(def, log);
        log(`  game #${g.id}: tournament ${def.title} (chosen by ${c.account})`);
        gameChat(g, `Tournament ${def.groupName} #${def.id}: ${def.races.length} races`);
        syncBots(g); assignBotCars(g); broadcastGame(g);
        careerNext(g);
      }
      return true;
    }
    case '/table':
      if (!T || !T.entrants.size) chatTo(g, c, T ? `Tournament #${T.def.id}: not started` : 'No tournament in this game');
      else chatTo(g, c, `#${T.def.id} after race ${T.race}/${T.def.races.length}: ${T.table().join(', ')}`);
      return true;
  }
  return false;
}
function careerMode(g) {
  // the frontend sends the MODE record again when it comes back from a race, briefly with another value: a tournament
  // that has started (entrants fixed at its first race) stays
  if (g.raceMode !== RACE_MODE_CAREER) { if (g.tournament && !g.tournament.entrants.size) g.tournament = null; return; }
  // a page from before 2026-12-25 still has the mode: a race with bots, and it says so
  if (!EVENTS.length) { gameChat(g, 'There are no career tournaments online any more: this is a quick race with bots'); return; }
  if (g.tournament) return;
  const want = /#(\d+)/.exec(g.name || '');
  const def = (want && EVENTS.find(t => t.id === +want[1])) || EVENTS[0];
  g.tournament = createTournament(def, log);
  log(`  game #${g.id}: tournament ${def.title}`);
  gameChat(g, `Tournament ${def.groupName} #${def.id}: ${def.races.length} races`);
  careerNext(g);
}
function careerNext(g) {
  const T = g.tournament;
  if (!T || !g.host) return;
  const line = T.directive();
  ctlSend(g.host.rinfo, line);
  if (!T.done) gameChat(g, `Next: ${line.replace(/ laps=.*track=/, ': ')}, ${T.current().laps} lap(s)`);
}
// Stage 2: every human gets the race in its own numbering (me = entry 0, the others by slot), so its runtime can run
// the stock career code on it (runtime/nettest.c career_apply, ON2 section 4.1 route B): points, prize, bonus, final
// prize, the event's progress. A car that did not finish gets the places after the finishers.
function careerResults(g, T, row, times) {
  const order = [...row.entries()].sort((a, b) => (a[1].place || 99) - (b[1].place || 99) || a[0] - b[0]);
  const place = new Map(order.map(([slot], i) => [slot, i + 1]));
  for (const m of g.members) {
    if (isBot(m) || !T.entrants.has(m.gameSlot) || !m.rinfo) continue;
    const slots = [m.gameSlot, ...[...T.entrants.keys()].filter(s => s !== m.gameSlot).sort((a, b) => a - b)];
    const res = slots.map(s => `${place.get(s)}:${times.get(s) || 0}`).join(' ');
    ctlSend(m.rinfo, `career id=${T.def.id} race=${T.race - 1} of=${T.def.races.length} fee=${T.def.fee} results ${res}`);
  }
}
function control(c, text) {
  text = text.slice(0, 400);
  if (!c.inLobby || !within(c, 'menu')) return;
  log(`  control <- ${c.account}: ${text}`);
  const g = c.game;
  if (g && text.startsWith('chat ')) { chatCommand(c, text.slice(5).trim()); return; }   // tests: a chat command
  if (carsControl(c, g, text)) return;
  if (match && match.control(c, g, text)) return;
  if (!g || g.host !== c) return;
  if (text === 'hello' && g.tournament) { careerNext(g); return; }
  if (!text.startsWith('result ')) return;
  // the creator is back first: the places are made when the last player is (who finished later had no points)
  if (g.racing) { g.result = text; return; }
  careerRace(g, text);
}
function careerRace(g, text) {
  const T = g.tournament;
  if (!T || T.done || !g.resultDue) return;       // one result a race
  g.resultDue = false;
  // The creator's array has the bots' (and its own) result; a remote player's finish may come after the creator left
  // the race, so a player's own B7 time counts, and a player without one did not finish. Places by time.
  const places = new Map(), times = new Map(), done = [];
  for (const f of text.slice(7).trim().split(/\s+/)) {
    const [slot, place, time] = f.split(':').map(Number);
    const m = g.members.find(x => x.gameSlot === slot);
    if (m && !isBot(m)) { if (m.finishTime >= 0) done.push([slot, m.finishTime]); continue; }
    if (place > 0 && place <= 8 && time > 0) done.push([slot, time]);
  }
  done.sort((a, b) => a[1] - b[1]).forEach(([slot, time], i) => { places.set(slot, i + 1); times.set(slot, time); });
  // no finish = no time, and a rally is won by the smallest total: a car without one gets the last car's time and ten minutes (MODES-2)
  if (T.def.rally) {
    const worst = Math.max(0, ...times.values());
    for (const slot of T.entrants.keys()) if (!places.has(slot)) times.set(slot, worst + 600 * 64);
  }
  const row = T.finish(places, times);
  if (!row) return;
  careerResults(g, T, row, times);
  const lines = [...row.entries()].sort((a, b) => (a[1].place || 99) - (b[1].place || 99))
    .map(([slot, r]) => `${r.place || '-'}. ${T.entrants.get(slot).name} +${r.points}`);
  gameChat(g, `Race ${T.race}/${T.def.races.length}: ${lines.join(', ')}`);
  gameChat(g, `${T.done ? 'Final' : 'Standings'}: ${T.table().join(', ')}`);
  log(`  game #${g.id}: ${T.done ? 'final' : 'standings'} ${T.table().join(' | ')}`);
  if (T.done) {                       // the next event of the list for the next start
    const i = EVENTS.indexOf(T.def);
    g.tournament = createTournament(EVENTS[(i + 1) % EVENTS.length], log);
    log(`  game #${g.id}: tournament ${g.tournament.def.title}`);
    gameChat(g, `Next tournament ${g.tournament.def.groupName} #${g.tournament.def.id}: ${g.tournament.def.races.length} races`);
  }
  careerNext(g);
}
function broadcastGame(g) { if (g.host) for (const m of lobbyMembers()) if (!oldPage(m)) sendReliable(m, gameEntry(g)); }
// A join that cannot be. The client is on its join screen already, which closes only when it was in a game and is not any
// more (0050A4F0), and an error (C6) drops its connection to the server (HPNET1: "that game is full" and out). So it
// gets a room of its own with the reason in the chat, and is back in the lobby after a moment.
const ROOM_MS = 2500, ROOM_SLOT = 7;
function refuseJoin(c, g, text) {
  log(`  join game: ${c.account} refused${g ? ` (#${g.id})` : ''}: ${text}`);
  if (c.game) leaveGame(c, false);
  else if (c.inLobby) lobbyDepart(c);
  const room = { waiting: true, id: null, host: null, name: g ? g.name : '', info: g ? g.info : `~${VERSION}`, members: [c], setup: new Map() };
  c.game = room; c.gameSlot = ROOM_SLOT;
  sendReliable(c, lobbyMsg(0xb2, ROOM_SLOT, MSG_NONE, room.info));
  sendReliable(c, lobbyMsg(0xb0, ROOM_SLOT, MSG_NONE, c.persona));
  sendReliable(c, serverLine(room, c, text));
  room.timer = setTimeout(() => guarded('a refused join', () => { if (c.game === room) { leaveRoom(c, room, true); lobbyLine(c, text); } }), ROOM_MS);
}
function leaveRoom(c, room, toLobby) {
  clearTimeout(room.timer);
  c.game = null;
  sendReliable(c, lobbyMsg(0xb1, ROOM_SLOT));
  sendReliable(c, lobbyMsg(0xb2, 0xfffffe, MSG_NONE, ''));
  if (toLobby && c.inLobby) lobbyArrive(c);
}
// Host side of a player entering a game (0048BB50): B2 slot + game info to
// the newcomer, B0 of every present member (C5 = that member is racing) to the newcomer,
// B0 of the newcomer to everyone in the game, then the updated B8 to the lobby.
function joinGame(c, g) {
  if (c.game) leaveGame(c, false);
  else if (c.inLobby) lobbyDepart(c);
  while (g.members.length >= MAX_SLOTS && g.members.some(isBot))
    removeBot(g, g.members.filter(isBot).sort((a, b) => a.gameSlot - b.gameSlot)[0]);
  const used = new Set(g.members.map(m => m.gameSlot));
  let slot = 0; while (used.has(slot)) slot++;
  c.game = g; c.gameSlot = slot; c.carId = null;
  // the join screen closes only after a first tick inside the game (0050A4F0): who is put out before (the creator went, an
  // eject) stayed on it. Its first setup record says that the screen is up.
  c.arriving = g.host === c ? 0 : Date.now();
  if (c.arriving) storeSetup(g, SETUP_READY, slot, setupValue(SETUP_READY, slot, 0));   // for those who come back from the race, too
  if (c.arriving) sendSetup(g, Buffer.concat([setupValue(SETUP_READY, slot, 0), setupValue(SETUP_CAR, slot, 0)]));
  sendReliable(c, lobbyMsg(0xb2, slot, MSG_NONE, g.info));
  for (const m of g.members) {
    sendReliable(c, lobbyMsg(0xb0, m.gameSlot, MSG_NONE, m.persona));
    // 0048BC68: C5 slot only for members whose "gone" bit (+CC2) is clear,
    // i.e. the ones actually in a race; the newcomer shows them as racing.
    if (g.racing && !m.raceGone) sendReliable(c, lobbyMsg(0xc5, m.gameSlot));
    sendReliable(m, lobbyMsg(0xb0, slot, MSG_NONE, c.persona));
  }
  g.members.push(c);
  sendReliable(c, lobbyMsg(0xb0, slot, MSG_NONE, c.persona));
  if (g.host !== c) {                   // current state of the game for the newcomer
    sendReliable(c, Buffer.concat([Buffer.from([0xb4]), u24(g.id), g.record]));
    // its tables still hold its last game's READY and cars
    for (let i = 0; i < MAX_SLOTS; i++) if (!g.setup.has(`${SETUP_READY}:${i}`)) sendReliable(c, Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), setupValue(SETUP_READY, i, 0)]));
    for (const r of g.setup.values()) sendReliable(c, Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), r.bytes]));
  }
  log(`  game #${g.id}: ${c.account} joined as slot ${slot} (${humans(g).length} players)`);
  if (g.host) ctlSend(g.host.rinfo, `humans ${humans(g).length}`);
  broadcastGame(g);
  rebuildBots(g);
  if (g.host !== c && g.cars && g.cars.rule) { tellCars(g, c); chatTo(g, c, ruleText(g.cars.rule, carNames.get(ruleRef(g).id)?.name || 'car of its creator', ruleFor(g, false))); }
  if (match && g.host !== c) match.joined(c, g);
}
// Host side of leaving (0048BDA0): B1 slot to everyone else, B2 0xFFFFFE "" to the leaver.
function leaveGame(c, toLobby = true) {
  const g = c.game;
  if (!g) return;
  if (g.waiting) { leaveRoom(c, g, toLobby); return; }
  const host = g.host === c;
  outOfGame(c, g);
  log(`  game #${g.id}: ${c.account} left (${humans(g).length} players)`);
  if (toLobby && c.inLobby) lobbyArrive(c);
  if (host) {
    g.host = null;
    for (const m of lobbyMembers()) sendReliable(m, lobbyMsg(0xb5, g.id));      // out of the list (0048BB30)
    // The race goes on for those who are in it (HPNET1: it ended for everybody): one of them drives the bots and the
    // police now (runtime/pu_net.c), the game closes when they are back in the menu.
    if (g.racing && humans(g).some(m => !m.raceGone)) log(`  game #${g.id}: the race goes on without its creator`);
    else removeGame(g);
    return;
  }
  raceOver(g);
  if (games.get(g.id) !== g || !g.host) return;
  broadcastGame(g);
  syncBots(g);
}
// One member out of a game (0048BDA0): B1 of the slot to everybody, B1 of the others and B2 "left" to the leaver.
function outOfGame(c, g) {
  c.game = null; c.away = false; c.menuAt = 0; c.heldMode = null; c.arriving = 0;
  g.members = g.members.filter(m => m !== c);
  for (const m of g.members) sendReliable(m, lobbyMsg(0xb1, c.gameSlot));
  clearSlot(g, c.gameSlot);
  sendReliable(c, lobbyMsg(0xb1, c.gameSlot));
  for (const m of g.members) sendReliable(c, lobbyMsg(0xb1, m.gameSlot));
  sendReliable(c, lobbyMsg(0xb2, 0xfffffe, MSG_NONE, ''));
}
const CLOSED_TEXT = 'The creator has left, the game is closed.';
function kick(c, g, text) {
  outOfGame(c, g);
  log(`  game #${g.id}: ${c.account} back to the lobby: ${text}`);
  if (c.inLobby) { lobbyArrive(c); lobbyLine(c, text); }
}
// The creator is gone and nobody races: who is in the menu goes to the lobby now, who is still on the way to it when the
// menu is up (welcomeBack): the join screen misses a "left" that comes before its first tick and stays for good.
function removeGame(g) {
  stopTimers(g);
  g.host = null;
  if (games.get(g.id) === g) {          // not the game that went on without this one's player (detach)
    games.delete(g.id);
    log(`  game #${g.id} "${g.name}" removed`);
    for (const m of lobbyMembers()) if (!oldPage(m)) sendReliable(m, lobbyMsg(0xb5, g.id));
  }
  for (const m of humans(g)) if (!m.away && !m.arriving) kick(m, g, CLOSED_TEXT);
  broadcastServerInfo();
}
// Setup records of BC (sizes from 004B4CD0; all little-endian u32):
//   id >= 0x21E            [id][index][value]              per player (index = slot)
//   0x14E..0x21D, < 0x10E  [id][value]
//   0x142..0x14D           [id]([index] if >= 0x147)[count][count x u32]
//   0x10E..0x141           [id]([index] if >= 0x13A)[string, padded to 4]
function parseSetup(buf, off) {
  const out = [];
  while (off + 8 <= buf.length) {
    const id = buf.readUInt32LE(off);
    let len = 8, idx = null;
    if (id >= 0x21e) { len = 12; idx = buf.readUInt32LE(off + 4); }
    else if (id >= 0x14e) len = 8;
    else if (id >= 0x142) {
      const base = id >= 0x147 ? 4 : 0;
      if (base) idx = buf.readUInt32LE(off + 4);
      if (off + base + 8 > buf.length) break;
      len = base + 8 + buf.readUInt32LE(off + base + 4) * 4;
    } else if (id >= 0x10e) {
      const base = id >= 0x13a ? 4 : 0;
      if (base) idx = buf.readUInt32LE(off + 4);
      const z = buf.indexOf(0, off + base + 4);
      if (z < 0) break;
      len = base + 4 + Math.ceil((z - (off + base + 4) + 1) / 4) * 4;
    }
    if (len <= 0 || off + len > buf.length) break;
    out.push({ key: idx === null ? `${id}` : `${id}:${idx}`, slot: idx, bytes: Buffer.from(buf.subarray(off, off + len)) });
    off += len;
  }
  return out;
}
function onJoin(msg, rinfo, key) {
  const p = msg.subarray(1);
  if (p.length < 0x88) { log(`  join: short payload ${p.length}`); return; }
  const login = cstr(p, 0x3c, 0x34);
  const info = cstr(p, 0x70, 0x18);
  const [account, password = ''] = login.replace(/^c/, '').split('~');
  const [typed, clientVer, serverVer] = info.split('~');
  const persona = personaFor(key, typed);
  let c = clients.get(key);
  let result = 1;
  if (!c) {
    // CONN: a reloaded page is a new one: its player from before the break is not kept beside it
    const t = rinfo.tab;
    for (const [k, o] of [...clients]) { const u = o.rinfo.tab;
      if (t && u && u !== t && Date.now() - o.lastSeen > 3000 && (t.account ? u.account === t.account : !u.account && u.addr === t.addr && o.persona === persona)) { log(`  ${k} (${o.persona}) signs in again as ${key}`); drop(k); } }
    const slot = freeSlot();
    if (slot < 0) result = -2;
    else {
      c = { slot, account, persona, rinfo, lastSeen: Date.now(),
            entryAddr: `${p[8]}.${p[9]}.${p[10]}.${p[11]}`, entryPort: p.readUInt16BE(6) };
      clients.set(key, c);
    }
  }
  if (c) c.lastSeen = Date.now();
  log(`  join: account="${account}" password=${password ? `"${password}"` : '(none)'} persona="${persona}" ` +
      `client=${clientVer} server=${serverVer} kind='${String.fromCharCode(p[0x3c])}' -> result ${result}` +
      (c ? ` slot ${c.slot}` : ''));
  const a = Buffer.alloc(0x20);
  p.copy(a, 0x00, 0x00, 0x04);          // request id
  p.copy(a, 0x04, 0x04, 0x18);          // address the client sent to
  a.writeInt32BE(result, 0x18);
  a.writeInt32BE(c ? c.slot : 0, 0x1c);
  send(rinfo, 0x61, a);
}

function datagram(key, rinfo, msg) {
  if (!msg.length) return;
  const type = msg[0];
  const known = clients.get(key);
  if (known) { known.lastSeen = Date.now(); known.rinfo = rinfo; }
  const quiet = type === 0x2a || type === 0x71 ||
    (type === 0x3d && msg.length === 7 && msg.readUInt16BE(3) === 0xfffd);   // keepalives
  if (!quiet && verbose) log(`UDP <- ${key} ${typeName(type)} ${msg.length} bytes${known ? ` (slot ${known.slot} ${known.account})` : ''}\n${hexdump(msg)}`);
  switch (type) {
    case 0x6a: onJoin(msg, rinfo, key); break;            // 'j'
    case 0x2a: break;                                     // '*' keepalive answer
    case 0x71: break;                                     // 'q': a known peer gets no answer ('!' = unknown)
    case 0x3d:
      if (known) { onLink(known, msg); break; }
      // CONN: its place is gone, or this server is a new one: the end of the link (00595740: length 0, number FFFF), so the game says
      // "Connection lost" now and not after a minute
      if (msg.length >= 7 && msg.readUInt16BE(3) !== SEQ_CLOSE) for (const b of [[0x3d, 0xff, 0xfd, 0xff, 0xff, msg[5], 0], [0x4b]]) transmit(rinfo, Buffer.from(b));
      break;
    case 0x62: case 0x4b:                                 // 'b' / 'K' leave
      if (known) { log(`client ${key} (${known.account}) left`); clients.delete(key); leaveLobby(known); }
      break;
    default: if (verbose) log(`  (${typeName(type)} not handled yet)`);
  }
}
function dropClient(key, c, why) { log(`client ${key} (${c.account}) ${why}`); clients.delete(key); leaveLobby(c); }
// CONN: how long a silent player keeps its place. Who races on the road costs the others little (its car is a ghost, somebody
// else drives the bots and the police); one everybody waits for, in the start barrier or as the creator of a room, costs more.
// The game itself gives up later than any of these (runtime/pu_net.c LINK_S).
const PATIENCE = { lobby: 30000, loading: 20000, race: 30000 };     // real breaks that ended: 1.4..4.4 s (12/2026)
function patience(c) {
  const g = c.game;
  return g && g.racing && !c.raceGone ? (g.startTick ? PATIENCE.race : PATIENCE.loading) : PATIENCE.lobby;
}
// CONN: a player whose connection broke is back (vnet.mjs): what it has not confirmed goes out again at once, in order.
function resumed(c) {
  c.lastSeen = Date.now();
  if (!c.link) return;
  for (const u of c.link.unacked) u.at = c.lastSeen;                          // its 60 s begin again
  for (const u of c.link.unacked.slice(0, c.link.sent)) { u.sentAt = c.lastSeen; sendLinkRaw(c, frame(c.link, u.seq, u.data), true); }
  pump(c);
  sendAck(c);
}
// CONN: who drives the bots and the police of a race, and whom nobody has heard of for AWAY_MS (every 0.5 s to all in it, as a
// car state no page takes for one: [BE][FF][driver's slot][slots away]). The driver stays until it leaves or is away, so a
// player who comes back does not take the cars from the one who has them now.
const AWAY_MS = 2000;
const inRace = m => !m.bot && !m.raceGone && m.away;
function raceWatch(g) {
  const now = Date.now(), here = g.members.filter(m => inRace(m) && now - m.lastSeen <= AWAY_MS);
  const all = g.members.filter(inRace).sort((a, b) => a.gameSlot - b.gameSlot);
  if (!all.includes(g.driver) || (!here.includes(g.driver) && here.length)) {
    const was = g.driver;
    g.driver = here.sort((a, b) => a.gameSlot - b.gameSlot)[0] || all[0] || null;
    if (was && g.driver) log(`  game #${g.id}: slot ${g.driver.gameSlot} drives the bots and the police now (slot ${was.gameSlot} is ${all.includes(was) ? 'away' : 'out'})`);
  }
  if (!g.driver) return;
  let away = 0;
  for (const m of all) if (!here.includes(m)) away |= 1 << m.gameSlot;
  if (away !== g.awayMask) { if (g.awayMask !== undefined) log(`  game #${g.id}: slots away ${away.toString(2)}`); g.awayMask = away; }
  for (const m of here) sendUnreliable(m, Buffer.from([0xbe, 0xff, g.driver.gameSlot, away]));
}
// Host keepalive: the client answers '*' and drops a silent host.
function tick() {
  const now = Date.now();
  for (const g of games.values()) guarded(`game #${g.id}`, () => { loadingWatch(g, now); sayCars(g, now); if (g.botsDue) { g.botsDue = false; syncBots(g); } });
  for (const [key, c] of [...clients]) guarded(`the tick of ${c.account}`, () => {
    if (now - c.lastSeen > patience(c)) { dropClient(key, c, 'timed out'); return; }
    if (c.game && c.game.racing && !c.game.startTick && games.get(c.game.id) !== c.game && now - c.activeAt > HANGS_MS) { dropClient(key, c, 'hangs in the loading'); return; }
    transmit(c.rinfo, Buffer.from([0x2a]));
    if (c.link) {
      sendAck(c);
      // resend unacknowledged data: the client takes it in order and its socket holds 64 datagrams, so the first ones only
      const late = c.link.unacked;
      for (let i = 0; i < c.link.sent && i < RESEND; i++) {
        const u = late[i];
        if (now - u.sentAt > 1000) { u.sentAt = now; sendLinkRaw(c, frame(c.link, u.seq, u.data), true); }
      }
      if (late.length > UNACKED_MAX || (late.length && now - late[0].at > UNACKED_MS && now - c.lastSeen < 5000)) {
        dropClient(key, c, `takes no messages (${late.length} wait, the oldest for ${Math.round((now - late[0].at) / 1000)} s)`);
        return;
      }
    }
    if (c.inLobby && !c.game && oldPage(c) && now - (c.askedAt || 0) > RELOAD_EVERY) { c.askedAt = now; lobbyLine(c, RELOAD_TEXT); }
    // back from a race and no READY record: 20 s after the menu's first one it is in the menu all the same
    if (c.game && c.arriving && !c.game.waiting && now - c.arriving > MENU_MS) { c.arriving = 0; if (!c.game.host) { kick(c, c.game, CLOSED_TEXT); return; } }
    if (c.game && c.away && c.raceGone && (c.menuAt ? now - c.menuAt > 20000 : now - c.goneAt > 90000)) welcomeBack(c, c.game);
  });
}
// A client socket went away for good (its WebSocket closed): as a leave.
function drop(key) {
  const c = clients.get(key);
  if (!c) return;
  log(`client ${key} (${c.account}) disconnected`);
  clients.delete(key); leaveLobby(c);
}
// CONN: a planned restart (a deploy): everything the lobby knows, for the next process (vnet.mjs). The object graph as it is
// (v8.serialize keeps Maps, Buffers and who is whose); timers stop here, a connection is its address there.
function dump() {
  const bare = c => { if (!c || !c.rinfo || !('tab' in c.rinfo)) return; const { tab, ...r } = c.rinfo; c.rinfo = { ...r, vip: tab ? tab.vip : 0 }; };
  for (const c of clients.values()) {
    if (c.game && c.game.waiting) leaveRoom(c, c.game, true);
    bare(c);
  }
  // the author of a chat line may have left long ago: his closed connection cannot be kept, and it cost everybody the whole state (2026-12-27)
  const chat = chatHistory.map(h => ({ ...h, from: [...clients.values()].includes(h.from) ? h.from : null }));
  for (const g of new Set([...games.values(), ...[...clients.values()].map(c => c.game).filter(Boolean)])) {     // also the games of the detached
    for (const t of ['clock', 'watch', 'frameTimer']) { if (g[t]) clearInterval(g[t]); g[t] = null; }
    for (const m of [g.host, ...(g.members || []), ...(g.order || [])]) bare(m);
    if (g.tournament) { const { def, race, entrants, left, results, done } = g.tournament; g.tournament = { id: def.id, race, entrants, left, results, done }; }
  }
  return { clients, games, chatHistory: chat, next: [nextMemberId, nextGameId, nextBotId], lastRaceAt };
}
function load(d, tabOf) {
  for (const [k, c] of d.clients) { c.lastSeen = Date.now(); if (c.rinfo.vip) c.rinfo.tab = tabOf(c.rinfo.vip); clients.set(k, c); }
  for (const [k, g] of d.games) {
    if (g.tournament) { const def = EVENTS.find(e => e.id === g.tournament.id); g.tournament = def ? Object.assign(createTournament(def, log), { ...g.tournament }) : null; }
    games.set(k, g);
    if (g.racing) { runTimers(g); startFramesIfReady(g); }
  }
  for (const g of new Set([...clients.values()].map(c => c.game))) if (g && g.racing && games.get(g.id) !== g) startClock(g);     // detached: only its clock
  chatHistory.push(...d.chatHistory); [nextMemberId, nextGameId, nextBotId] = d.next; setLastRace(d.lastRaceAt);
  log(`taken over from the server before: ${clients.size} players, ${games.size} games`);
}
// NOW1: when an online race last started (ms since 1970, 0 = none since the start; standalone.mjs keeps it on disk)
let lastRaceAt = 0;
function setLastRace(t) { if (t > lastRaceAt) lastRaceAt = t; }
// what a status page shows: who is online, the games and their tournaments
/** for match.mjs */
const readyOf = (g, c) => { const r = g.setup.get(`${SETUP_READY}:${c.gameSlot}`); return !!r && r.bytes.length >= 12 && r.bytes.readInt32LE(8) !== 0; };
// NOW2: the room's race as its creator set it up (the frontend's records 0C TRACKLOCALEID0, 0D TRACKDIRECTION0): the id of the track's name
// (web/server.mjs has the names), against its direction, at night
const SETUP_TRACK_NAME = 0x0c, SETUP_TRACK_BACK = 0x0d;
function raceOf(g) {
  const n = id => { const r = g.setup.get(String(id)); return r && r.bytes.length >= 8 ? r.bytes.readInt32LE(4) : null; };
  return { track: n(SETUP_TRACK_NAME), back: n(SETUP_TRACK_BACK) === 1, night: g.raceMode !== RACE_MODE_24H && n(SETUP_TIME_OF_DAY) === 1, priv: !!(g.m && g.m.priv) };
}
function status() {
  const players = [...clients.values()].filter(c => c.account).map(c => ({ name: c.persona || c.account, game: c.game ? c.game.id : null }));
  const list = [...games.values()].map(g => ({
    id: g.id, mode: ['quick', 'quick+bots', 'career', 'pursuit', '24h'][g.raceMode] || 'quick', racing: !!g.racing, ...raceOf(g),
    players: humans(g).map(m => m.persona || m.account), bots: g.members.filter(isBot).length,
    tournament: g.tournament ? { title: g.tournament.def.title, race: g.tournament.race, of: g.tournament.def.races.length,
                                 table: g.tournament.race ? g.tournament.table() : [] } : null,
  }));
  return { players, games: list, events: EVENTS.length, lastRace: lastRaceAt };
}
return { datagram: (key, rinfo, msg) => whole(() => guarded(`a datagram of ${key}`, () => datagram(key, rinfo, msg))), tick: () => whole(tick),
         drop: key => whole(() => guarded(`the end of ${key}`, () => drop(key))), clients, games, dump: () => { flushAll(); return dump(); }, load, resumed: c => whole(() => guarded('a player who is back', () => resumed(c))),
         control: (c, text) => whole(() => guarded(`a control line of ${c.account}`, () => control(c, text))), events: EVENTS, status, setLastRace, say: text => whole(() => guarded("the operator's line", () => say(text))) || 0,
         whole, humans, readyOf, gameChat, chatTo, broadcastGame,
         faults: () => faults };
}
