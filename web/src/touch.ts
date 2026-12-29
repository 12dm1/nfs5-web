// nfs5-web: on-screen driving controls for touch screens (phones, tablets). Shown only while driving (the game's pad mode 2) and
// only on a touch screen (touchScreen below; ?touch=1 forces them, ?touch=0 hides them), and not while a real pad is in use. They
// act as a second pad (input.ts touchPad), merged with a real one by the same code: steering from a thumb stick on the
// left, gas and brake on the right, hand brake, gears, camera, look back, reset, pause. CTRL1: the player may choose the size, the side,
// two buttons or the phone's lean to steer with, and more buttons (controls.ts Touch, touch-layout.ts).
// In the menus and the race menu a tap is a click on the picture (input.ts).
import { controls, touchPad, padState } from './input';
import { TOUCH, actionOf, type Touch } from './controls';
import { askLean, layout, lean, leanSteer, spotCss, type Spot } from './touch-layout';

const STEER_RANGE = 0.11;     // thumb travel for full lock, of the screen's height (unit())
const STEER_DEAD = 0.04;
/** the screen's unit --u in the CSS: 1 % of the height, less on an upright screen, whose width must hold two columns and the stick */
const unit = () => Math.min(innerHeight, 1.15 * innerWidth) / 100;
const PAD_IDLE_MS = 8000;     // a real pad that has not moved for this long gives the screen back to the touch controls

