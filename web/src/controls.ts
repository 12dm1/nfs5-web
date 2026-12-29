// CTRL1 (user 2026-12-29): which key, button, pedal or shifter does what in a race: one table for every device, changed in the
// Controls window (controls-window.ts) and kept on this device in localStorage 'nfs5.controls'. input.ts asks drive() once a frame and hands
// the answer to the game (runtime/pu_controls.h), so the game never sees which button it was. No DOM here: web/tools/controls_test.mjs
// runs it with made-up devices.
//
// An input is a string. Keyboard: KeyboardEvent.code. A gamepad with the browser's standard layout: "b7" a button, "a0:0:-1" an axis from
// where it rests to where it is all the way. Any other device (wheels, pedals, shifters: each may be a USB device of its own) the
// same with its name before it: "046d-c24f#b4", "046d-c24f#a2:1:-1" (a pedal that rests at 1), "046d-c24f#h9u" (the d-pad that Chrome shows as axis 9).

export type Device = 'keyboard' | 'pad' | 'wheel';
export const DEVICES: Device[] = ['keyboard', 'pad', 'wheel'];
/** bit: runtime/pu_controls.h (9, high beams, is not offered: they change nothing one can see); key: the game's own key, for what it does with a race menu open */
export interface Action { id: string; name: string; bit?: number; key?: string; analog?: boolean }
export const GROUPS: { name: string; actions: Action[] }[] = [
  { name: 'Driving', actions: [
    { id: 'gas', name: 'Accelerate', analog: true }, { id: 'brake', name: 'Brake', analog: true }, { id: 'left', name: 'Steer left', analog: true }, { id: 'right', name: 'Steer right', analog: true },
    { id: 'hand', name: 'Hand brake', bit: 0 }, { id: 'reset', name: 'Reset car', bit: 4 } ] },
  { name: 'Gears', actions: [
    { id: 'up', name: 'Shift up', bit: 2 }, { id: 'down', name: 'Shift down', bit: 3 }, { id: 'clutch', name: 'Clutch', analog: true },
    { id: 'g1', name: '1st gear' }, { id: 'g2', name: '2nd gear' }, { id: 'g3', name: '3rd gear' }, { id: 'g4', name: '4th gear' }, { id: 'g5', name: '5th gear' }, { id: 'g6', name: '6th gear' },
    { id: 'gr', name: 'Reverse' } ] },
  { name: 'Lights and horn', actions: [
    { id: 'lights', name: 'Headlights', bit: 8 }, { id: 'horn', name: 'Horn, police siren', bit: 1 }, { id: 'lsig', name: 'Left signal', bit: 5 },
    { id: 'rsig', name: 'Right signal', bit: 6 }, { id: 'haz', name: 'Hazard lights', bit: 7 } ] },
  { name: 'Camera', actions: [
    { id: 'cam', name: 'Change camera', bit: 14 }, { id: 'back', name: 'Look back', bit: 10 }, { id: 'll', name: 'Look left', bit: 11 }, { id: 'lr', name: 'Look right', bit: 12 }, { id: 'lf', name: 'Look forward', bit: 13 } ] },
  { name: 'Race', actions: [{ id: 'pause', name: 'Pause', key: 'Escape' }] },
  { name: 'Screen', actions: [
    { id: 'hud', name: 'Show the HUD', bit: 15 }, { id: 'clearhud', name: 'See-through HUD', bit: 16 }, { id: 'mirror', name: 'Mirror', bit: 17 }, { id: 'map', name: 'Map', bit: 18 },
    { id: 'mapmode', name: 'Map mode', bit: 19 }, { id: 'mapup', name: 'Bigger map', bit: 20 }, { id: 'mapdown', name: 'Smaller map', bit: 21 }, { id: 'sky', name: 'Sky', bit: 22 } ] },
  { name: 'Sound', actions: [{ id: 'music', name: 'Music', bit: 23 }, { id: 'fx', name: 'Sound effects', bit: 24 }] },
  { name: 'While paused', actions: [
    { id: 'hide', name: 'Hide the menu', key: 'F1' }, { id: 'turnr', name: 'Turn camera right', key: 'F2' }, { id: 'turnl', name: 'Turn camera left', key: 'F4' }, { id: 'stop', name: 'Stop the camera', key: 'F3' } ] },
];
export const ACTIONS = GROUPS.flatMap(g => g.actions);
export const actionOf = (id: string) => ACTIONS.find(a => a.id === id);
const PAUSED = ACTIONS.filter(a => a.key && a.id !== 'pause');
/** the gear of CtlIn.gear: 0 R, 1 N, 2 = 1st */
const GEARS: [string, number][] = [['gr', 0], ['g1', 2], ['g2', 3], ['g3', 4], ['g4', 5], ['g5', 6], ['g6', 7]];

