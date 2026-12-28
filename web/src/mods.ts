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
  { id: 'online', name: 'Online overlay', off: {},                            // web/src/online.ts; kept with its own choices (readOnline)
    text: 'Shows how many players are in the game and tells you when somebody wants to race online. Off: the game never asks you.' },
];

/** the race's HUD, the first one unless another is chosen: `nfs5.mods` keeps "hud": "<id>" (runtime/pu_ext.c hud_scale) */
export const HUD_SIZES: { id: string; name: string; env: Record<string, string> }[] = [
  { id: 'normal', name: 'Normal', env: {} },                              // 0.67, as on the PC
  { id: 'large', name: 'Large', env: { HUD_SCALE: '0.85' } },
  { id: 'extra', name: 'Extra large', env: { HUD_SCALE: '1' } },          // as large on the screen as in 2000
];

/** ON3: what the player chose for the online overlay. yes: undefined = he was not asked yet. id: a random number of this browser for the counts
 *  (web/online/stats.mjs); min: with a mouse the overlay is a small button; note: changed in the Mods window, the game's next start has it counted */
export interface OnlineChoice { yes?: boolean; join: boolean; races: boolean; min?: boolean; id?: string; note?: 'left' | 'back' }
const ONLINE = 'nfs5.online';
export function readOnline(): OnlineChoice {
  let k: Record<string, unknown> = {};
  try { const v = JSON.parse(localStorage.getItem(ONLINE) ?? 'null') as unknown; if (v && typeof v === 'object') k = v as Record<string, unknown>; } catch { /* storage off, or not ours */ }
  return { ...(typeof k.yes === 'boolean' ? { yes: k.yes } : {}), join: k.join === true, races: k.races !== false, ...(k.min === true ? { min: true } : {}),
    ...(typeof k.id === 'string' && /^[0-9a-f]{16}$/.test(k.id) ? { id: k.id } : {}), ...(k.note === 'left' || k.note === 'back' ? { note: k.note } : {}) };
}
export function saveOnline(c: OnlineChoice): boolean {
  try { localStorage.setItem(ONLINE, JSON.stringify(c)); return true; } catch { return false; }
}

const KEY = 'nfs5.mods';
function readKept(): Record<string, unknown> {
  let kept: unknown = null;
  try { kept = JSON.parse(localStorage.getItem(KEY) ?? 'null'); } catch { /* storage off, or not ours */ }
  return (kept && typeof kept === 'object' ? kept : {}) as Record<string, unknown>;
}
/** the HUD's size */
export const readHud = () => { const id = readKept().hud; return HUD_SIZES.find(h => h.id === id) ?? HUD_SIZES[0]; };
/** which mods are on, by id */
export function readMods(): Record<string, boolean> {
  const k = readKept();
  return Object.fromEntries(MODS.map(m => [m.id, m.id === 'online' ? readOnline().yes !== false : k[m.id] !== false]));
}
/** false: this browser keeps nothing (a private window) */
export function saveMods(on: Record<string, boolean>, hud = readHud().id): boolean {
  const o = readOnline();
  if (on.online !== undefined && on.online !== (o.yes !== false) && !saveOnline({ ...o, yes: on.online, join: on.online && o.join, note: o.note ? undefined : on.online ? 'back' : 'left' })) return false;
  const off: [string, unknown][] = MODS.filter(m => m.id !== 'online' && on[m.id] === false).map(m => [m.id, false]);
  if (hud !== HUD_SIZES[0].id) off.push(['hud', hud]);
  try {
    if (off.length) localStorage.setItem(KEY, JSON.stringify(Object.fromEntries(off))); else localStorage.removeItem(KEY);
    return true;
  } catch { return false; }
}
/** the game's environment for what is off, and for the HUD's size */
export function modsEnv(on = readMods()): Record<string, string> {
  return Object.assign({}, ...MODS.filter(m => !on[m.id] || (m.needs && !on[m.needs])).map(m => m.off), readHud().env);
}
