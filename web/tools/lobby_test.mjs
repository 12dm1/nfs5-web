// HPNET1: the online lobby's server code (web/online/netgather.mjs) against a model of the game's client, no game running.
//
//   node web/tools/lobby_test.mjs [--data M:/Games/nfs5_clean] [--cars <cars.json>] [--only <part of a test's name>] [--verbose]
//
// The model keeps what the client keeps from the server's messages (0048F060): its slot, the member list, who races, the
// start barrier's bits, the setup records per slot, the game list, the chat. A test plays the messages the game sends and
// looks at that state. Exit code 0 = all passed.
import { createNetGather } from '../online/netgather.mjs';

const arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const DATA = arg('data', 'M:/Games/nfs5_clean') + '/FEData/Data/', CARS = arg('cars', 'M:/Games/nfspu_nglide/_mod/netserver/cars.json');
const VERBOSE = process.argv.includes('--verbose'), ONLY = arg('only', '');
const CAR = 0x226, COLOUR = 0x225, READY = 0x255, LOADING = 0x256, NAME = 0x141, MODE = 0x14, LAPS = 0x11, TRACK = 0x0c;
const PVP = 0, PVE = 1, CAREER = 2, PURSUIT = 3;
const POLICE = 217, RACER = 152;                   // Cop 356 B, 911 Turbo 3.6
const RACING_TEXT = /Race in progress\. Please wait a moment and join!/;
const sleep = ms => new Promise(r => setTimeout(r, ms));