export type Binds = Record<string, string[]>;
const KEYS: Binds = { hand: ['Space'], reset: ['KeyR'], lights: ['KeyL'], horn: ['KeyH'], haz: ['KeyT'], cam: ['KeyC'], back: ['KeyB'], ll: ['KeyY'], lr: ['KeyI'], lf: ['KeyU'], pause: ['Escape'],
  hud: ['F5'], clearhud: ['F8'], mirror: ['F6'], map: ['F7'], mapmode: ['Tab'], mapup: ['NumpadAdd'], mapdown: ['NumpadSubtract'], sky: ['F12'], music: ['F9'], fx: ['F10'], hide: ['F1'], turnr: ['F2'], turnl: ['F4'], stop: ['F3'] };
/** the keyboard's two starting points. No Ctrl in them: Ctrl + W, with W the gas, closes the browser's tab and no page can stop that */
export const PRESETS: { id: string; name: string; binds: Binds }[] = [
  { id: 'arrows', name: 'Arrows (original)', binds: { ...KEYS, gas: ['ArrowUp'], brake: ['ArrowDown'], left: ['ArrowLeft'], right: ['ArrowRight'], up: ['KeyA'], down: ['KeyZ'], lsig: ['KeyW'], rsig: ['KeyE'] } },
  { id: 'wasd', name: 'WASD', binds: { ...KEYS, gas: ['KeyW', 'ArrowUp'], brake: ['KeyS', 'ArrowDown'], left: ['KeyA', 'ArrowLeft'], right: ['KeyD', 'ArrowRight'], up: ['KeyE', 'ShiftLeft'], down: ['KeyQ'], lsig: ['KeyZ'], rsig: ['KeyX'],
    g1: ['Digit1'], g2: ['Digit2'], g3: ['Digit3'], g4: ['Digit4'], g5: ['Digit5'], g6: ['Digit6'], gr: ['Backquote'] } },
];
/** as the pad was before CTRL1, and the buttons that did nothing then */
export const PAD: Binds = { gas: ['b7'], brake: ['b6'], left: ['a0:0:-1'], right: ['a0:0:1'], hand: ['b0'], up: ['b5'], down: ['b4'], reset: ['b3'], lights: ['b12'], horn: ['b10'], lsig: ['b14'], rsig: ['b15'], haz: ['b13'],
  cam: ['b1'], back: ['b2'], ll: ['a2:0:-1'], lr: ['a2:0:1'], pause: ['b9'] };

