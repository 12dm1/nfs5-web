// nfs5-web ON1: the page side of the game's virtual network (runtime/web/winsock_web.c, mailbox layout net_proto.h
// after nfsu2-web). The C side queues datagrams in the TX ring and rings tx_bell; this link sends them over one
// WebSocket to the server's switch (web/online/vnet.mjs) and puts what comes back into the RX ring.
//
// Frames on the WebSocket, big-endian (as nfsu2-web's switch):
//   [0] kind  [1..3] 0  [4..7] source vip  [8..11] destination vip  [12..13] source port  [14..15] destination port
//   [16..] payload
// kind 0x40 from the switch: the address the page got ([4..7] vip, [8..11] netmask, [16] 1 = the one it had before).
//
// CONN: a break costs nothing. The page names itself with a random number (a subprotocol, so not in the address that servers log); the switch keeps the address and the player's
// place while the page is away and gives them back. What the game sent reliably and the server has not confirmed goes out again at
// once (the game itself waits 3, 6, 12 .. s for that); car states of the break are not sent. The server says something every
// second to a game that is logged in: a connection silent for SILENT_MS is given up here, the browser would notice after minutes.
const H = {                           // byte offsets in the mailbox header (net_proto.h net_mailbox)
  txSlots: 16, rxSlots: 20, txOff: 24, rxOff: 28, mode: 32, txHead: 40, txBell: 44,
  rxTail: 48, want: 56, pageState: 64, vip: 68, netmask: 72, generation: 76,
  txTail: 80, rxHead: 84, rxBell: 88, rxFullDrop: 92, txOfflineDrop: 96,
};
const SLOT_BYTES = 1536, SLOT_HDR = 32, MAX_PAYLOAD = 1472;
const KIND_HELLO = 0x40, KIND_MATCH = 0x50;
const PAGE_CONNECTING = 1, PAGE_ONLINE = 2, PAGE_OFFLINE = 3;

export interface LanStats {
  sent: number; received: number; state: string; vip: string; breaks: number; lost: number;
  /** ON3, the online overlay's talk with web/online/match.mjs (kind 0x50, JSON text): to the server (false: not connected), from it, and
   *  after every new connection */
  say?: (text: string) => boolean; heard?: (text: string) => void; up?: () => void;
}

// Raise it with every change of what the games say to each other (car states, police, pursuit, setup records): the server
// keeps pages with different numbers out of one race (netgather.mjs formatOf).
const LAN_PROTO = 1;            // raised together with web/online/netgather.mjs FORMAT when a race's messages change: older pages then have to be reloaded
declare const __BUILD__: string | undefined;

