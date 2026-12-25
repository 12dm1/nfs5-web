// nfs5-web: on-screen driving controls for touch screens (phones, tablets). Shown only while driving (the game's pad mode 2) and
// only on a touch screen (touchScreen below; ?touch=1 forces them, ?touch=0 hides them), and not while a real pad is in use. They
// act as a second pad (input.ts touchPad), merged with a real one by the same code: steering from a thumb stick on the
// left, gas and brake on the right, hand brake, gears, camera, look back, reset, pause.
// In the menus and the race menu a tap is a click on the picture (input.ts).
import { touchPad, padState } from './input';

// Gamepad API standard mapping bits, as runtime/pu_ext.c pu_pad_input reads them
const BIT = { A: 0, B: 1, X: 2, Y: 3, LB: 4, RB: 5, START: 9 };
const STEER_RANGE = 0.11;     // thumb travel for full lock, of the screen's height (unit())
const STEER_DEAD = 0.04;
/** the screen's unit --u in the CSS: 1 % of the height, less on an upright screen, whose width must hold two columns and the stick */
const unit = () => Math.min(innerHeight, 1.15 * innerWidth) / 100;
const PAD_IDLE_MS = 8000;     // a real pad that has not moved for this long gives the screen back to the touch controls

const CSS = `
#touch { position: fixed; inset: 0; z-index: 10; pointer-events: none; user-select: none; -webkit-user-select: none; touch-action: none; display: none; --u: min(1vh, 1.15vw); }
#touch.on { display: block; }
#touch .t { position: absolute; pointer-events: auto; touch-action: none; display: flex; align-items: center; justify-content: center;
  border: 2px solid rgba(255,255,255,.45); background: rgba(20,20,20,.28); color: rgba(255,255,255,.85); border-radius: calc(2.2*var(--u));
  font: 600 calc(2.6*var(--u)) system-ui, sans-serif; letter-spacing: .05em; -webkit-tap-highlight-color: transparent; box-sizing: border-box; }
#touch .t.down { background: rgba(255,255,255,.35); border-color: rgba(255,255,255,.9); }
#touch .round { border-radius: 50%; }
#touch #steer { left: 0; bottom: 0; width: 46vw; height: calc(78*var(--u)); border: none; background: none; border-radius: 0; }
#touch #steer .hint { position: absolute; left: 50%; bottom: 22%; transform: translate(-50%, 50%); width: calc(30*var(--u)); height: calc(30*var(--u));
  border-radius: 50%; border: 2px dashed rgba(255,255,255,.3); display: flex; align-items: center; justify-content: space-between;
  padding: 0 calc(3*var(--u)); box-sizing: border-box; font-size: calc(4*var(--u)); color: rgba(255,255,255,.5); }
#touch #steer.active .hint { display: none; }
#touch .base, #touch .knob { position: absolute; border-radius: 50%; transform: translate(-50%, -50%); display: none; pointer-events: none; }
#touch .base { width: calc(26*var(--u)); height: calc(26*var(--u)); border: 2px solid rgba(255,255,255,.35); background: rgba(20,20,20,.2); }
#touch .knob { width: calc(11*var(--u)); height: calc(11*var(--u)); background: rgba(255,255,255,.45); }
#touch #steer.active .base, #touch #steer.active .knob { display: block; }
#touch #gas { right: 3vw; bottom: calc(5*var(--u)); width: calc(19*var(--u)); height: calc(38*var(--u)); }
#touch #brake { right: calc(3vw + 22*var(--u)); bottom: calc(5*var(--u)); width: calc(19*var(--u)); height: calc(26*var(--u)); }
#touch #hand { right: calc(3vw + 22*var(--u)); bottom: calc(34*var(--u)); width: calc(19*var(--u)); height: calc(11*var(--u)); font-size: calc(2.2*var(--u)); }
#touch #up { right: 3vw; bottom: calc(46*var(--u)); width: calc(19*var(--u)); height: calc(11*var(--u)); }
#touch #downg { right: calc(3vw + 22*var(--u)); bottom: calc(48*var(--u)); width: calc(19*var(--u)); height: calc(9*var(--u)); }
#touch .top { top: calc(2.5*var(--u)); width: calc(11*var(--u)); height: calc(8*var(--u)); font-size: calc(2*var(--u)); }
#touch #pause { right: 2vw; }
#touch #cam { right: calc(2vw + 13*var(--u)); }
#touch #look { right: calc(2vw + 26*var(--u)); }
#touch #reset { right: calc(2vw + 39*var(--u)); }
/* a screen about as wide as high, or higher: the small buttons under the two of touchbar.ts, which are in the middle */
@media (max-aspect-ratio: 5/4) { #touch .top { top: calc(46px + env(safe-area-inset-top)); } }
`;

interface Btn { id: string; label: string; cls?: string; bit?: number; rt?: boolean; lt?: boolean }
const BUTTONS: Btn[] = [
  { id: 'gas', label: 'GAS', rt: true },
  { id: 'brake', label: 'BRAKE', lt: true },
  { id: 'hand', label: 'HAND BRAKE', bit: BIT.A },
  { id: 'up', label: 'GEAR +', bit: BIT.RB },
  { id: 'downg', label: 'GEAR −', bit: BIT.LB },
  { id: 'pause', label: '❚❚', cls: 'top', bit: BIT.START },
  { id: 'cam', label: 'CAMERA', cls: 'top', bit: BIT.B },
  { id: 'look', label: 'LOOK', cls: 'top', bit: BIT.X },
  { id: 'reset', label: 'RESET', cls: 'top', bit: BIT.Y },
];

