// ON3 (user 2026-12-27): the online overlay: how many play, "Join when possible", and the questions that bring two players into one
// race (docs/tasks/ON3-online-overlay.md). Who is asked is the server's (web/online/match.mjs, over the /lan socket). An offer in the
// menus is a message in the overlay (user 2026-12-27, instead of a window): "Online game available", Join; with "Join when possible" on a
// countdown and Cancel. Only the first question is a window of the game's own (runtime/pu_online.c, lines through a block of shared
// memory). This module has the overlay in the corner, the quiet line of a race, the two letters of a private lobby, and what the player
// chose, kept on this device:
//   localStorage 'nfs5.online' = { yes, join, races, min, id, note }      no "yes" in it: he was not asked yet
// With a mouse the overlay can be made as small as the phone's button (user 2026-12-27): a person and one number, a message beside it.
// On a touch screen (touch.ts touchScreen) nothing lies on the small picture: the overlay opens from a button of touchbar.ts, the
// first question is a large window of the page, an offer is a line at the top, in the menus as in a race (off the driving controls).
import { controls, grab, padState } from './input';
import { touchScreen } from './touch';
import { onTap, PERSON } from './touchbar';
import type { LanStats } from './net/lan';
import { readOnline, saveOnline } from './mods';

const COUNTDOWN = 6, AWAY_MS = 7000, ASK_MS = 10 * 60e3, LINE_MS = 10000, FOUND_MS = 100000, LIMIT_MS = 10 * 60e3, SILENT_AFTER = 2;
const PAD_BACK = 8, PAD_DOWN = 13;
const FIRST = 'This game has an online mode, but it is not always easy to find somebody to race. Shall we tell you when other players want to race?';
const BYE = 'OK, we will not ask again. You can turn the online overlay on again in Mods, on the start page.';