function world() {
  const logs = [], ctl = [], boxes = new Map();
  const ng = createNetGather({
    log: l => { logs.push(l); if (VERBOSE) console.log('    |', l.slice(0, 170)); },
    carFile: DATA + 'nfs5.car', trnFile: DATA + 'nfs5.trn', carsJson: CARS,
    ctlSend: (r, t) => ctl.push([r.port, t]),
    transmit: (r, pkt) => { const c = boxes.get(r.port); if (c) c.receive(Buffer.from(pkt)); },
  });
  let port = 1000;
  const settle = () => { for (let again = true; again;) { again = false; for (const c of boxes.values()) if (c.ack && !c.deaf && c.acked !== c.last && ng.clients.has(c.key)) { c.ack(); again = true; } } };
  function client(name, tab) {                       // tab: the page it is in ({ proto: its online format })
    const c = {
      name, port: port++, seq: 1, last: 0, join: null, error: null,
      slot: -1, members: new Map(), order: [], joined: 0, racing: 0, bits: 0, info: new Map(), globals: new Map(), games: new Map(), chat: [],
      states: [], started: 0, running: 0,
      toggles: 0,
    };
    c.key = 'c' + c.port; const rinfo = { address: 'x', port: c.port, ...(tab ? { tab } : {}) }; boxes.set(c.port, c);
    const slotInfo = s => { if (!c.info.has(s)) c.info.set(s, {}); return c.info.get(s); };
    c.take = d => {                                 // 0048F060
      const t = d[0], a = d.length >= 4 ? d.readUIntBE(1, 3) : 0, b = d.length >= 8 ? d.readInt32BE(4) : 0;
      switch (t) {
        case 0xb0: if (!c.members.has(a)) { c.members.set(a, { name: d.toString('latin1', 4, d.length - 1), time: -1 }); c.order.push(a); }
          if (c.slot >= 0) c.joined |= 1 << a; break;
        case 0xb1: c.members.delete(a); c.order = c.order.filter(x => x !== a); c.joined &= ~(1 << a); c.racing &= ~(1 << a); break;
        case 0xb2: c.slot = a === 0xfffffe ? -2 : a; c.racing = 0; c.games.clear(); break;
        case 0xb3: c.racing = c.joined; c.bits = 0; c.started++; c.running = 0; break;
        case 0xb4: c.games.set(a, { mode: d[4 + 0x35], racing: d[4 + 0x37], players: d.readUInt32LE(4 + 0x48) }); break;
        case 0xb5: c.games.delete(a); break;
        case 0xb7: if (b === -2) c.racing &= ~(1 << a); else if (c.members.has(a)) c.members.get(a).time = b; break;
        case 0xbb: c.chat.push(d.toString('latin1', 8, d.length - 1)); break;
        case 0xbc: for (let o = 4; o + 8 <= d.length;) o += c.record(d, o); break;
        case 0xbd: c.bits ^= 1 << (a & 31); break;
        case 0xbe: c.states.push(d); break;
        case 0xc5: c.running++; break;
        case 0xc6: if (a !== 0x0e) c.error = a; break;
      }
    };
    c.record = (d, o) => {                          // 004B4B80, sizes 004B4CD0
      const id = d.readUInt32LE(o);
      if (id >= 0x21e) { slotInfo(d.readUInt32LE(o + 4))[id] = d.readInt32LE(o + 8); return 12; }
      if (id >= 0x10e && id <= 0x141) {
        const base = id >= 0x13a ? 4 : 0, z = d.indexOf(0, o + base + 4), text = d.toString('latin1', o + base + 4, z);
        if (base) slotInfo(d.readUInt32LE(o + 4))[id] = text; else c.globals.set(id, text);
        return base + 4 + Math.ceil((z - (o + base + 4) + 1) / 4) * 4;
      }
      c.globals.set(id, d.readInt32LE(o + 4)); return 8;
    };
    c.receive = p => {
      if (p[0] === 0x61) { c.join = p.readInt32BE(1 + 0x18); return; }
      if (p[0] !== 0x3d) return;
      const seq = p.readUInt16BE(3), len = p[6], d = p.subarray(7, 7 + len);
      if (seq === 0xfffe) c.take(d);
      else if (seq < 0xfffc && seq === c.last + 1) { c.last = seq; c.take(d); }
    };
    c.raw = (d, reliable = true) => {
      const f = Buffer.alloc(7 + d.length);
      f[0] = 0x3d; f.writeUInt16BE(c.last, 1); f.writeUInt16BE(reliable ? c.seq++ : 0xfffe, 3); f[6] = d.length; d.copy(f, 7);
      ng.datagram(c.key, rinfo, f); c.acked = c.last;
      settle();
    };
    // the link's own acknowledgement (00596080): the server sends the next ones after it (CHAT1)
    c.ack = () => { const f = Buffer.alloc(7); f[0] = 0x3d; f.writeUInt16BE(c.last, 1); f.writeUInt16BE(0xfffd, 3); c.acked = c.last; ng.datagram(c.key, rinfo, f); };
    c.msg = (t, a, b) => {
      const x = Buffer.alloc(b === undefined ? (a === undefined ? 1 : 4) : 8);
      x[0] = t; if (a !== undefined) x.writeUIntBE(a & 0xffffff, 1, 3); if (b !== undefined) x.writeInt32BE(b | 0, 4);
      c.raw(x);
    };
    c.set = (id, slot, v) => {
      const x = Buffer.alloc(slot === null ? 12 : 16);
      x[0] = 0xbc; x.writeUInt32LE(id, 4);
      if (slot === null) x.writeInt32LE(v, 8); else { x.writeUInt32LE(slot, 8); x.writeInt32LE(v, 12); }
      c.raw(x);
    };
    // the create screen as it opens (0050B810): MODE row 1 first, the player's own MODE later, READY last
    c.createScreen = (mode, car) => {
      c.set(MODE, null, PVE); c.set(TRACK, null, 303); c.set(COLOUR, c.slot, 0);
      c.set(MODE, null, mode); c.set(CAR, c.slot, car); c.set(COLOUR, c.slot, -16244135); c.set(MODE, null, mode); c.set(READY, c.slot, 1);
    };
    c.create = (mode, car, name = 'Game') => {
      const x = Buffer.alloc(4 + 0x4c); x[0] = 0xb4; x.write(name + '~3.2', 4 + 0x14, 'latin1'); c.raw(x);
      c.createScreen(mode, car);
      return [...ng.games.values()].find(g => g.host === c.obj());
    };
    // the join screen as it opens (0050A4F0), then READY by the player
    c.joinScreen = car => { for (const [id, v] of [[READY, 0], [CAR, car], [COLOUR, -3881010]]) if (c.slot >= 0) c.set(id, c.slot, v); };
    c.enter = (g, car) => { c.msg(0xb6, g.id); c.joinScreen(car); c.set(READY, c.slot, 1); };
    c.toggle = () => { c.msg(0xbd, c.slot + (c.toggles & 1 ? 8 : 0)); c.toggles++; };
    // 0048CDF0: the phase of the barrier this client waits in is over
    c.phaseOver = phase => {
      const lo = c.bits & 0xff, hi = (c.bits >> 8) & 0xff, m = c.racing;
      return phase === 0 ? (lo & m) === m : phase === 1 ? (hi & m) === m : phase === 2 ? (lo & m) === 0 : (hi & m) === 0;
    };
    c.say = t => { const x = Buffer.concat([Buffer.alloc(4), Buffer.from(t + '\0', 'latin1')]); x[0] = 0xbb; x.writeUIntBE(0xffffff, 1, 3); c.raw(x); };
    c.finish = t => c.msg(0xb7, t, 3200);
    c.toMenu = () => { c.msg(0xb7, -1, -1); c.msg(0xb7, -2, -1); };
    c.ready = s => (c.info.get(s) || {})[READY];
    c.car = s => (c.info.get(s) || {})[CAR];
    c.obj = () => ng.clients.get(c.key);
    const p = Buffer.alloc(0x89);
    p[0] = 0x6a; p.writeUInt16BE(9442, 7); p.write('c' + name, 1 + 0x3c, 'latin1'); p.write(name + '~3.5~3.5', 1 + 0x70, 'latin1');
    ng.datagram(c.key, rinfo, p);
    if (c.join === 1) c.raw(Buffer.from([0xff, 0, 0, 0]));
    return c;
  }
  // all four phases of the start barrier for those who are in it; false = somebody waits for good
  function barrier(list) {
    for (const c of list) c.toggles = 0;
    for (let phase = 0; phase < 4; phase++) {
      for (const c of list) c.toggle();
      for (const c of list) if (!c.phaseOver(phase)) return false;
    }
    return true;
  }
  return { settle, ng, client, logs, ctl, barrier, bots: g => g.members.filter(m => m.bot) };
}