/** server: a remote online server's wss:// address (a development server's ?lan= test parameter, main.ts), else this site's */
export function attachLan(memory: WebAssembly.Memory, ptr: number, log: (s: string) => void, server: string | null = null, tell: (s: string) => void = log): LanStats {
  const u32 = new Uint32Array(memory.buffer);
  const i32 = new Int32Array(memory.buffer);
  const w = (off: number) => (ptr + off) >> 2;
  const get = (off: number) => Atomics.load(u32, w(off));
  const set = (off: number, v: number) => Atomics.store(u32, w(off), v >>> 0);
  const txSlots = get(H.txSlots), rxSlots = get(H.rxSlots), txOff = get(H.txOff), rxOff = get(H.rxOff);
  const stats: LanStats = { sent: 0, received: 0, state: 'connecting', vip: '', breaks: 0, lost: 0 };
  // LAN-RECON: one socket at most, and one way back after a close: the retry timer. (Before, the pump below
  // reconnected at once whatever the backoff, and every failed attempt also left a timer that later opened another
  // socket over the open one. On a network that failed a few attempts the orphans, kept alive by the browser's
  // answers to the server's pings, filled the address's 16-socket cap: then 429 about once a second, seen live
  // 2026-12-10/14. web/tools/lan_reconnect_test.mjs.)
  const BACKOFF_MIN = 500, BACKOFF_MAX = 15000, BACKOFF_PLAYER = 2000, STABLE_MS = 10000;
  let ws: WebSocket | null = null;
  let retry: ReturnType<typeof setTimeout> | null = null;
  let backoff = BACKOFF_MIN;
  const SILENT_MS = 4000, OPEN_MS = 5000, KEEP = 64, CTL_PORT = 9443;
  const sid = Array.from(crypto.getRandomValues(new Uint8Array(16)), x => x.toString(16).padStart(2, '0')).join('');
  let heard = 0, startedAt = 0, silentMs = SILENT_MS, lastLook = 0;
  let spoke = 0, woke = 0;                         // the server's last word (heard is set back on waking); the page stood still or came to the front
  let talks = false;                               // the server's once-a-second keepalive was heard on this connection
  let toldAt = 0;                                  // when the player was told of the break that is on
  const logins = new Set<number>();                // the game's ports the lobby knows
  const kept = new Map<number, { seq: number; f: Uint8Array }[]>();   // by the game's port: its reliable frames without an answer
  let lines: Uint8Array[] = [];                    // control lines of the break
  const after = (a: number, b: number) => ((a - b + 0xfffc) % 0xfffc) < 0x7ffe;       // a is b or later in the ring of numbers
  function keep(f: Uint8Array, port: number) {
    if (f[0] !== 1) return;
    if (((f[14] << 8) | f[15]) === CTL_PORT) { if (!ws || ws.readyState !== WebSocket.OPEN) lines.push(f); return; }
    if (f[16] === 0x6a || f[16] === 0x62) { kept.delete(port); logins.delete(port); if (!logins.size) talks = false; }   // a login: its link counts from 1 again; a goodbye
    if (f[16] !== 0x3d || f.length < 23) return;
    const seq = (f[19] << 8) | f[20];
    if (seq >= 0xfffc) return;
    let l = kept.get(port); if (!l) kept.set(port, l = []);
    if (!l.some(x => x.seq === seq)) l.push({ seq, f });
    if (l.length > KEEP) l.shift();
  }
  function confirmed(b: Uint8Array) {
    if (b[0] !== 1 || b[16] !== 0x3d || b.length < 22) return;
    const port = (b[14] << 8) | b[15], ack = (b[17] << 8) | b[18], l = kept.get(port);
    if (l && l.length && ack < 0xfffc) kept.set(port, l.filter(x => !after(ack, x.seq)));
  }
  /** the connection is of no use any more (or never came up): the next one now */
  function giveUp(why: string) {
    const s = ws; if (!s) return;
    log(`[lan] ${why}: connecting again`);
    if (logins.size && !toldAt) lost();
    ws = null; set(H.pageState, PAGE_OFFLINE); stats.state = 'offline';
    try { s.close(4000); } catch { /* it is closed */ }
    if (retry) { clearTimeout(retry); retry = null; }
  }
  function lost() { toldAt = performance.now(); tell('Connection lost, reconnecting...'); }
  function watch() {
    const now = performance.now(), slept = lastLook && now - lastLook > 2000; lastLook = now;
    if (slept) woke = now;
    // told only of a silence that was listened to: after a stop of the page or back in its tab the server has 2.5 s again (it said "lost" every time)
    if (logins.size && (talks || stats.state !== 'online') && now - Math.max(spoke, woke) > 2500 && (!toldAt || now - toldAt > 8000)) lost();
    // the page itself stood still (a phone in the pocket): what waits in the socket comes first, then the question whether it lives
    if (slept) { heard = Math.max(heard, now - silentMs + 1500); return; }
    if (ws && ws.readyState === WebSocket.CONNECTING && now - startedAt > OPEN_MS) { giveUp('no answer'); return; }
    if (ws && talks && now - heard > silentMs) { silentMs = Math.min(silentMs * 2, 16000); giveUp(`nothing heard for ${Math.round(now - heard)} ms`); }
  }
  // a network is there again, or the page is looked at again: no waiting for the timer
  const wake = () => { woke = performance.now(); if (ws && talks) heard = Math.min(heard, performance.now() - silentMs + 1500); if (retry && !ws) { clearTimeout(retry); retry = null; backoff = BACKOFF_MIN; } };
  if (typeof addEventListener === 'function') { addEventListener('online', wake); document.addEventListener('visibilitychange', () => { if (!document.hidden) wake(); }); }

  const ipText = (v: number) => `${v >>> 24}.${(v >>> 16) & 255}.${(v >>> 8) & 255}.${v & 255}`;
  function connect() {
    if (ws || retry) return;
    set(H.pageState, PAGE_CONNECTING);
    const at = server || `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/lan`;
    const url = `${at}${at.includes('?') ? '&' : '?'}p=${LAN_PROTO}&v=${typeof __BUILD__ === 'string' ? __BUILD__ : 'dev'}`;
    const s = ws = new WebSocket(url, ['nfs5', 's' + sid]);
    startedAt = performance.now(); talks = false;
    let opened = 0;
    s.binaryType = 'arraybuffer';
    s.onopen = () => { opened = performance.now(); };
    s.onmessage = e => { if (ws === s) receive(new Uint8Array(e.data as ArrayBuffer)); };
    s.onclose = () => {
      if (ws !== s) return;
      ws = null; set(H.pageState, PAGE_OFFLINE); stats.state = 'offline';
      // a connection that lived a while starts the backoff over; a refused one (429) or one dropped at once doubles it
      if (opened && performance.now() - opened >= STABLE_MS) backoff = BACKOFF_MIN;
      // the first try after a connection that lived is made at once; jitter: tabs behind one address spread out
      const wait = opened && backoff === BACKOFF_MIN ? 30 : Math.round(backoff * (0.75 + Math.random() * 0.5));
      log(`[lan] switch connection closed, again in ${wait} ms`);
      retry = setTimeout(() => { retry = null; if (get(H.want)) connect(); }, wait);
      backoff = Math.min(backoff * 2, logins.size ? BACKOFF_PLAYER : BACKOFF_MAX);     // who is in the lobby or a race has a place to lose
    };
  }
  function receive(b: Uint8Array) {
    if (b.length < 16) return;
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength), was = heard;
    heard = spoke = performance.now();
    if (toldAt && b[0] !== KIND_HELLO && stats.state === 'online') { toldAt = 0; tell('Connected again.'); }      // it was only slow
    if (b[0] === KIND_HELLO) {
      const same = b.length > 16 && b[16] === 1;
      if (logins.size && !same) tell('You were away too long, your place in the game is gone. Please go online again.');
      else if (toldAt) tell('Connected again.');
      toldAt = 0; if (!same) logins.clear();
      if (was && stats.vip) { stats.breaks++; if (!same) stats.lost++; log(`[lan] a break of ${Math.round(heard - was)} ms, ${same ? 'the place is kept' : 'the place is lost'}`); }
      set(H.vip, dv.getUint32(4)); set(H.netmask, dv.getUint32(8));
      set(H.generation, get(H.generation) + 1);
      set(H.pageState, PAGE_ONLINE);
      stats.state = 'online'; stats.vip = ipText(dv.getUint32(4));
      log(`[lan] online as ${stats.vip}`);
      if (same && ws) { let n = 0; for (const l of kept.values()) for (const x of l) { ws.send(x.f); n++; } for (const f of lines) { ws.send(f); n++; } if (n) log(`[lan] ${n} messages again`); }
      if (!same) kept.clear();
      lines = [];
      stats.up?.();
      return;
    }
    if (b[0] === KIND_MATCH) { stats.heard?.(new TextDecoder().decode(b.slice(16))); return; }
    if (b[0] === 1 && b.length === 17 && b[16] === 0x2a) { talks = true; logins.add((b[14] << 8) | b[15]); if (heard - was < 2000) silentMs = SILENT_MS; }
    confirmed(b);
    const n = b.length - 16;
    if (n > MAX_PAYLOAD) return;
    const head = get(H.rxHead), tail = get(H.rxTail);
    if (head - tail >= rxSlots) { set(H.rxFullDrop, get(H.rxFullDrop) + 1); return; }
    const s = ptr + rxOff + (head % rxSlots) * SLOT_BYTES;
    const m = new DataView(memory.buffer, s, SLOT_HDR);
    m.setUint32(0, n, true); m.setUint32(4, b[0], true);
    m.setUint32(8, dv.getUint32(4), true); m.setUint32(12, dv.getUint32(8), true);
    m.setUint16(16, dv.getUint16(12), true); m.setUint16(18, dv.getUint16(14), true);
    m.setFloat64(24, performance.timeOrigin + performance.now(), true);
    new Uint8Array(memory.buffer, s + SLOT_HDR, n).set(b.subarray(16));
    set(H.rxHead, head + 1);
    Atomics.add(i32, w(H.rxBell), 1);
    Atomics.notify(i32, w(H.rxBell));
    stats.received++;
  }
  function flush() {
    let tail = get(H.txTail);
    const head = get(H.txHead);
    for (; tail !== head; tail = (tail + 1) >>> 0) {
      const s = ptr + txOff + (tail % txSlots) * SLOT_BYTES;
      const m = new DataView(memory.buffer, s, SLOT_HDR);
      const n = Math.min(m.getUint32(0, true), MAX_PAYLOAD);
      const f = new Uint8Array(16 + n), fv = new DataView(f.buffer);
      f[0] = m.getUint32(4, true);
      fv.setUint32(4, get(H.vip)); fv.setUint32(8, m.getUint32(12, true));
      fv.setUint16(12, m.getUint16(16, true)); fv.setUint16(14, m.getUint16(18, true));
      f.set(new Uint8Array(memory.buffer, s + SLOT_HDR, n), 16);
      keep(f, m.getUint16(16, true));
      if (!ws || ws.readyState !== WebSocket.OPEN || stats.state !== 'online') { set(H.txOfflineDrop, get(H.txOfflineDrop) + 1); continue; }
      ws.send(f);
      stats.sent++;
    }
    set(H.txTail, tail);
  }
  stats.say = text => {
    if (!ws || ws.readyState !== WebSocket.OPEN || stats.state !== 'online') return false;
    const t = new TextEncoder().encode(text), f = new Uint8Array(16 + t.length);
    f[0] = KIND_MATCH; new DataView(f.buffer).setUint32(4, get(H.vip)); f.set(t, 16);
    ws.send(f);
    return true;
  };
  // wait for C's tx_bell; also look every 20 ms (an Atomics.waitAsync wake can be late on some browsers)
  async function pump() {
    for (;;) {
      if (!ws && !retry && get(H.want)) connect();
      flush();
      watch();
      const bell = Atomics.load(i32, w(H.txBell));
      const r = Atomics.waitAsync(i32, w(H.txBell), bell, 20);
      if (r.async) await r.value;
    }
  }
  void pump();
  return stats;
}