const CSS = `
.ov-pl { position: fixed; z-index: 9; box-sizing: border-box; color: #17191a; font: 600 var(--f, 14px)/1.25 system-ui, sans-serif; background: linear-gradient(#e9e3c8, #cfcdb8);
  border: 2px solid #97a6a8; outline: 1px solid #0b0d0e; box-shadow: 0 3px 10px #000a; cursor: default; user-select: none; -webkit-user-select: none; touch-action: manipulation; }
.ov-pl[hidden], .ov-pl [hidden], .ov-line[hidden] { display: none !important; }
.ov-pl button, .ov-line button { font: inherit; color: #fff; border: 1px solid #1a0201; background: linear-gradient(#d0231a, #8d0c06); padding: .35em .7em; cursor: pointer; }
@media (hover: hover) { .ov-pl button:hover, .ov-line button:hover { background: linear-gradient(#ffc93a, #eda30b); color: #17140a; } }
.ov-pl button.q, .ov-line button.q { background: linear-gradient(#8d999b, #59686b); }
#overlay { display: flex; padding: .2em .5em .25em; }
#overlay .s { flex: 1 0 auto; min-width: 16em; }
#overlay .t { display: flex; align-items: center; gap: .7em; }
#overlay .c { flex: 1; display: flex; justify-content: space-between; gap: .6em; white-space: nowrap; }
#overlay .less { flex: none; width: 1.7em; min-width: 22px; height: 1.35em; min-height: 18px; margin: 0; padding: 0; display: flex; align-items: center; justify-content: center; }
#overlay .less::before { content: ''; width: .75em; height: 2px; background: currentColor; }
#overlay .mini { display: none; flex: none; align-items: center; gap: .3em; width: auto; height: 2.1em; min-height: 26px; margin: 0; padding: 0 .6em 0 .45em; border: 1px solid #ffffff66; border-radius: 5px;
  background: #101114cc; color: #fff; font-weight: 700; font-size: 1.05em; }
#overlay .mini svg { width: 1.45em; height: 1.45em; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; pointer-events: none; }
#overlay .mini.gold { background: linear-gradient(#ffc93a, #eda30b); border-color: #1a0201; color: #17140a; }
@media (hover: hover) { #overlay .mini:hover { border-color: #fff; box-shadow: 0 0 0 1px #fff; } }
#overlay.min { align-items: flex-start; gap: .35em; padding: 0; border: 0; outline: 0; background: none; box-shadow: none; }
#overlay.min .s { display: none; }
#overlay.min .mini { display: flex; }
#overlay.min .o { margin: 0; padding: .35em .6em .45em; border: 1px solid #0b0d0e; }
#overlay .c b { color: #8d0c06; font-weight: 800; font-size: 1.12em; }
#overlay button { display: block; width: 100%; margin-top: .35em; }
#overlay .join { text-align: left; }
#overlay .join i { display: inline-block; box-sizing: border-box; width: 1.15em; height: 1.15em; margin-right: .5em; border: 1px solid currentColor; font: 800 1em/1.05em system-ui, sans-serif; text-align: center; vertical-align: -.15em; }
#overlay .join[aria-checked=true] { background: linear-gradient(#ffc93a, #eda30b); color: #17140a; }
#overlay .o { display: flex; flex-wrap: wrap; align-content: center; gap: .4em; box-sizing: border-box; width: 23em; margin: -.2em .5em -.25em -.5em; padding: .3em .6em; background: linear-gradient(#ffc93a, #eda30b); border-right: 1px solid #0b0d0e; animation: ov-new .5s ease-in-out 3; }       /* beside the numbers: below them are the menus' buttons */
#overlay .o span { flex: 0 0 100%; }
#overlay .o button { flex: 1 1 0; width: auto; margin: 0; }
#overlay .o button.q { flex: 0 1 auto; }
@keyframes ov-new { 50% { filter: brightness(1.35); } }
@media (prefers-reduced-motion: reduce) { #overlay .o { animation: none; } }
#overlay .m { margin-top: .5em; padding-top: .4em; border-top: 1px solid #97a6a8; }
.ov-line { position: fixed; z-index: 9; left: 50%; bottom: 18%; transform: translateX(-50%); display: flex; flex-wrap: wrap; align-items: center; justify-content: center; gap: .4em .6em;
  max-width: 60vw; padding: .35em .45em .35em .8em; color: #f4f5ee; background: #101214d9; font: 600 var(--f, 14px)/1.25 system-ui, sans-serif; cursor: default; user-select: none; -webkit-user-select: none; }
.ov-line kbd { font: 800 .9em system-ui, sans-serif; border: 1px solid currentColor; padding: 0 .35em; margin-right: .5em; }
#ov-back { position: fixed; inset: 0; z-index: 12; background: #0006; touch-action: none; }
#ov-back.clear { background: none; z-index: 8; }
.ov-pl button.down, .ov-line button.down { background: linear-gradient(#ffc93a, #eda30b); color: #17140a; }
#ov-ask { left: 50%; transform: translateX(-50%); z-index: 16; width: min(27em, calc(100vw - 24px)); padding: .9em .9em 1em; font-size: 16px; }
#ov-ask p { margin: 0 0 .8em; text-align: center; }
#ov-ask .b { display: flex; gap: .7em; }
#ov-ask .b button { flex: 1 1 0; min-height: 46px; padding: .3em .4em; }
.ov-touch .ov-pl button { min-height: 44px; }
.ov-touch #overlay { right: auto !important; left: 50%; transform: translateX(-50%); top: calc(44px + env(safe-area-inset-top)) !important; min-width: 17em; padding: .5em .6em .6em; }
.ov-touch #overlay button { margin-top: .5em; }
.ov-touch #overlay .less { display: none; }
.ov-touch .ov-line { z-index: 11; bottom: auto; top: calc(46px + env(safe-area-inset-top)); box-sizing: border-box; width: max-content; max-width: calc(100vw - 16px); padding: .4em .6em; }
.ov-touch .ov-line button { min-height: 42px; }
@media (max-aspect-ratio: 5/4) { .ov-touch .ov-line span { flex: 0 0 100%; text-align: center; } .ov-touch .ov-line { top: calc(54px + 8 * min(1vh, 1.15vw) + env(safe-area-inset-top)); } }      /* under the small buttons of touch.ts */
#ov-code { left: 50%; top: 46%; transform: translate(-50%, -50%); z-index: 13; width: min(24em, calc(100vw - 24px)); padding-bottom: .8em; text-align: center; }
#ov-code .h { background: linear-gradient(#ffc93a, #eda30b); border-bottom: 1px solid #000; padding: .3em .7em; font-weight: 800; text-align: left; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
#ov-code p { margin: .7em .9em .4em; min-height: 1.3em; }
#ov-code .two { display: flex; justify-content: center; gap: .3em; margin-bottom: .6em; }
#ov-code .two span { width: 1.6em; min-height: 1.5em; font-size: 1.9em; font-weight: 800; line-height: 1.5em; background: #f4f5ee; border: 1px solid #59686b; color: #8d0c06; }
#ov-code .g { display: grid; grid-template-columns: repeat(8, 1fr); gap: .25em; padding: 0 .8em .7em; }
#ov-code .g button { padding: .45em 0; min-width: 0; }
#ov-code .g button.on { background: linear-gradient(#ffc93a, #eda30b); color: #17140a; }`;