/** per cent: a stick's strength, its slack, how much of a wheel's whole way is full lock (30 of 900 degrees = 270); rumble; the shifter is an H gate */
export interface Options { sens: number; dead: number; lock: number; vib: boolean; h: boolean }
export const OPTIONS: Options = { sens: 100, dead: 10, lock: 30, vib: true, h: false };
/** a touch screen: the buttons' size and how well they are seen, per cent; swap: gas and brake on the left; what steers; which buttons besides */
export interface Touch { size: number; vis: number; swap: boolean; steer: 'stick' | 'arrows' | 'tilt'; horn: boolean; lights: boolean; signals: boolean; map: boolean }
export const TOUCH: Touch = { size: 100, vis: 100, swap: false, steer: 'stick', horn: false, lights: false, signals: false, map: false };
export interface Kept { v: 1; keyboard?: Binds; preset?: string; pad?: Binds; wheel?: Binds; touch?: Touch; opt: Options; asked: string[] }     // absent: the usual ones; asked: devices whose set-up was offered
const STORE = 'nfs5.controls';
const INPUT = /^([0-9a-z.-]{1,40}#)?(b\d{1,2}|h\d{1,2}[udlr]|a\d{1,2}(:-?\d(\.\d+)?){2})$/;
function readBinds(v: unknown, dev: Device): Binds | undefined {
  if (!v || typeof v !== 'object') return undefined;
  const out: Binds = {};
  for (const a of ACTIONS) {
    const l = (v as Record<string, unknown>)[a.id];
    if (Array.isArray(l)) { const ok = l.slice(0, 2).map(x => typeof x === 'string' && (dev === 'keyboard' ? /^[A-Za-z0-9]{1,24}$/ : INPUT).test(x) ? x : ''); if (ok.some(Boolean)) out[a.id] = ok; }
  }
  return out;
}
const num = (v: unknown, lo: number, hi: number, d: number) => typeof v === 'number' && Number.isFinite(v) ? Math.max(lo, Math.min(hi, v)) : d;
export function parseKept(text: string | null): Kept {
  let k: Record<string, unknown> = {};
  try { const v = JSON.parse(text ?? 'null') as unknown; if (v && typeof v === 'object') k = v as Record<string, unknown>; } catch { /* not ours */ }
  const o = (k.opt && typeof k.opt === 'object' ? k.opt : {}) as Record<string, unknown>;
  const kept: Kept = { v: 1, opt: { sens: num(o.sens, 50, 150, 100), dead: num(o.dead, 0, 30, 10), lock: num(o.lock, 5, 100, 30), vib: o.vib !== false, h: o.h === true }, asked: Array.isArray(k.asked) ? k.asked.filter((x): x is string => typeof x === 'string').slice(0, 32) : [] };
  for (const d of DEVICES) { const b = readBinds(k[d], d); if (b) kept[d] = b; }
  if (k.touch && typeof k.touch === 'object') {
    const t = k.touch as Record<string, unknown>;
    kept.touch = { size: num(t.size, 70, 140, 100), vis: num(t.vis, 20, 100, 100), swap: t.swap === true, steer: t.steer === 'arrows' || t.steer === 'tilt' ? t.steer : 'stick', horn: t.horn === true, lights: t.lights === true, signals: t.signals === true, map: t.map === true };
  }
  if (typeof k.preset === 'string' && PRESETS.some(p => p.id === k.preset)) kept.preset = k.preset;
  return kept;
}
export function readKept(): Kept { try { return parseKept(localStorage.getItem(STORE)); } catch { return parseKept(null); } }
/** false: this browser keeps nothing (a private window); the choice holds until the page goes */
export function saveKept(k: Kept): boolean {
  let ok = true;
  try { localStorage.setItem(STORE, JSON.stringify(k)); } catch { ok = false; }
  for (const f of onSaved) f();
  return ok;
}
/** called after every change (cloud/controls-sync.ts) */
export const onSaved: (() => void)[] = [];

// ---------------------------------------------------------------------------------------------- devices ----
export interface PadLike { id: string; index: number; mapping: string; connected: boolean; axes: readonly number[]; buttons: readonly { pressed: boolean; value: number }[] }
/** a device's short name: vendor and product ("046d-c24f") where the browser tells them, else its words */
export function shortName(id: string): string {
  const m = /vendor:\s*([0-9a-f]{4}).*?product:\s*([0-9a-f]{4})/i.exec(id) ?? /^([0-9a-f]{3,4})-([0-9a-f]{3,4})-/i.exec(id);
  return m ? `${m[1]}-${m[2]}`.toLowerCase() : id.toLowerCase().replace(/[^0-9a-z]+/g, '-').replace(/^-|-$/g, '').slice(0, 40) || 'device';
}
/** its name for a person */
export const longName = (id: string) => id.replace(/\s*\((standard gamepad|vendor|xinput)[^)]*\)?.*$/i, '').replace(/^[0-9a-f]{3,4}-[0-9a-f]{3,4}-/i, '').trim() || 'Controller';

