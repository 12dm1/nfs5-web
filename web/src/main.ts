// nfs5-web WEB3: the page. Starts the game process (host/process.ts) and attaches WebGPU, input and sound to it.
// URL parameters for the tests: log=1 (the game's log to the server's stdout, POST /test-log), env=K=V,K=V, save=<OPFS
// folder>, seed=<file>,<file>, shots=<frame>,<frame> (POST /test-shot/<frame>: raw RGBA of the frame), tag=<name>,
// lan=<wss://...>, nocloud=1, online=1|0 (the online overlay, online.ts). They are taken only from a development server (it answers /test-dev.json): on the public
// site a link must not change a player's game or saves (CLOUD1 review, after nfsu2-web's audit PAGE-1).
// CLOUD1: a signed-in player's saves are brought from the cloud before the game starts and sent after every save
// (cloud/sync.ts).
import { startProcess } from './host/process';
import { openSaves, type NoStorage } from './host/storage';
import { HostKind } from './host/abi';
import { MANIFEST_URL, DATA_BASE } from './host/datacache';
import { attachRenderer, raceMode } from './gpu/renderer';
import { attachInput, controls } from './input';
import { renewControls } from './controls-window';
import { ControlsSync } from './cloud/controls-sync';
import { attachLan } from './net/lan';
import { attachTouch } from './touch';
import { attachSoftKeyboard } from './softkb';
import { attachTouchBar } from './touchbar';
import { startCloud, type CloudSync } from './cloud/sync';
import { gfx, gfxChosen, gfxEnv, setGfxForTest } from './quality';
import { modsEnv } from './mods';
import { saveMark } from './savemark';
import { fullScreenHint } from './fullhint';
import { RACE, watchRace, type RaceReport } from './gpu/perf';
import { newVersion, raceState } from './update';
import { checkBrowser, hintOf, osName, showHint } from './cannot';
import { startOverlay } from './online';
import { crashText, errorParts, gameSaid, guardTo, lastSaid, startTrace } from './errtrace';
import { gameState } from './gamestate';
declare const __BUILD__: string;

const devInfo = await fetch('/test-dev.json', { cache: 'no-store' }).then(r => r.ok ? r.json() : null).catch(() => null) as { dev?: boolean; perf?: boolean; errors?: boolean; tune?: boolean } | null;
const dev = devInfo?.dev === true;
const q = dev ? new URLSearchParams(location.search) : new URLSearchParams();
setGfxForTest(q.get('gfx'));