type Where = 'menu' | 'lobby' | 'room' | 'sub' | 'race' | 'net' | 'career' | 'other';
interface Offer { id: number; kind: 'found' | 'ask' | 'line'; who: string; n: number; room: boolean; left: number; at: number }
interface Box { send(line: string): void; take(): string | null }

/** the block of lines of runtime/pu_online.c (g_box): heads and tails, 8 lines to the game, 16 from it */
function openBox(memory: WebAssembly.Memory, ptr: number): Box {
  const i32 = new Int32Array(memory.buffer), u8 = new Uint8Array(memory.buffer), w = ptr >> 2;
  const inN = i32[w + 1], outN = i32[w + 2], size = i32[w + 3], IN = ptr + 64, OUT = IN + inN * size;
  const waiting: string[] = [];
  const flush = () => {
    while (waiting.length) {
      const h = Atomics.load(i32, w + 5) >>> 0;
      if (h - (Atomics.load(i32, w + 6) >>> 0) >= inN) return;
      const at = IN + (h % inN) * size, text = waiting.shift()!, n = Math.min(text.length, size - 1);
      for (let i = 0; i < n; i++) { const c = text.charCodeAt(i); u8[at + i] = c < 256 ? c : 63; }          // the game's text is 8-bit
      u8[at + n] = 0;
      Atomics.store(i32, w + 5, h + 1);
    }
  };
  return {
    send(line) { waiting.push(line); flush(); },
    take() {
      flush();
      const t = Atomics.load(i32, w + 8) >>> 0;
      if (t === Atomics.load(i32, w + 7) >>> 0) return null;
      const at = OUT + (t % outN) * size;
      let s = '';
      for (let i = 0; i < size && u8[at + i]; i++) s += String.fromCharCode(u8[at + i]);
      Atomics.store(i32, w + 8, t + 1);
      return s;
    },
  };
}

const stop = (el: HTMLElement) => { for (const ev of ['pointerdown', 'mousedown', 'mousemove', 'touchstart', 'wheel']) el.addEventListener(ev, e => e.stopPropagation(), { passive: true }); };
function button(text: string, on: () => void, cls = ''): HTMLButtonElement {
  const b = document.createElement('button');
  b.type = 'button'; b.textContent = text; b.className = cls; b.tabIndex = -1;
  onTap(b, () => { b.blur(); on(); });
  return b;
}
const div = (cls: string, ...kids: (Node | string)[]) => { const d = document.createElement('div'); d.className = cls; d.append(...kids); return d; };