/** What the devices say now. The browser gives 0 for an axis until it moves for the first time: a pedal that rests at 1 would be half pressed,
 * so an axis that never said anything but 0 has no value (NaN). An axis beyond 1 is a d-pad (Chrome: 1.29 or 3.29 with nothing pressed). */
export class Reader {
  private live = new Map<string, boolean[]>();
  private hats = new Set<string>();
  now = new Map<string, number>();                 // "b0" of the standard pad, "<name>#b0" of the others, a number 0..1; "a2" -1..1 or NaN
  wheels = new Map<string, string>();              // the devices without the standard layout: short name -> id
  pad: PadLike | null = null;
  private stamps = new Map<number, string>();
  read(list: readonly (PadLike | null)[]) {
    this.now.clear(); this.wheels.clear();
    let pad: PadLike | null = null;
    for (const p of list) {
      if (!p || !p.connected) continue;
      if (p.mapping === 'standard') {
        // the pad used last, of several
        const s = p.buttons.map(b => b.pressed ? 1 : 0).join('') + p.axes.map(a => Math.round(a * 4)).join();
        const moved = this.stamps.get(p.index) !== s;
        this.stamps.set(p.index, s);
        if (!pad || moved || (this.pad?.index === p.index && pad.index !== this.pad.index)) pad = p;
        continue;
      }
      let name = shortName(p.id);
      while (this.wheels.has(name)) name += '.2';
      this.wheels.set(name, p.id);
      this.take(name + '#', p);
    }
    this.pad = pad;
    if (pad) this.take('', pad);
  }
  private take(pre: string, p: PadLike) {
    p.buttons.forEach((b, i) => { if (i < 64) this.now.set(`${pre}b${i}`, b.value || (b.pressed ? 1 : 0)); });
    const live = this.live.get(pre) ?? []; this.live.set(pre, live);
    p.axes.forEach((v, i) => {
      const key = `${pre}a${i}`;
      if (Math.abs(v) > 1.05) this.hats.add(key);
      if (this.hats.has(key)) {
        const step = Math.abs(v) > 1.05 ? -1 : Math.round((v + 1) * 3.5);       // 0 up, clockwise, 7 up-left
        const is = (...s: number[]) => s.includes(step) ? 1 : 0;
        this.now.set(`${pre}h${i}u`, is(7, 0, 1)); this.now.set(`${pre}h${i}r`, is(1, 2, 3)); this.now.set(`${pre}h${i}d`, is(3, 4, 5)); this.now.set(`${pre}h${i}l`, is(5, 6, 7));
        return;
      }
      if (v !== 0) live[i] = true;
      this.now.set(key, live[i] || pre === '' ? v : NaN);
    });
  }
  /** how far an input is pressed, 0..1 */
  value(input: string): number {
    const m = /^(.*a\d+):(-?[\d.]+):(-?[\d.]+)$/.exec(input);
    if (!m) return this.now.get(input) ?? 0;
    const v = this.now.get(m[1]), from = +m[2], to = +m[3];
    if (v === undefined || Number.isNaN(v) || from === to) return 0;
    return Math.max(0, Math.min(1, (v - from) / (to - from)));
  }
}