// ERR1: automatic error reports to the server (no player action). At most 5 per page load; each carries the error,
// the GPU adapter, the system, the graphics profile, how far the game got (frames drawn, seconds), where it was (menu, loading, race and
// its track) and how many textures it loaded just before. No player name or account.
const _err = { n: 0, adapter: '', memory: null as WebAssembly.Memory | null, frames: () => 0, where: (): { stage: string; track?: string; up?: string } => ({ stage: 'load' }) };
function reportError(kind: string, msg: string, hint = '', more = '') {
  if (!devInfo?.errors || _err.n >= (kind === 'crash' ? 7 : 5)) return;      // (a crash is told after five others too)
  _err.n++;
  const body = JSON.stringify({ v: 1, kind, hint, msg: String(msg).slice(0, 400), ...(more ? { more: more.slice(0, 300) } : {}), ...(kind === 'crash' || kind === 'guard' ? { state: gameState(_err.memory) } : {}), adapter: _err.adapter, os: osName(), gfx: gfx(), size: `${screen.width}x${screen.height}`, frames: _err.frames(), secs: Math.round(performance.now() / 1000), ..._err.where() });
  void fetch('/error', { method: 'POST', body, keepalive: true }).catch(() => {});
}
/** an error in words: the stack of Firefox and Safari is without the message, and empty for some errors */
const errText = (e: unknown): string => {
  if (!(e instanceof Error)) return String(e);
  const head = `${e.name}: ${e.message}`;
  // (indented as in Chrome: the server's log takes the line ends out)
  return !e.stack ? head : e.message && e.stack.includes(e.message) ? e.stack : `${head}\n${e.stack.trim()}`.replace(/\n/g, '\n    ');
};
startTrace(errText);
// ERR6: a crash the module prevented: told twice a visit at most (it may come back at every scratch)
{ let n = 0; guardTo(l => { if (n++ < 2) reportError('guard', l, '', lastSaid()); }); }
let brokeOnce = false;
window.addEventListener('error', e => {
  const p = errorParts(e, errText);
  reportError('exception', p.msg, '', p.more);
  // ERR2: the error alone does not say whether it hurts: 5 s after the first one, does the game still draw?
  if (brokeOnce) return;
  brokeOnce = true; const f = _err.frames();
  setTimeout(() => reportError('after', `${_err.frames() - f} frames in the 5 s after the first exception${document.hidden ? ', page hidden' : ''}`), 5000);
});
window.addEventListener('unhandledrejection', e => reportError('rejection', errText(e.reason)));
// NOW1: the PLAY page's "playing now": an open game page says it is here once a minute (a random id per tab, nothing else)
{
  let kept: string | null = null; try { kept = sessionStorage.getItem('here'); } catch { /* storage off */ }
  const id = kept || Array.from(crypto.getRandomValues(new Uint8Array(12)), b => (b % 36).toString(36)).join('');
  try { sessionStorage.setItem('here', id); } catch { /* storage off: a new id at every load */ }
  // only while the tab is shown: a game left in a background tab is not someone playing
  const here = () => { if (!document.hidden) void fetch('/here', { method: 'POST', body: id, keepalive: true }).then(r => r.status === 200 ? r.json() : null)
    .then((j: { v?: string } | null) => { if (j?.v && j.v !== __BUILD__) newVersion(); }).catch(() => {}); };
  here(); setInterval(here, 60e3);
  document.addEventListener('visibilitychange', here);
}
const statusEl = document.getElementById('status')!;
const canvas = document.getElementById('game') as HTMLCanvasElement;
const setStatus = (s: string) => { statusEl.textContent = s; };
const toastEl = document.getElementById('toast')!;
let toastTimer: ReturnType<typeof setTimeout> | undefined;
/** a line for the player over the game, for 9 s */
const toast = (s: string, ms = 9000) => {
  toastEl.textContent = s; toastEl.classList.add('on');
  clearTimeout(toastTimer); toastTimer = setTimeout(() => toastEl.classList.remove('on'), ms);
};
const touchBar = attachTouchBar(canvas, toast);
const mark = saveMark(canvas);
fullScreenHint();

let pendingLog: string[] = [];
const toServer = q.get('log') === '1';
if (toServer) setInterval(() => {
  if (!pendingLog.length) return;
  const body = pendingLog.join('\n') + '\n'; pendingLog = [];
  void fetch('/test-log', { method: 'POST', body });
}, 500);
// tag=<name>: every line starts with [name] (several games on one test server: web/tools/online_test.mjs)
const tag = q.get('tag') ? `[${q.get('tag')}] ` : '';
const NL = String.fromCharCode(10);
const log = (s: string) => {
  if (!toServer) { console.log(s); return; }
  pendingLog.push(tag ? s.split(NL).filter(l => l.length).map(l => tag + l).join(NL) : s);
};

