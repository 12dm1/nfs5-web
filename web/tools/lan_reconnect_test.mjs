// nfs5-web LAN-RECON: web/src/net/lan.ts must never hold more than one WebSocket to /lan, and must back off when
// the switch refuses it. Seen live 2026-12-10/14 (a Chromebook behind a school network): a few failed attempts left
// timers behind, each later opened another socket over the open one; the orphans (the browser answers the server's
// pings for them) filled the address's 16-socket cap and every further attempt got 429, about one a second.
//
// This runs lan.ts in Node against a fake WebSocket and a fake network:
//   blocked phase: every attempt fails before it reaches the server (as a filter or a dead route does),
//   open phase:    attempts reach the server; handshakes are one at a time (as Chrome's per-host throttle),
//                  the server refuses (429) past 16 sockets from the address.
// Usage: node web/tools/lan_reconnect_test.mjs   (about 40 s; exit code 1 on a failure)
import { attachLan } from '../src/net/lan.ts';

const PER_IP = 16, HANDSHAKE_MS = 180, FAIL_MS = 30;
let phase = 'blocked';
const net = { attempts: 0, refused: 0, open: 0, maxOpen: 0, pending: Promise.resolve() };
const sockets = [];

class FakeWebSocket {
  static CONNECTING = 0; static OPEN = 1; static CLOSING = 2; static CLOSED = 3;
  constructor(url) {
    this.url = url; this.readyState = 0; this.binaryType = 'blob';
    this.onopen = this.onclose = this.onmessage = this.onerror = null;
    this.serverSide = false;
    net.attempts++; sockets.push(this);
    if (phase === 'blocked') { setTimeout(() => this._fail(), FAIL_MS); return; }
    // one handshake at a time
    net.pending = net.pending.then(() => new Promise(done => setTimeout(() => {
      if (this.readyState !== 0) { done(); return; }          // closed by the page while waiting
      if (net.open >= PER_IP) { net.refused++; this._fail(); done(); return; }
      this.serverSide = true; net.open++; net.maxOpen = Math.max(net.maxOpen, net.open);
      this.readyState = 1;
      this.onopen && this.onopen({});
      const hello = new Uint8Array(16); hello[0] = 0x40;
      new DataView(hello.buffer).setUint32(4, 0x0A4D0100 + net.attempts); new DataView(hello.buffer).setUint32(8, 0xFFFF0000);
      this.onmessage && this.onmessage({ data: hello.buffer });
      done();
    }, HANDSHAKE_MS)));
  }
  _fail() { if (this.readyState === 3) return; this.readyState = 3; this.onerror && this.onerror({}); this.onclose && this.onclose({ code: 1006 }); }
  send() {}
  close() {
    if (this.readyState === 3) return;
    const was = this.readyState; this.readyState = 3;
    if (this.serverSide) { this.serverSide = false; net.open--; }
    if (was !== 3) setTimeout(() => this.onclose && this.onclose({ code: 1000 }), 0);
  }
}
globalThis.WebSocket = FakeWebSocket;
globalThis.location = { protocol: 'https:', host: 'test' };

// the mailbox: header + 4 TX + 4 RX slots of 1536 bytes, "want" set (the game called WSAStartup)
const memory = new WebAssembly.Memory({ initial: 1, maximum: 1, shared: true });
const u32 = new Uint32Array(memory.buffer);
const ptr = 1024;
u32[(ptr + 16) >> 2] = 4; u32[(ptr + 20) >> 2] = 4; u32[(ptr + 24) >> 2] = 128; u32[(ptr + 28) >> 2] = 128 + 4 * 1536;
u32[(ptr + 56) >> 2] = 1;
const lines = [];
attachLan(memory, ptr, s => lines.push(s));

const sleep = ms => new Promise(r => setTimeout(r, ms));
let failed = 0;
const check = (what, ok, info) => { console.log(`${ok ? 'PASS' : 'FAIL'} ${what}${info ? ` (${info})` : ''}`); if (!ok) failed++; };

await sleep(8000);                                    // 8 s of a network that refuses every attempt
const blockedAttempts = net.attempts;
check('blocked network: at most ~1 attempt per backoff step, not one every 20 ms', blockedAttempts <= 8, `${blockedAttempts} attempts in 8 s`);
phase = 'open';
await sleep(25000);                                   // network back: every pending retry gets its chance
const live = sockets.filter(s => s.readyState === 1).length;
check('one socket open at the server after recovery', net.open === 1, `server holds ${net.open}, max ${net.maxOpen}`);
check('never more than one at the server', net.maxOpen === 1, `max ${net.maxOpen}`);
check('the page holds one open socket', live === 1, `${live}`);
check('no 429 refusals', net.refused === 0, `${net.refused}`);

// the switch drops us: one reconnect, after the backoff
const before = net.attempts;
sockets.find(s => s.readyState === 1).close();
await sleep(3000);
check('after a drop: reconnected with one new attempt', net.attempts - before === 1 && net.open === 1, `${net.attempts - before} attempts, ${net.open} open`);

// refused at the cap (other tabs behind the same address hold all 16): attempts slow down to the backoff's ceiling
for (const s of sockets) if (s.readyState === 1) s.close();
net.open = PER_IP;                                    // 16 other tabs
const a0 = net.attempts;
await sleep(5000);
const after = net.attempts - a0;
check('at the cap: few attempts while refused', after <= 5, `${after} attempts in 5 s`);
console.log(failed ? `${failed} FAILED` : 'ALL PASS');
process.exit(failed ? 1 : 0);