/** Waits for the next button or axis (the window's "Press a button"). Axes are measured from where they were when the wait began. */
export class Capture {
  private base = new Map<string, number>();
  private down = new Set<string>();
  /** least: how far an axis must go to count. A wheel of 900 degrees turned by 60 has gone 0.13 of its way */
  constructor(private r: Reader, private least = 0.5) {
    for (const [k, v] of r.now) if (/a\d+$/.test(k)) { if (!Number.isNaN(v)) this.base.set(k, v); } else if (v > 0.5) this.down.add(k);
  }
  /** wheel: from the devices without the standard layout, else from the standard pad */
  poll(wheel: boolean): string | null {
    for (const [k, v] of this.r.now) {
      if (k.includes('#') !== wheel) continue;
      if (!/a\d+$/.test(k)) {
        if (v <= 0.5) this.down.delete(k); else if (!this.down.has(k)) return k;
        continue;
      }
      if (Number.isNaN(v)) continue;
      const b = this.base.get(k);
      if (b === undefined) { this.base.set(k, v); continue; }        // its first word is where it rests, near enough
      if (Math.abs(v - b) < this.least) continue;
      // a pedal rests at one end and goes to the other, a stick or a wheel rests in the middle
      const from = b > 0.6 ? 1 : b < -0.6 ? -1 : 0, to = from ? -from : Math.sign(v - b);
      return `${k}:${from}:${to}`;
    }
    return null;
  }
}

// the numeric keypad drives as the arrows do, as in the game, unless its keys have work of their own
const NUMPAD: Record<string, string> = { ArrowUp: 'Numpad8', ArrowDown: 'Numpad2', ArrowLeft: 'Numpad4', ArrowRight: 'Numpad6' };
/** the ten keys of the game's own Controllers page (the number of each: its accessor's +8) */
const GAMEKEYS: Record<number, string> = { 0x150: 'left', 0x151: 'right', 0x152: 'gas', 0x153: 'brake', 0x154: 'hand', 0x169: 'up', 0x16A: 'down', 0x16C: 'reset', 0x201: 'back', 0x205: 'cam' };
/** what a player had changed on that page before there was this window: [number, KeyboardEvent.code]; undefined: nothing */
export function fromGame(list: [number, string][]): Binds | undefined {
  const usual = PRESETS[0].binds; let b = usual, changed = false;
  for (const [n, code] of list) { const id = GAMEKEYS[n]; if (id && code !== (usual[id][0])) { b = assign(b, id, 0, code).binds; changed = true; } }
  // one key moved on may have taken the place of another that moved too: once more, in order
  if (changed) for (const [n, code] of list) if (GAMEKEYS[n] && code) b = assign(b, GAMEKEYS[n], 0, code).binds;
  return changed ? b : undefined;
}

