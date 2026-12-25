// FPS1: the race's performance on this machine.
// 1. The picture's own size by itself: a race whose GPU is the limit under 57 fps is drawn smaller and scaled up, one step of SCALES
//    at a time (or the step its GPU time asks for), and larger again once there is room. A machine that holds 57 fps never changes,
//    whatever its display's rate. The game thread's limits have measures of their own (runtime/web/r_web.c cube_adapt, draw_adapt).
// 2. One line per race in the log: what the machine is, what it held, what the measures did.
import type { GpuTimer } from './gputime';

/** what the renderer counts for it; the window below takes the differences */
export interface PerfSource {
  frames: number;                      // presents
  gaps: Uint32Array;                   // presents by the ms since the one before (the last bin: longer)
  jsAll: number;                       // ms of the page's thread in the renderer
  timer: GpuTimer | null;
  W: number; H: number;
}
/** the race as the game publishes it: r_web.c Ring perf_* */
export interface GameSide { flags(): number; frames(): number; workUs(): number; track(): string; /** for its own measures: the display's frame, us */ display(us: number): void }
export const RACE = 1, NET = 2, DRIVER = 4, SHORT = 8, HOURS = 16;

export const SCALES = [1, 0.85, 0.72, 0.6, 0.5];
const WINDOW = 500, SETTLE = 3000, GOAL = 1000 / 60;

/** the size's controller, fed with windows of about half a second; no clock and no page in it (web/tools/perf_scale_test.mjs) */
export class AutoScale {
  step = 0; steps = 0;
  private slow = 0; private room = 0; private wait = 0; private block = 0; private blockFor = 30; private raisedAt = -1e9;
  constructor(private max = SCALES.length - 1) {}
  get scale() { return SCALES[this.step]; }
  /** a new race: its first seconds are uploads and shaders. */
  begin() { this.slow = this.room = 0; this.wait = SETTLE / 1000; }
  /** t s; frame, thread, gpu: ms a frame (gpu null: no clock). Returns true when the step changed */
  window(t: number, dt: number, frame: number, thread: number, gpu: number | null): boolean {
    if (this.wait > 0) { this.wait -= dt; return false; }
    // the GPU is the limit: its own passes fill the frame, or more than half of it (the clock misses what lies between them) while the
    // game thread waits; without its clock: the game thread waits for more than a quarter of the frame
    const limit = gpu !== null ? gpu > frame * 0.8 || (gpu > frame * 0.5 && thread < frame * 0.7) : thread < frame * 0.7;
    this.slow = limit && frame > 1000 / 57 ? this.slow + dt : Math.max(0, this.slow - dt / 4);
    if (this.slow >= 2 && this.step < this.max) {
      // the cost goes with the pixels: the first step that would fit with a little room
      const cost = gpu ?? frame;
      let s = this.step + 1;
      while (s < this.max && cost * (SCALES[s] / this.scale) ** 2 > GOAL * 0.92) s++;
      if (t - this.raisedAt < 20) { this.block = t + this.blockFor; this.blockFor = Math.min(this.blockFor * 2, 480); }   // the last step up was one too many
      return this.go(s);
    }
    // back up a step: the larger picture would leave a third of the frame free, for 10 s, and the frames come on time
    if (this.step > 0 && gpu !== null && frame < 1000 / 57 && gpu * (SCALES[this.step - 1] / this.scale) ** 2 < GOAL * 0.67) this.room += dt; else this.room = 0;
    if (this.room >= 10 && t >= this.block) { this.raisedAt = t; return this.go(this.step - 1); }
    return false;
  }
  private go(s: number) { this.step = s; this.steps++; this.slow = this.room = 0; this.wait = 1.5; return true; }
}

/** the lowest rate of the slowest share p of the frames */
export function lowFps(gaps: ArrayLike<number>, p: number): number {
  let n = 0; for (let i = 0; i < gaps.length; i++) n += gaps[i];
  let left = n * p, sum = 0, k = 0;
  for (let i = gaps.length - 1; i >= 0 && left > 0; i--) { const c = Math.min(gaps[i], left); sum += c * (i + 0.5); k += c; left -= c; }
  return k ? 1000 * k / sum : 0;
}

