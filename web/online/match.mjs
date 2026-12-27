// nfs5-web ON3: the online overlay's side of the online server: who would like to race, who is asked, which room they go to
// (design: docs/research/ON3-who-is-online.md section 6, how it is built: docs/tasks/ON3-online-overlay.md).
//
// Every page that has the overlay on says what it is doing over its /lan socket (vnet.mjs frame kind 0x50, JSON text; the page's part is
// web/src/online.ts). A page that says nothing (an older one, the overlay refused) is counted as "in the game" and never asked.
//   page -> server
//     { t: 'me', yes, join, ask, races, where, act, hid, name, id, hi }   all of it, at every change (hi: the first one of a connection)
//         yes: the overlay is on; join: "Join when possible"; ask: may be asked now (the page keeps the 10 minutes and the two "Not now");
//         races: may be told during a race; act: moved in the last 7 s; hid: in another tab
//         where: menu | lobby (the list of games) | room | sub (a room's settings) | race (a single race) | net | career | other
//         id: a random number of the browser, only for the counts (stats.mjs)
//     { t: 'ans', id, a: 'yes' | 'no' | 'late', auto }            the answer to an offer; auto: the countdown gave it
//     { t: 'code', game, code }                                   the two letters of a private lobby
//     { t: 'fail', why }                                          it could not get into the room
//     { t: 'ev', e, ... }                                         something to count that only the page knows (stats.mjs PAGE)
//   server -> page
//     { t: 'n', game, ready, open }                               the three numbers
//     { t: 'offer', id, kind, who, n, room }                      kind: found (he wants to join) | ask (a message) | line (in a race); room: there is one
//     { t: 'off', id, why }                                       the offer is over
//     { t: 'go', game }                                           go into this game; 0 = make one
//     { t: 'wait' }                                               the room is being made
//     { t: 'call', who }                                          sound and the tab's title: somebody is there, he is not
//     { t: 'joined', who }                                        to the creator: somebody came
//     { t: 'code', ok, game, wait }
// The settings of a room travel over the game's own control line (nettest.c career_tick -> pu_online.c): "private 0|1" from the
// creator's game; "room ready" (back to the room's page, READY) and "room start" (START RACE) to the games.
//
// The state of a room is g.m, plain data: it goes through a planned restart with the lobby (netgather.mjs dump).

import { isId, pageEvent } from './stats.mjs';

export const T = {
  tell: 10000,           // a room somebody made himself: the others are told after that
  first: 2500,           // the chat's first line waits for the room's page
  sorry: 40000,          // ... and after that much without anybody: "Sorry, nobody ..."
  start: 60000,          // a room the server made starts by itself, from the second player on
  late: 15000,           // who comes later than that before the start gets this much
  ready: 4000,           // everybody back to the room's page before the start
  retry: 8000, tries: 3, // the creator's game did not start
  make: 45000,           // a room that was not made in this time, a player who did not arrive
  offer: 120000, ask: 660000,   // an offer nobody answered is forgotten (the page answers earlier); a message in the menus stays long
  pause: 120000,         // "Not now" of somebody who has "Join when possible" on
  quiet: 30000,          // a question that went away by itself (the other one left, the room closed): that long no new one
  away: 600000,          // for whom others are still asked while he is away
  call: 60000,           // sounds, at most that often
  hidden: 120000,        // a page in the background is not "in the game" any more
  wrong: 60000, wrongs: 5,
};
const EVENTS = 200;                                                      // what one page may have counted
const MAX = 8, LETTERS = 'ABCDEFGHJKLMNPQRSTUVWXYZ';                     // no I and no O: read as 1 and 0
const PLACES = new Set(['menu', 'lobby', 'race']);                       // where somebody may be spoken to

// Names are typed by players and shown to strangers: not these. After the usual disguises (4 for a, 0 for o ...) and without what is
// between the letters. Short on purpose; the lobby itself shows names as they are.
const RUDE = /fuck|fuk|shit|cunt|nigg|fagg|faggot|bitch|whore|slut|rape|dick|cock|penis|pussy|porn|hitler|nazi|heil|kkk|retard|pidor|pidar|blyat|bljat|suka|hui$|^hui|xuy|huy|huj|pizd|jeban|jebat|ebat|mudak|gandon|zalup|пид[оа]р|бля|сук[аи]|ху[йяеи]|пизд|еба|ёба|муда|гандон|залуп|шлюх|хуй/i;
const LEET = { 0: 'o', 1: 'i', 3: 'e', 4: 'a', 5: 's', 7: 't', '@': 'a', $: 's', '!': 'i' };
export function cleanWho(name) {
  const n = String(name || '').trim();
  if (!n || /^player$/i.test(n)) return 'A player';
  const flat = n.toLowerCase().replace(/[013457@$!]/g, x => LEET[x]).replace(/[^a-zа-яё]/g, '').replace(/(.)\1{2,}/g, '$1');
  return RUDE.test(flat) || RUDE.test(n) ? 'A player' : n;
}