const tests = [];
const test = (name, f) => tests.push([name, f]);
function check(ok, what) { if (!ok) throw new Error(what); }
const same = (a, b, what) => check(a === b, `${what}: ${a}, not ${b}`);

test('a broken message costs nobody the server', w => {
  const a = w.client('a'), b = w.client('b');
  a.create(PVE, RACER);
  for (let t = 0xb0; t <= 0xff; t++) for (const n of [1, 2, 3, 4, 5, 8]) { if ([0xb2, 0xba, 0xb6].includes(t)) continue; const d = Buffer.alloc(n, 0xee); d[0] = t; b.raw(d); }
  const g = [...w.ng.games.values()][0];
  for (let t = 0xb0; t <= 0xff; t++) for (const n of [1, 2, 3, 5]) { const d = Buffer.alloc(n, 0xee); d[0] = t; if (t !== 0xba) a.raw(d); }
  check(w.ng.faults() > 0, 'no message broke anything, the test is empty');
  const c = w.client('c');
  c.enter(g, 82);
  check(c.slot > 0, 'a player cannot join after it');
});

test('a short create packet makes no game, the lobby stays open', w => {
  const a = w.client('a');
  for (const n of [4, 8, 40, 79]) { const d = Buffer.alloc(n); d[0] = 0xb4; a.raw(d); }
  const b = w.client('b');
  check(b.obj().inLobby, 'the next player is not in the lobby');
  same(w.ng.faults(), 0, 'broken messages');
  same(b.games.size, 0, 'games in the list');
  const g = a.create(PVP, RACER);
  same(b.games.size, 1, 'games in the list after a real one');
  a.msg(0xba);
  same(w.ng.games.has(g.id), false, 'the game is still there after its creator went back');
  same(b.games.size, 0, 'games in the list at the end');
});

test('a very long chat line does not break the one after it', w => {
  const a = w.client('a'), b = w.client('b');
  b.chat = [];
  const say = text => { const d = Buffer.alloc(8 + text.length + 1); d[0] = 0xbb; d.writeUIntBE(0xffffff, 1, 3); d.writeInt32BE(-1, 4); d.write(text, 8, 'latin1'); a.raw(d); };
  say('x'.repeat(245)); say('hello');
  check(b.chat.some(t => t.includes('hello')), `the second line did not arrive: ${JSON.stringify(b.chat.map(t => t.slice(0, 30)))}`);
  check(b.chat.every(t => t.length < 250), 'a line longer than a link frame');
});

test('more than eight players online', w => {
  const all = Array.from({ length: 20 }, (_, i) => w.client('p' + i));
  for (const c of all) { same(c.join, 1, `join answer of ${c.name}`); check(c.obj().inLobby, `${c.name} is not in the lobby`); }
  const g1 = all[0].create(PVP, RACER), g2 = all[10].create(PVP, RACER);
  for (let i = 1; i < 8; i++) { all[i].enter(g1, 82); all[10 + i].enter(g2, 82); }
  same(g1.members.length, 8, 'players of game 1'); same(g2.members.length, 8, 'players of game 2');
});