export interface RaceReport {
  v: 1; track: string; role: 'offline' | 'driver' | 'joiner'; cars: number; s: number;
  fps: number; low: number; thread: number; gpu: number | null; page: number; hz: number;
  size: string; scale: number; short: boolean; hours: boolean; cube: string; steps: number;
  adapter: string; cores: number; mem: number | null; os: string; gfx: string;
}
/** watches every race from here on */
export function watchRace(o: { src: PerfSource; game: GameSide; auto: boolean; setScale(s: number): void; hz(): number; device: Pick<RaceReport, 'adapter' | 'cores' | 'mem' | 'os' | 'gfx'>;
                              log(s: string): void; report(r: RaceReport): void }): AutoScale {
  const { src, game } = o, auto = new AutoScale(), gpuTime = src.timer?.reader();
  let race: null | { t0: number; t: number; frames: number; gframes: number; us: number; js: number; gaps: Uint32Array; gpu: number; gpuN: number; f: number; cars: number; track: string; driver: boolean } = null;
  let last = { t: performance.now(), frames: 0, gf: 0, us: 0 };
  const end = () => {
    const r = race!; race = null;
    if (auto.step) o.setScale(1);                       // the menus and their garage at the full size
    const s = (r.t - r.t0) / 1000, n = r.frames, gf = r.gframes;
    if (s < 10 || n < 100) return;                     // a race left at once
    const rep: RaceReport = { v: 1, track: r.track, role: !(r.f & NET) ? 'offline' : r.driver ? 'driver' : 'joiner', cars: r.cars, s: Math.round(s),
      fps: +(n / s).toFixed(1), low: +lowFps(r.gaps, 0.01).toFixed(1), thread: +(r.us / 1000 / Math.max(1, gf)).toFixed(1), gpu: r.gpuN ? +(r.gpu / r.gpuN).toFixed(1) : null, page: +(r.js / n).toFixed(1), hz: Math.round(o.hz()),
      size: `${src.W}x${src.H}`, scale: auto.scale, short: !!(r.f & SHORT), hours: !!(r.f & HOURS), cube: `${r.f >> 8 & 15}/${r.f >> 12 & 15}`, steps: auto.steps, ...o.device };
    auto.steps = 0;
    o.log(`[race perf] ${JSON.stringify(rep)}`);
    o.report(rep);
  };
  addEventListener('pagehide', () => { if (race) end(); });          // the tab closed in a race
  setInterval(() => {
    const t = performance.now(), dt = t - last.t;
    if (dt < WINDOW * 0.8) return;
    const f = game.flags(), gf = game.frames(), us = game.workUs();
    const n = src.frames - last.frames, dg = (gf - last.gf) >>> 0, du = (us - last.us) >>> 0;
    last = { t, frames: src.frames, gf, us };
    const hz = o.hz(); if (hz > 0 && !document.hidden) game.display(Math.round(1e6 / hz));
    const gpu = gpuTime?.() ?? null;
    if (!(f & RACE)) { if (race) end(); src.gaps.fill(0); src.jsAll = 0; return; }
    if (!race) {
      race = { t0: t, t, frames: 0, gframes: 0, us: 0, js: 0, gaps: new Uint32Array(src.gaps.length), gpu: 0, gpuN: 0, f, cars: f >> 16 & 63, track: game.track(), driver: !!(f & DRIVER) };
      if (auto.step) o.setScale(auto.scale);
      auto.begin(); src.gaps.fill(0); src.jsAll = 0; return;
    }
    // a hidden tab, a sleeping display, a load: no window to judge by
    if (document.hidden || dt > 2000 || n < 1 || dg < 1) { race.t0 += dt; race.t = t; src.gaps.fill(0); src.jsAll = 0; return; }
    race.t = t; race.frames += n; race.gframes += dg; race.us += du; race.js += src.jsAll; src.jsAll = 0;
    for (let i = 0; i < src.gaps.length; i++) race.gaps[i] += src.gaps[i];
    src.gaps.fill(0);
    if (gpu) { race.gpu += gpu.all * gpu.n; race.gpuN += gpu.n; }
    race.f = f; race.cars = Math.max(race.cars, f >> 16 & 63); race.driver ||= !!(f & DRIVER);
    const was = auto.scale;
    if (o.auto && auto.window(t / 1000, dt / 1000, dt / n, du / 1000 / dg, gpu ? gpu.all : null)) {
      o.log(`[auto] the GPU ${auto.scale < was ? `is the limit (${gpu ? gpu.all.toFixed(1) + ' ms' : 'no clock'}, ${(1000 * n / dt).toFixed(0)} fps)` : 'has room'}: the picture at ${Math.round(auto.scale * 100)} %`);
      o.setScale(auto.scale);
    }
  }, WINDOW / 2);
  return auto;
}
