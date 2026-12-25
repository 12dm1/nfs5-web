// The on-screen keyboard of phones and tablets, drawn by the page (the phone's own keyboard is never asked for: it opened by
// itself, covered half of a landscape screen and has no Esc, arrows or F keys). The button at the top of the screen
// (touchbar.ts) opens and closes it, nothing else does, but for one case: a race that starts closes it.
// Its keys are real keys for the game (input.ts screenKeys): down while the finger is on them, several at once, past or
// through the focus layer as a keyboard's. A finger on it never reaches the canvas: no click, no cursor move, and the page's
// focus stays where it was (preventDefault), so the field keeps its caret and no held key is let go.
// Menus: along the bottom, and the picture moves up as far as the field typed in needs (follow). While driving: at the top,
// half transparent, beside the gas and brake column (touch.ts), so the other fingers go on driving.
//
// The text fields are found as KB1's focus research found them (docs/research/KB1-menu-focus.md on main): the
// frontend 0065B928, its layer vector +0xD8, the top layer's window, its children vector +0x10C, panels +0x14C,
// the position block +0xE0 (+0x38/+0x3C), the rectangle +0xF8..+0x104, hidden/disabled flags 0x30 at +0x10C.
import { screenKeys, padState } from './input';
import { readFocusPage, readRaceFocusPage } from './focus-page';

const INPUT_VTABLES = new Set([0x005b60ac /* FEInputBox */, 0x005b59e4 /* character-vector input */, 0x005b5ac8 /* chat input */]);
const PANEL_VTABLES = new Set([0x005b6358, 0x005b6600]);

interface Rect { x: number; y: number; w: number; h: number; vt?: number; cmd?: string }

/** The visible text fields of the top frontend layer, in 640x480 frontend coordinates; [] when anything looks off. */
/** all = every visible child with its vtable and button command (tests) */
export function readTextFields(buffer: ArrayBufferLike, all = false): Rect[] {
  const m = new DataView(buffer);
  const ok = (p: number, n: number) => p >= 0x10000 && p <= m.byteLength - n;
  const u = (p: number) => ok(p, 4) ? m.getUint32(p, true) : 0;
  const i = (p: number) => ok(p, 4) ? m.getInt32(p, true) : 0;
  const fe = u(0x0065b928), layers = u(fe + 0xd8);
  if (!ok(fe, 0xdc) || !ok(layers, 8)) return [];
  const first = u(layers), last = u(layers + 4);
  if (last <= first || last - first > 32 || (last - first) % 4) return [];
  const layer = u(last - 4), win = u(layer);
  if (!ok(layer, 8) || u(layer + 4) || !ok(win, 0x110)) return [];
  const out: Rect[] = [], seen = new Set<number>();
  const walk = (owner: number, px: number, py: number, depth: number) => {
    if (depth > 8 || seen.has(owner) || !ok(owner, 0x110)) return;
    seen.add(owner);
    const vec = u(owner + 0x10c), begin = u(vec), end = u(vec + 4), origin = u(owner + 0xe0);
    if (!ok(vec, 8) || end < begin || end - begin > 4096 || (end - begin) % 4 || !ok(origin, 0x40)) return;
    const ox = px + i(origin + 0x38), oy = py + i(origin + 0x3c);
    for (let p = begin; p < end; p += 4) {
      const obj = u(p);
      if (!ok(obj, 0x114)) continue;
      const vt = u(obj), pos = u(obj + 0xe0);
      if (u(obj + 0x10c) & 0x30 || !ok(pos, 0x40)) continue;
      if (PANEL_VTABLES.has(vt) && ok(obj, 0x150)) { walk(u(obj + 0x14c), ox + i(pos + 0x38), oy + i(pos + 0x3c), depth + 1); continue; }
      if (!all && !INPUT_VTABLES.has(vt)) continue;
      const x = ox + i(pos + 0x38) + i(obj + 0xf8), y = oy + i(pos + 0x3c) + i(obj + 0xfc);
      const w = i(obj + 0x100) - i(obj + 0xf8), h = i(obj + 0x104) - i(obj + 0xfc);
      if (!(w > 0 && h > 0 && x >= 0 && y >= 0 && x + w <= 640 && y + h <= 480)) continue;
      if (!all) { out.push({ x, y, w, h }); continue; }
      let cmd = '';
      const at = u(obj + 0x148), a = u(at + 0x3c), b = u(at + 0x40);
      if (ok(obj, 0x14c) && ok(at, 0x44) && b >= a && b - a <= 64 && ok(a, b - a)) for (let k = a; k < b; k++) cmd += String.fromCharCode(m.getUint8(k));
      out.push({ x, y, w, h, vt, cmd });
    }
  };
  walk(win, 0, 0, 0);
  return out;
}

