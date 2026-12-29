// CTRL1: the Controls window, over the game (main.ts) and on the PLAY page (play.ts): every key, button, pedal and gear of a race in one place
// (the table: controls.ts). A change counts at once and is kept at once. Design: the user's mock-up of 2026-12-29.
import { GROUPS, OPTIONS, PRESETS, TOUCH, Capture, actionOf, assign, inputName, keyRefused, longName, saveKept, type Binds, type Device, type Driver, type Kept, type Reader, type Touch } from './controls';
import { askLean, layout, spotCss } from './touch-layout';

const CSS = `
#ctl { position: fixed; inset: 0; z-index: 40; display: flex; align-items: center; justify-content: center; padding: 12px; box-sizing: border-box; background: rgba(0,0,0,.66); font: 14px/1.35 system-ui, sans-serif; color: #e8e6e3; cursor: default; user-select: none; -webkit-user-select: none; }
#ctl * { box-sizing: border-box; }
#ctl .w { width: min(1120px, 100%); max-height: 100%; display: flex; flex-direction: column; background: #141416; border: 1px solid #2a2a2d; border-radius: 8px; overflow: hidden; }
#ctl header { display: flex; align-items: center; justify-content: space-between; padding: 12px 12px 4px 24px; }
#ctl h1 { margin: 0; font-size: 24px; font-weight: 900; font-style: italic; text-transform: uppercase; }
#ctl h2 { margin: 0 0 4px; font-size: 14px; font-weight: 700; color: #ffcc00; text-transform: none; letter-spacing: 0; }
#ctl button { font: 600 14px system-ui, sans-serif; color: #e8e6e3; background: #1e1e21; border: 1px solid #3a3a3c; border-radius: 5px; min-height: 36px; padding: 0 14px; cursor: pointer; }
#ctl button:hover { border-color: #6b6967; }
#ctl button:focus-visible, #ctl input:focus-visible { outline: 2px solid #ffcc00; outline-offset: 2px; }
#ctl button.x { width: 44px; height: 44px; padding: 0; border: 0; background: none; color: #aaa7a3; font-size: 28px; line-height: 1; }
#ctl button.on { background: #4a0d18; border-color: #e01b3a; }
#ctl button.go { background: #c8102e; border-color: #c8102e; color: #fff; font-weight: 800; font-size: 16px; min-height: 44px; padding: 0 32px; }
#ctl button.go:hover { background: #ffcc00; border-color: #ffcc00; color: #111; }
#ctl nav { display: flex; align-items: flex-end; gap: 4px; padding: 0 24px; border-bottom: 1px solid #2a2a2d; }
#ctl nav button { display: flex; flex-direction: column; align-items: flex-start; gap: 1px; padding: 8px 18px 10px 14px; border: 0; border-bottom: 3px solid transparent; border-radius: 0; background: none; font-size: 16px; font-weight: 700; color: #b9b6b2; max-width: 260px; }
#ctl nav button small { font-size: 13px; font-weight: 400; color: #aaa7a3; max-width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
#ctl nav button.on { background: none; border-bottom-color: #e01b3a; color: #e8e6e3; }
#ctl nav > span { margin-left: auto; padding-bottom: 14px; font-size: 13px; color: #aaa7a3; }
#ctl .b { flex: 1; min-height: 0; overflow-y: auto; display: flex; gap: 28px; padding: 16px 24px; }
#ctl .side { width: 330px; flex: none; display: flex; flex-direction: column; gap: 14px; }
#ctl .main { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 12px; }
#ctl .bar { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
#ctl .dim { color: #aaa7a3; }
#ctl .cols { display: grid; column-gap: 28px; align-content: start; }
#ctl .col { display: flex; flex-direction: column; gap: 10px; min-width: 0; }
#ctl .r { display: flex; align-items: center; gap: 6px; height: 30px; border-top: 1px solid #242427; }
#ctl .r > span { flex: 1; min-width: 0; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
#ctl .r.lit > span { color: #ffcc00; }
#ctl .r button, #ctl .gate button { min-height: 0; height: 27px; width: 78px; padding: 0 3px; font-size: 13px; border-radius: 4px; border-color: #4a4a4f; background: #0b0b0c; overflow: hidden; white-space: nowrap; }
#ctl .r button.none { border-color: #2f2f33; background: transparent; color: #8f8c88; }
#ctl .r button.wait, #ctl .gate button.wait { border-color: #ffcc00; background: #2b2711; color: #ffcc00; }
#ctl .r button.lit { border-color: #ffcc00; background: #ffcc00; color: #111; }
#ctl footer { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; padding: 10px 24px; border-top: 1px solid #2a2a2d; background: #19191c; }
#ctl footer > div { flex: 1; min-width: 200px; display: flex; align-items: center; gap: 10px; flex-wrap: wrap; color: #b9b6b2; }
#ctl footer > div.wait { color: #ffcc00; }
#ctl label { display: flex; flex-direction: column; gap: 4px; }
#ctl label > span { display: flex; justify-content: space-between; }
#ctl label.c { flex-direction: row; align-items: center; justify-content: space-between; min-height: 32px; }
#ctl input[type=range] { width: 100%; height: 24px; margin: 0; accent-color: #e01b3a; }
#ctl input[type=checkbox] { width: 22px; height: 22px; margin: 0; accent-color: #e01b3a; }
#ctl .meter { height: 10px; margin-top: 4px; background: #2a2a2d; border-radius: 5px; position: relative; overflow: hidden; }
#ctl .meter i { position: absolute; top: 0; bottom: 0; left: 0; width: 0; background: #ffcc00; }
#ctl .gate { position: relative; height: 150px; }
#ctl .gate svg { position: absolute; inset: 0; }
#ctl .gate button { position: absolute; width: 78px; height: 42px; display: flex; flex-direction: column; align-items: center; justify-content: center; font-size: 17px; font-weight: 800; line-height: 1.1; background: #1e1e21; }
#ctl .gate button small { font-size: 13px; font-weight: 500; color: #b9b6b2; }
#ctl .gate button.lit { background: #ffcc00; color: #111; border-color: #ffcc00; } #ctl .gate button.lit small { color: #111; }
#ctl .phone { position: relative; width: 100%; max-width: 620px; aspect-ratio: 19.5/9; border: 6px solid #2f2f33; border-radius: 18px; background: linear-gradient(#3a4652, #23272b 48%, #2d2d30 49%, #1c1c1e); overflow: hidden; container-type: size; }
#ctl .phone > div { position: absolute; inset: 0; --u: calc(min(1cqh, 1.15cqw) * var(--size, 1)); --top: calc(2.5*var(--u)); }
#ctl .phone b { position: absolute; display: flex; align-items: center; justify-content: center; text-align: center; border: 1px solid rgba(255,255,255,.55); background: rgba(20,20,20,.35); color: #fff; border-radius: calc(2.2*var(--u)); line-height: 1; font-weight: 600; }
#ctl .phone b.dash { border-style: dashed; border-radius: 50%; } #ctl .phone b.dash.text { border-radius: calc(3*var(--u)); }
#ctl .pad { position: relative; height: 215px; }
#ctl .pad svg { position: absolute; inset: 0; }
#ctl .pad b { position: absolute; display: flex; align-items: center; justify-content: center; border: 1px solid #5c5c62; background: #3a3a40; color: #fff; font-size: 13px; }
#ctl .pad b.lit { background: #ffcc00; border-color: #ffcc00; color: #111; }
#ctl .setup { flex: 1; display: flex; flex-direction: column; align-items: center; text-align: center; gap: 14px; padding: 10px 0 4px; }
#ctl .setup h3 { margin: 0; font-size: 32px; line-height: 1.1; font-weight: 900; font-style: italic; }
#ctl .setup p { margin: 0; font-size: 16px; color: #b9b6b2; }
#ctl .setup .dots { display: flex; gap: 4px; width: 100%; } #ctl .setup .dots i { flex: 1; height: 4px; border-radius: 2px; background: #2f2f33; } #ctl .setup .dots i.done { background: #e01b3a; } #ctl .setup .dots i.now { background: #ffcc00; }
#ctl .setup .pic { min-height: 200px; display: flex; align-items: center; justify-content: center; gap: 14px; flex-wrap: wrap; }
#ctl .setup .pic button { display: flex; flex-direction: column; gap: 4px; align-items: center; justify-content: center; width: 220px; padding: 20px 12px; font-size: 17px; } #ctl .setup .pic button small { font-weight: 400; color: #b9b6b2; font-size: 14px; }
@media (max-width: 1000px), (max-height: 600px) { #ctl { padding: 0; } #ctl .w { height: 100%; border-radius: 0; } #ctl .b { flex-direction: column; padding: 12px 16px; } #ctl .side { width: 100%; } #ctl .main { flex: none; } #ctl .cols { grid-template-columns: 1fr !important; } #ctl nav > span { display: none; } }
`;
// the drawing of a standard pad: button number (or axis), x, y, width, height, radius, what is on it
const PADPIC: [string, number, number, number, number, number, string][] = [['b6', 50, 2, 46, 18, 5, 'LT'], ['b7', 204, 2, 46, 18, 5, 'RT'], ['b4', 46, 23, 54, 14, 5, 'LB'], ['b5', 200, 23, 54, 14, 5, 'RB'], ['b10', 72, 62, 32, 32, 18, 'LS'], ['b11', 166, 96, 32, 32, 18, 'RS'],
  ['b3', 206, 48, 19, 19, 11, 'Y'], ['b2', 188, 66, 19, 19, 11, 'X'], ['b1', 224, 66, 19, 19, 11, 'B'], ['b0', 206, 84, 19, 19, 11, 'A'], ['b8', 124, 58, 20, 14, 7, ''], ['b9', 156, 58, 20, 14, 7, ''], ['b12', 109, 94, 16, 16, 3, '↑'], ['b14', 93, 110, 16, 16, 3, '←'], ['b15', 125, 110, 16, 16, 3, '→'], ['b13', 109, 126, 16, 13, 3, '↓']];