test('the list shows a running race, joining it says to wait', async w => {
  const h = w.client('h'), j = w.client('j'), x = w.client('x');
  const g = h.create(PVP, RACER);
  j.enter(g, 82);
  same(x.games.get(g.id).racing, 0, 'racing flag before the start');
  h.msg(0xb3);
  same(x.games.get(g.id).racing, 1, 'racing flag in the race');
  x.chat = [];
  x.msg(0xb6, g.id);
  check(x.slot >= 0, 'no room for the refused player: its join screen would wait for good');
  check(x.chat.some(t => RACING_TEXT.test(t)), 'no text on the join screen');
  x.joinScreen(82);                                 // the screen's first tick
  same(g.members.length, 2, 'members of the racing game');
  await sleep(2800);
  same(x.slot, -2, 'slot after a moment (-2 = left)');
  same(x.error, null, 'connection error');
  check(x.games.has(g.id), 'the game list is empty after the refusal');
  same(x.chat.filter(t => RACING_TEXT.test(t)).length, 2, 'lines about the race');
  check(w.ctl.some(([p, t]) => p === x.port && /^notice Race in progress/.test(t)), 'no notice for the message window');
  check([...x.members.values()].some(m => m.name === 'x'), 'not in the lobby\'s player list again');
  h.toMenu(); j.toMenu();
  same(x.games.get(g.id).racing, 0, 'racing flag after the race');
  x.enter(g, 82);
  check(x.slot > 0, 'cannot join after the race');
});

test('a full game and a game that is over', async w => {
  const h = w.client('h'), g = h.create(PVP, RACER);
  for (let i = 0; i < 7; i++) w.client('p' + i).enter(g, 82);
  const x = w.client('x'), y = w.client('y');
  x.msg(0xb6, g.id); y.msg(0xb6, 99999);
  check(x.chat.some(t => /full/.test(t)) && y.chat.some(t => /over/.test(t)), 'no text');
  x.msg(0xba);                                      // "back" before the moment is over
  same(x.slot, -2, 'slot after "back"');
  await sleep(2800);
  same(y.slot, -2, 'slot after a moment');
  check(x.error === null && y.error === null, 'the connection was dropped');
  check(w.ng.faults() === 0, 'the server had an error');
});

test('a menu does not reach those who still race', w => {
  const h = w.client('h'), j = w.client('j');
  const g = h.create(PURSUIT, RACER);
  j.enter(g, 82);
  h.msg(0xb3);
  check(w.barrier([h, j]), 'the start barrier hangs');
  h.set(LAPS, null, 4);                             // the race build
  same(j.globals.get(LAPS), 4, 'LAPS of the race build');
  h.toMenu();
  h.createScreen(PURSUIT, 209); h.set(LAPS, null, 9);
  same(j.globals.get(MODE), PURSUIT, 'MODE of the racing player');
  same(j.globals.get(LAPS), 4, 'LAPS of the racing player');
  check(!w.logs.slice(w.logs.findIndex(l => /race start/.test(l))).some(l => /race mode ->/.test(l)), 'the MODE of the game flipped while the creator came back');
  same(h.ready(j.slot), 0, 'READY of the racing player in the creator\'s menu');
  j.toMenu(); j.joinScreen(82);
  same(j.globals.get(LAPS), 9, 'LAPS in the menu');
  same(j.car(h.slot), 209, 'the creator\'s new car');
  for (const b of w.bots(g)) same(j.ready(b.gameSlot), 1, `READY of bot ${b.gameSlot}`);
  same(h.ready(j.slot), 0, 'READY before the player is ready');
  j.set(READY, j.slot, 1);
  same(h.ready(j.slot), 1, 'READY of the player');
});

test('the race build speaks of cars, not of slots', w => {
  const h = w.client('h'), j = w.client('j');
  const g = h.create(PURSUIT, RACER);
  j.enter(g, 82);
  check(j.slot > 1, 'the test needs a slot that is not the car number');
  h.msg(0xb3);
  const dense = j.order.indexOf(j.slot);
  j.set(CAR, dense, 82); j.set(LOADING, dense, 3);
  for (const b of w.bots(g)) same(h.info.get(h.order.indexOf(b.gameSlot))[LOADING], 3, `loading progress of bot ${b.gameSlot}`);
  h.toMenu(); h.createScreen(PURSUIT, RACER);
  for (const b of w.bots(g)) check(h.car(b.gameSlot) !== 82, `bot ${b.gameSlot} got the player's car`);
});