export function startOverlay(o: { memory: WebAssembly.Memory; ptr: number; lan: LanStats; canvas: HTMLCanvasElement; toast: (s: string) => void; log: (s: string) => void;
  bar: { act: () => void; show(on: boolean, n: string, gold: boolean): void } }) {
  const box = openBox(o.memory, o.ptr), kept = readOnline(), log = (s: string) => o.log('[overlay] ' + s);
  document.head.append(Object.assign(document.createElement('style'), { textContent: CSS }));
  const now = () => performance.now();
  let where: Where = 'other', screen = '', whereAt = now(), profile = '';
  let numbers: { game: number; ready: number; open: number } | null = null;
  let offer: Offer | null = null;
  let lastAsk = -1e12, noes = 0, silent = false, owed = false, hello = true, told = '';
  const save = () => { if (!saveOnline(kept)) log('this browser keeps no settings'); };

  // ---- what is counted (web/online/stats.mjs): what happened and a random number of this browser; no name, no account
  if (!kept.id) { kept.id = [...crypto.getRandomValues(new Uint8Array(8))].map(b => b.toString(16).padStart(2, '0')).join(''); save(); }
  const evs: object[] = []; let looked = false;
  const evFlush = () => { while (evs.length && !hello && say(evs[0])) evs.shift(); };
  function ev(e: string, more: object = {}) { if (evs.length < 50) evs.push({ t: 'ev', e, ...more }); evFlush(); }
  const look = () => { if (!looked) { looked = true; ev('panel'); } };

  // ---- is he there: the mouse, a key, a touch, the pad
  let moved = now();
  for (const ev of ['mousemove', 'pointerdown', 'pointermove', 'keydown', 'touchstart', 'wheel']) addEventListener(ev, e => { if (e.isTrusted) moved = now(); }, { capture: true, passive: true });
  const active = () => !document.hidden && now() - Math.max(moved, padState.padAt) < AWAY_MS;

  // ---- the game's own windows; on a touch screen one of the page, whose buttons a finger hits
  let nextWin = 1; const wins = new Map<number, (a: string) => void>();
  const clean = (s: string) => s.replace(/[\t\n\r]/g, ' ');
  function win(text: string, yes: string, no: string, on: (a: string) => void): number {
    const id = nextWin++; wins.set(id, on);
    if (touchScreen.on) {
      if (ask) { wins.delete(id); setTimeout(() => on('busy')); return id; }
      ask = id; askText.textContent = text; askYes.textContent = yes; askNo.textContent = no; askNo.hidden = !no;
      askBox.hidden = false; laid = ''; lay(); veil(); log(`window of the page: ${text}`);
      return id;
    }
    box.send(`win ${id}\t${clean(text)}\t${yes}\t${no}`);
    return id;
  }
  let ask = 0;
  const askText = document.createElement('p'), askYes = button('', () => askAnswer('yes')), askNo = button('', () => askAnswer('no'), 'q');
  const askBox = div('ov-pl', askText, div('b', askYes, askNo)); askBox.id = 'ov-ask'; askBox.hidden = true; askBox.setAttribute('role', 'dialog'); stop(askBox); document.body.append(askBox);
  function askClose() { ask = 0; askBox.hidden = true; veil(); }
  function askAnswer(a: string) { const on = wins.get(ask); wins.delete(ask); askClose(); on?.(a); }
  // what lies between an open window of ours and the game: a tap beside it does nothing in the menu
  const back = div(''); back.id = 'ov-back'; stop(back); document.body.append(back);
  onTap(back, () => { if (opened && !ask && !codeGame) { opened = false; show(); } });
  const veil = () => { const dark = !!ask || !!codeGame; back.hidden = !dark && !opened; back.style.display = back.hidden ? 'none' : ''; back.classList.toggle('clear', !dark); };

  // ---- sound and the tab's title, for somebody who is not looking
  const title = document.title; let blink: ReturnType<typeof setInterval> | null = null, ac: AudioContext | null = null;
  function sound() {
    try {
      ac ??= new AudioContext();
      void ac.resume();
      const t = ac.currentTime + .05;
      [660, 880, 1320].forEach((f, i) => {
        const osc = ac!.createOscillator(), g = ac!.createGain(), at = t + i * .16;
        osc.frequency.value = f; osc.type = 'triangle';
        g.gain.setValueAtTime(0, at); g.gain.linearRampToValueAtTime(.25, at + .02); g.gain.exponentialRampToValueAtTime(.001, at + .3);
        osc.connect(g).connect(ac!.destination); osc.start(at); osc.stop(at + .32);
      });
    } catch { /* no sound here */ }
  }
  function callHim(text: string) {
    log(`calls him: ${text}`);
    sound();
    let on = false;
    if (!blink) blink = setInterval(() => { on = !on; document.title = on ? text : title; }, 1000);
    document.title = text;
  }
  const calm = () => { if (blink) { clearInterval(blink); blink = null; document.title = title; } };

  // ---- the overlay
  let there = false, opened = false;                  // its place is on this screen; a touch screen: it was opened by its button
  const count = div('c'), hint = div(''), more = div('m');
  // an offer in the menus: at the top of the overlay, on a touch screen the line at the top of the screen
  const offerText = document.createElement('span'), offerYes = button('Join', () => answer('yes')), offerNo = button('', () => answer('no'), 'q'), offerBox = div('o'); offerBox.hidden = true; offerBox.setAttribute('role', 'status');
  const join = button('', () => setJoin(!kept.join, touchScreen.on ? 'touch' : 'mouse'), 'join'); join.setAttribute('role', 'checkbox');
  const races = button('', () => { kept.races = !kept.races; save(); paint(); ev('races', { on: kept.races, by: 'panel' }); }, 'q');
  more.append(hint, races, button('Not interested', () => { ev('left', { from: 'panel' }); leave(); }, 'q')); more.hidden = true;
  // small or not, with a mouse; a second click at once is a double click, not a change of mind
  let flipped = -1e9;
  const setMin = (on: boolean) => {
    if (now() - flipped < 350) return;
    flipped = now(); if (on) kept.min = true; else delete kept.min;
    save(); more.hidden = true; show(); ev('min', { on }); log(on ? 'made small' : 'full size');
  };
  const less = button('', () => setMin(true), 'q less'); less.title = 'Minimize'; less.setAttribute('aria-label', 'Minimize');
  const mini = button('', () => setMin(false), 'mini'), miniN = document.createElement('span'); mini.innerHTML = `<svg viewBox="0 0 24 24">${PERSON}</svg>`; mini.append(miniN);
  const panel = div('ov-pl', offerBox, div('s', div('t', count, less), join, more), mini); panel.id = 'overlay'; panel.hidden = true;
  stop(panel);
  let looks: ReturnType<typeof setTimeout> | undefined;                      // the mouse only passing over it is not a look
  panel.addEventListener('pointerenter', () => { if (panel.classList.contains('min')) return; more.hidden = false; clearTimeout(looks); looks = setTimeout(look, 600); });
  panel.addEventListener('pointerdown', () => { if (!panel.classList.contains('min')) look(); });
  panel.addEventListener('pointerleave', e => { clearTimeout(looks); if (e.pointerType === 'mouse') more.hidden = true; });
  addEventListener('pointerdown', e => { if (!touchScreen.on && !panel.contains(e.target as Node)) more.hidden = true; }, { capture: true, passive: true });
  document.body.append(panel);
  function paint() {
    const n = numbers;
    count.replaceChildren(...([[n?.game, 'in game'], [n?.ready, 'ready'], [n?.open, 'open']] as const).map(([v, t]) => {
      const s = document.createElement('span'), b = document.createElement('b'); b.textContent = v === undefined ? '-' : String(v); s.append(b, ' ' + t); return s; }));
    const i = document.createElement('i'); i.textContent = kept.join ? '✓' : '';
    join.replaceChildren(i, 'Join when possible'); join.setAttribute('aria-checked', String(kept.join));
    races.textContent = `Ask me during races: ${kept.races ? 'on' : 'off'}`;
    const others = (n?.ready ?? 0) - (kept.join ? 1 : 0);
    const one = n ? String(n.ready + n.open) : '-', says = n ? `Online: ${n.game} in game, ${n.ready} ready, ${n.open} open` : 'Online';
    if (miniN.textContent !== one) miniN.textContent = one;
    if (mini.title !== says) { mini.title = says; mini.setAttribute('aria-label', says); }
    mini.classList.toggle('gold', kept.join);
    o.bar.show(there, one, kept.join);                // one number (user 2026-12-27): players who are ready and open games together
    hint.textContent = others > 0 || n?.open ? '' : kept.join ? 'We are asking the others.' : 'Be the first: we will ask the others.';
  }
  function setJoin(on: boolean, by: 'mouse' | 'touch' | 'pad') { kept.join = on; save(); paint(); tell(); ev('join', { on, by }); log(`join when possible: ${on ? 'on' : 'off'}`); }
  function leave() {
    kept.yes = false; kept.join = false; save(); drop(''); tell(); show();
    if (touchScreen.on) win(BYE, 'OK', '', () => { }); else box.send('msg ' + BYE);
    log('not interested');
  }
  function show() {
    if (kept.yes !== true) there = false;
    else if (where !== 'other') there = (where === 'menu' || where === 'lobby');       // "other": a window is up, it stays as it was
    const t = touchScreen.on; if (!there || !t) opened = false;
    panel.hidden = !there || (t && !opened);
    panel.classList.toggle('min', !t && kept.min === true);
    if (t) more.hidden = false; else if (panel.hidden || kept.min) more.hidden = true;
    document.body.classList.toggle('ov-touch', t);
    veil(); paint(); offerPaint();
  }
  o.bar.act = () => { if (ask || codeGame) return; opened = !opened; show(); if (opened) look(); };
  touchScreen.changed.push(() => { more.hidden = true; laid = ''; show(); lay(); });
  let laid = '';
  function lay() {                                    // the corner of the menus' 4:3 picture
    const r = o.canvas.getBoundingClientRect(), f = touchScreen.on ? 16 : Math.max(11, Math.min(20, r.width * .0148)), key = `${r.right} ${r.top} ${r.width} ${r.bottom} ${innerHeight}`;
    if (key === laid) return; laid = key;
    for (const e of [panel, line, codeBox]) e.style.setProperty('--f', f + 'px');
    const under = innerHeight - r.bottom >= Math.max(170, askBox.offsetHeight + 20);       // an upright phone: the black under the picture
    askBox.style.top = under ? r.bottom + 12 + 'px' : 'auto'; askBox.style.bottom = under ? 'auto' : 'max(12px, env(safe-area-inset-bottom))';
    panel.style.right = `${Math.max(4, innerWidth - r.right + r.width * .006)}px`;
    panel.style.top = `max(${Math.max(4, r.top + r.height * .008)}px, env(safe-area-inset-top))`;
  }

  // ---- the quiet line of a race
  const line = div('ov-line'); line.hidden = true; line.setAttribute('role', 'status'); stop(line); document.body.append(line);
  let lineTill = 0;
  // CTRL1: never a key or a button the player drives with: 1 may be the first gear, and "Join now" leaves the race. None free: the mouse only
  const drives = (d: 'keyboard' | 'pad', input: string) => Object.values(controls.driver.kept[d] ?? {}).some(l => l.includes(input));
  const linePair = () => [['Digit1', 'Digit2'], ['Digit9', 'Digit0'], ['KeyO', 'KeyP']].find(p => !p.some(k => drives('keyboard', k))) ?? ['', ''];
  let lineKeys = ['Digit1', 'Digit2'];
  const cap = (k: string, p: string) => { if (touchScreen.on || !(now() - padState.padAt < 8000 ? p : k)) return ''; const e = document.createElement('kbd'); e.textContent = now() - padState.padAt < 8000 ? p : k; return e; };
  function lineOffer(of: Offer) {
    const a = button('Join now', () => lineAnswer(true)), b = button('Not during races', () => lineAnswer(false), 'q');
    lineKeys = linePair();
    a.prepend(cap(lineKeys[0].slice(-1), drives('pad', 'b' + PAD_BACK) ? '' : 'Back')); b.prepend(cap(lineKeys[1].slice(-1), drives('pad', 'b' + PAD_DOWN) ? '' : 'Down'));
    const who = document.createElement('span'); who.textContent = `${of.who} is waiting to race`;
    line.replaceChildren(who, a, b);
    line.hidden = false; lineTill = now() + LINE_MS;
  }
  function lineAnswer(yes: boolean) {
    const of = offer; if (!of || of.kind !== 'line') return;
    if (yes) { answer('yes'); line.hidden = true; return; }
    kept.races = false; save(); paint(); owed = true; ev('races', { on: false, by: 'line' }); answer('late');              // the question itself is not refused
    line.replaceChildren('OK, we will only ask you in the menu'); line.hidden = false; lineTill = now() + 4000;
  }

  // ---- offers
  function answer(a: 'yes' | 'no' | 'late', auto = false) {
    const of = offer; if (!of) return;
    offer = null; if (of.kind === 'line') line.hidden = true; else offerPaint(true);
    log(`offer ${of.id} (${of.kind}): ${a}`);
    say({ t: 'ans', id: of.id, a, auto });
    if (a === 'yes') noes = 0;
    else if (of.kind === 'ask') lastAsk = now();                       // the 10 minutes begin with his answer
    if (a === 'no' && of.kind === 'ask' && ++noes >= SILENT_AFTER) { silent = true; ev('silent'); log('two times not now: no questions until the next start'); }
    tell();
  }
  /** the offer is over without an answer */
  function drop(why: string) {
    const of = offer; if (!of) return;
    offer = null;
    if (of.kind === 'line') { line.hidden = true; owed = true; } else offerPaint(true);
    if (why === 'gone') o.toast('The other player has left.');
  }
  /** the message of an offer in the menus, as it is now; what it says */
  let offerLook = '';
  function offerPaint(over = false): string {
    const of = offer && offer.kind !== 'line' ? offer : null, on = !!of && there, t = touchScreen.on;
    offerBox.hidden = !on || t;
    if (!on) { if (over ? offerText.parentNode === line : !!of && t) line.hidden = true; return ''; }
    const text = of.kind === 'found' ? `Online game found: ${of.who}. ${active() ? `Joining in ${Math.max(1, Math.ceil(of.left))}...` : 'Are you here?'}`
      : of.room ? `Online game available: ${of.who}${of.n > 1 ? `, ${of.n} players` : ''}.` : `${of.who} wants to race online.`;
    const home = t ? line : offerBox, main = of.kind === 'ask' ? offerYes : offerNo;
    if (offerText.parentNode !== home) home.replaceChildren(offerText, offerYes, offerNo);
    if (offerText.textContent !== text) offerText.textContent = text;
    const pad = !t && now() - padState.padAt < 8000, look = of.kind + pad;
    if (look !== offerLook) {                          // not at every look: a button that changes under the mouse loses the click
      offerLook = look; offerYes.hidden = of.kind === 'found'; offerYes.textContent = 'Join'; offerNo.textContent = of.kind === 'found' ? 'Cancel' : 'Not now';
      if (pad) main.prepend(cap('', 'Back'));
    }
    if (t) { line.hidden = false; lineTill = Infinity; }
    return text;
  }
  function offerTick(dt: number) {
    const of = offer; if (!of || of.kind === 'line') return;
    if (now() - of.at > (of.kind === 'ask' ? ASK_MS : FOUND_MS)) { answer('late'); return; }
    if (of.kind === 'found' && there && active()) { of.left -= dt; if (of.left <= 0) { answer('yes', true); return; } }
    offerPaint();
  }

  // ---- the server
  const say = (v: object) => o.lan.say?.(JSON.stringify(v)) ?? false;
  const mayAsk = () => !silent && ((owed && where !== 'race') || now() - lastAsk > LIMIT_MS);
  function tell() {
    const me = { t: 'me', yes: kept.yes === true, join: kept.yes === true && kept.join, ask: mayAsk(), races: kept.races, where, act: active(), hid: document.hidden, name: profile, id: kept.id };
    const text = JSON.stringify(me);
    if (text === told && !hello) return;
    if (say(hello ? { ...me, hi: true } : me)) { told = text; hello = false; }
  }
  o.lan.up = () => { hello = true; tell(); };
  o.lan.heard = text => {
    let v: { t?: string; [k: string]: unknown }; try { v = JSON.parse(text); } catch { return; }
    const who = String(v.who ?? 'A player').slice(0, 24);
    if (v.t === 'n') { numbers = { game: Number(v.game) || 0, ready: Number(v.ready) || 0, open: Number(v.open) || 0 }; paint(); }
    else if (v.t === 'offer') {
      if (offer) drop('');
      offer = { id: Number(v.id), kind: v.kind as Offer['kind'], who, n: Number(v.n) || 1, room: v.room === true, left: COUNTDOWN, at: now() };
      log(`offer ${offer.id}: ${offer.kind}, ${who}`);
      if (offer.kind === 'line') { lastAsk = now(); lineOffer(offer); } else { if (offer.kind === 'ask') owed = false; log(`message: ${offerPaint()}`); }
      tell();
    } else if (v.t === 'off') {
      if (offer && offer.id === v.id) drop(String(v.why ?? ''));
      else if (v.why === 'gone') o.toast('The other player has left.');
      else if (v.why === 'failed') o.toast('The race did not come together.');
    } else if (v.t === 'go') { log(`go ${v.game}`); if (where === 'race') box.send('quit'); box.send(`go ${Number(v.game) || 0}`); }
    else if (v.t === 'wait') o.toast('The room is being made...');
    else if (v.t === 'call') callHim('Race found!');
    else if (v.t === 'joined') { if (!active()) callHim(`${who} is here!`); }
    else if (v.t === 'code') codeAnswer(v as unknown as { ok: boolean; game: number; wait: number; gone?: boolean });
  };

  // ---- the two letters of a private lobby
  const LETTERS = 'ABCDEFGHJKLMNPQRSTUVWXYZ';
  const codeHead = div('h'), codeText = document.createElement('p'), cells = [document.createElement('span'), document.createElement('span')], grid = div('g');
  const codeBox = div('ov-pl', codeHead, codeText, div('two', ...cells), grid, button('Cancel', () => closeCode(), 'q')); codeBox.id = 'ov-code'; codeBox.hidden = true; stop(codeBox);
  codeBox.setAttribute('role', 'dialog'); codeBox.setAttribute('aria-label', 'Code of the private lobby');
  const letters = [...LETTERS].map(l => button(l, () => type(l))); grid.append(...letters);
  document.body.append(codeBox);
  let codeGame = 0, code = '', asked = false, sel = -1;
  const codePaint = () => { cells.forEach((c, i) => { c.textContent = code[i] ?? ''; }); letters.forEach((b, i) => b.classList.toggle('on', i === sel)); };
  function openCode(game: number, name: string) {
    codeGame = game; code = ''; asked = false; sel = now() - padState.padAt < 8000 ? 0 : -1;
    codeHead.textContent = `Private lobby: ${name}`; codeText.textContent = 'Type its two letters. The creator sees them in the chat.';
    codePaint(); codeBox.hidden = false; veil();
  }
  function closeCode() { codeGame = 0; codeBox.hidden = true; veil(); }
  function type(l: string) {
    if (asked || !codeGame || code.length > 1) return;
    code += l; codePaint();
    if (code.length === 2) { asked = true; if (!say({ t: 'code', game: codeGame, code })) codeAnswer({ ok: false, game: codeGame, wait: 0, gone: true }); }
  }
  function codeAnswer(v: { ok: boolean; game: number; wait: number; gone?: boolean }) {
    if (!codeGame) return;
    asked = false;
    if (v.ok) { const g = codeGame; closeCode(); box.send(`go ${g} may`); return; }
    code = ''; codePaint();
    codeText.textContent = v.gone ? 'This game is not there any more.' : v.wait > 0 ? `Too many wrong codes. Please wait ${v.wait} seconds.` : 'This is not the code. Try again.';
  }

  // ---- keys and pad buttons that are ours for the moment
  const taken = new Set<string>();
  grab.key = (id, ch, down) => {
    if (!down) return taken.delete(id);
    if (ask) { taken.add(id); if (id === 'Enter') askAnswer('yes'); else if (id === 'Escape') askAnswer('no'); return true; }
    if (codeGame) {
      taken.add(id);
      const l = /^[a-z]$/i.test(ch) ? ch.toUpperCase() : /^Key[A-Z]$/.test(id) ? id[3] : '';       // a layout without Latin letters: the key's place
      if (l && LETTERS.includes(l)) type(l);
      else if (id === 'Escape') closeCode();
      else if (id === 'Backspace' && !asked) { code = code.slice(0, -1); codePaint(); }
      return true;
    }
    if (!line.hidden && offer?.kind === 'line' && lineKeys.includes(id)) { taken.add(id); lineAnswer(id === lineKeys[0]); return true; }
    return taken.has(id);                             // a held key repeats
  };
  const NAV = [0, 1, 12, 13, 14, 15];
  grab.pad = b => {
    if (ask) { if (b < 2) askAnswer(b ? 'no' : 'yes'); }
    else if (codeGame) {
      const step: Record<number, number> = { 12: -8, 13: 8, 14: -1, 15: 1 };
      if (b in step) { sel = sel < 0 ? 0 : (sel + step[b] + LETTERS.length) % LETTERS.length; codePaint(); }
      else if (b === 0) type(LETTERS[Math.max(0, sel)]);
      else if (b === 1) closeCode();
    } else if (offer?.kind === 'line' && !line.hidden) lineAnswer(b === PAD_BACK);
    else if (b === PAD_BACK && there && offer) answer(offer.kind === 'ask' ? 'yes' : 'no');
    else if (b === PAD_BACK && there) { setJoin(!kept.join, 'pad'); o.toast(`Join when possible: ${kept.join ? 'on' : 'off'}`); }
  };
  const padMask = () => ask || codeGame ? NAV.reduce((m, b) => m | 1 << b, 0) : offer?.kind === 'line' && !line.hidden ? [PAD_BACK, PAD_DOWN].reduce((m, b) => drives('pad', 'b' + b) ? m : m | 1 << b, 0) : there ? 1 << PAD_BACK : 0;

  // ---- what the game says
  function fromGame(l: string) {
    const [cmd, a, ...rest] = l.split(' ');
    if (cmd === 'at') {
      const was = where; where = a as Where; screen = rest.join(' ').toLowerCase(); whereAt = now();
      if (where !== was && codeGame && where !== 'lobby') closeCode();
      if (where === 'race' && offer && offer.kind !== 'line') { owed = true; answer('late'); }       // he drives off: the menu says it again after the race
      show(); tell();
    } else if (cmd === 'name') { profile = l.slice(5); tell(); }
    else if (cmd === 'win') { const id = Number(a), on = wins.get(id); wins.delete(id); on?.(rest[0]); }
    else if (cmd === 'went') { if (a !== 'ok') { say({ t: 'fail', why: a }); o.toast(a === 'gone' ? 'This game is not there any more.' : 'Could not get into the race.'); } log(l); }
    else if (cmd === 'private') openCode(Number(a), rest.join(' '));
  }
  // the first time in the main menu, when nothing else is asked
  let asking = false, wasAsked = false;
  function firstTime() {
    if (kept.yes !== undefined || asking || where !== 'menu' || screen !== 'gamesetup' || !profile || o.lan.state !== 'online' || now() - whereAt < 1200) return;
    asking = true;
    if (!wasAsked) { wasAsked = true; ev('asked'); }
    win(FIRST, 'Yes, tell me', 'No, not interested', a => {
      asking = false;
      if (a === 'busy') { whereAt = now(); return; }
      if (a === 'yes') { kept.yes = true; save(); log('yes'); tell(); show(); ev('yes'); } else { ev('no'); leave(); }
    });
  }

  show(); lay();
  let last = now();
  setInterval(() => {
    const t = now(), dt = Math.min(1, (t - last) / 1000); last = t;
    for (let l = box.take(), i = 0; l !== null && i < 32; l = box.take(), i++) fromGame(l);
    if (active()) calm();
    if (!line.hidden && t > lineTill) { if (offer?.kind === 'line') { owed = true; answer('late'); } line.hidden = true; }
    offerTick(dt); firstTime(); lay(); tell(); evFlush();
    grab.mask = padMask();
  }, 200);
  if (kept.note) { ev(kept.note, kept.note === 'left' ? { from: 'mods' } : {}); delete kept.note; save(); }
  ev('start', { yes: kept.yes === undefined ? -1 : kept.yes ? 1 : 0, join: kept.join, races: kept.races, touch: touchScreen.on, min: kept.min === true });
  log(`starts: ${kept.yes === undefined ? 'not asked yet' : kept.yes ? `on, join when possible ${kept.join ? 'on' : 'off'}` : 'refused'}`);
  return { send: box.send, state: () => ({ where, screen, offer, kept, numbers, profile }) };          // for the tests
}
