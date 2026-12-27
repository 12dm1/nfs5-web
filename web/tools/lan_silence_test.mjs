// nfs5-web CONN: when web/src/net/lan.ts says "Connection lost" and when not. Seen live 2026-12-27: a player read it all the time on a good line,
// at every return to the tab and after every stop of the page (loading a race). lan.ts in Node against a fake server that speaks once a second.
// Usage: node web/tools/lan_silence_test.mjs   (about 30 s; exit code 1 on a failure)
import { attachLan } from '../src/net/lan.ts';

const on = {}; globalThis.addEventListener = (n, f) => { on[n] = f; };
globalThis.document = { hidden: false, addEventListener: (n, f) => { on[n] = f; } };
globalThis.location = { protocol: 'https:', host: 'test' };
let mute = false, dead = false, opened = 0, cur = null;
const frame = (kind, payload = []) => { const b = new Uint8Array(16 + payload.length); b[0] = kind; new DataView(b.buffer).setUint32(4, 0x0A4D0101); new DataView(b.buffer).setUint16(14, 49152); b.set(payload, 16); return b.buffer; };
globalThis.WebSocket = class { static CONNECTING = 0; static OPEN = 1;
  constructor() { this.readyState = 0; cur = this; setTimeout(() => { if (this.readyState || dead) return; this.readyState = 1; opened++; this.onopen?.({}); this.onmessage?.({ data: frame(0x40, [1]) }); }, 60); }
  send() {} close() { this.readyState = 3; } };
let ticks = 0; setInterval(() => { ticks++; if (cur?.readyState === 1 && !mute) cur.onmessage?.({ data: frame(1, [0x2a]) }); }, 1000);

const memory = new WebAssembly.Memory({ initial: 1, maximum: 1, shared: true }), u32 = new Uint32Array(memory.buffer), ptr = 1024;
u32[(ptr + 16) >> 2] = 4; u32[(ptr + 20) >> 2] = 4; u32[(ptr + 24) >> 2] = 128; u32[(ptr + 28) >> 2] = 128 + 4 * 1536; u32[(ptr + 56) >> 2] = 1;
const told = []; attachLan(memory, ptr, () => {}, null, s => told.push(s));
setInterval(() => { u32[(ptr + 80 + 8) >> 2] = 0; Atomics.store(u32, (ptr + 48) >> 2, Atomics.load(u32, (ptr + 84) >> 2)); }, 50);       // the game reads
const sleep = ms => new Promise(r => setTimeout(r, ms)), stall = ms => { for (const t = performance.now(); performance.now() - t < ms;); };
let failed = 0; const check = (what, ok, info = '') => { console.log(`${ok ? 'PASS' : 'FAIL'} ${what} (${info || JSON.stringify(told)})`); if (!ok) failed++; told.length = 0; };

await sleep(2300);
for (let i = 0; i < 6; i++) { document.hidden = true; on.visibilitychange(); await sleep(350); document.hidden = false; on.visibilitychange(); await sleep(420); }
check('back in the tab six times on a good line: not a word', !told.length);
for (const ms of [2600, 1900, 3500, 2100]) { stall(ms); await sleep(1300); }
check('the page stands still while it loads: not a word', !told.length);
for (const t = ticks; ticks === t; await sleep(5));             // right after a word of the server's: it misses two, the third comes after 3 s
let n = opened; mute = true; await sleep(2500); mute = false; await sleep(1200);
check('3 s of silence: told, and told when it is over, the same connection', told.join('|') === 'Connection lost, reconnecting...|Connected again.' && opened === n);
n = opened; mute = true; await sleep(5600); mute = false; await sleep(3200);         // two words of the server in a row: patience back to 4 s
check('a dead line: told, a new connection, told', told.join('|') === 'Connection lost, reconnecting...|Connected again.' && opened === n + 1, `${JSON.stringify(told)}, ${opened - n} new`);
n = opened; cur.readyState = 1; const old = cur; old.onmessage = null; await sleep(200); stall(2300); await sleep(3500);
check('the line died while the page stood still: told once, a new connection', told.filter(t => /lost/.test(t)).length === 1 && told.at(-1) === 'Connected again.' && opened === n + 1, `${JSON.stringify(told)}, ${opened - n} new`);
console.log(failed ? `${failed} FAILED` : 'ALL PASS'); process.exit(failed ? 1 : 0);
