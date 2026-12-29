// CTRL1: the driving controls of a touch screen as the player set them in the Controls window: which there are and where. Drawn by touch.ts
// over the race and, small, by the window (controls-window.ts).
import type { Touch } from './controls';

/** place: vw = the margin to the side, x, y = from there and from the bottom (from the top: top), w, h; all but vw in --u, a hundredth of the screen's height */
export interface Spot { id: string; label: string; act?: string; side: 'left' | 'right'; vw: number; x: number; y: number; w: number; h: number; fs: number; top?: boolean }
export function layout(t: Touch): Spot[] {
  const drive = t.swap ? 'left' : 'right', steer = t.swap ? 'right' : 'left', out: Spot[] = [];
  const add = (id: string, label: string, side: 'left' | 'right', x: number, y: number, w: number, h: number, act?: string, fs = 2.6) => out.push({ id, label, act, side, vw: 3, x, y, w, h, fs });
  add('gas', 'GAS', drive, 0, 5, 19, 38); add('brake', 'BRAKE', drive, 22, 5, 19, 26); add('hand', 'HAND BRAKE', drive, 22, 34, 19, 11, 'hand', 2.2);
  add('up', 'GEAR +', drive, 0, 46, 19, 11, 'up'); add('downg', 'GEAR −', drive, 22, 48, 19, 9, 'down');
  if (t.steer === 'arrows') { const l = t.swap ? 24 : 0; add('tleft', '◀', steer, l, 5, 21, 30, undefined, 6); add('tright', '▶', steer, 24 - l, 5, 21, 30, undefined, 6); }
  const top = (id: string, label: string, side: 'left' | 'right', i: number, act?: string) => out.push({ id, label, act, side, vw: 2, x: 13 * (i % 4), y: 10 * Math.floor(i / 4), w: 11, h: 8, fs: 2, top: true });
  top('pause', '❚❚', 'right', 0); top('cam', 'CAMERA', 'right', 1, 'cam'); top('look', 'LOOK', 'right', 2, 'back'); top('reset', 'RESET', 'right', 3, 'reset');
  const more: [string, string, string][] = [];
  if (t.horn) more.push(['thorn', 'HORN', 'horn']);
  if (t.lights) more.push(['tlights', 'LIGHTS', 'lights']);
  if (t.signals) more.push(['tlsig', '◀ SIGNAL', 'lsig'], ['trsig', 'SIGNAL ▶', 'rsig']);
  if (t.map) more.push(['tmap', 'MAP', 'map']);
  // over the steering, where there is room: on the left three in a row, on the right under the four that are always there
  const row = t.swap ? 4 : 3;
  more.forEach(([id, label, act], i) => { const s = out.length; top(id, label, steer, 0, act); Object.assign(out[s], { x: 13 * (i % row), y: 10 * (Math.floor(i / row) + +t.swap), fs: label.length > 6 ? 1.7 : 2 }); });
  return out;
}
/** the CSS of a spot; w: one hundredth of the screen's width, --u and --top from the holder */
export const spotCss = (s: Spot, w: string) => `${s.side}:calc(${s.vw}*${w} + ${s.x}*var(--u));${s.top ? `top:calc(var(--top) + ${s.y}*var(--u))` : `bottom:calc(${s.y}*var(--u))`};width:calc(${s.w}*var(--u));height:calc(${s.h}*var(--u));font-size:calc(${s.fs}*var(--u))`;

/** how far the phone leans to the right, in degrees, whether it stands like a wheel or lies on a table: the sideways part of gravity.
 * beta, gamma: DeviceOrientationEvent; angle: how the screen is turned */
export function lean(beta: number, gamma: number, angle: number): number {
  const r = Math.PI / 180, x = Math.cos(beta * r) * Math.sin(gamma * r), y = -Math.sin(beta * r), a = ((angle % 360) + 360) % 360;
  const s = a === 90 ? -y : a === 270 ? y : a === 180 ? -x : x;
  return Math.asin(Math.max(-1, Math.min(1, s))) / r;
}
const LEAN_DEAD = 2, LEAN_FULL = 28;
export const leanSteer = (deg: number) => Math.abs(deg) <= LEAN_DEAD ? 0 : Math.max(-1, Math.min(1, (deg - Math.sign(deg) * LEAN_DEAD) / (LEAN_FULL - LEAN_DEAD)));
/** an iPhone tells how it leans only after the player allowed it, asked from a tap, on every visit */
export function askLean() {
  const E = globalThis.DeviceOrientationEvent as unknown as { requestPermission?(): Promise<string> } | undefined;
  try { void E?.requestPermission?.().catch(() => { }); } catch { /* not from a tap */ }
}