/** tabs(): the connected pages; games: the lobby's; humans(g): a game's players; say(g, text), sayTo(g, c, text): the room's chat; ctl(c, text): a
 *  control line to a player's game; ready(g, c): his READY; changed(g): the lists of games; send(tab, message); stat(event): counted (stats.mjs) */
export function createMatch({ tabs, games, humans, say: chat, sayTo, ctl, ready, changed, send, stat = () => {}, log = () => {}, now = Date.now, random = Math.random }) {
  let nextOffer = 1, sent = '';
  const say = (g, text) => { log(`match: chat of game #${g.id}: ${text.replace(/Code: \w+/, 'Code: --')}`); chat(g, text); };
  const wrong = new Map();                                             // address -> { n, till }
  const all = () => [...tabs()].filter(t => t.m && (t.socket || t.socket === undefined));
  const who = t => cleanWho(t.account || t.m.name);
  const tabOf = c => c && c.rinfo && c.rinfo.tab || null;
  const proto = t => t.proto || 0;
  const note = (t, ev) => stat({ ...(t && t.m && t.m.d ? { d: t.m.d } : {}), ...ev });

  // ---- who and where
  const free = t => t.m.yes && PLACES.has(t.m.where) && !t.m.going;
  const isReady = t => free(t) && t.m.join;
  const here = t => t.m.act && !t.m.hid;
  /** on whose behalf others may be asked: he is there, or he left the page not long ago and hears the sound */
  const wants = t => isReady(t) && now() >= t.m.noTill && (here(t) || now() - t.m.hereAt < T.away);
  const isOpen = g => !!g && !!g.host && games.get(g.id) === g && !g.racing && !(g.m && g.m.priv) && humans(g).length < MAX;
  const hostAt = g => { const t = tabOf(g.host); return t && t.m ? t.m.where : 'room'; };
  function room(t, fits) {
    const list = [...games.values()].filter(g => isOpen(g) && !!g.m && !!tabOf(g.host) && !g.host.away && fits(g) && !t.m.no.has(g.id) && proto(tabOf(g.host)) === proto(t) && tabOf(g.host) !== t);
    return list.sort((a, b) => humans(b).length - humans(a).length || a.id - b.id)[0] || null;
  }
  const opened = g => now() - g.m.at >= T.first;                         // its page is up: a lobby that is to be private has said so
  /** a room he may be told of */
  const roomFor = t => room(t, g => g.m.told);
  /** where somebody goes who said yes: also a room whose creator still waits for the others to be told (he is not in its settings, where he
   *  may be making it private). Without it the yes made a second room beside the first, and both sat alone (2026-12-27, #109 and #110) */
  const roomNow = t => room(t, g => g.m.told || opened(g) && hostAt(g) !== 'sub');
  /** a room that is just being opened: nobody else has to make one */
  const roomSoon = t => room(t, g => !g.m.told && !opened(g));
  const quiet = t => now() < (t.m.quietTill || 0);
  const maker = () => all().find(t => t.m.going && t.m.going.make) || null;
  function numbers() {
    const n = now();
    return { game: [...tabs()].filter(t => (t.socket || t.socket === undefined) && !(t.m && t.m.hid && n - t.m.hidAt > T.hidden)).length,
             ready: all().filter(isReady).length, open: [...games.values()].filter(isOpen).length };
  }

  // ---- offers
  function offer(t, kind, g, from, n = 1) {
    const id = nextOffer++;
    t.m.offer = { id, kind, game: g ? g.id : 0, from: from ? from.vip : 0, at: now() };
    log(`match: ${kind} ${id} to ${who(t)}${g ? `, game #${g.id}` : ''}${from ? `, for ${who(from)}` : ''}`);
    note(t, { e: 'offer', k: kind, o: id });
    send(t, { t: 'offer', id, kind, who: g ? cleanWho(g.host.persona) : from ? who(from) : 'A player', n, room: !!g });
    return id;
  }
  function off(t, why) {
    const o = t.m.offer; if (!o) return;
    t.m.offer = null;
    log(`match: offer ${o.id} to ${who(t)} is over: ${why}`);
    note(t, { e: 'over', k: o.kind, why });
    send(t, { t: 'off', id: o.id, why });
  }
  /** is there still somebody behind the offer */
  function holds(t) {
    const o = t.m.offer;
    if (o.game && isOpen(games.get(o.game))) return true;
    if (o.game) return false;
    if (maker() || roomNow(t) || roomSoon(t)) return true;
    return all().some(x => x !== t && isReady(x) && now() >= x.m.noTill && (o.kind === 'found' ? here(x) || !!x.m.offer : x.vip === o.from));
  }
  function go(t, g) {
    t.m.offer = null;
    t.m.going = { game: g ? g.id : 0, make: !g, at: now() };
    log(`match: ${who(t)} goes ${g ? `to game #${g.id}` : 'to make a room'}`);
    note(t, { e: 'go', g: g ? g.id : 0 });
    send(t, { t: 'go', game: g ? g.id : 0 });
    if (g) {
      if (g.m) g.m.came = true;
      if (g.host) say(g, `${who(t)} is coming.`);
    }
  }
  function accept(t, auto) {
    note(t, { e: 'ans', k: t.m.offer.kind, a: 'yes', auto, ms: now() - t.m.offer.at });
    const o = t.m.offer, want = o.game ? games.get(o.game) : null, g = isOpen(want) ? want : roomNow(t);
    if (g) { go(t, g); return; }
    if (o.game) { off(t, 'gone'); return; }
    if (maker() || roomSoon(t)) { t.m.offer = null; t.m.going = { game: 0, make: false, at: now() }; send(t, { t: 'wait' }); return; }
    if (!holds(t)) { off(t, 'gone'); return; }
    go(t, null);
  }
  function refuse(t, late) {
    const o = t.m.offer, later = late && o.kind !== 'found';           // not answered is not refused: the page says when he may be told again
    note(t, { e: 'ans', k: o.kind, a: late ? 'late' : 'no', ms: now() - o.at });
    t.m.offer = null;
    if (o.game && !later) t.m.no.add(o.game);
    if (t.m.join && !later) t.m.noTill = now() + T.pause;
    log(`match: ${who(t)} ${late ? 'did not answer' : 'said not now to'} offer ${o.id}`);
  }
  /** somebody who asked for it and does not look: a sound, once for each thing */
  function call(t, key, name) {
    if (t.m.calledFor === key || now() - t.m.calledAt < T.call) return;
    t.m.calledFor = key; t.m.calledAt = now();
    log(`match: calls ${who(t)}`);
    send(t, { t: 'call', who: name });
  }

  function matching() {
    const list = all().filter(t => free(t) && !t.m.offer);
    for (const t of list) {
      const g = roomFor(t);
      if (!g) continue;
      if (t.m.join && now() >= t.m.noTill) {
        if (!here(t)) call(t, 'g' + g.id, cleanWho(g.host.persona));
        else if (t.m.where !== 'race') offer(t, 'found', g, null, humans(g).length);
        else if (t.m.races && t.m.ask && !quiet(t)) { offer(t, 'line', g, null, humans(g).length); g.m.racers++; }
      } else if (!t.m.join && t.m.ask && !quiet(t) && here(t) && (t.m.where !== 'race' || t.m.races)) {
        offer(t, t.m.where === 'race' ? 'line' : 'ask', g, null, humans(g).length);
        if (t.m.where === 'race') g.m.racers++;
      } else continue;
      if (t.m.offer && t.m.where !== 'race') g.m.asked++;
    }
    if (maker()) return;                                               // the next look finds its room
    // nobody has a room: two who want to race are brought together, and one who does is worth a question to the others
    // (a room that opens now is told to them in a moment: no second one beside it)
    const waiting = all().filter(t => wants(t) && !roomNow(t) && !roomSoon(t));
    if (!waiting.length) return;
    const there = waiting.filter(t => here(t) && t.m.where !== 'race');
    if (waiting.length > 1) {
      for (const t of waiting) {
        const others = waiting.filter(x => x !== t), best = others.find(here) || others[0];
        if (t.m.offer) continue;
        if (!here(t)) { if (others.some(here)) call(t, 'w' + best.vip, who(best)); continue; }
        if (t.m.where === 'race') { if (t.m.races && t.m.ask && !quiet(t)) offer(t, 'line', null, best, others.length); continue; }
        if (there.length > 1) offer(t, 'found', null, best, others.filter(here).length);
      }
    }
    if (there.length > 1) return;
    const from = there[0] || waiting.sort((a, b) => b.m.hereAt - a.m.hereAt)[0];
    for (const t of all()) {
      if (t === from || !free(t) || t.m.offer || t.m.join || !t.m.ask || quiet(t) || !here(t) || proto(t) !== proto(from)) continue;
      if (t.m.where !== 'race') offer(t, 'ask', null, from);
      else if (t.m.races) offer(t, 'line', null, from);
    }
  }

  // ---- rooms
  const said = (g, key) => g.m.said.includes(key) || !g.m.said.push(key);
  const STAYS = 'Your game stays open, we will call you when someone comes.';
  const plural = (n, one, many) => `${n} ${n === 1 ? one : many}`;
  function ownRoom(g) {                                                // somebody made it himself
    const m = g.m, t = tabOf(g.host), place = t && t.m ? t.m.where : 'room', age = now() - m.at;
    if (m.priv || g.racing || g.host.away || age < T.first) { m.look = now(); return; }
    if (!m.told) {
      const others = [...tabs()].filter(x => x !== t && (x.socket || x.socket === undefined));
      const askable = all().filter(x => x !== t && free(x) && (x.m.join ? wants(x) : x.m.ask && here(x) && (x.m.where !== 'race' || x.m.races)));
      if (!said(g, 'tell')) {
        if (humans(g).length > 1) { m.told = true; return; }
        if (!askable.length) {
          say(g, others.length ? 'Nobody can be asked right now.' : 'Nobody else is in the game right now.');
          say(g, STAYS); m.told = true; m.toldAt = 0;
          return;
        }
        say(g, 'Other players will be told in 10 seconds. Friends only? Settings, Private Lobby.');
        m.left = T.tell; m.look = now();
        return;
      }
      if (place !== 'sub') m.left -= now() - m.look;                   // in the settings the clock stands still
      m.look = now();
      if (m.left > 0) return;
      m.told = true; m.toldAt = now(); m.asked = m.racers = 0;
      return;
    }
    if (!m.toldAt || humans(g).length > 1) return;
    if (now() - m.toldAt >= 1000 && !said(g, 'asked')) {
      if (m.asked) say(g, `${plural(m.asked, 'player was', 'players were')} asked.${m.racers ? ` ${plural(m.racers, 'more is', 'more are')} racing, we ask them after the finish.` : ''}`);
      else if (m.racers) say(g, `${plural(m.racers, 'player is', 'players are')} racing, we ask them after the finish.`);
    }
    const coming = all().some(x => x.m.going && x.m.going.game === g.id) || all().some(x => x.m.offer && x.m.offer.game === g.id && now() - x.m.offer.at < T.sorry);
    if (now() - m.toldAt >= T.sorry && !coming && !m.came && !said(g, 'sorry')) { note(t, { e: 'sorry', g: g.id }); say(g, 'Sorry, nobody is ready to play online right now.'); say(g, STAYS); }
  }
  const SECONDS = [60, 30, 10];
  /** the room's page starts with an empty chat every time it opens: the creator gets the code again when he is back from the settings */
  function codeAgain(g) {
    const t = tabOf(g.host), place = t && t.m ? t.m.where : 'room', was = g.m.place;
    g.m.place = place;
    if (g.m.priv && place === 'room' && was === 'sub') sayTo(g, g.host, `Private lobby: nobody will be asked. Code: ${g.m.code}`);
  }
  function serverRoom(g) {                                             // the server had it made: it starts by itself
    const m = g.m, people = humans(g), menu = people.filter(c => !c.away && !c.arriving);
    if (g.racing || m.priv) { m.startAt = 0; m.pressed = 0; return; }
    if (g.host.away || people.length < 2 || menu.length < 2) {
      if (m.startAt && people.length < 2) say(g, 'The other players have left, the start is stopped.');
      m.startAt = 0; m.pressed = 0; m.count = 0;
      return;
    }
    const n = now();
    if (!m.startAt) {
      m.startAt = n + T.start; m.count = people.length; m.step = 60;
      say(g, 'Race starts in 60 seconds. Press READY to start earlier.');
      return;
    }
    if (people.length > m.count && m.startAt - n < T.late) { m.startAt = n + T.late; m.pressed = 0; say(g, 'A new player is here. Race starts in 15 seconds.'); }
    m.count = people.length;
    if (!m.pressed && m.startAt - n > 11000 && people.every(c => c === g.host || (!c.away && ready(g, c)))) {
      m.startAt = n + 10000; m.step = 10; say(g, 'Everybody is ready. Race starts in 10 seconds.');
    }
    const left = Math.ceil((m.startAt - n) / 1000);
    for (const s of SECONDS) if (s < m.step && left <= s) { m.step = s; say(g, `Race starts in ${s} seconds.`); break; }
    if (left * 1000 <= T.ready && !m.readied) { m.readied = true; for (const c of people) ctl(c, 'room ready'); }
    if (left > 0) return;
    if (people.some(c => c.arriving)) return;
    if (m.pressed && n - m.pressedAt < T.retry) return;
    if (m.pressed >= T.tries) { if (!said(g, 'press')) say(g, `${cleanWho(g.host.persona)}, please press START RACE.`); return; }
    m.pressed++; m.pressedAt = n; m.readied = false;
    log(`match: game #${g.id} starts by itself (${m.pressed})`);
    ctl(g.host, 'room start');
  }

  function tick() {
    const n = now();
    for (const t of all()) {
      const m = t.m;
      if (here(t)) m.hereAt = n;
      if (m.offer && (!free(t) || !m.yes)) off(t, 'elsewhere');
      if (m.offer && n - m.offer.at > (m.offer.kind === 'ask' ? T.ask : T.offer)) refuse(t, true);
      if (m.offer && !holds(t)) { if (m.offer.kind !== 'found') m.quietTill = n + T.quiet; off(t, 'gone'); }
      if (m.going && n - m.going.at > T.make) { log(`match: ${who(t)} did not arrive`); note(t, { e: 'fail', why: 'time' }); m.going = null; send(t, { t: 'off', id: 0, why: 'failed' }); }
    }
    for (const g of [...games.values()]) if (g.host && g.m) { codeAgain(g); if (g.m.auto) serverRoom(g); else ownRoom(g); }
    // who waits for a room that nobody makes any more: the first of them makes it
    const lost = all().filter(t => t.m.going && !t.m.going.make && !t.m.going.game);
    if (lost.length && !maker()) { const g = roomNow(lost[0]); if (g) for (const t of lost) go(t, g); else if (!roomSoon(lost[0])) go(lost[0], null); }
    matching();
    const c = numbers(), text = JSON.stringify(c);
    for (const t of all()) if (t.m.yes && (text !== sent || !t.m.told)) { t.m.told = true; send(t, { t: 'n', ...c }); }
    sent = text;
  }

  function message(t, v) {
    if (!v || typeof v !== 'object') return;
    if (v.t === 'me') {
      const m = t.m || (t.m = { offer: null, going: null, no: new Set(), noTill: 0, calledAt: 0, calledFor: '', hereAt: now(), hidAt: now(), told: false });
      const wasHid = m.hid, wasJoin = m.join;
      Object.assign(m, { yes: v.yes === true, join: v.join === true, ask: v.ask === true, races: v.races !== false, act: v.act === true, hid: v.hid === true,
                         where: String(v.where || 'other').slice(0, 8), name: String(v.name || '').slice(0, 24) });
      if (isId(v.id)) m.d = v.id;
      if (m.hid && !wasHid) m.hidAt = now();
      if (v.hi) m.told = false;                                              // a new connection: the numbers again
      if (m.join && !wasJoin) { m.noTill = 0; m.no.clear(); }                 // ticked again: he wants it now
      if (here(t)) m.hereAt = now();
      return;
    }
    if (!t.m) return;
    if (v.t === 'ev') {
      const e = pageEvent(v);
      if (e && (t.m.evs = (t.m.evs || 0) + 1) <= EVENTS) note(t, e.e === 'start' ? { ...e, v: t.version || '' } : e);
      return;
    }
    if (v.t === 'ans') {
      if (!t.m.offer || t.m.offer.id !== v.id) { if (v.a === 'yes') send(t, { t: 'off', id: v.id, why: 'gone' }); return; }
      if (v.a === 'yes') accept(t, v.auto === true); else refuse(t, v.a !== 'no');
    } else if (v.t === 'fail') {
      if (t.m.going) { log(`match: ${who(t)} could not get in`); note(t, { e: 'fail', why: /^[a-z]{1,12}$/.test(v.why) ? v.why : 'page' }); if (t.m.going.game) t.m.no.add(t.m.going.game); t.m.going = null; }
    } else if (v.t === 'code') {
      const g = games.get(Number(v.game)), key = t.addr || t.vip, w = wrong.get(key) || { n: 0, till: 0 };
      if (now() < w.till) { send(t, { t: 'code', ok: false, game: v.game, wait: Math.ceil((w.till - now()) / 1000) }); return; }
      if (!g || !g.host || !g.m || !g.m.priv) { t.m.may = g ? g.id : 0; send(t, { t: 'code', ok: !!g, game: v.game, gone: !g }); return; }
      const ok = String(v.code || '').toUpperCase() === g.m.code;
      if (ok) { wrong.delete(key); t.m.may = g.id; } else {
        if (++w.n >= T.wrongs) { w.n = 0; w.till = now() + T.wrong; }
        if (wrong.size > 5000) wrong.clear();
        wrong.set(key, w);
      }
      log(`match: ${who(t)} ${ok ? 'knows' : 'does not know'} the code of game #${g.id}`);
      note(t, { e: 'code', ok });
      send(t, { t: 'code', ok, game: g.id, wait: now() < w.till ? Math.ceil((w.till - now()) / 1000) : 0 });
    }
  }

  // ---- what the lobby tells (netgather.mjs)
  const PRIVATE_TEXT = 'This is a private lobby. Ask its creator for the code.';
  return {
    tick, message, numbers,
    /** c made the game g */
    created(c, g) {
      const t = tabOf(c), auto = !!(t && t.m && t.m.going && t.m.going.make);
      g.m = { auto, priv: false, code: '', at: now(), told: auto, toldAt: 0, left: T.tell, look: now(), asked: 0, racers: 0, came: false, said: [],
              startAt: 0, count: 0, step: 60, readied: false, pressed: 0, pressedAt: 0 };
      if (t && t.m) { t.m.going = null; if (t.m.offer) off(t, 'elsewhere'); }
      note(t, { e: 'made', g: g.id, auto });
      if (auto) {
        log(`match: game #${g.id} is the server's`);
        for (const x of all()) if (x.m.going && !x.m.going.make && !x.m.going.game) go(x, g);
      }
    },
    /** may c come in: null, or why not */
    refusal(c, g) {
      if (!g.m || !g.m.priv) return null;
      const t = tabOf(c);
      return t && t.m && t.m.may === g.id ? null : PRIVATE_TEXT;
    },
    joined(c, g) {
      const t = tabOf(c);
      note(t, { e: 'in', g: g.id, via: t && t.m && t.m.going ? 'offer' : 'self' });
      if (t && t.m) { t.m.going = null; t.m.may = 0; if (t.m.offer) off(t, 'elsewhere'); }
      if (g.m) g.m.came = true;
      const h = tabOf(g.host);
      if (h && h !== t && h.m) send(h, { t: 'joined', who: cleanWho(c.persona) });
    },
    /** a control line of the creator's game; true: it was ours */
    control(c, g, text) {
      const p = /^private ([01])$/.exec(text);
      if (!p) return false;
      if (!g || g.host !== c || !g.m) return true;
      const on = p[1] === '1';
      if (on === g.m.priv) return true;
      g.m.priv = on;
      if (on) {
        g.m.code = LETTERS[Math.floor(random() * LETTERS.length)] + LETTERS[Math.floor(random() * LETTERS.length)];
        say(g, `Private lobby: nobody will be asked. Code: ${g.m.code}`);
      } else {
        say(g, 'The lobby is open for everybody again.');
        Object.assign(g.m, { told: g.m.auto, toldAt: 0, left: T.tell, look: now(), said: [], came: false });
      }
      log(`match: game #${g.id} is ${on ? 'private' : 'open'}`);
      note(tabOf(c), { e: 'private', g: g.id, on });
      changed(g);
      return true;
    },
    raced(g) {
      const h = humans(g);
      stat({ e: 'race', g: g.id, n: h.length, auto: !!(g.m && g.m.pressed), priv: !!(g.m && g.m.priv), ds: h.map(tabOf).map(t => t && t.m && t.m.d).filter(Boolean) });
      if (g.m) Object.assign(g.m, { startAt: 0, pressed: 0, readied: false, count: 0, step: 60 });
    },
  };
}