function attachAudio(memory: WebAssembly.Memory, ptr: number, stat: boolean) {
  // latencyHint 0: the smallest output buffer the device allows ('interactive' may pick a larger one)
  const ac = new AudioContext({ sampleRate: 48000, latencyHint: 0 });
  void ac.audioWorklet.addModule('/audio/worklet.js').then(() => {
    const node = new AudioWorkletNode(ac, 'nfs5-ring', { numberOfInputs: 0, outputChannelCount: [2] });
    node.port.postMessage({ sab: memory.buffer, ptr, stat });
    // the worklet reads play cursors on the game's clock (each worker's time origin + now, game-worker.ts): the
    // context time of now, sent again every second
    const clock = () => node.port.postMessage({ hostUs: (performance.timeOrigin + performance.now()) * 1000, ctx: ac.currentTime });
    clock(); setInterval(clock, 1000);
    node.port.onmessage = (e: MessageEvent<{ stat?: string }>) => {
      if (e.data.stat) log(`[audiostat] worklet: ${e.data.stat}; output: base ${(ac.baseLatency * 1000).toFixed(1)} ms, device ${((ac.outputLatency ?? 0) * 1000).toFixed(1)} ms, ${ac.state}`);
    };
    node.connect(ac.destination);
  });
  // browsers start sound on the first click, key or touch
  const resume = () => { if (ac.state !== 'running') void ac.resume(); };
  for (const ev of ['mousedown', 'keydown', 'pointerdown', 'touchend']) window.addEventListener(ev, resume);
}