/** Is the player's hand on a touch screen? Always on a phone or tablet (primary pointer coarse); on a laptop with a touch screen
 * from a finger on the page until the mouse moves or a key of the real keyboard goes down. */
export const touchScreen = { on: false, changed: [] as (() => void)[] };
{
  const force = new URLSearchParams(location.search).get('touch'), coarse = matchMedia('(pointer: coarse)');
  const set = (on: boolean) => { if (on !== touchScreen.on) { touchScreen.on = on; for (const f of touchScreen.changed) f(); } };
  if (force === '1' || force === '0') touchScreen.on = force === '1';
  else {
    let touched = -1e9;
    touchScreen.on = coarse.matches;
    coarse.addEventListener('change', () => set(coarse.matches));
    window.addEventListener('pointerdown', e => { if (e.pointerType === 'touch') { touched = performance.now(); set(true); } }, { capture: true });
    // (a mouse that lies still gets events too, when the page under it changes)
    window.addEventListener('pointermove', e => { if (e.pointerType === 'mouse' && (e.movementX || e.movementY) && performance.now() - touched > 1000) set(coarse.matches); }, { capture: true });
    window.addEventListener('keydown', e => { if (e.isTrusted) set(coarse.matches); }, { capture: true });
  }
}

export function attachTouch() {
  const style = document.createElement('style'); style.textContent = CSS; document.head.appendChild(style);
  const root = document.createElement('div'); root.id = 'touch';
  root.addEventListener('contextmenu', e => e.preventDefault());
  document.body.appendChild(root);

  // which button each finger holds; the stick has its own finger
  const held = new Map<number, Btn>();
  const els = new Map<string, HTMLElement>();
  const update = () => {
    let bits = 0, rt = 0, lt = 0;
    for (const b of held.values()) { if (b.bit !== undefined) bits |= 1 << b.bit; if (b.rt) rt = 1; if (b.lt) lt = 1; }
    touchPad.buttons = bits; touchPad.rt = rt; touchPad.lt = lt;
    for (const b of BUTTONS) els.get(b.id)!.classList.toggle('down', [...held.values()].includes(b));
  };
  for (const b of BUTTONS) {
    const e = document.createElement('div');
    e.id = b.id; e.className = 't ' + (b.cls ?? ''); e.textContent = b.label;
    e.addEventListener('pointerdown', ev => { ev.preventDefault(); e.setPointerCapture(ev.pointerId); held.set(ev.pointerId, b); update(); });
    const up = (ev: PointerEvent) => { if (held.get(ev.pointerId) === b) { held.delete(ev.pointerId); update(); } };
    e.addEventListener('pointerup', up); e.addEventListener('pointercancel', up); e.addEventListener('lostpointercapture', up);
    root.appendChild(e); els.set(b.id, e);
  }

  // the stick: where the thumb lands is the centre, sideways is the wheel
  const steer = document.createElement('div'); steer.id = 'steer'; steer.className = 't';
  steer.innerHTML = '<div class="hint"><span>◀</span><span>▶</span></div><div class="base"></div><div class="knob"></div>';
  const base = steer.querySelector('.base') as HTMLElement, knob = steer.querySelector('.knob') as HTMLElement;
  let stickId: number | null = null, x0 = 0, y0 = 0;
  const setSteer = (x: number, y: number) => {
    const r = STEER_RANGE * 100 * unit();
    let v = Math.max(-1, Math.min(1, (x - x0) / r));
    if (Math.abs(v) < STEER_DEAD) v = 0;
    touchPad.lx = v;
    const box = steer.getBoundingClientRect();
    knob.style.left = (x0 - box.left + v * r) + 'px'; knob.style.top = (y0 - box.top) + 'px';
    void y;
  };
  steer.addEventListener('pointerdown', ev => {
    ev.preventDefault();
    if (stickId !== null) return;
    stickId = ev.pointerId; steer.setPointerCapture(ev.pointerId);
    x0 = ev.clientX; y0 = ev.clientY;
    const box = steer.getBoundingClientRect();
    base.style.left = (x0 - box.left) + 'px'; base.style.top = (y0 - box.top) + 'px';
    steer.classList.add('active');
    setSteer(ev.clientX, ev.clientY);
  });
  steer.addEventListener('pointermove', ev => { if (ev.pointerId === stickId) setSteer(ev.clientX, ev.clientY); });
  const stickUp = (ev: PointerEvent) => {
    if (ev.pointerId !== stickId) return;
    stickId = null; touchPad.lx = 0; steer.classList.remove('active');
  };
  steer.addEventListener('pointerup', stickUp); steer.addEventListener('pointercancel', stickUp); steer.addEventListener('lostpointercapture', stickUp);
  root.insertBefore(steer, root.firstChild);

  const releaseAll = () => {
    held.clear(); stickId = null; steer.classList.remove('active');
    touchPad.buttons = 0; touchPad.lx = 0; touchPad.rt = 0; touchPad.lt = 0;
    update();
  };
  // a phone vibrates on impacts while its screen drives (input.ts passes the game's rumble on)
  padState.rumble = ms => { if (touchPad.active && navigator.vibrate) navigator.vibrate(Math.max(15, Math.min(200, ms | 0))); };

  let shown = false;
  const tick = () => {
    requestAnimationFrame(tick);
    const show = touchScreen.on && padState.mode === 2 && performance.now() - padState.padAt > PAD_IDLE_MS;
    if (show === shown) return;
    shown = show;
    root.classList.toggle('on', show);
    touchPad.active = show;
    if (!show) releaseAll();
  };
  requestAnimationFrame(tick);
}
