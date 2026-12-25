// MODS1 (user 2026-12-25): what this version adds to the picture of the 2000 game and a player can turn off, in the "Mods"
// window of the PLAY page (play.ts). Kept on this device: localStorage 'nfs5.mods' = {"<id>": false} for each one that is off
// (one that is not in it, a new one too, is on). The game page (main.ts) hands them to the game as its environment.
export type Mod = {
  id: string;
  name: string;
  text: string;
  needs?: string;                          // another mod's id: without that one this one shows nothing
  off: Record<string, string>;             // the game's environment when it is off (runtime/)
};
export const MODS: Mod[] = [
  { id: 'headlights', name: 'New headlights', off: { HEADLIGHTS: '0' },       // runtime/pu_paint.c pu_head_frame, pu_head_old; main.ts: the lamps' glare (LAMP1)
    text: 'Real beams on the road, on walls and on other cars, with shadows, and the glare around lamps. Off: the simple headlights and lamps of the original game; easier on a slow computer.' },
  { id: 'paint', name: 'New car paint', off: { PAINT: '0' },                  // runtime/web/r_web.c game_state
    text: 'Metallic paint with clear coat and sun glints, real glass and rims. Off: the original look of the cars.' },
  { id: 'reflections', name: 'Live reflections', needs: 'paint', off: { CUBE: '0' },   // runtime/pu_cube.c
    text: 'Cars mirror the track around them as you drive. Off: the fixed reflection of the original game; easier on a slow computer.' },
];

const KEY = 'nfs5.mods';
/** which mods are on, by id */
export function readMods(): Record<string, boolean> {
  let kept: unknown = null;
  try { kept = JSON.parse(localStorage.getItem(KEY) ?? 'null'); } catch { /* storage off, or not ours */ }
  const k = (kept && typeof kept === 'object' ? kept : {}) as Record<string, unknown>;
  return Object.fromEntries(MODS.map(m => [m.id, k[m.id] !== false]));
}
/** false: this browser keeps nothing (a private window) */
export function saveMods(on: Record<string, boolean>): boolean {
  const off = MODS.filter(m => on[m.id] === false).map(m => [m.id, false]);
  try {
    if (off.length) localStorage.setItem(KEY, JSON.stringify(Object.fromEntries(off))); else localStorage.removeItem(KEY);
    return true;
  } catch { return false; }
}
/** the game's environment for what is off */
export function modsEnv(on = readMods()): Record<string, string> {
  return Object.assign({}, ...MODS.filter(m => !on[m.id] || (m.needs && !on[m.needs])).map(m => m.off));
}