/** the display's rate: the median of its last frames */
function displayHz(): () => number {
  const d: number[] = []; let last = 0;
  const f = (t: number) => { if (last && t > last) { d.push(t - last); if (d.length > 121) d.shift(); } last = t; requestAnimationFrame(f); };
  requestAnimationFrame(f);
  return () => d.length ? 1000 / [...d].sort((a, b) => a - b)[d.length >> 1] : 0;
}
async function main() {
  await checkBrowser();
  const info = await (await fetch('/nfs5.json', { cache: 'no-cache' })).json();
  setStatus('Loading the game module...');
  const module = await WebAssembly.compileStreaming(fetch('/nfs5.wasm', { cache: 'no-cache' }));
  const mods = modsEnv();                       // MODS1: what the player turned off on the PLAY page
  const env: Record<string, string> = { NFS5_SAVEDIR: '/save', ...gfxEnv(), ...mods };
  log(`[gfx] profile ${gfx()}${Object.keys(mods).length ? ', off: ' + Object.keys(mods).join(' ') : ''}`);
  // the race's mode comes from the window when a race starts (renderer.ts raceMode); the canvas starts with it
  [canvas.width, canvas.height] = raceMode();
  for (const kv of (q.get('env') ?? '').split(',')) { const i = kv.indexOf('='); if (i > 0) env[kv.slice(0, i)] = kv.slice(i + 1); }
  // tests: seed=<name>,<name> puts save files of the native test folder into this browser's save folder
  for (const name of (q.get('seed') ?? '').split(',').filter(Boolean)) {
    const dir = await (await (await navigator.storage.getDirectory()).getDirectoryHandle(q.get('save') ?? 'save', { create: true })).getDirectoryHandle('SaveData', { create: true });
    const w = await (await dir.getFileHandle(name, { create: true })).createWritable();
    await w.write(await (await fetch('/test-seed/' + name)).arrayBuffer());
    await w.close();
  }
  const saveDir = q.get('save') ?? 'save';
  // a private window of Firefox gives no storage: the game plays from memory, and says so (and no cloud: it would sync nothing)
  let noSaves: NoStorage | null = null, inMenu = false;
  const sayNoSaves = () => { if (noSaves && inMenu) toast(noSaves === 'refused' ? 'Private window or blocked cookies: your progress will not be saved.'
    : `The browser\'s storage ${noSaves === 'late' ? 'does not answer' : 'does not work'}: your progress will not be saved. Close the other tabs of the game and reload the page.`, 25000); };
  setStatus('Opening the saves...');
  const saves = await openSaves(saveDir, s => log(s));
  if ('why' in saves) { noSaves = saves.why; log(`[save] the browser's storage: ${saves.why}, ${saves.error}: playing without saving`); }
  let cloud: CloudSync | null = null;
  if (q.get('nocloud') !== '1' && !noSaves) {
    setStatus('Cloud saves...');
    cloud = await startCloud({ saveDir, note: s => log(s), tell: s => { log('[cloud] ' + s); toast(s); } });
    if (cloud) addEventListener('pagehide', () => void cloud!.flush());
    // CTRL1: the player's keys and buttons are the account's too. The game does not wait for them
    const keys = new ControlsSync(() => controls.driver.kept, k => { controls.use(k); renewControls(); }, s => log(s));
    void keys.start(); addEventListener('pagehide', () => keys.flush());
  }
  setStatus('Starting the game...');
  const p = await startProcess({
    module,
    cfg: { args: ['nfs5', '/data/PORSCHE.EXE'], env, dataBase: DATA_BASE, manifestUrl: MANIFEST_URL, saveDir, ...(noSaves ? { saves: 'memory' as const } : {}) },
    initialPages: info.pages,
    onLog: (s, _fd, tid) => { gameSaid(s); log(`[${tid}] ${s}`); },
    onTrap: (tid, msg, stack) => reportError('crash', crashText(tid, msg, stack), '', lastSaid()),
    onNote: s => log(s),
    onNoSaves: why => { noSaves = why; sayNoSaves(); },
    // the game wrote or removed a save: to the cloud a few seconds later (paths are the save folder's, any case)
    onSaved: path => { mark(path, true); if (/^savedata\//i.test(path)) cloud?.changed(); },
    onLost: path => { log(`[save] not kept: ${path}`); mark(path, false); },
    onRemoved: path => { if (/^savedata\//i.test(path)) cloud?.changed(); },
    onExit: code => {
      log(`[exit] ${code}`);
      if (code !== 0 && code !== 134) reportError('crash', `the game ended with ${code}`, '', lastSaid());
      void cloud?.flush();
      // a page cannot close its own tab. (A thread that broke may be followed by another one's end: the stage is gone by then)
      document.getElementById('stage')?.remove();
      statusEl.className = 'ended';
      statusEl.innerHTML = code === 0 ? 'The game has ended. <a href="">Play again</a>' : `The game stopped with an error (${code}). <a href="">Start again</a>`;
    },
  });
  _err.memory = p.memory;
  const g = globalThis as unknown as Record<string, unknown>;
  g.game = p;
  void p.registered(HostKind.Input).then(r => { attachInput(p.memory, r.ptr, canvas); attachTouch(); touchBar.give(attachSoftKeyboard(p.memory, canvas, touchBar.changed)); });
  void p.registered(HostKind.Audio).then(r => attachAudio(p.memory, r.ptr, !!env.AUDIOSTAT && env.AUDIOSTAT !== '0'));
  // the game's Winsock (runtime/web/winsock_web.c) registers its mailbox at WSAStartup
  const lan = p.registered(HostKind.Lan).then(r => { const l = attachLan(p.memory, r.ptr, log, q.get('lan'), s => { log('[lan] ' + s); toast(s); }); g.lan = l; return l; });
  // ON3: the online overlay. Not in the tests that walk through the menus by themselves (its first question would stop them): online=1 there
  if (q.has('online') ? q.get('online') === '1' : !q.has('env') && !q.has('seed'))
    void Promise.all([p.registered(HostKind.Online), lan]).then(([r, l]) => { g.overlay = startOverlay({ memory: p.memory, ptr: r.ptr, lan: l, canvas, toast, log, bar: touchBar.online }); });
  const shots = (q.get('shots') ?? '').split(',').filter(Boolean).map(Number);
  const r = await p.registered(HostKind.Gpu);
  const stats = await attachRenderer(p.memory, r.ptr, canvas, log, shots, Number(q.get('gpuload')) || 0, env.HEADLIGHTS !== '0');   // the lamps' glare goes with the new headlights (mods.ts)
  g.stats = stats;
  _err.adapter = stats.adapter; _err.frames = () => stats.frames; _err.where = stats.where;
  stats.onDeviceLost = msg => { reportError('gpu-lost', msg, 'lost'); showHint('lost', msg, stats.adapter); };      // the picture stands still from here on
  raceState(() => !!(stats.game.flags() & RACE));
  setStatus(''); inMenu = true; sayNoSaves();
  // TOD2: the night tool, only from a server started with --tune; a file of its own that the site does not get (deploy/push-web.sh)
  if (devInfo?.tune) void (import(new URL('./nighttool.js', import.meta.url).href) as Promise<typeof import('./nighttool')>).then(m => m.startNightTool({ canvas, memory: p.memory, ring: r.ptr, toast,
    shot: () => new Promise((res, rej) => { const t = setTimeout(() => { stats.grab = null; rej(new Error('no frame')); }, 3000); stats.grab = (px, w, h) => { clearTimeout(t); res({ px, w, h }); }; }) }))
    .catch(e => log('[night tool] ' + (e instanceof Error ? e.message : String(e))));
  setInterval(() => {
    for (const [frame, px] of stats.shots) { stats.shots.delete(frame); void fetch('/test-shot/' + frame, { method: 'POST', body: px }); log(`[shot] frame ${frame}`); }
  }, 200);
  // FPS1: the picture's size by the GPU's time, and one line about the machine after every race (gpu/perf.ts). The line goes to the
  // server only when that asks for it (web/server.mjs --perf-log); it names no player
  watchRace({ src: stats, game: stats.game, setScale: stats.setScale, log, hz: displayHz(),
    // the player's own choice of the high profile stands above the measure
    auto: gfxChosen() !== 'high' && q.get('autoscale') !== '0',
    device: { adapter: stats.adapter, cores: navigator.hardwareConcurrency, mem: (navigator as { deviceMemory?: number }).deviceMemory ?? null, os: osName(), gfx: gfx() },
    report: (r: RaceReport) => { if (devInfo?.perf) void fetch('/perf', { method: 'POST', body: JSON.stringify(r), keepalive: true }).catch(() => {}); } });
  const gpuTime = stats.timer?.reader();
  if (toServer) { let last = 0; setInterval(() => {
    log(`[fps] ${(stats.frames - last) / 5} frames/s, frame ${stats.frames}, last segment ${stats.lastDraws} draws ${stats.lastVerts} verts, ${stats.textures} textures`);
    if (stats.frames > last) log(`[perf page] js per frame ${(stats.jsSum / (stats.frames - last)).toFixed(2)} ms (max ${stats.jsMax.toFixed(1)}), longest submit ${stats.submitMax.toFixed(1)} ms, longest gap between presents ${stats.gapMax.toFixed(1)} ms, gaps over 25 ms ${stats.slow}`);
    const gpu = gpuTime?.(), f = Math.max(1, stats.frames - last);
    log(`[perf gpu] ${stats.W}x${stats.H}: ${gpu ? `${gpu.all.toFixed(2)} ms a frame (scene ${gpu.scene.toFixed(2)}, cube ${gpu.cube.toFixed(2)}, bloom ${gpu.bloom.toFixed(2)}, present ${gpu.present.toFixed(2)})` : 'no clock'}, submit to done ${(stats.doneSum / f).toFixed(1)} ms, display frames ${(stats.rafs / 5).toFixed(0)}/s, ${stats.blocked} of them held back by the GPU`);
    stats.rafs = 0; stats.blocked = 0; stats.doneSum = 0;
    stats.jsSum = 0; stats.jsMax = 0; stats.gapMax = 0; stats.slow = 0; stats.submitMax = 0;
    last = stats.frames;
  }, 5000); }
}
main().catch(e => { const m = errText(e), h = hintOf(e, m); log(`[page error] (${h}) ${m}`); reportError('page-error', m, h); showHint(h, m); });