test('the racers of a pursuit start in front of the police', () => {
  const GRID = 0x247, FILENAME = 0x13d;
  const record = (...v) => { const b = Buffer.alloc(4 * v.length); v.forEach((x, i) => b.writeInt32LE(x, 4 * i)); return b; };
  for (const [mode, mine, his, racers] of [[PURSUIT, POLICE, POLICE, 3], [PURSUIT, POLICE, 82, 3], [PURSUIT, RACER, POLICE, 3], [PURSUIT, RACER, 82, 3], [PVE, RACER, 82, 8]])
    for (let k = 0; k < 12; k++) {
      const v = world(), h = v.client('h'), j = v.client('j'), g = h.create(mode, mine), what = `${mode}, cars ${mine} and ${his}`;
      j.enter(g, his);
      const police = h.order.filter(s => h.car(s) === POLICE), n = h.order.length;
      same(n - police.length, racers, `racers (${what})`);
      h.msg(0xb3);
      // the creator's race build: his dice for the places, among other records of the same message
      const dice = h.order.map((s, i) => (i + k) % n);
      h.raw(Buffer.concat([Buffer.from([0xbc, 0, 0, 0]), record(LAPS, 2), record(FILENAME, 0), Buffer.from('964_t36\0'),
        ...dice.map((at, i) => record(GRID, i, at)), record(LOADING, 0, 1)]));
      const places = c => dice.map((_, i) => (c.info.get(i) || {})[GRID]);
      same(places(h).join(), places(j).join(), `the places on both PCs (${what})`);
      same([...places(h)].sort().join(), [...dice].sort().join(), `every place once (${what})`);
      if (mode !== PURSUIT) same(places(h).join(), dice.join(), `the creator's places (${what})`);
      else h.order.forEach((s, i) => same(places(h)[i] >= racers, police.includes(s), `car ${i} starts behind the racers (${what}; ${places(h)})`));
      same(j.globals.get(LAPS), 2, 'the record before the places'); same(j.info.get(0)[FILENAME], '964_t36', 'the text before the places');
      same(j.info.get(0)[LOADING], 1, 'the record after the places');
    }
});

test('a player who leaves while loading does not hang the others', () => {
  for (const others of [1, 2]) for (const toggled of [true, false]) for (const when of [0, 1, 2, 3]) {
    const v = world(), stay = [v.client('h'), v.client('k')].slice(0, others), j = v.client('j');
    const g = stay[0].create(PURSUIT, RACER);
    if (others > 1) stay[1].enter(g, 82);
    j.enter(g, 82);
    stay[0].msg(0xb3);
    let list = [...stay, j];
    for (let phase = 0; phase < 4; phase++) {
      for (const c of list) if (c !== j || phase !== when || toggled) c.toggle();
      if (phase === when) { v.ng.drop(j.key); list = stay; }
      for (const c of list) check(c.phaseOver(phase), `${others} left: phase ${phase} hangs when a player left in phase ${when} ${toggled ? 'after' : 'before'} its signal`);
    }
    check(v.barrier(stay), `the second barrier hangs when a player left in phase ${when} of the first`);
  }
});

test('CHAT1: a chat line does not wait behind a flood of setup records', () => {
  const v = world(), h = v.client('h'), j = v.client('j'), g = h.create(PVE, RACER);
  const before = h.last;
  for (let i = 0; i < 3; i++) { j.enter(g, 82); j.msg(0xba); }
  j.enter(g, 82);
  check(h.last - before < 200, `${h.last - before} messages to the creator for four joins and three leaves`);
  // one that does not read: at most the window is on its way, and what it gets later is in order and whole
  j.deaf = true; const from = j.last; let sent = 0; const take = j.receive; j.receive = p => { if (p[0] === 0x3d && p.readUInt16BE(3) < 0xfffc) sent++; };
  for (let i = 0; i < 60; i++) { h.set(CAR, h.slot, i & 1 ? RACER : 157); if (i % 10 === 9) h.say('x' + i); }
  check(sent <= 64, `${sent} messages on their way to a client that does not answer: its socket holds 64`);
  j.receive = take; j.deaf = false;
  for (let i = 0; i < 6 && !j.chat.some(t => /x59/.test(t)); i++) { const t = Date.now; Date.now = () => t() + 1500 * (i + 1); v.ng.tick(); Date.now = t; j.ack(); v.settle(); }
  check(j.chat.some(t => /x59/.test(t)), `the last line did not come (${j.last - from} messages taken)`);
  same(j.car(h.slot), RACER, 'the creator\'s car at the end');
});

test('NET3: a player who presses Esc in the loading barrier does not hang the others', () => {
  for (const mode of [PVP, PVE, PURSUIT]) for (const when of [0, 1, 2, 3]) for (const again of [0, 1, 2]) {
    const v = world(), h = v.client('h'), j = v.client('j'), g = h.create(mode, RACER);
    j.enter(g, 82); h.msg(0xb3);
    const leaver = h, stay = [j];
    let list = [h, j];
    // the leaver is the first in every phase: it has signalled phase `when` and waits; Esc -> B7 -2, then its game walks through the next
    // barriers: each starts with its "high1" signal and ends at once (0048CDF0, +C5 set)
    for (let phase = 0; phase < 4; phase++) {
      if (phase <= when) leaver.toggle();
      if (phase === when) { leaver.msg(0xb7, 0xfffffe, 0); for (let i = 0; i < again; i++) leaver.msg(0xbd, leaver.slot); list = stay; }
      j.toggle();
      for (const c of list) check(c.phaseOver(phase), `mode ${mode}: phase ${phase} hangs, Esc in phase ${when}, ${again} signals after it`);
    }
    check(v.barrier(stay), `mode ${mode}: the next barrier hangs, Esc in phase ${when}, ${again} signals after it`);
  }
});

