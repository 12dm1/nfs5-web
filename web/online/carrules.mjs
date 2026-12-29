// CARRULE (user 2026-12-29): which cars a room allows. The creator picks a rule on the room's page (runtime/pu_carrule.c); this file
// says which cars that means, netgather.mjs sends it to everybody's game, whose list of cars has only those then (docs/tasks/CARRULE-room-cars.md).
//
// creator's game -> server   cars rule=<n> id=<his car> ix=<its strength> stock=<0|1>
// server -> a player's game  cars rule=0                                                                 any car
//                            cars rule=<n> police=<0|1> ids=<*|id,id,..> own=<-|*|from-to> plus=<-|id:from,..>
//   ids: the cars of the list, and a garage car of that kind without tuning; own: tuned garage cars by their strength; plus: a tuned
//   garage car of that kind from that strength on.
// The strength is the index of "similar opponents" (runtime/ext/opp_similar.cpp): the root of (hp per tonne x top speed).
export const ANY = 0, STOCK = 1, SAME = 2, SIMILAR = 3, SIMILAR_STOCK = 4;
/** rule 5 and on: the kinds of car (nfs5.car +115h), in the order of the menu's rows (pu_carrule.c k_rows) */
export const GROUPS = [
  { rule: 5, kinds: ['356', '356A', '356B'], say: 'only the 356' },
  { rule: 6, kinds: ['914'], say: 'only the 914' },
  { rule: 7, kinds: ['944'], say: 'only the 944' },
  { rule: 8, kinds: ['993T', '996T'], say: 'only the 993 Turbo and the 996 Turbo' },
  { rule: 9, kinds: ['959', 'GT2', 'GT3'], say: 'only the 959, the 911 GT2 and the 911 GT3 Cup' },
  { rule: 10, kinds: ['935', 'GT1'], say: 'only the 935 "Moby Dick" and the 911 GT1' },
];
export const RULES = 11;

// How far "similar" reaches, as a part of the creator's car: the 959 has two cars above it (GT3 Cup, GT2) and three below (996 Turbo,
// 993 Turbo, 964 Turbo 3.6), a 356 about fifteen around it.
export const BELOW = 0.865, ABOVE = 1.12;
const AT_LEAST = 2;                                       // other cars: the nearest ones, however far (the GT2 has only the GT3 in reach)
const TOP = ['935', 'GT1'], TOP_TUNED = ['993T', '996T'];  // user: a GT1 meets the Moby Dick, a GT1 and the 993 / 996 Turbo with full tuning
const FULL = 0.95;                                        // of a full tuning's strength counts as one

/** cars: [{ id, name, kind (nfs5.car +115h), stock, tuned }], the racers of the online list; ref: the creator's car { id, ix, stock }.
 *  own: the creator himself (he picks the car the others are measured by). null: any car */
export function allowed(rule, ref, cars, own = false) {
  if (!(rule > ANY && rule < RULES)) return null;
  if (rule === STOCK) return { ids: '*', own: '-', plus: '-' };
  const group = GROUPS.find(g => g.rule === rule);
  if (group) return { ids: cars.filter(c => group.kinds.includes(c.kind)).map(c => c.id), own: '-', plus: '-' };
  if (own) return rule === SAME ? { ids: '*', own: '-', plus: '-' } : { ids: '*', own: '*', plus: '-' };
  const car = cars.find(c => c.id === ref.id);
  if (rule === SAME) return { ids: [ref.id], own: '-', plus: '-' };
  const from = ref.ix * BELOW, to = ref.ix * ABOVE, far = c => Math.abs(Math.log(c.stock / ref.ix));
  const ids = new Set(cars.filter(c => c.stock >= from && c.stock <= to).map(c => c.id));
  if (ref.stock) ids.add(ref.id);
  const near = cars.filter(c => c.id !== ref.id).sort((a, b) => far(a) - far(b));
  for (const c of near) { if ([...ids].filter(id => id !== ref.id).length >= (car && TOP.includes(car.kind) ? 1 : AT_LEAST)) break; ids.add(c.id); }
  const turbos = cars.filter(c => TOP_TUNED.includes(c.kind)), top = car && TOP.includes(car.kind);
  const full = car && !ref.stock && TOP_TUNED.includes(car.kind) && ref.ix >= car.tuned * FULL;
  if (full) for (const c of cars) if (TOP.includes(c.kind)) ids.add(c.id);
  const list = cars.filter(c => ids.has(c.id)).map(c => c.id);
  if (rule === SIMILAR_STOCK) return { ids: list, own: '-', plus: '-' };
  return { ids: list, own: `${from.toFixed(1)}-${to.toFixed(1)}`, plus: top || full ? turbos.map(c => `${c.id}:${(c.tuned * FULL).toFixed(1)}`).join() : '-' };
}

export function ruleLine(rule, a, police) {
  return a ? `cars rule=${rule} police=${police ? 1 : 0} ids=${Array.isArray(a.ids) ? a.ids.join() : a.ids} own=${a.own} plus=${a.plus}` : 'cars rule=0';
}

/** the line for the room's chat */
export function ruleText(rule, name, a) {
  if (!a) return 'Any car is allowed in this room again.';
  const group = GROUPS.find(g => g.rule === rule), n = Array.isArray(a.ids) ? a.ids.length : 0;
  if (group) return `Cars in this room: ${group.say}, no tuning.`;
  if (rule === STOCK) return 'Cars in this room: any, but no tuning.';
  if (rule === SAME) return `Cars in this room: only the ${name}, no tuning.`;
  return `Cars in this room: similar to the ${name}, ${n} to choose from${rule === SIMILAR ? ' and tuned ones as fast.' : ', no tuning.'}`;
}
