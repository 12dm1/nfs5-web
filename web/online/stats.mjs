// ON3 (user 2026-12-27): what players do with the online overlay: who uses it, who refuses it, who takes it off, who gets into a room and races.
//   createStats({ dir }).write(event)          one line of JSON per event, <dir>/overlay-YYYY-MM.jsonl
//   node web/online/stats.mjs <dir> [days, 30] the report (deploy/overlay_stats.sh does it on the site)
//
// Kept: the time, a random number of the browser (web/src/online.ts makes it, it says nothing about the player), what happened. Not kept: names,
// accounts, addresses. Files older than KEEP months are deleted.
//   { t: ms, d: the browser's number, e: event, ... }
// From the page (match.mjs message 'ev'; only what PAGE lists is taken):
//   start { yes: 1 on | 0 off | -1 not asked yet, join, races, touch, min, v }  the game was opened
//   asked, yes, no                                                           the first question and its answer
//   left { from: panel | mods }, back                                        "Not interested" or off in Mods; on again in Mods
//   join { on, by: mouse | touch | pad }, races { on, by: panel | line }, panel (opened, once in a start), silent (two times "Not now")
//   min { on }                                                               made as small as the phone's button; full size again
// From the rules (match.mjs):
//   offer { k: found | ask | line, o }, ans { k, a: yes | no | late, auto, ms }, over { k, why }
//   go { g }, in { g, via: offer | self }, fail { why }, made { g, auto }, private { g, on }, code { ok }, sorry { g }, race { g, n, auto, priv, ds }
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const KEEP = 12, FILE_MAX = 30e6, NAME = /^overlay-(\d{4})-(\d\d)\.jsonl$/;
const bool = v => v === true, one = (...l) => v => l.includes(v) ? v : undefined;
const PAGE = {
  start: { yes: one(1, 0, -1), join: bool, races: bool, touch: bool, min: bool }, asked: {}, yes: {}, no: {}, left: { from: one('panel', 'mods') }, back: {},
  join: { on: bool, by: one('mouse', 'touch', 'pad') }, races: { on: bool, by: one('panel', 'line') }, panel: {}, silent: {}, min: { on: bool },
};
export const isId = s => typeof s === 'string' && /^[0-9a-f]{16}$/.test(s);
/** a page's event as it may be kept, or null */
export function pageEvent(v) {
  const f = typeof v.e === 'string' && Object.hasOwn(PAGE, v.e) ? PAGE[v.e] : null;
  if (!f) return null;
  const r = { e: v.e };
  for (const [k, take] of Object.entries(f)) { const x = take(v[k]); if (x !== undefined) r[k] = x; }
  return r;
}

export function createStats({ dir, log = () => {}, now = Date.now }) {
  let month = '', file = '', size = 0, broken = false;
  function open(m) {
    month = m; file = path.join(dir, `overlay-${m}.jsonl`);
    try { size = fs.statSync(file).size; } catch { size = 0; }
    const d = new Date(now()), oldest = d.getUTCFullYear() * 12 + d.getUTCMonth() - KEEP;
    try { for (const f of fs.readdirSync(dir)) { const x = NAME.exec(f); if (x && +x[1] * 12 + +x[2] - 1 < oldest) fs.unlinkSync(path.join(dir, f)); } } catch { /* the next month again */ }
  }
  return {
    /** a full disk costs the statistics, not the server */
    write(ev) {
      try {
        const t = now(), m = new Date(t).toISOString().slice(0, 7);
        if (m !== month) open(m);
        if (size > FILE_MAX) return;
        const line = JSON.stringify({ t, ...ev }) + '\n';
        fs.appendFileSync(file, line, { mode: 0o600 });
        size += line.length;
      } catch (e) { if (!broken) log(`no overlay statistics: ${e.message}`); broken = true; }
    },
  };
}

