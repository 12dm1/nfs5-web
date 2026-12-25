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
  function client(name) {
    const c = {
      name, port: port++, seq: 1, last: 0, join: null, error: null,
      slot: -1, members: new Map(), order: [], joined: 0, racing: 0, bits: 0, info: new Map(), globals: new Map(), games: new Map(), chat: [],
      states: [], started: 0, running: 0,
      toggles: 0,
    };
    c.key = 'c' + c.port; const rinfo = { address: 'x', port: c.port }; boxes.set(c.port, c);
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
      ng.datagram(c.key, rinfo, f);
    };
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
  return { ng, client, logs, ctl, barrier, bots: g => g.members.filter(m => m.bot) };
}


const ctlTo = (w,c)=>w.ctl.filter(([p])=>p===c.port).map(x=>x[1]);
const res = (g, t) => 'result ' + g.members.map((m,i)=>`${m.gameSlot}:${i+1}:${t[m.gameSlot]||0}`).join(' ');
const show = (g,T=g.tournament) => `#${T.def.id} race ${T.race}/${T.def.races.length} entrants ${T.entrants.size}: ${T.table().join(', ')}`;
function race(w, list, times, creatorTimes){           // list[0] the creator; times by slot; creatorTimes: what its array holds
  const g = list[0].obj().game;
  list[0].msg(0xb3); if (!g.racing) { console.log('   ! no race'); return; }
  w.barrier(list); for (const c of list) c.msg(0xc5, 0);
  for (const c of list) if (times[c.slot]) c.finish(times[c.slot]);
  for (const c of list) c.toMenu();
}
function back(list, mode, car){ list[0].createScreen(mode, car); for (const c of list.slice(1)) { c.joinScreen(car); c.set(READY, c.slot, 1); } }

console.log('--- T1: a single player race before: the creator reports it as race 1 at once (career_tick)');
{ const w = world(), h = w.client('h'); const g = h.create(CAREER, RACER);
  console.log('   ', show(g)); w.ng.control(h.obj(), 'result 0:0:0'); console.log('    after the stale result:', show(g)); console.log('    ctl', ctlTo(w,h).slice(-3)); console.log('    chat', h.chat.slice(-4)); }

console.log('--- T2: a player leaves after race 1, another one takes the slot');
{ const w = world(), h = w.client('host'), a = w.client('anna'), b = w.client('bert'); const g = h.create(CAREER, RACER); a.enter(g, RACER);
  const all={}; for(let s=0;s<8;s++) all[s]=10000+s*100; all[1]=9000;
  race(w,[h,a],all); w.ng.control(h.obj(), res(g, all)); console.log('    after race 1:', show(g));
  back([h,a],CAREER,RACER); a.msg(0xba); console.log('    members now', g.members.map(m=>m.gameSlot+m.persona).join(' '));
  b.enter(g, RACER); console.log('    bert slot', b.slot, 'members', g.members.map(m=>m.gameSlot+m.persona).join(' '));
  race(w,[h,b],all); w.ng.control(h.obj(), res(g, all)); console.log('    after race 2, chat:', h.chat.filter(t=>/Final|Race 2/.test(t))); console.log('    bert career lines:', ctlTo(w,b)); }

console.log('--- T3: the creator leaves the race first, the bots finish later');
{ const w = world(), h = w.client('host'), a = w.client('anna'); const g = h.create(CAREER, RACER); a.enter(g, RACER);
  const t={0:9000,1:15000};                             // anna 8th on the road: six bots finished between, after the creator went
  race(w,[h,a],t); w.ng.control(h.obj(), 'result 0:1:9000 1:8:0 2:2:0 3:3:0 4:4:0 5:5:0 6:6:0 7:7:0');
  console.log('   ', h.chat.filter(t=>/Race 1/.test(t))); console.log('    anna gets', ctlTo(w,a)); }

console.log('--- T4: MODE changed to PvP in the middle of a tournament, a PvP race on any track');
{ const w = world(), h = w.client('host'), a = w.client('anna'); const g = h.create(CAREER, RACER); a.enter(g, RACER);
  const all={}; for(let s=0;s<8;s++) all[s]=10000+s*100;
  race(w,[h,a],all); w.ng.control(h.obj(), res(g, all)); back([h,a],PVP,RACER); console.log('    mode', g.raceMode, show(g));
  const t0={0:5000,1:6000}; race(w,[h,a],t0); w.ng.control(h.obj(),'result 0:1:5000 1:2:6000'); console.log('    after a PvP race:', show(g)); console.log('    chat', h.chat.slice(-4)); console.log('    anna gets', ctlTo(w,a)); }

console.log('--- T5: the tournament is over: the mode is PvP, the next event');
console.log('--- T6: career: creator leaves the game after race 1');
{ const w = world(), h = w.client('host'), a = w.client('anna'); const g = h.create(CAREER, RACER); a.enter(g, RACER);
  const all={}; for(let s=0;s<8;s++) all[s]=10000+s*100;
  race(w,[h,a],all); w.ng.control(h.obj(), res(g, all)); back([h,a],CAREER,RACER); h.msg(0xba); console.log('    anna slot', a.slot, a.chat.slice(-2), ctlTo(w,a).slice(-1)); }
console.log('--- T7: the creator quits during a tournament race, the others finish');
{ const w = world(), h = w.client('host'), a = w.client('anna'), b=w.client('bert'); const g = h.create(CAREER, RACER); a.enter(g, RACER); b.enter(g,RACER);
  h.msg(0xb3); w.barrier([h,a,b]); h.toMenu(); w.ng.control(h.obj(), 'result 0:0:0 1:0:0 2:0:0 3:0:0 4:0:0 5:0:0 6:0:0 7:0:0'); a.finish(9000); b.finish(9500); a.toMenu(); b.toMenu();
  console.log('   ', h.chat.filter(t=>/Race 1/.test(t))); }
setTimeout(()=>process.exit(0),100);

console.log('--- T8: a rally event (#41, 3 races), anna gives up every race');
{ const w = world(), h = w.client('host'), a = w.client('anna'); const g = h.create(CAREER, RACER); a.enter(g, RACER);
  w.ng.control(h.obj(), 'chat /event 41'); console.log('    event', g.tournament?.def.title, '| rally', g.tournament?.def.rally);
  for (let r = 0; r < 3; r++) { const all={}; for(let s=0;s<8;s++) all[s]=10000+s*100; delete all[1];
    race(w,[h,a],all); w.ng.control(h.obj(), res(g, all)); back([h,a],CAREER,RACER); }
  console.log('   ', h.chat.filter(t=>/Final/.test(t))); console.log('    anna career:', ctlTo(w,a).filter(t=>/^career/.test(t))); }