for (const how of ['menu', 'closed tab']) test(`the creator leaves the race: ${how}`, w => {
  const h = w.client('h'), j = w.client('j'), k = w.client('k'), x = w.client('x');
  const g = h.create(PURSUIT, RACER), hs = h.slot;
  j.enter(g, 82); k.enter(g, 82);
  h.msg(0xb3);
  check(w.barrier([h, j, k]), 'the start barrier hangs');
  if (how === 'menu') { h.toMenu(); h.createScreen(PURSUIT, RACER); h.msg(0xba); same(h.slot, -2, 'the creator\'s slot'); }
  else w.ng.drop(h.key);
  check(j.slot >= 0 && k.slot >= 0, 'the others were thrown out of the race');
  check(!j.members.has(hs), 'the creator is still a member');
  for (const b of w.bots(g)) check(j.members.has(b.gameSlot), `bot ${b.gameSlot} is gone`);
  check(!x.games.has(g.id), 'the game is still in the list');
  const be = Buffer.alloc(0x28, 1); be[0] = 0xbe; be[1] = j.slot; k.states = []; j.raw(be, false);
  same(k.states.length, 1, 'car states between the two who race');
  j.finish(6400); same(k.members.get(j.slot).time, 6400, 'finish time');
  j.toMenu();
  check(j.slot >= 0, 'out before the join screen is up: it would hang');
  j.joinScreen(82);
  same(j.slot, -2, 'slot of the first one back (-2 = lobby)');
  check(j.chat.some(t => /creator has left/.test(t)), 'no reason in the chat');
  check(k.slot >= 0 && k.members.has(k.slot), 'the last one was thrown out of the race');
  k.toMenu(); k.joinScreen(82);
  same(k.slot, -2, 'slot of the last one back');
  same(w.ng.games.size, 0, 'games left');
  const g2 = k.create(PVE, RACER); j.enter(g2, 82);
  check(j.slot > 0, 'a new game with the same players does not work');
});

test('the creator closes the game in the menu', w => {
  const h = w.client('h'), j = w.client('j'), g = h.create(PVE, RACER);
  j.enter(g, 82);
  h.msg(0xba);
  same(j.slot, -2, 'slot of the other'); same(j.members.size, 2, 'players in the lobby\'s list'); same(w.ng.games.size, 0, 'games');
});

test('police players are no racers', w => {
  const h = w.client('h'), j = w.client('j');
  const g = h.create(PURSUIT, RACER);
  same(w.bots(g).length, 2, 'bots for one racer');
  h.set(CAR, h.slot, POLICE);
  same(w.bots(g).length, 3, 'bots for one police player');
  j.enter(g, POLICE);
  same(w.bots(g).length, 3, 'bots for two police players');
  for (const b of w.bots(g)) check(h.car(b.gameSlot) > 0 && h.car(b.gameSlot) !== POLICE, `bot ${b.gameSlot} drives ${h.car(b.gameSlot)}`);
  j.set(CAR, j.slot, 82);
  same(w.bots(g).length, 2, 'bots for a police player and a racer');
  h.set(CAR, h.slot, RACER);
  same(w.bots(g).length, 1, 'bots for two racers');
});

test('the bots follow the creator\'s car and have factory colours', w => {
  const h = w.client('h'), g = h.create(PVE, 82);
  const slow = w.bots(g).map(b => h.car(b.gameSlot)).join();
  h.set(CAR, h.slot, 157);
  const fast = w.bots(g).map(b => h.car(b.gameSlot)).join();
  check(slow !== fast, 'the same cars for a 356 and a 993 Turbo');
  const pure = [0xffffffff, 0xff000000, 0xffff0000, 0xff0000ff, 0xff008000, 0xffffff00, 0xffffa500, 0xff800080];
  const colours = w.bots(g).map(b => h.info.get(b.gameSlot)[COLOUR] >>> 0);
  check(new Set(colours).size > 3, `colours ${colours.map(c => c.toString(16))}`);
  check(colours.filter(c => !pure.includes(c)).length > 2, `only pure colours: ${colours.map(c => c.toString(16))}`);
});