// ---- the report
export function readEvents(dir, from = 0) {
  const list = [];
  for (const f of fs.readdirSync(dir).filter(f => NAME.test(f)).sort())
    for (const l of fs.readFileSync(path.join(dir, f), 'utf8').split('\n')) { if (!l) continue; try { const v = JSON.parse(l); if (v.t >= from) list.push(v); } catch { /* a cut line */ } }
  return list;
}
export function report(events, { days = 30, now = Date.now() } = {}) {
  const out = [], put = (s = '') => out.push(s), pct = (a, b) => b ? ` (${Math.round(100 * a / b)} %)` : '';
  const dev = new Map(), get = d => { let x = dev.get(d); if (!x) dev.set(d, x = { d, starts: 0, offers: 0, yes: 0, no: 0, late: 0, rooms: 0, races: 0, first: 0, last: 0, state: '', join: false, line: true, touch: false, before: 0 }); return x; };
  const n = {}, inc = (k, v = 1) => { n[k] = (n[k] || 0) + v; }, set = {}, add = (k, d) => (set[k] ??= new Set()).add(d), size = k => set[k]?.size || 0;
  const kinds = { found: {}, ask: {}, line: {} }, day = new Map(), leftAfter = [];
  for (const v of events) {
    const k = new Date(v.t).toISOString().slice(0, 10), D = day.get(k) || day.set(k, { dev: new Set(), offers: 0, yes: 0, rooms: 0, races: 0, left: 0 }).get(k);
    if (v.e === 'race') {
      inc('race'); D.races++; if (v.auto) inc('raceAuto'); if (v.priv) inc('racePriv'); inc('raceN' + Math.min(v.n, 8));
      for (const d of v.ds || []) { get(d).races++; add('raced', d); }
      continue;
    }
    if (!v.d) { inc('noId'); continue; }
    const x = get(v.d); x.first ||= v.t; x.last = v.t; D.dev.add(v.d);
    const K = v.k && kinds[v.k], kin = f => { if (K) K[f] = (K[f] || 0) + 1; };
    switch (v.e) {
      case 'start': x.starts++; inc('start'); x.touch = v.touch; x.state = v.yes === 1 ? 'on' : v.yes === 0 ? x.state.startsWith('off') || x.state === 'refused' ? x.state : 'off' : x.state || 'not asked'; x.join = v.join; x.min = v.min === true; x.line = v.races; break;
      case 'asked': add('asked', v.d); if (x.state !== 'on') x.state = 'no answer'; break;
      case 'yes': add('yes', v.d); x.state = 'on'; break;
      case 'no': add('no', v.d); x.state = 'refused'; x.join = false; break;
      case 'left': add(v.from === 'mods' ? 'leftMods' : 'leftPanel', v.d); x.state = v.from === 'mods' ? 'off (Mods)' : 'off (panel)'; x.join = false; leftAfter.push(x.before); D.left++; break;
      case 'back': add('back', v.d); x.state = 'on'; break;
      case 'join': x.join = v.on; if (v.on) add('ticked', v.d); break;
      case 'races': x.line = v.on; if (!v.on) add(v.by === 'line' ? 'lineOffLine' : 'lineOffPanel', v.d); break;
      case 'panel': add('panel', v.d); break;
      case 'min': x.min = v.on; add(v.on ? 'small' : 'big', v.d); break;
      case 'silent': add('silent', v.d); break;
      case 'offer': x.offers++; x.before++; kin('offer'); D.offers++; add('offered', v.d); break;
      case 'ans': kin(v.a === 'yes' && v.auto ? 'auto' : v.a); if (v.a === 'yes') { x.yes++; D.yes++; add('accepted', v.d); } else x[v.a]++; break;
      case 'over': kin('over'); break;
      case 'go': inc('go'); break;
      case 'in': inc(v.via === 'offer' ? 'inOffer' : 'inSelf'); x.rooms++; D.rooms++; add('in', v.d); break;
      case 'made': inc(v.auto ? 'madeAuto' : 'madeSelf'); x.rooms++; D.rooms++; add('in', v.d); break;
      case 'fail': inc('fail'); break;
      case 'private': if (v.on) inc('private'); break;
      case 'code': inc(v.ok ? 'codeOk' : 'codeBad'); break;
      case 'sorry': inc('sorry'); break;
    }
  }
  const all = [...dev.values()].filter(x => x.first), count = f => all.filter(f).length, row = (a, b) => put(`  ${a.padEnd(44)} ${b}`);
  put(`Online overlay, the last ${days} days: ${events.length} events, ${all.length} browsers (${count(x => x.touch)} with a touch screen), ${n.start || 0} starts of the game`);
  if (!all.length) return out.join('\n');
  put(); put('THE FIRST QUESTION ("Shall we tell you when other players want to race?")');
  const asked = size('asked'), answered = new Set([...(set.yes || []), ...(set.no || [])]).size;
  row('asked', asked); row('Yes', size('yes') + pct(size('yes'), asked)); row('No', size('no') + pct(size('no'), asked)); row('left without an answer', Math.max(0, asked - answered) + pct(Math.max(0, asked - answered), asked));
  put(); put('HOW IT STANDS NOW, browsers');
  const on = count(x => x.state === 'on');
  row('overlay on', on + pct(on, all.length)); row('  of them "Join when possible" ticked', count(x => x.state === 'on' && x.join)); row('  of them kept small', count(x => x.state === 'on' && x.min && !x.touch)); row('  of them no line during races', count(x => x.state === 'on' && !x.line));
  for (const s of ['refused', 'off (panel)', 'off (Mods)', 'off', 'no answer', 'not asked']) if (count(x => x.state === s)) row({ refused: 'refused at the first question', 'off (panel)': 'taken off: "Not interested"', 'off (Mods)': 'taken off in Mods', off: 'off since before these days', 'no answer': 'asked, no answer yet', 'not asked': 'not asked yet' }[s], count(x => x.state === s));
  put(); put('WHAT THEY DID, browsers');
  row('made it small / full size again', `${size('small')} / ${size('big')}`); row('opened the panel', size('panel')); row('ticked "Join when possible"', size('ticked'));
  row('took it off', new Set([...(set.leftPanel || []), ...(set.leftMods || [])]).size + (leftAfter.length ? `   after ${leftAfter.sort((a, b) => a - b)[leftAfter.length >> 1]} questions (median)` : '')); row('turned it on again', size('back'));
  row('"Not during races"', size('lineOffLine') + size('lineOffPanel')); row('silent after two "Not now"', size('silent'));
  put(); put('QUESTIONS'); put(`  ${''.padEnd(26)}${['shown', 'yes', 'countdown', 'not now', 'no answer', 'gone'].map(s => s.padStart(11)).join('')}`);
  for (const [k, t] of [['found', 'Race found (he asked)'], ['ask', '"wants to race online"'], ['line', 'the line in a race']]) { const q = kinds[k]; put(`  ${t.padEnd(26)}${['offer', 'yes', 'auto', 'no', 'late', 'over'].map(f => String(q[f] || 0).padStart(11)).join('')}`); }
  row('browsers asked / said yes', `${size('offered')} / ${size('accepted')}${pct(size('accepted'), size('offered'))}`);
  put(); put('ROOMS AND RACES');
  row('went to a room after a question', `${n.go || 0}, arrived ${(n.inOffer || 0) + (n.madeAuto || 0)}, failed ${n.fail || 0}`); row('came in from the list by themselves', n.inSelf || 0);
  row('rooms made by the server / by players', `${n.madeAuto || 0} / ${n.madeSelf || 0}   private ${n.private || 0}, right codes ${n.codeOk || 0}, wrong ${n.codeBad || 0}`); row('a player\'s room nobody came to', n.sorry || 0);
  const two = Object.entries(n).filter(([k]) => /^raceN[2-8]$/.test(k)).reduce((a, [, v]) => a + v, 0);
  row('online races', `${n.race || 0}, with two or more players ${two}, started by itself ${n.raceAuto || 0}, private ${n.racePriv || 0}`); row('browsers that raced online', size('raced'));
  put(); put('BY DAY'); put(`  ${'day'.padEnd(12)}${['browsers', 'questions', 'yes', 'in rooms', 'races', 'taken off'].map(s => s.padStart(11)).join('')}`);
  for (const [k, v] of [...day].sort().slice(-21)) put(`  ${k.padEnd(12)}${[v.dev.size, v.offers, v.yes, v.rooms, v.races, v.left].map(s => String(s).padStart(11)).join('')}`);
  put(); put('THE MOST ACTIVE BROWSERS'); put(`  ${'number'.padEnd(9)}${'device'.padEnd(8)}${'state'.padEnd(13)}${['starts', 'questions', 'yes', 'not now', 'rooms', 'races'].map(s => s.padStart(10)).join('')}   last seen`);
  for (const x of all.sort((a, b) => b.races - a.races || b.yes - a.yes || b.offers - a.offers || b.starts - a.starts).slice(0, 15))
    put(`  ${x.d.slice(0, 6).padEnd(9)}${(x.touch ? 'touch' : 'PC').padEnd(8)}${(x.state + (x.state === 'on' && x.join ? ' +join' : '')).padEnd(13)}${[x.starts, x.offers, x.yes, x.no, x.rooms, x.races].map(s => String(s).padStart(10)).join('')}   ${new Date(x.last).toISOString().slice(0, 16).replace('T', ' ')}`);
  return out.join('\n');
}
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const dir = process.argv[2], days = +(process.argv[3] || 30);
  if (!dir || !(days > 0)) { console.error('node stats.mjs <folder of the online server\'s logs> [days, 30]'); process.exit(2); }
  console.log(report(readEvents(dir, Date.now() - days * 86400e3), { days }));
}