// ---- the keys. A row is a list of keys: "a" = the character, "Name" = a key of NAMED, both with ":<width>" (1 when left out),
// "|:<width>" = a gap. Characters with a key of their own on a US keyboard are that key (the race's controls may be set to it),
// the others only the character. The menus' fonts have Latin letters only.
const CODES: Record<string, string> = { '-': 'Minus', '=': 'Equal', '[': 'BracketLeft', ']': 'BracketRight', ';': 'Semicolon', "'": 'Quote', '`': 'Backquote', '\\': 'Backslash', ',': 'Comma', '.': 'Period', '/': 'Slash' };
const NAMED: Record<string, [label: string, code: string]> = {
  Esc: ['Esc', 'Escape'], Tab: ['Tab', 'Tab'], Back: ['⌫', 'Backspace'], Enter: ['Enter', 'Enter'], Space: ['Space', 'Space'],
  Left: ['◀', 'ArrowLeft'], Right: ['▶', 'ArrowRight'], Up: ['▲', 'ArrowUp'], Down: ['▼', 'ArrowDown'],
  Ins: ['Ins', 'Insert'], Del: ['Del', 'Delete'], Home: ['Home', 'Home'], End: ['End', 'End'], PgUp: ['PgUp', 'PageUp'], PgDn: ['PgDn', 'PageDown'],
  Shift: ['Shift', ''], Page: ['', ''],
};
for (let n = 1; n <= 12; n++) NAMED['F' + n] = ['F' + n, 'F' + n];
const REPEATS = new Set(['Backspace', 'Delete', 'ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown']);
/** [letters, symbols and function keys] for a screen wider than high and for the other */
const WIDE = [[
  'Esc:1.2 1 2 3 4 5 6 7 8 9 0 Back:1.2',
  'Tab:1.2 q w e r t y u i o p -:1.2',
  '|:.6 a s d f g h j k l ! Enter:1.8',
  'Shift:1.4 z x c v b n m , . Up /',
  'Page:1.4 @ _ Space:5 ? Left Down Right',
], [
  'Esc:1.2 F1:.833 F2:.833 F3:.833 F4:.833 F5:.833 F6:.833 F7:.833 F8:.833 F9:.833 F10:.833 F11:.833 F12:.833 Back:1.2',
  '! @ # $ % & * ( ) + = ~',
  '` ^ ; : \' " [ ] { } \\ -',
  'Tab:1.4 Ins:1.5 Del:1.5 Home:1.5 End:1.5 PgUp:1.5 PgDn:1.5 Up /',
  'Page:1.4 < > Space:3.2 Enter:1.8 ? Left Down Right',
]];
const TALL = [[
  'Esc:1.5 Tab:1.5 Left Up Down Right ? ! /',
  '1 2 3 4 5 6 7 8 9 0',
  'q w e r t y u i o p',
  '|:.5 a s d f g h j k l |:.5',
  'Shift:1.5 z x c v b n m Back:1.5',
  'Page:1.5 @ Space:3.5 . - Enter:2',
], [
  'Esc:1.5 Ins Del Home:1.5 End PgUp:1.5 PgDn:1.5',
  'F1 F2 F3 F4 F5 F6',
  'F7 F8 F9 F10 F11 F12',
  '! @ # $ % & * ( ) _',
  '+ = / \\ ; : \' " [ ]',
  'Page:1.5 , Space:3 . Back:1.5 Enter:2',
]];
const HOLD = 150;                                     // a key stays down this long at least: the race polls the keys once a frame
const REPEAT_DELAY = 400, REPEAT_PERIOD = 70;

const CSS = `
#softkb { position: fixed; z-index: 14; display: none; box-sizing: border-box; user-select: none; -webkit-user-select: none; -webkit-touch-callout: none;
  touch-action: none; -webkit-tap-highlight-color: transparent; font: 600 17px system-ui, sans-serif; color: #e8e6e3; --kh: clamp(28px, 10.4vh, 50px);
  left: 0; right: 0; bottom: 0; background: rgba(16, 17, 20, .96); border-top: 2px solid #c8102e;
  padding: 3px max(3px, env(safe-area-inset-right)) max(3px, env(safe-area-inset-bottom)) max(3px, env(safe-area-inset-left)); }
#softkb.on { display: block; }
#softkb .page { display: none; max-width: 940px; margin: 0 auto; }
#softkb .page.on { display: block; }
#softkb .row { display: flex; }
#softkb .k { height: var(--kh); min-width: 0; padding: 2px; box-sizing: border-box; position: relative; }
#softkb .k i { display: flex; align-items: center; justify-content: center; height: 100%; font-style: normal; border-radius: 4px; box-sizing: border-box;
  background: linear-gradient(#43464d, #33363c); border-bottom: 2px solid rgba(0, 0, 0, .55); pointer-events: none; overflow: hidden; }
#softkb .k.fn i { background: linear-gradient(#2b2d32, #202226); font-size: 13px; font-weight: 700; }
#softkb .k.lit i { background: #c8102e; color: #fff; }
#softkb .k.down i { background: #ffcc00; color: #000; }
#softkb .k.gap i { visibility: hidden; }
@media (orientation: portrait) { #softkb { --kh: clamp(38px, 5.6vh, 56px); } #softkb .k.fn i { font-size: 12px; } }
#softkb.drive { --kh: clamp(26px, 8vh, 44px); bottom: auto; border: 0; border-radius: 6px; padding: 3px; background: rgba(16, 17, 20, .35); opacity: .72;
  top: max(44px, 11.5vh); left: max(8px, env(safe-area-inset-left)); right: calc(41vh + 3vw + 8px); }
@media (max-aspect-ratio: 5/4) { #softkb.drive { --kh: clamp(32px, 4.6vh, 48px); top: calc(56px + 9.2vw + env(safe-area-inset-top)); left: 4px; right: 4px; } }
`;