test('nobody is ready for the one who sat there before', w => {
  const h = w.client('h'), g = h.create(PVE, RACER), j = w.client('j');
  j.msg(0xb6, g.id);
  same(h.ready(j.slot), 0, 'READY of a newcomer in a bot\'s slot');
  const s = j.slot; j.joinScreen(82); j.set(READY, s, 1); same(h.ready(s), 1, 'READY of the player');
  j.msg(0xba);
  same(h.car(s) === 82 ? 'the car' : 'none', 'none', 'left of the player who went');
});

test('the start waits for those on the way back, and says so', w => {
  const h = w.client('h'), j = w.client('j'), g = h.create(PVE, RACER);
  j.enter(g, 82);
  h.msg(0xb3); w.barrier([h, j]);
  h.toMenu(); h.createScreen(PVE, RACER); h.chat = [];
  h.msg(0xb3);
  check(h.chat.some(t => /still in the last race: j/.test(t)), 'no line for the creator');
  same(j.started, 1, 'starts');
  j.toMenu(); h.msg(0xb3);
  same(j.started, 1, 'starts while the other one\'s menu loads');
  j.joinScreen(82); j.set(READY, j.slot, 1); h.msg(0xb3);
  same(j.started, 2, 'starts');
  check(w.barrier([h, j]), 'the second race\'s barrier hangs');
});

test('eject', w => {
  const h = w.client('h'), j = w.client('j'), g = h.create(PVE, RACER);
  j.enter(g, 82);
  j.msg(0xb1, h.slot); check(h.slot === 0, 'a joiner ejected the creator');
  h.msg(0xb1, j.slot);
  same(j.slot, -2, 'slot of the ejected player');
  check(j.chat.some(t => /removed you/.test(t)), 'no reason');
  same(g.members.filter(m => !m.bot).length, 1, 'players left');
});

const later = (ms, f) => { const now = Date.now; Date.now = () => now() + ms; try { f(); } finally { Date.now = now; } };
const listed = (w, g) => w.ng.games.get(g.id) === g;
// a player away from the keyboard in the race held the others for ever: neither START nor the creator's eject worked
test('the others go on without a player who stays in the race', w => {
  const h = w.client('h'), j = w.client('j'), k = w.client('k'), g = h.create(PVE, RACER);
  j.enter(g, 82); k.enter(g, 82);
  h.msg(0xb3); w.barrier([h, j, k]);
  h.toMenu(); h.createScreen(PVE, RACER); k.toMenu(); k.joinScreen(82); k.set(READY, k.slot, 1);
  h.chat = []; h.msg(0xb3); h.msg(0xb3);
  same(k.started, 1, 'START twice at once leaves nobody behind');
  check(h.chat.every(t => !/without/.test(t)), 'the offer comes too early');
  later(50000, () => {
    h.msg(0xb3); check(h.chat.some(t => /START again to go on without/.test(t)), 'no offer'); same(k.started, 1, 'starts at the offer');
    h.msg(0xb3);
  });
  same(k.started, 2, 'starts of the others'); same(j.started, 1, 'starts of the one left behind');
  check(!g.members.some(m => m.account === 'j'), 'he is still in the game');
  check(w.barrier([h, k]), 'the barrier waits for the one left behind');
  j.chat = []; j.toMenu(); j.joinScreen(82);
  same(j.slot, -2, 'his slot'); check(j.chat.some(t => /went on without you/.test(t)), 'no reason for him');
  check(listed(w, g), 'the game is gone from the list when he comes back'); check(g.racing, 'the race of the others ended');
});
test('eject a player who is still in the race; the game stays when he closes', w => {
  const h = w.client('h'), j = w.client('j'), g = h.create(PVE, RACER);
  j.enter(g, 82); const slot = j.slot;
  h.msg(0xb3); w.barrier([h, j]);
  h.toMenu(); h.createScreen(PVE, RACER); h.msg(0xb1, slot);
  same(g.members.filter(m => !m.bot).length, 1, 'players left'); check(h.members.get(slot)?.name !== 'j', 'still in the creator\'s list');
  w.ng.drop(j.key);
  check(listed(w, g), 'the game is gone from the list'); check(g.host, 'no creator');
  const x = w.client('x'); check(x.games.has(g.id), 'a newcomer does not see the game'); x.enter(g, 82); same(x.slot, slot, 'the slot is free again');
});
test('a police car picked while others still race, and back: the bots follow', w => {
  const h = w.client('h'), j = w.client('j'), g = h.create(PURSUIT, RACER);
  j.enter(g, 82); same(w.bots(g).length, 1, 'bots with two racers');
  h.msg(0xb3); w.barrier([h, j]);
  j.toMenu(); j.joinScreen(82); j.set(CAR, j.slot, POLICE);
  h.toMenu(); h.createScreen(PURSUIT, RACER);
  same(w.bots(g).length, 2, 'bots with one racer');
  j.set(CAR, j.slot, 82); same(w.bots(g).length, 1, 'bots with two racers again');
});
test('a joiner writes only its own records', w => {
  const h = w.client('h'), j = w.client('j'), x = w.client('x'), g = h.create(PVE, RACER);
  j.enter(g, 82); x.enter(g, 82);
  j.set(CAR, h.slot, 157); j.set(READY, x.slot, 1); j.set(CAR, 1 << 20, 7); j.set(READY, j.slot, 1);
  same(x.car(h.slot), RACER, 'the creator\'s car'); check(!x.info.has(1 << 20), 'a record outside the tables came through');
  same(x.info.get(j.slot)[READY], 1, 'his own READY');
});