const GATE: [string, string, number, number][] = [['g1', '1', 0, 2], ['g3', '3', 84, 2], ['g5', '5', 168, 2], ['g2', '2', 0, 106], ['g4', '4', 84, 106], ['g6', '6', 168, 106], ['gr', 'R', 252, 106]];
const COLS: Record<Device, string[][][]> = {
  keyboard: [[['Driving', 'Camera', 'Race'], ['Gears', 'Lights and horn'], ['Screen', 'Sound', 'While paused']]],
  pad: [[['Driving', 'Camera', 'Race'], ['Gears', 'Lights and horn']], [['Screen'], ['Sound', 'While paused']]],
  wheel: [[['Driving', 'Camera', 'Race'], ['Gears', 'Lights and horn']], [['Screen'], ['Sound', 'While paused']]],
};
const WHEEL_LEAST = 0.12;
const esc = (s: string) => s.replace(/[&<>"]/g, c => `&#${c.charCodeAt(0)};`);

export interface ControlsHost { reader: Reader; driver: Driver; open: boolean; use(k: Kept): void }
let close: (() => void) | null = null, renew: (() => void) | null = null;
/** the choices came from the account meanwhile */
export const renewControls = () => renew?.();
export const controlsOpen = () => close !== null;
export const closeControls = () => close?.();
/** start: the tab to begin with (none: the device used last), setup: begin with the wheel's set-up */
export function openControls(host: ControlsHost, start?: Device, setup = false, closed: () => void = () => { }) {
  if (close) return;
  if (!document.getElementById('ctl-css')) { const s = document.createElement('style'); s.id = 'ctl-css'; s.textContent = CSS; document.head.appendChild(s); }
  const r = host.reader, was = document.activeElement as HTMLElement | null;
  r.read(navigator.getGamepads && document.hasFocus() ? navigator.getGamepads() : []);
  let kept: Kept = structuredClone(host.driver.kept);
  // a phone or a tablet with nothing connected begins with its screen
  const touchable = navigator.maxTouchPoints > 0 || matchMedia('(pointer: coarse)').matches;
  let phone = !start && !setup && !r.pad && !r.wheels.size && matchMedia('(pointer: coarse)').matches;
  let dev: Device = start ?? (r.wheels.size && (kept.wheel || !r.pad) ? 'wheel' : r.pad ? 'pad' : 'keyboard'), more = 0;
  let wait: { id: string; slot: number; cap: Capture | null } | null = null, note = '', undo: Kept | null = null, step = -1, h = true, gearAt = 0, farthest = 0;
  let letters: Map<string, string> | undefined, stored = true;
  void (navigator as unknown as { keyboard?: { getLayoutMap?(): Promise<Map<string, string>> } }).keyboard?.getLayoutMap?.().then(m => { letters = m; paint(); }).catch(() => { });
  const root = document.createElement('div'); root.id = 'ctl'; root.setAttribute('role', 'dialog'); root.setAttribute('aria-modal', 'true'); root.setAttribute('aria-label', 'Controls');
  const binds = (): Binds => kept[dev] ?? host.driver.binds(dev);
  const keep = (next: Kept, say: string, back: Kept | null = kept) => { undo = back; kept = next; host.use(kept); stored = saveKept(kept); note = say; wait = null; paint(); };
  const nameOf = (id: string) => actionOf(id)?.name ?? id;

  const slotHtml = (id: string, i: number, b: Binds) => {
    const v = b[id]?.[i] ?? '', w = wait?.id === id && wait.slot === i, text = w ? 'Press…' : !v ? '+' : dev === 'wheel' && /a\d+:/.test(v) && /^(left|right)$/.test(id) ? `Wheel ${id === 'left' ? '←' : '→'}` : inputName(v, dev, letters);
    return `<button data-slot="${id} ${i}" data-in="${esc(v)}" class="${w ? 'wait' : v ? '' : 'none'}" aria-label="${esc(`${nameOf(id)}: ${v ? inputName(v, dev, letters) : 'nothing'}. Change`)}">${esc(text)}</button>`;
  };
  const groupHtml = (name: string, b: Binds) => {
    const l = GROUPS.find(g => g.name === name)!.actions.filter(a => dev !== 'wheel' || !/^g[1-6r]$/.test(a.id) || !kept.opt.h);       // the gate's drawing has them
    return `<div><h2>${name}</h2>${l.map(a => `<div class="r" data-row="${a.id}"><span>${a.name}</span>${slotHtml(a.id, 0, b)}${slotHtml(a.id, 1, b)}</div>`).join('')}</div>`;
  };
  const range = (id: string, name: string, lo: number, hi: number, by: number, v: number) => `<label><span>${name} <b>${v} %</b></span><input type="range" data-opt="${id}" min="${lo}" max="${hi}" step="${by}" value="${v}"></label>`;
  const touch = (): Touch => kept.touch ?? TOUCH;
  const phoneHtml = () => {
    const t = touch(), pick = (id: string, name: string, on: boolean) => `<button data-touch="${id}" class="${on ? 'on' : ''}" aria-pressed="${on}">${name}</button>`;
    const s = t.swap ? 'right' : 'left', at = (x: number, y: number, w: number, h: number) => `${s}:calc(6cqw + ${x}*var(--u));bottom:calc(${y}*var(--u));width:calc(${w}*var(--u));height:calc(${h}*var(--u));font-size:calc(4.5*var(--u))`;
    return `<div class="side"><label><span>Size of the buttons <b>${t.size} %</b></span><input type="range" data-range="size" min="70" max="140" step="5" value="${t.size}"></label><label><span>How well they are seen <b>${t.vis} %</b></span><input type="range" data-range="vis" min="20" max="100" step="5" value="${t.vis}"></label>
      <div>Steer with<div class="bar" style="margin-top:4px">${pick('steer stick', 'Stick', t.steer === 'stick')}${pick('steer arrows', 'Two buttons', t.steer === 'arrows')}${pick('steer tilt', 'Tilt', t.steer === 'tilt')}</div></div>
      <div>More buttons<div class="bar" style="margin-top:4px">${pick('horn', 'Horn', t.horn)}${pick('lights', 'Lights', t.lights)}${pick('signals', 'Signals', t.signals)}${pick('map', 'Map', t.map)}</div></div>
      <label class="c">Gas and brake on the left <input type="checkbox" data-range="swap"${t.swap ? ' checked' : ''}></label></div>
      <div class="main"><div class="phone" aria-hidden="true"><div style="--size:${t.size / 100};opacity:${t.vis / 100}">${layout(t).map(b => `<b style="${spotCss(b, '1cqw')}">${b.label}</b>`).join('')}${
      t.steer === 'stick' ? `<b class="dash" style="${at(0, 8, 30, 30)}">◀ ▶</b>` : t.steer === 'tilt' ? `<b class="dash text" style="${at(0, 12, 46, 16)}">Turn the phone</b>` : ''}</div></div><div class="dim">${
      t.steer === 'tilt' ? 'Hold the phone like a wheel: turned by about 30 degrees is full lock. A phone that does not tell how it leans keeps the stick.' : t.steer === 'stick' ? 'The stick is wherever your thumb lands on that side.' : 'The buttons turn the wheel like the arrow keys.'}</div></div>`;
  };
  const side = (b: Binds) => dev === 'pad' ? `<div class="side"><div class="pad" aria-hidden="true"><svg width="330" height="215" viewBox="0 0 300 195"><path d="M70 40C95 30 205 30 230 40C262 46 292 122 283 160C277 186 248 184 232 162L213 140L87 140L68 162C52 184 23 186 17 160C8 122 38 46 70 40Z" fill="#26262a" stroke="#4a4a4f" stroke-width="1.5"/><circle cx="88" cy="78" r="23" fill="#1a1a1d"/><circle cx="182" cy="112" r="23" fill="#1a1a1d"/></svg>${
      PADPIC.map(([i, x, y, w, hh, rr, t]) => `<b data-pic="${i}" style="left:${x * 1.1}px;top:${y * 1.1}px;width:${w * 1.1}px;height:${hh * 1.1}px;border-radius:${rr}px">${t}</b>`).join('')}</div>${
      range('sens', 'Steering strength', 50, 150, 5, kept.opt.sens)}${range('dead', 'Slack of the stick', 0, 30, 1, kept.opt.dead)}<label class="c">Vibration on impacts <input type="checkbox" data-opt="vib"${kept.opt.vib ? ' checked' : ''}></label></div>`
    : dev === 'wheel' ? `<div class="side"><div><div>Wheel<div class="meter"><i data-meter="steer"></i></div></div>${['gas', 'brake', 'clutch'].map(id => `<div style="margin-top:8px">${{ gas: 'Gas', brake: 'Brake', clutch: 'Clutch' }[id]}<div class="meter"><i data-meter="${id}"></i></div></div>`).join('')}</div>${
      range('lock', 'Full lock, of the wheel\'s whole way', 5, 100, 1, kept.opt.lock)}<div>Shifter<div class="bar" style="margin-top:4px"><button data-gate="0" class="${kept.opt.h ? '' : 'on'}">Up and down</button><button data-gate="1" class="${kept.opt.h ? 'on' : ''}">H gate 1–6, R</button></div></div>${
      kept.opt.h ? `<div class="gate"><svg width="330" height="150" aria-hidden="true"><path d="M39 24V126M123 24V126M207 24V126M291 75V126M39 75H291" fill="none" stroke="#4a4a4f" stroke-width="8" stroke-linecap="round" stroke-linejoin="round"/></svg>${
        GATE.map(([id, t, x, y]) => { const v = b[id]?.[0] ?? '', w = wait?.id === id; return `<button data-slot="${id} 0" data-in="${esc(v)}" class="${w ? 'wait' : ''}" style="left:${x}px;top:${y}px" aria-label="${esc(`Gear ${t}: ${v ? inputName(v, dev) : 'nothing'}. Change`)}">${t}<small>${w ? 'Move it…' : v ? esc(inputName(v, dev)) : 'none'}</small></button>`; }).join('')}</div>` : ''}<button data-do="setup">${kept.wheel ? 'Set up the wheel again' : 'Set up the wheel'}</button></div>` : '';

  // ---- the wheel's set-up: every step goes on by itself when it sees the movement
  const STEPS: [string, string, string][] = [['left', 'Turn the wheel left', 'As far as you want to turn it in a sharp bend: that will be full lock. Then let it come back.'], ['right', 'Now turn it right', 'The same way to the other side.'], ['gas', 'Press the gas pedal', 'All the way down, then let go.'], ['brake', 'Press the brake pedal', 'All the way down, then let go.'],
    ['clutch', 'Press the clutch pedal', 'All the way down, then let go.'], ['shifter', 'How do you change gears?', 'With a car that has manual gears. You can choose again later.'], ['gears', '', ''], ['done', 'Ready to drive', 'Horn, lights, camera and the rest: in the lists of this window.']];
  const GEARSEQ = ['g1', 'g2', 'g3', 'g4', 'g5', 'g6', 'gr'];
  let made: Binds = {}, before: Kept = kept, resting = 0;
  const begin = () => { before = kept; made = {}; last = ''; peak = 0; pending = ''; step = 0; gearAt = 0; farthest = 0; h = true; arm(); };
  const arm = () => { wait = null; resting = performance.now(); capture = null; paint(); };
  let capture: Capture | null = null, peak = 0, pending = '', turned = '', last = '';
  const nextStep = () => { step++; if (step === 7) finish(); else arm(); };
  const finish = () => {
    const next = structuredClone(kept);
    // the rest keeps what it had: the wheel's own buttons under the usual actions are the player's to choose
    const keepOld = Object.fromEntries(Object.entries(kept.wheel ?? {}).filter(([id]) => !STEPS.some(s => s[0] === id) && !GEARSEQ.includes(id) && id !== 'up' && id !== 'down'));
    let b: Binds = keepOld;
    for (const [id, l] of Object.entries(made)) b = assign(b, id, 0, l[0]).binds;
    next.wheel = b; next.opt.h = h && !!made.g1; if (farthest > 0.05) next.opt.lock = Math.max(5, Math.min(100, Math.round(farthest * 100)));
    keep(next, 'The wheel is set up.', before); step = 7; paint();
  };
  const seen = (input: string) => {
    last = input;
    const id = STEPS[step][0];
    if (id === 'gears') {
      if (h) { made[GEARSEQ[gearAt]] = [input]; if (++gearAt >= GEARSEQ.length) nextStep(); else arm(); }
      else { made[gearAt ? 'down' : 'up'] = [input]; if (++gearAt >= 2) nextStep(); else arm(); }
    } else { made[id] = [input]; nextStep(); }
  };
  const setupHtml = () => {
    const [id, t, p] = STEPS[step], g = ['1st gear', '2nd gear', '3rd gear', '4th gear', '5th gear', '6th gear', 'reverse'][gearAt];
    const title = id === 'gears' ? h ? `Put the stick into ${g}` : gearAt ? 'Now shift down' : 'Shift up' : t, text = id === 'gears' ? h ? 'A gate with fewer gears: “I don\'t have this” for the others.' : 'With the paddle or the stick you want to use.' : p;
    const pic = id === 'shifter' ? `<button data-shifter="h">H gate<small>1 to 6 and reverse</small></button><button data-shifter="seq">Up and down<small>paddles or a stick</small></button><button data-shifter="none">Automatic<small>the car shifts itself</small></button>`
      : id === 'done' ? `<div style="font-size:16px;line-height:1.8">Full lock: ${kept.opt.lock} % of the wheel's way<br>Pedals: ${['gas', 'brake', 'clutch'].filter(x => kept.wheel?.[x]).join(', ') || 'none'}<br>Gears: ${kept.opt.h ? 'H gate' : kept.wheel?.up ? 'up and down' : 'automatic'}</div>`
      : step < 2 ? `<svg width="180" height="180" viewBox="0 0 128 128" aria-hidden="true"><g data-wheel transform="rotate(0 64 64)"><circle cx="64" cy="64" r="52" fill="none" stroke="#3f3f45" stroke-width="12"/><path d="M58 12h12" stroke="#ffcc00" stroke-width="12"/><path d="M17 58L48 54L80 54L111 58L111 70L82 76L72 110L56 110L46 76L17 70Z" fill="#2c2c31"/></g></svg>`
      : `<div class="meter" style="width:320px;height:18px"><i data-setup></i></div>`;
    return `<div class="setup"><div class="dots">${STEPS.slice(0, 7).map((_, i) => `<i class="${i < step ? 'done' : i === step ? 'now' : ''}"></i>`).join('')}</div><h3>${title}</h3><p>${text}</p><div class="pic">${pic}</div><div class="bar">${
      step === 7 ? '' : `<button data-do="stepback">${step ? 'Back' : 'Not now'}</button>`}${step >= 2 && step !== 5 && step < 7 ? '<button data-do="skip">I don\'t have this</button>' : ''}${step === 7 ? '<button data-do="lists">Show the lists</button>' : ''}</div></div>`;
  };

  const paint = () => {
    const at = (document.activeElement as HTMLElement | null)?.dataset, sel = at?.slot ? `[data-slot="${at.slot}"]` : at?.do ? `[data-do="${at.do}"]` : at?.dev ? `[data-dev="${at.dev}"]` : at?.opt ? `[data-opt="${at.opt}"]` : at?.touch ? `[data-touch="${at.touch}"]` : at?.range ? `[data-range="${at.range}"]` : '';
    const scroll = root.querySelector('.b')?.scrollTop ?? 0, b = binds(), wheels = [...r.wheels.values()].map(longName).join(' + ');
    const tab = (id: Device, name: string, sub: string) => `<button data-dev="${id}" class="${!phone && dev === id ? 'on' : ''}" aria-pressed="${!phone && dev === id}">${name}<small>${esc(sub)}</small></button>`;
    const sets = COLS[dev], cols = sets[Math.min(more, sets.length - 1)];
    const idle = { keyboard: 'Click a box, then press the new key. Changes are saved at once.', pad: 'Click a box, then press the button. A button pressed by itself lights up what it does.', wheel: 'Click a box, then press the button. Pedals and shifter may be devices of their own.' }[dev];
    root.innerHTML = `<div class="w"><header><h1>Controls</h1><button class="x" data-do="close" aria-label="Close">×</button></header><nav>${tab('keyboard', 'Keyboard', 'Always on')}${tab('pad', 'Gamepad', r.pad ? longName(r.pad.id) : 'Not connected')}${tab('wheel', 'Wheel', wheels || 'Not connected')}${touchable ? `<button data-dev="touch" class="${phone ? 'on' : ''}" aria-pressed="${phone}">Touch screen<small>Buttons on the picture</small></button>` : ''}<span>Something missing? Press any button on it.</span></nav><div class="b">${
      phone ? phoneHtml() : step >= 0 && dev === 'wheel' ? setupHtml() : `${side(b)}<div class="main">${dev === 'keyboard' ? `<div class="bar">Start from ${PRESETS.map(p => `<button data-preset="${p.id}" class="${(kept.preset ?? 'arrows') === p.id ? 'on' : ''}">${p.name}</button>`).join('')}<span class="dim">Two keys can do the same thing. 1st to 6th gear, reverse and clutch need a car with manual gears.</span></div>` : ''
      }${dev === 'wheel' && !kept.wheel ? '<div class="bar dim">Set up the wheel first, then choose its buttons here.</div>' : ''}<div class="cols" style="grid-template-columns:repeat(${cols.length},minmax(0,1fr))">${cols.map(c => `<div class="col">${c.map(g => groupHtml(g, b)).join('')}</div>`).join('')}</div>${
      sets.length > 1 ? `<div><button data-do="more">${more ? 'Back to driving, gears, lights and camera' : 'Screen, sound and pause'}</button></div>` : ''}</div>`}</div><footer><div role="status" class="${wait ? 'wait' : ''}">${
      wait ? `<span>${dev === 'keyboard' ? 'Press a key' : dev === 'pad' ? 'Press a button or push a stick' : 'Press a button or a pedal, or turn the wheel'} for “${esc(nameOf(wait.id))}”.</span><button data-do="clear">Leave empty</button><button data-do="cancel">Cancel</button>`
        : `<span>${esc(note || (phone ? 'Changes are saved at once.' : idle))}${stored ? '' : ' This browser keeps nothing for this page (a private window?).'}</span>${undo ? '<button data-do="undo">Undo</button>' : ''}`}</div><button data-do="reset">Reset ${phone ? 'touch screen' : { keyboard: 'keyboard', pad: 'gamepad', wheel: 'wheel' }[dev]}</button><button class="go" data-do="close">Done</button></footer></div>`;
    root.querySelector('.b')!.scrollTop = scroll;
    if (sel) root.querySelector<HTMLElement>(sel)?.focus();
  };

  const give = (input: string) => {
    if (!wait) return;
    const { id, slot } = wait, x = assign(binds(), id, slot, input), next = { ...kept, [dev]: x.binds };
    keep(next, !input ? `${nameOf(id)} has one ${dev === 'keyboard' ? 'key' : 'button'} less now.` : x.taken ? `${inputName(input, dev, letters)} was “${nameOf(x.taken)}”${x.binds[x.taken] ? ', which keeps its other one.' : ', which has nothing now.'}` : `${nameOf(id)}: ${inputName(input, dev, letters)}. Saved.`);
  };
  const act = (what: string) => {
    if (what === 'close') { done(); return; }
    if (what === 'clear') give('');
    else if (what === 'cancel') { wait = null; paint(); }
    else if (what === 'undo' && undo) { const u = undo; keep(u, 'Put back.', null); }
    else if (what === 'more') { more = 1 - more; wait = null; paint(); }
    else if (what === 'reset' && phone) keep({ ...kept, touch: { ...TOUCH } }, 'The usual ones are back.');
    else if (what === 'reset') { const next = { ...kept, opt: { ...kept.opt } }; delete next[dev]; if (dev === 'keyboard') { next.keyboard = structuredClone(PRESETS[0].binds); next.preset = PRESETS[0].id; } if (dev === 'pad') Object.assign(next.opt, { sens: OPTIONS.sens, dead: OPTIONS.dead, vib: OPTIONS.vib }); if (dev === 'wheel') Object.assign(next.opt, { lock: OPTIONS.lock, h: OPTIONS.h }); keep(next, dev === 'wheel' ? 'The wheel is not set up any more.' : 'The usual ones are back.'); }
    else if (what === 'setup') begin();
    else if (what === 'skip') { if (step === 6 && h && gearAt < 6) { gearAt++; arm(); } else nextStep(); }
    else if (what === 'stepback') { if (step <= 0) { step = -1; paint(); } else { step = step === 6 && gearAt ? 6 : step - 1; gearAt = 0; arm(); } }
    else if (what === 'lists') { step = -1; paint(); }
  };
  root.addEventListener('click', e => {
    const t = (e.target as HTMLElement).closest<HTMLElement>('button'); if (!t) return;
    const d = t.dataset;
    if (d.do) act(d.do);
    else if (d.dev) { phone = d.dev === 'touch'; if (!phone) dev = d.dev as Device; more = 0; wait = null; note = ''; undo = null; step = -1; paint(); }
    else if (d.slot) { const [id, i] = d.slot.split(' '); wait = wait?.id === id && wait.slot === +i ? null : { id, slot: +i, cap: null }; note = ''; undo = null; resting = performance.now(); paint(); }
    else if (d.touch) {
      const [id, v] = d.touch.split(' '), t = touch();
      if (v === 'tilt') askLean();
      keep({ ...kept, touch: id === 'steer' ? { ...t, steer: v as Touch['steer'] } : { ...t, [id]: !t[id as 'horn'] } }, '', null);
    }
    else if (d.preset) { const p = PRESETS.find(x => x.id === d.preset)!; keep({ ...kept, keyboard: structuredClone(p.binds), preset: p.id }, `The ${p.name} keys are set.`); }
    else if (d.gate) keep({ ...kept, opt: { ...kept.opt, h: d.gate === '1' } }, '', null);
    else if (d.shifter) { if (d.shifter === 'none') { h = false; finish(); } else { h = d.shifter === 'h'; gearAt = 0; last = ''; nextStep(); } }
  });
  const option = (e: Event) => {
    const t = e.target as HTMLInputElement, id = t.dataset.opt as keyof typeof OPTIONS | undefined, r = t.dataset.range;
    if (r) {
      kept = { ...kept, touch: { ...touch(), [r]: t.type === 'checkbox' ? t.checked : +t.value } }; host.use(kept); stored = saveKept(kept);
      if (r === 'swap') { paint(); return; }
      t.parentElement!.querySelector('b')!.textContent = t.value + ' %';
      const p = root.querySelector<HTMLElement>('.phone > div')!; p.style.setProperty('--size', String(touch().size / 100)); p.style.opacity = String(touch().vis / 100);
      return;
    }
    if (!id) return;
    (kept.opt as unknown as Record<string, unknown>)[id] = t.type === 'checkbox' ? t.checked : +t.value;
    if (t.type === 'range') t.parentElement!.querySelector('b')!.textContent = t.value + ' %';
    host.use(kept); stored = saveKept(kept);
  };
  root.addEventListener('input', option);
  // the keys are the window's: nothing of them reaches the game or the page
  const downKeys = new Set<string>();
  const onKey = (e: KeyboardEvent) => {
    e.stopImmediatePropagation();
    const down = e.type === 'keydown';
    if (!down) { downKeys.delete(e.code); return; }
    if (wait && dev === 'keyboard') {
      e.preventDefault(); if (e.repeat) return;
      if (keyRefused(e.code)) { note = ''; const s = root.querySelector('footer span'); if (s) s.textContent = 'The browser or the system has this key for itself. Press another one.'; return; }
      give(e.code); return;
    }
    downKeys.add(e.code);
    if (e.code === 'Escape') { e.preventDefault(); if (e.repeat) return; if (wait) { wait = null; paint(); } else done(); return; }
    if (/^Arrow/.test(e.code) && (e.target as HTMLElement)?.tagName !== 'INPUT') { e.preventDefault(); go(e.code.slice(5)); }
    else if (!/^(Tab|Enter|Space|NumpadEnter|Arrow)/.test(e.code) && !e.ctrlKey && !e.altKey && !e.metaKey) e.preventDefault();
  };
  /** the focus one step in a direction: the nearest button that way */
  const go = (dir: string) => {
    const all = [...root.querySelectorAll<HTMLElement>('button, input')].map(el => ({ el, b: el.getBoundingClientRect() })), cur = all.find(x => x.el === document.activeElement);
    if (!cur) { (root.querySelector<HTMLElement>('nav button.on') ?? all[0]?.el)?.focus(); return; }
    const cx = cur.b.left + cur.b.width / 2, cy = cur.b.top + cur.b.height / 2, side = dir === 'Left' || dir === 'Right', sign = dir === 'Left' || dir === 'Up' ? -1 : 1;
    let best: HTMLElement | null = null, least = Infinity;
    for (const { el, b } of all) {
      const dx = b.left + b.width / 2 - cx, dy = b.top + b.height / 2 - cy, along = (side ? dx : dy) * sign, off = Math.abs(side ? dy : dx);
      if (el === cur.el || along < 4) continue;
      const far = along + off * (side ? 4 : 2); if (far < least) { least = far; best = el; }
    }
    best?.focus(); best?.scrollIntoView({ block: 'nearest' });
  };
  const EVENTS = ['keydown', 'keyup', 'keypress'] as const;
  for (const t of EVENTS) window.addEventListener(t, onKey as EventListener, { capture: true });
  // mouse and fingers do not reach the game under the window either
  for (const t of ['mousedown', 'mouseup', 'mousemove', 'pointerdown', 'pointerup', 'pointermove', 'wheel', 'contextmenu', 'touchstart', 'touchend']) root.addEventListener(t, e => e.stopPropagation(), { passive: true });

  // ---- once a frame: what is pressed, the capture, the pad's own way through the window
  let raf = 0, devices = '', prev = new Set<string>(), first = true;
  const NAV: Record<string, string> = { b12: 'Up', b13: 'Down', b14: 'Left', b15: 'Right' };
  const frame = (now: number) => {
    raf = requestAnimationFrame(frame);
    r.read(navigator.getGamepads && document.hasFocus() ? navigator.getGamepads() : []);
    const list = (r.pad?.id ?? '') + '|' + [...r.wheels.values()].join('|');
    if (list !== devices) { const had = devices; devices = list; if (had !== '' || first) paint(); }
    const pressed = new Set([...r.now].filter(([k, v]) => /b\d+$|h\d+[udlr]$/.test(k) && v > 0.5).map(([k]) => k));
    const fresh = [...pressed].filter(k => !prev.has(k));
    if (first) { first = false; prev = pressed; return; }
    prev = pressed;
    if (step >= 0 && step < 7 && dev === 'wheel' && !phone) {
      const id = STEPS[step][0];
      if (id !== 'shifter') {
        // a new step starts from where everything rests: the last pedal or the wheel let go for a quarter of a second. (A gear: at once)
        if (last && r.value(last) > (step < 2 ? 0.08 : 0.15)) resting = now;
        if (!capture) { if (id === 'gears' ? !last || /b\d+$|h\d+[udlr]$/.test(last) || now - resting > 250 : now - resting > 250) capture = new Capture(r, step < 2 ? WHEEL_LEAST : undefined); }
        else {
          const got = capture.poll(true);
          if (got && (step < 2 ? /a\d+:/.test(got) : id !== 'gears' || !/a\d+:/.test(got))) {
            if (step < 2) {        // the wheel: how far it goes before it comes back
              const v = r.value(got); peak = Math.max(peak, v);
              if (v < peak * 0.6) { farthest = Math.max(farthest, peak); peak = 0; pending = ''; seen(turned); }
              else { turned = got; pending = got; }
            } else seen(got);
          } else if (pending && step < 2) { farthest = Math.max(farthest, peak); peak = 0; pending = ''; seen(turned); }
        }
        const w = root.querySelector('[data-wheel]'); if (w) { const ax = [...r.now].filter(([k, v]) => /#a\d+$/.test(k) && !Number.isNaN(v) && Math.abs(v) < 0.99).sort((a, b) => Math.abs(b[1]) - Math.abs(a[1]))[0]; w.setAttribute('transform', `rotate(${((ax?.[1] ?? 0) * 450).toFixed(0)} 64 64)`); }
      }
    } else if (wait && dev !== 'keyboard') {
      if (!wait.cap) { if (now - resting > 200) wait.cap = new Capture(r, dev === 'wheel' && /^(left|right)$/.test(wait.id) ? WHEEL_LEAST : undefined); }
      else { const got = wait.cap.poll(dev === 'wheel'); if (got) { give(got); return; } }
    } else if (fresh.length) {
      // the pad walks through the window; its buttons light up below what they do anyway
      const k = fresh[0].replace(/^.*#h\d+u$/, 'b12').replace(/^.*#h\d+d$/, 'b13').replace(/^.*#h\d+l$/, 'b14').replace(/^.*#h\d+r$/, 'b15').replace(/^.*#/, '');
      if (NAV[k]) go(NAV[k]); else if (k === 'b0') { const el = document.activeElement as HTMLElement | null; if (el && root.contains(el)) el.click(); else go('Down'); } else if (k === 'b1') { done(); return; }
    }
    // what is held lights up
    const held = (i: string) => i !== '' && (dev === 'keyboard' ? downKeys.has(i) : r.value(i) > 0.5);
    for (const el of root.querySelectorAll<HTMLElement>('[data-in]')) el.classList.toggle('lit', !wait && held(el.dataset.in!));
    for (const el of root.querySelectorAll<HTMLElement>('[data-row]')) el.classList.toggle('lit', !!el.querySelector('.lit'));
    for (const el of root.querySelectorAll<HTMLElement>('[data-pic]')) el.classList.toggle('lit', (r.now.get(el.dataset.pic!) ?? 0) > 0.5);
    if (dev === 'wheel') {
      const b = binds(), v = (id: string) => Math.max(0, ...(b[id] ?? []).map(i => i ? r.value(i) : 0)), s = Math.max(-1, Math.min(1, (v('right') - v('left')) * 100 / kept.opt.lock));
      for (const el of root.querySelectorAll<HTMLElement>('[data-meter]')) { const id = el.dataset.meter!; if (id === 'steer') { el.style.left = `${50 + Math.min(0, s) * 50}%`; el.style.width = `${Math.abs(s) * 50}%`; } else el.style.width = `${v(id) * 100}%`; }
    }
  };
  const done = () => {
    cancelAnimationFrame(raf);
    for (const t of EVENTS) window.removeEventListener(t, onKey as EventListener, { capture: true });
    root.remove(); close = renew = null; host.open = false; was?.focus?.(); closed();
  };
  close = done; host.open = true; renew = () => { kept = structuredClone(host.driver.kept); undo = null; paint(); };
  document.body.appendChild(root);
  if (setup) { dev = 'wheel'; begin(); } else paint();
  root.querySelector<HTMLElement>('nav button.on')?.focus();
  raf = requestAnimationFrame(frame);
}