const CSS = `
#touch { position: fixed; inset: 0; z-index: 10; pointer-events: none; user-select: none; -webkit-user-select: none; touch-action: none; display: none;
  --u: calc(min(1vh, 1.15vw) * var(--size, 1)); --top: calc(2.5*var(--u)); }
#touch.on { display: block; }
#touch .t { position: absolute; pointer-events: auto; touch-action: none; display: flex; align-items: center; justify-content: center;
  border: 2px solid rgba(255,255,255,.45); background: rgba(20,20,20,.28); color: rgba(255,255,255,.85); border-radius: calc(2.2*var(--u));
  font: 600 calc(2.6*var(--u)) system-ui, sans-serif; letter-spacing: .05em; -webkit-tap-highlight-color: transparent; box-sizing: border-box; }
#touch .t.down { background: rgba(255,255,255,.35); border-color: rgba(255,255,255,.9); }
#touch .round { border-radius: 50%; }
#touch #steer { left: 0; bottom: 0; width: 46vw; height: min(78*var(--u), 78vh); border: none; background: none; border-radius: 0; }
#touch.swap #steer { left: auto; right: 0; }
#touch #steer .hint { position: absolute; left: 50%; bottom: 22%; transform: translate(-50%, 50%); width: calc(30*var(--u)); height: calc(30*var(--u));
  border-radius: 50%; border: 2px dashed rgba(255,255,255,.3); display: flex; align-items: center; justify-content: space-between;
  padding: 0 calc(3*var(--u)); box-sizing: border-box; font-size: calc(4*var(--u)); color: rgba(255,255,255,.5); }
#touch #steer.active .hint { display: none; }
#touch .base, #touch .knob { position: absolute; border-radius: 50%; transform: translate(-50%, -50%); display: none; pointer-events: none; }
#touch .base { width: calc(26*var(--u)); height: calc(26*var(--u)); border: 2px solid rgba(255,255,255,.35); background: rgba(20,20,20,.2); }
#touch .knob { width: calc(11*var(--u)); height: calc(11*var(--u)); background: rgba(255,255,255,.45); }
#touch #steer.active .base, #touch #steer.active .knob { display: block; }
/* a screen about as wide as high, or higher: the small buttons under the two of touchbar.ts, which are in the middle */
@media (max-aspect-ratio: 5/4) { #touch { --top: calc(46px + env(safe-area-inset-top)); } }
`;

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
  const held = new Map<number, Spot>();
  const els = new Map<string, HTMLElement>();
  let set: Touch = TOUCH, leanAt = -1e9, leanNow = 0;
  const update = () => {
    let act = 0;
    const ids = new Set([...held.values()].map(b => b.id));
    for (const b of held.values()) if (b.act) act |= 1 << actionOf(b.act)!.bit!;
    touchPad.act = act; touchPad.pause = ids.has('pause'); touchPad.rt = +ids.has('gas'); touchPad.lt = +ids.has('brake');
    if (set.steer === 'arrows') touchPad.lx = +ids.has('tright') - +ids.has('tleft');
    for (const [id, e] of els) e.classList.toggle('down', ids.has(id));
  };
  const build = () => {
    held.clear();
    for (const e of els.values()) e.remove();
    els.clear();
    root.style.setProperty('--size', String(set.size / 100)); root.style.opacity = String(set.vis / 100); root.classList.toggle('swap', set.swap);
    const spots = layout(set);
    for (const b of spots) {
      const e = document.createElement('div');
      e.id = b.id; e.className = 't ' + (b.top ? 'top' : ''); e.textContent = b.label; e.style.cssText = spotCss(b, '1vw');
      e.addEventListener('pointerdown', ev => { ev.preventDefault(); e.setPointerCapture(ev.pointerId); held.set(ev.pointerId, b); update(); });
      const arrow = b.id === 'tleft' || b.id === 'tright';
      const up = (ev: PointerEvent) => { const h = held.get(ev.pointerId)?.id; if (h && (h === b.id || arrow && (h === 'tleft' || h === 'tright'))) { held.delete(ev.pointerId); update(); } };
      // one thumb steers both ways: it slides from one arrow to the other without being lifted
      if (arrow) e.addEventListener('pointermove', ev => {
        if (!held.has(ev.pointerId)) return;
        const l = els.get('tleft')!.getBoundingClientRect(), r = els.get('tright')!.getBoundingClientRect();
        const to = ev.clientX * 2 < (l.left + l.right + r.left + r.right) / 2 ? 'tleft' : 'tright';
        if (held.get(ev.pointerId)!.id !== to) { held.set(ev.pointerId, spots.find(x => x.id === to)!); update(); }
      });
      e.addEventListener('pointerup', up); e.addEventListener('pointercancel', up); e.addEventListener('lostpointercapture', up);
      root.appendChild(e); els.set(b.id, e);
    }
    touchPad.digital = set.steer === 'arrows';
  };
  // the phone's lean. No sensor, or not allowed: the stick is there instead
  window.addEventListener('deviceorientation', e => {
    if (e.beta === null || e.gamma === null) return;
    leanAt = performance.now(); leanNow = leanSteer(lean(e.beta, e.gamma, screen.orientation?.angle ?? 0));
  });
  window.addEventListener('touchend', () => { if (controls.driver.kept.touch?.steer === 'tilt' && performance.now() - leanAt > 1000) askLean(); });

  // the stick: where the thumb lands is the centre, sideways is the wheel
  const steer = document.createElement('div'); steer.id = 'steer'; steer.className = 't';
  steer.innerHTML = '<div class="hint"><span>◀</span><span>▶</span></div><div class="base"></div><div class="knob"></div>';
  const base = steer.querySelector('.base') as HTMLElement, knob = steer.querySelector('.knob') as HTMLElement;
  let stickId: number | null = null, x0 = 0, y0 = 0;
  const setSteer = (x: number, y: number) => {
    const r = STEER_RANGE * 100 * unit() * set.size / 100;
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
    touchPad.act = 0; touchPad.pause = false; touchPad.lx = 0; touchPad.rt = 0; touchPad.lt = 0;
    update();
  };
  // a phone vibrates on impacts while its screen drives (input.ts passes the game's rumble on)
  padState.rumble = ms => { if (touchPad.active && navigator.vibrate) navigator.vibrate(Math.max(15, Math.min(200, ms | 0))); };

  let shown = false, leaned = false;
  const tick = () => {
    requestAnimationFrame(tick);
    const now = performance.now(), show = touchScreen.on && padState.mode === 2 && now - padState.padAt > PAD_IDLE_MS, want = controls.driver.kept.touch ?? TOUCH;
    if (want !== set || !els.size) { releaseAll(); set = want; build(); }
    const leans = set.steer === 'tilt' && now - leanAt < 1000;
    steer.hidden = set.steer === 'arrows' || leans; steer.style.display = steer.hidden ? 'none' : '';
    if (leans && show) touchPad.lx = leanNow;
    else if (set.steer === 'tilt' && leaned) touchPad.lx = 0;      // the sensor went: no turn stays
    leaned = leans;
    if (show === shown) return;
    shown = show;
    root.classList.toggle('on', show);
    touchPad.active = show;
    if (!show) releaseAll();
  };
  requestAnimationFrame(tick);
}