// ---------------------------------------------------------------------------------------------- driving ----
export interface Drive { act: number; steer: number; gas: number; brake: number; clutch: number; gear: number; digital: boolean; keys: Set<string> }
const SHIFTS = 1 << 2 | 1 << 3;                   // up, down
const PEDAL_DEAD = 0.05, CLUTCH_OUT = 2.6, GEAR_HOLD = 600, GATE_EMPTY = 450;      // clutch: a key's or button's, per second on the way up; the others ms
export class Driver {
  private clutch = 0; private last = 0; private shifts = 0;
  private gear = -1; private gearTill = 0; private gateHeld = -1; private gateAt = -1e9;
  constructor(public kept: Kept) { }
  binds(d: Device): Binds { return this.kept[d] ?? (d === 'keyboard' ? PRESETS[0].binds : d === 'pad' ? PAD : {}); }
  /** the devices that say something: r (null: none), the keys that are down (null: the game reads the keyboard itself) */
  drive(r: Reader | null, keys: ReadonlySet<string> | null, now: number): Drive {
    const opt = this.kept.opt, dt = Math.min(0.1, Math.max(0, (now - this.last) / 1000)); this.last = now;
    const tables: { b: Binds; read: (i: string) => number; wheel: boolean }[] = [];
    if (keys) { const b = this.binds('keyboard'), own = new Set(Object.values(b).flat()); tables.push({ b, read: i => keys.has(i) || (NUMPAD[i] && !own.has(NUMPAD[i]) && keys.has(NUMPAD[i])) ? 1 : 0, wheel: false }); }
    if (r?.pad) tables.push({ b: this.binds('pad'), read: i => r.value(i), wheel: false });
    if (r?.wheels.size) tables.push({ b: this.kept.wheel ?? guessed(r), read: i => r.value(i), wheel: true });
    const out: Drive = { act: 0, steer: 0, gas: 0, brake: 0, clutch: 0, gear: -1, digital: true, keys: new Set() };
    let clutchKey = 0, gate = -1, gateIsH = false;
    for (const t of tables) {
      const most = (id: string) => { let v = 0, analog = false; for (const i of t.b[id] ?? []) { const x = i ? t.read(i) : 0; if (x > v) { v = x; analog = /[ab]\d+(:|$)/.test(i) && (i.includes(':') || x < 1); } } return { v, analog }; };
      const pedal = (id: string) => { const { v } = most(id); return v <= PEDAL_DEAD ? 0 : (v - PEDAL_DEAD) / (1 - PEDAL_DEAD); };
      out.gas = Math.max(out.gas, pedal('gas')); out.brake = Math.max(out.brake, pedal('brake'));
      const l = most('left'), right = most('right'), far = right.v > l.v ? right : l;
      // a stick has slack round its middle, a wheel next to none
      const dead = !far.analog ? 0 : t.wheel && this.kept.wheel ? 0.004 : opt.dead / 100;
      let steer = far.v <= dead ? 0 : (far.v - dead) / (1 - dead);
      if (far.analog) steer = Math.min(1, t.wheel && this.kept.wheel ? steer * 100 / opt.lock : steer * opt.sens / 100);
      if (right.v <= l.v) steer = -steer;
      if (l.v > 0 && l.v === right.v) steer = 0;
      if (Math.abs(steer) > Math.abs(out.steer)) { out.steer = steer; out.digital = !far.analog; }
      const c = most('clutch'); if (c.analog) out.clutch = Math.max(out.clutch, pedal('clutch')); else clutchKey = Math.max(clutchKey, c.v);
      for (const a of ACTIONS) if ((a.bit !== undefined || a.key) && most(a.id).v > 0.5) { if (a.bit !== undefined) out.act |= 1 << a.bit; if (a.key) out.keys.add(a.key); }
      for (const [id, g] of GEARS) if (most(id).v > 0.5) { gate = g; gateIsH = t.wheel && opt.h; }
    }
    // a clutch without a pedal goes down at once and comes up in a third of a second
    this.clutch = clutchKey > 0.5 ? 1 : Math.max(0, this.clutch - CLUTCH_OUT * dt);
    out.clutch = Math.max(out.clutch, this.clutch);
    // a gear's key asks for its gear until the game has had time to take it; an H gate holds it, and stays empty a moment between two gears
    if (gate >= 0) { this.gear = gate; this.gearTill = now + GEAR_HOLD; if (gateIsH) { this.gateHeld = gate; this.gateAt = now; } }
    else if (opt.h && this.gateHeld >= 0 && now - this.gateAt > GATE_EMPTY) { this.gateHeld = -1; this.gear = 1; this.gearTill = now + GEAR_HOLD; }
    if (out.act & SHIFTS & ~this.shifts && gate < 0) this.gearTill = 0;      // shifted by hand meanwhile: that counts
    this.shifts = out.act & SHIFTS;
    out.gear = now < this.gearTill || (this.gateHeld >= 0 && gate >= 0) ? this.gear : -1;
    out.act >>>= 0;
    return out;
  }
  /** the keyboard with a race menu open: the game's own key for what this one does there, or the key itself */
  menuKey(code: string): string {
    if (!this.kept.keyboard) return code;
    const b = this.kept.keyboard, a = PAUSED.find(x => b[x.id]?.includes(code));
    return a?.key ?? (PAUSED.some(x => x.key === code) ? '' : code);
  }
}
/** a device without the standard layout and without a set-up: read as the standard pad (most plain pads have their buttons there) */
function guessed(r: Reader): Binds {
  const name = [...r.wheels.keys()][0] + '#';
  return Object.fromEntries(Object.entries(PAD).map(([id, l]) => [id, l.map(i => name + i)]));
}