interface Key { el: HTMLElement; char: string; code: string; name: string; label: HTMLElement }
interface Held { key: Key; code: string; at: number; timer: number }

export interface SoftKeyboard { readonly open: boolean; toggle(): void; hide(): void }

export function attachSoftKeyboard(memory: WebAssembly.Memory, canvas: HTMLElement, changed: () => void): SoftKeyboard {
  // tests (web/tools/softkb_test.mjs, menu_walk.mjs): the fields the page sees
  (globalThis as unknown as Record<string, unknown>).nfs5TextFields = (all = false) => readTextFields(memory.buffer, all);

  let root: HTMLElement | null = null, open = false, wide = false, symbols = false, lastMode = -1, watch = 0;
  let shift: 'off' | 'once' | 'lock' = 'off', shiftAt = -1e9;
  let pages: HTMLElement[] = [], keys: Key[] = [];
  const held = new Map<number, Held>();
  const rising = new Map<string, number>();           // keys whose finger left before HOLD: the timer of their key-up

  const paint = () => {
    pages.forEach((p, n) => p.classList.toggle('on', n === +symbols));
    for (const k of keys) {
      if (/^[a-z]$/.test(k.char)) k.label.textContent = shift === 'off' ? k.char : k.char.toUpperCase();
      if (k.name === 'Shift') { k.el.classList.toggle('lit', shift !== 'off'); k.label.textContent = shift === 'lock' ? 'CAPS' : 'Shift'; }
    }
  };
  const build = () => {
    releaseAll();
    if (!root) {
      const style = document.createElement('style'); style.textContent = CSS; document.head.appendChild(style);
      root = document.createElement('div'); root.id = 'softkb';
      // the finger's events stop here: no emulated mouse events, no focus change, no selection
      for (const t of ['touchstart', 'touchmove', 'touchend', 'mousedown', 'contextmenu']) root.addEventListener(t, e => e.preventDefault(), { passive: false });
      root.addEventListener('pointerdown', press);
      document.body.appendChild(root);
    }
    wide = innerWidth > innerHeight; keys = [];
    pages = (wide ? WIDE : TALL).map((rows, page) => {
      const box = document.createElement('div'); box.className = 'page';
      for (const text of rows) {
        const line = document.createElement('div'); line.className = 'row';
        for (const token of text.split(' ')) {
          const at = token.lastIndexOf(':'), name = at > 0 ? token.slice(0, at) : token, width = at > 0 ? token.slice(at + 1) : '1';
          const named = NAMED[name], el = document.createElement('div'), label = document.createElement('i');
          el.className = 'k' + (named ? ' fn' : name === '|' ? ' gap' : ''); el.style.flex = `${width} 1 0`;
          label.textContent = name === 'Page' ? (page ? 'ABC' : 'F1 #+') : named ? named[0] : name;
          el.dataset.k = name; el.appendChild(label); line.appendChild(el);
          if (name !== '|') keys.push({ el, label, name, char: named ? (name === 'Space' ? ' ' : '') : name,
            code: named ? named[1] : /[a-z]/.test(name) ? 'Key' + name.toUpperCase() : /[0-9]/.test(name) ? 'Digit' + name : CODES[name] ?? '' });
        }
        box.appendChild(line);
      }
      return box;
    });
    root.replaceChildren(...pages);
    paint();
  };

  const up = (h: Held) => {
    clearTimeout(h.timer);
    h.key.el.classList.remove('down');
    if (!h.code) return;
    rising.set(h.code, window.setTimeout(() => { rising.delete(h.code); screenKeys.up(h.code); }, Math.max(0, HOLD - (performance.now() - h.at))));
  };
  const releaseAll = () => { for (const h of held.values()) up(h); held.clear(); };
  function press(e: PointerEvent) {
    e.preventDefault();
    if (e.pointerType === 'mouse' && e.button) return;
    const el = (e.target as HTMLElement).closest?.('.k'), key = keys.find(k => k.el === el);
    if (!key) return;
    const h: Held = { key, code: key.code, at: performance.now(), timer: 0 };
    held.set(e.pointerId, h);
    key.el.classList.add('down');
    if (key.name === 'Page') { symbols = !symbols; paint(); return; }
    if (key.name === 'Shift') {                       // one letter; twice quickly = until it is tapped again
      const now = performance.now();
      shift = shift === 'once' && now - shiftAt < 400 ? 'lock' : shift === 'off' ? 'once' : 'off';
      shiftAt = now; paint(); return;
    }
    const shifted = shift !== 'off', ch = shifted ? key.char.toUpperCase() : key.char;
    if (!h.code) { screenKeys.char(ch); return; }
    const late = rising.get(h.code);                  // the same key again before its key-up went out
    if (late !== undefined) { clearTimeout(late); rising.delete(h.code); screenKeys.up(h.code); }
    screenKeys.down(h.code, ch, shifted, false);
    if (REPEATS.has(h.code)) {
      const again = () => { screenKeys.down(h.code, '', shifted, true); h.timer = window.setTimeout(again, REPEAT_PERIOD); };
      h.timer = window.setTimeout(again, REPEAT_DELAY);
    }
    if (shift === 'once' && (/^[a-z]$/.test(key.char) || key.name === 'Tab')) { shift = 'off'; paint(); }
  }
  // on the window: a key's page may be hidden by the time its finger leaves
  const release = (e: PointerEvent) => { const h = held.get(e.pointerId); if (h) { held.delete(e.pointerId); up(h); } };
  window.addEventListener('pointerup', release); window.addEventListener('pointercancel', release);

  // the field typed in: the one tapped last, else the lowest one on the page
  let tapX = -1, tapY = -1;
  canvas.addEventListener('pointerdown', e => {
    const r = canvas.getBoundingClientRect();
    tapX = (e.clientX - r.left) / r.width * 640; tapY = (e.clientY - r.top) / r.height * 480;
  });
  /** the picture moves up while the keyboard would cover what is typed in; the taps follow (input.ts reads the canvas's box) */
  const follow = () => {
    let dy = 0;
    if (open && root && padState.mode !== 2) {
      const top = canvas.offsetTop, h = canvas.offsetHeight, room = root.offsetTop - 2;
      if (top + h > room) {
        const all = room - (top + h);                 // the whole picture above the keyboard
        if (top + all >= 0) dy = all;
        else {
          const items = (padState.mode === 1 ? readRaceFocusPage : readFocusPage)(memory.buffer)?.items ?? [], fields = items.filter(i => i.kind === 'input');
          const at = fields.find(f => tapX >= f.x - 4 && tapX < f.x + f.width + 4 && tapY >= f.y - 4 && tapY < f.y + f.height + 4)
            ?? fields.sort((a, b) => b.y - a.y)[0] ?? items.find(i => i.id === screenKeys.focused());
          // a question or a race menu is a small box in the middle: all of it, when it has room under the top bar
          const y0 = Math.min(...items.map(i => i.y)), y1 = Math.max(...items.map(i => i.y + i.height));
          const end = items.length && (y1 - y0 + 8) * h / 480 < room - 44 ? y1 : at ? at.y + at.height : 0;
          dy = Math.max(all, Math.min(0, room - (top + (end + 8) * h / 480)));
        }
      }
    }
    const t = dy ? `translateY(${Math.round(dy)}px)` : '';
    if (canvas.style.transform !== t) canvas.style.transform = t;
  };
  const place = () => {
    if (!open || !root) return;
    if (!canvas.isConnected) { kb.hide(); return; }   // the game has ended
    if (wide !== innerWidth > innerHeight) build();
    const mode = padState.mode;
    if (mode === 2 && lastMode === 0) { lastMode = mode; kb.hide(); return; }   // left open in the menus: not over the start of a race
    lastMode = mode;
    root.classList.toggle('drive', mode === 2);
    follow();
  };
  const kb: SoftKeyboard = {
    get open() { return open; },
    toggle() {
      if (open) { kb.hide(); return; }
      open = true; symbols = false; shift = 'off'; lastMode = padState.mode;
      build();
      root!.classList.add('on');
      place();
      watch = window.setInterval(place, 100);
      changed();
    },
    hide() {
      if (!open) return;
      open = false;
      clearInterval(watch); releaseAll(); follow();
      root!.classList.remove('on');
      changed();
    },
  };
  return kb;
}
