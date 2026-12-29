// CTRL1: the controls (controls.ts) of a signed-in player go to the account and come from it. Not as a file of the saves: there the newer
// side wins as a whole, and a key changed on one device would put its old career over a newer one.
// What was last the same on both sides is kept here ('nfs5.controls.sync'): a part changed here since then (the keyboard, the pad, the wheel,
// each option) goes up, the others come from the account. Which devices were asked about stays on the device.
import { OPTIONS, TOUCH, onSaved, parseKept, saveKept, type Kept } from '../controls';
import { api, CloudError } from './api';

const STORE = 'nfs5.controls.sync';
const same = (a: unknown, b: unknown) => JSON.stringify(a ?? null) === JSON.stringify(b ?? null);
/** base: what both sides last had (null: they never met; then the account's own choices come first) */
export function merge(here: Kept, there: Kept, base: Kept | null): Kept {
  const out: Kept = { v: 1, opt: { ...here.opt }, asked: here.asked };
  const mine = <T>(h: T, t: T, b: T | undefined, usual?: T) => base ? !same(h, b) : t === undefined || same(t, usual);
  const keys = mine(here.keyboard, there.keyboard, base?.keyboard) || (base !== null && here.preset !== base.preset) ? here : there;
  if (keys.keyboard) out.keyboard = keys.keyboard;
  if (keys.preset) out.preset = keys.preset;
  for (const d of ['pad', 'wheel'] as const) { const v = mine(here[d], there[d], base?.[d]) ? here[d] : there[d]; if (v) out[d] = v; }
  const fields = <T extends object>(h: T, t: T, b: T | undefined, usual: T) => Object.fromEntries((Object.keys(usual) as (keyof T)[]).map(f => [f, mine(h[f], t[f], b?.[f], usual[f]) ? h[f] : t[f]])) as T;
  out.opt = fields(here.opt, there.opt, base?.opt, OPTIONS);
  if (here.touch || there.touch) out.touch = fields(here.touch ?? TOUCH, there.touch ?? TOUCH, base ? base.touch ?? TOUCH : undefined, TOUCH);
  return parseKept(JSON.stringify(out));
}
const shared = (k: Kept) => { const { asked: _, ...rest } = parseKept(JSON.stringify(k)); return rest; };

export class ControlsSync {
  private user: string | null = null; private at = 0; private base: Kept | null = null;
  private timer: ReturnType<typeof setTimeout> | null = null; private busy = false;
  constructor(private get: () => Kept, private use: (k: Kept) => void, private note: (s: string) => void = () => { }) {
    onSaved.push(() => this.changed());
  }
  /** at the page's start and after signing in; no account, no cloud on this server: nothing happens */
  async start(): Promise<void> {
    try {
      const r = await api.controls();
      if (!r?.user) { this.stop(); return; }
      let s: { user?: string; kept?: unknown } = {};
      try { s = JSON.parse(localStorage.getItem(STORE) ?? '{}') as typeof s; } catch { /* none */ }
      this.user = r.user; this.base = s?.user === r.user && s.kept ? parseKept(JSON.stringify(s.kept)) : null;
      this.take(r.at, r.kept);
      await this.push();
    } catch (e) { this.note(`[cloud] controls: ${e instanceof Error ? e.message : e}`); }
  }
  stop() { this.user = null; if (this.timer) clearTimeout(this.timer); this.timer = null; }
  private take(at: number, kept: unknown) {
    this.at = at;
    if (!kept) { this.base = null; return; }
    const there = parseKept(JSON.stringify(kept)), here = this.get(), now = merge(here, there, this.base);
    this.settle(there);
    if (!same(shared(now), shared(here))) { this.use(now); saveKept(now); this.note('[cloud] controls: taken from the account'); }
  }
  private settle(k: Kept) { this.base = k; try { localStorage.setItem(STORE, JSON.stringify({ user: this.user, kept: shared(k) })); } catch { /* not kept */ } }
  private changed() {
    if (!this.user) return;
    if (this.timer) clearTimeout(this.timer);
    this.timer = setTimeout(() => { this.timer = null; void this.push().catch(e => this.note(`[cloud] controls: ${e instanceof Error ? e.message : e}`)); }, 1500);
  }
  private async push() {
    if (this.busy) { this.changed(); return; }
    this.busy = true;
    try {
      for (let k = 0; k < 3 && this.user; k++) {
        const here = this.get(), usual = parseKept(null);
        if (same(shared(here), shared(this.base ?? usual))) return;
        try { this.at = (await api.putControls(this.at, shared(here))).at; this.settle(parseKept(JSON.stringify(here))); this.note('[cloud] controls: sent to the account'); return; }
        catch (e) {      // another device was first: together with its change once more
          if (!(e instanceof CloudError) || e.status !== 412) throw e;
          const r = await api.controls(); if (!r?.user) { this.stop(); return; } this.take(r.at, r.kept);
        }
      }
    } finally { this.busy = false; }
  }
  /** the page goes: what waits is sent now */
  flush() { if (this.timer) { clearTimeout(this.timer); this.timer = null; void this.push().catch(() => { }); } }
}