// ---------------------------------------------------------------------------------------------- changing ----
/** b with input in the slot of an action; an input does one thing, so it goes from where it was. taken: whose it was */
export function assign(b: Binds, id: string, slot: number, input: string): { binds: Binds; taken: string } {
  const part = (i: string) => i.replace(/^(.*a\d+):.*:(-?)[\d.]+$/, '$1$2'), out: Binds = {};
  let taken = '';
  for (const [k, l] of Object.entries(b)) {
    const n = l.map((x, i) => { if (!x || !input || part(x) !== part(input) || (k === id && i === slot)) return x; if (k !== id) taken = k; return ''; });
    if (n.some(Boolean)) out[k] = n;
  }
  const row = [...(out[id] ?? [])]; while (row.length < 2) row.push('');
  row[slot] = input;
  if (row.some(Boolean)) out[id] = row; else delete out[id];
  return { binds: out, taken };
}
const KEYNAMES: Record<string, string> = { ArrowUp: '↑', ArrowDown: '↓', ArrowLeft: '←', ArrowRight: '→', Escape: 'Esc', ShiftLeft: 'L Shift', ShiftRight: 'R Shift', ControlLeft: 'L Ctrl', ControlRight: 'R Ctrl', AltLeft: 'L Alt', AltRight: 'R Alt',
  NumpadAdd: 'Num +', NumpadSubtract: 'Num −', NumpadMultiply: 'Num *', NumpadDivide: 'Num /', NumpadDecimal: 'Num .', NumpadEnter: 'Num Enter', Comma: ',', Period: '.', Slash: '/', Semicolon: ';', Quote: "'", BracketLeft: '[', BracketRight: ']',
  Backslash: '\\', Backquote: '`', Minus: '−', Equal: '=', PageUp: 'Page Up', PageDown: 'Page Down', CapsLock: 'Caps Lock' };
const PADNAMES = ['A', 'B', 'X', 'Y', 'LB', 'RB', 'LT', 'RT', 'View', 'Menu', 'L stick', 'R stick', 'Pad ↑', 'Pad ↓', 'Pad ←', 'Pad →', 'Home'];
/** letters: what the keys of this keyboard have on them (navigator.keyboard, Chrome only) */
export function inputName(input: string, dev: Device, letters?: Map<string, string>): string {
  if (!input) return '';
  if (dev === 'keyboard') return letters?.get(input)?.toUpperCase().trim() || KEYNAMES[input] || input.replace(/^(Key|Digit)/, '').replace(/^Numpad/, 'Num ');
  const i = input.replace(/^.*#/, ''), b = /^b(\d+)$/.exec(i), h = /^h\d+([udlr])$/.exec(i), a = /^a(\d+):(-?[\d.]+):(-?[\d.]+)$/.exec(i);
  if (h) return 'Pad ' + { u: '↑', d: '↓', l: '←', r: '→' }[h[1] as 'u'];
  if (b) return dev === 'pad' ? PADNAMES[+b[1]] ?? `Button ${+b[1] + 1}` : `Button ${+b[1] + 1}`;
  if (!a) return input;
  const plus = +a[3] > +a[2];
  if (dev === 'pad' && +a[1] < 4) return (+a[1] < 2 ? 'Stick ' : 'R stick ') + (+a[1] % 2 ? plus ? '↓' : '↑' : plus ? '→' : '←');
  return Math.abs(+a[2]) > 0.6 ? `Pedal ${+a[1] + 1}` : `Axis ${+a[1] + 1} ${plus ? '+' : '−'}`;
}
/** keys that cannot be a control: the browser or the system has them, whatever the page does */
export const keyRefused = (code: string) => /^(Meta|OS|F11$|PrintScreen|ContextMenu|Fn)/.test(code) || !code;