test('car states: own car, bots and police only', w => {
  const h = w.client('h'), j = w.client('j'), x = w.client('x'), g = h.create(PURSUIT, RACER);
  j.enter(g, 82);
  h.msg(0xb3);
  const be = (c, slot, n = 0x28) => { const d = Buffer.alloc(n, 1); d[0] = 0xbe; d[1] = slot; c.raw(d, false); };
  const seen = (c, f) => { c.states = []; f(); return c.states.length; };
  same(seen(j, () => be(h, h.slot)), 1, 'own car');
  same(seen(j, () => be(h, w.bots(g)[0].gameSlot)), 1, 'a bot');
  same(seen(j, () => be(h, 0x83, 0x2c)), 1, 'a police car');
  same(seen(j, () => be(h, 0xc1, 0x14)), 1, 'a pursuit\'s state');
  same(seen(j, () => be(h, j.slot)), 0, 'another player\'s car');
  same(seen(j, () => be(h, h.slot, 5)), 0, 'a short one');
  same(seen(x, () => be(h, h.slot)), 0, 'to the lobby');
  j.toMenu();
  same(seen(j, () => be(h, h.slot)), 0, 'to a player in the menu');
});

test('a tournament race counts when the last player is back', w => {
  const h = w.client('h'), j = w.client('j'), g = h.create(CAREER, RACER);
  j.enter(g, 82);
  h.msg(0xb3);
  h.finish(6400); h.toMenu();
  w.ng.control(h.obj(), `result ${h.slot}:1:6400 1:3:7000`);
  same(g.tournament.race, 0, 'races counted while a player drives');
  j.finish(6500); j.toMenu();
  same(g.tournament.race, 1, 'races counted');
  check(/ j /.test(w.logs.filter(l => /standings|final/.test(l)).at(-1).replace(/[|,:]/g, ' ')), 'the later player is not in the table');
});

test('a page from before the update is asked to reload', w => {
  const h = w.client('h', { proto: 1 }), g = h.create(PVE), old = w.client('old', { proto: 0 }), n = w.client('n', { proto: 1 });
  same(n.games.size, 1, 'games in the new page\'s list'); check(n.games.has(g.id), 'the new page does not see the game');
  same(old.games.size, 1, 'lines in the old page\'s list'); check(!old.games.has(g.id), 'the old page sees the game');
  check(/reload the page/.test(old.chat.join(' ')), 'the old page is not told');
  h.set(MODE, null, PURSUIT); same(old.games.size, 1, 'lines after a change of the game');
  const id = Buffer.from([0xb6, 0, 0, 0]); id.writeUIntBE(g.id, 1, 3); old.raw(id);
  same(g.members.filter(m => !m.bot).length, 1, 'players after the old page\'s JOIN');
  const before = w.ng.games.size; old.msg(0xb4); const x = Buffer.alloc(4 + 0x4c); x[0] = 0xb4; x.write('mine~3.2', 4 + 0x14, 'latin1'); old.raw(x);
  same(w.ng.games.size, before, 'games after the old page\'s CREATE');
  const pc = w.client('pc'); check(pc.games.has(g.id), 'a PC (no page) does not see the game');
});

let failed = 0;
for (const [name, f] of tests) {
  if (ONLY && !name.includes(ONLY)) continue;
  const w = world();
  try { await f(w); console.log(`ok    ${name}`); }
  catch (e) { failed++; console.log(`FAIL  ${name}\n        ${e.message}`); if (!/^[^\n]*$/.test(e.message) || !e.message) console.log(e.stack); }
}
console.log(failed ? `${failed} of ${tests.length} failed` : `all ${tests.length} passed`);
process.exit(failed ? 1 : 0);
