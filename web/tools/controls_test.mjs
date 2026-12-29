// CTRL1: the controls' core (web/src/controls.ts) with made-up devices, no browser, no game:   node web/tools/controls_test.mjs
import * as esbuild from 'esbuild';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const { outputFiles } = await esbuild.build({ entryPoints: [path.join(HERE, '../src/controls.ts')], bundle: true, format: 'esm', write: false, platform: 'neutral' });
const C = await import('data:text/javascript;base64,' + Buffer.from(outputFiles[0].contents).toString('base64'));
let failed = 0;
const check = (ok, what, got) => { console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${ok || got === undefined ? '' : ': ' + JSON.stringify(got)}`); if (!ok) failed++; };
const near = (a, b, e = 0.02) => Math.abs(a - b) <= e;
const dev = (id, index, axes, buttons, mapping = '') => ({ id, index, mapping, connected: true, axes: Array(axes).fill(0), buttons: Array.from({ length: buttons }, () => ({ pressed: false, value: 0 })) });
const press = (d, b, on = true, v = on ? 1 : 0) => { d.buttons[b] = { pressed: on, value: v }; };
const keptOf = o => C.parseKept(JSON.stringify(o));
const ACT = Object.fromEntries(C.ACTIONS.filter(a => a.bit !== undefined).map(a => [a.id, 1 << a.bit]));

// ---- names
check(C.shortName('G29 Driving Force Racing Wheel (Vendor: 046d Product: c24f)') === '046d-c24f', 'a name from Chrome');
check(C.shortName('046d-c24f-G29 Driving Force Racing Wheel') === '046d-c24f', 'the same device from Firefox');
check(C.longName('G29 Driving Force Racing Wheel (Vendor: 046d Product: c24f)') === 'G29 Driving Force Racing Wheel' && C.longName('046d-c24f-G29 Driving Force Racing Wheel') === 'G29 Driving Force Racing Wheel', 'its words');
check(C.longName('Xbox 360 Controller (XInput STANDARD GAMEPAD)') === 'Xbox 360 Controller', 'a pad\'s words', C.longName('Xbox 360 Controller (XInput STANDARD GAMEPAD)'));

// ---- every action's bit once, none beyond 31, and the same numbers as runtime/pu_controls.h
{ const bits = C.ACTIONS.filter(a => a.bit !== undefined).map(a => a.bit); check(new Set(bits).size === bits.length && Math.max(...bits) < 31, 'each action has a bit of its own');
  const fs = await import('node:fs'), h = fs.readFileSync(path.join(HERE, '../../runtime/pu_controls.h'), 'utf8'), names = [...h.slice(h.indexOf('enum {'), h.indexOf('};')).replace(/\/\*.*?\*\//g, '').matchAll(/ACT_(\w+)/g)].map(m => m[1]);
  const same = { hand: 'HAND', horn: 'HORN', up: 'UP', down: 'DOWN', reset: 'RESET', lsig: 'LSIG', rsig: 'RSIG', haz: 'HAZARD', lights: 'LIGHTS', back: 'BACK', ll: 'LEFT', lr: 'RIGHT', lf: 'FORWARD', cam: 'CAMERA',
    hud: 'HUD', clearhud: 'CLEARHUD', mirror: 'MIRROR', map: 'MAP', mapmode: 'MAPMODE', mapup: 'MAPUP', mapdown: 'MAPDOWN', sky: 'SKY', music: 'MUSIC', fx: 'FX' };
  const bad = C.ACTIONS.filter(a => a.bit !== undefined && names[a.bit] !== same[a.id]).map(a => a.id); check(!bad.length && names.length === bits.length + 1 && !C.actionOf('high'), 'the bits are those of runtime/pu_controls.h', bad); }
for (const p of C.PRESETS) { const all = Object.values(p.binds).flat(); check(new Set(all).size === all.length && !all.some(k => k.startsWith('Control')), `${p.name}: no key twice, no Ctrl`); }

// ---- a standard pad, as before
{ const pad = dev('Xbox 360 Controller (XInput STANDARD GAMEPAD)', 0, 4, 17, 'standard'), r = new C.Reader(), d = new C.Driver(keptOf({}));
  const go = t => { r.read([pad]); return d.drive(r, null, t); };
  let o = go(0); check(o.steer === 0 && o.gas === 0 && o.act === 0 && o.gear === -1 && o.clutch === 0, 'a pad at rest does nothing', o);
  pad.axes[0] = -1; press(pad, 7, true, 0.5); o = go(16); check(o.steer === -1 && !o.digital && near(o.gas, 0.47), 'stick left, right trigger half', o);
  pad.axes[0] = 0.08; o = go(32); check(o.steer === 0, 'the slack in the middle');
  press(pad, 7, false); press(pad, 5); press(pad, 12); press(pad, 0); o = go(48); check(o.act === (ACT.up | ACT.lights | ACT.hand), 'RB, d-pad up, A', o.act);
  press(pad, 9); check(go(64).keys.has('Escape'), 'Menu = Esc'); }

// ---- a G29 with a TH8A: a wheel of 900 degrees, three pedals that rest at 1, a d-pad on axis 9, the shifter a device of its own
{ const wheel = dev('G29 Driving Force Racing Wheel (Vendor: 046d Product: c24f)', 0, 10, 25), gate = dev('T500 RS Gear Shift (Vendor: 044f Product: b660)', 1, 0, 13), r = new C.Reader();
  const read = () => r.read([wheel, gate]);
  read(); check(Number.isNaN(r.now.get('046d-c24f#a2')), 'an axis that has not moved has no value');
  const wants = { gas: [2, 1, -1], brake: [5, 1, -1], clutch: [1, 1, -1] }, w = {};
  let c = new C.Capture(r);
  for (const v of [-0.1, -0.3, -0.62]) { wheel.axes[0] = v; read(); const got = c.poll(true); if (got) { w.left = [got]; break; } }
  check(w.left?.[0] === '046d-c24f#a0:0:-1', 'turning left is caught', w.left);
  wheel.axes[0] = 0; read(); c = new C.Capture(r); wheel.axes[0] = 0.7; read(); w.right = [c.poll(true)]; check(w.right[0] === '046d-c24f#a0:0:1', 'turning right', w.right); wheel.axes[0] = 0;
  for (const [id, [ax]] of Object.entries(wants)) {
    read(); c = new C.Capture(r); let got = null;
    for (const v of [0.97, 0.6, 0.2, -0.4, -1]) { wheel.axes[ax] = v; read(); got ??= c.poll(true); }
    w[id] = [got]; check(got === `046d-c24f#a${ax}:1:-1`, `the ${id} pedal: its first word is where it rests`, got); wheel.axes[ax] = 1; }
  wheel.axes[9] = 3.29; read(); c = new C.Capture(r); wheel.axes[9] = 0.714; read(); w.lsig = [c.poll(true)]; check(w.lsig[0] === '046d-c24f#h9l', 'the d-pad on axis 9', w.lsig); wheel.axes[9] = 3.29;
  ['g1', 'g2', 'g3', 'g4', 'g5', 'g6', 'gr'].forEach((id, i) => { read(); const k = new C.Capture(r); press(gate, i); read(); w[id] = [k.poll(true)]; press(gate, i, false); });
  check(w.g1[0] === '044f-b660#b0' && w.gr[0] === '044f-b660#b6', 'the gate, another device', [w.g1, w.gr]);
  const kept = keptOf({ wheel: w, opt: { h: true, lock: 30 } }); check(Object.keys(kept.wheel).length === Object.keys(w).length, 'all of it is kept', kept.wheel);
  const d = new C.Driver(kept); let t = 1000; const go = (ms = 16) => { t += ms; read(); return d.drive(r, null, t); };
  let o = go(); check(o.gas === 0 && o.brake === 0 && o.clutch === 0 && o.steer === 0 && o.gear === -1, 'at rest: no pedal, no gear', o);
  wheel.axes[0] = -0.15; o = go(); check(near(o.steer, -0.49) && !o.digital, '67 degrees left are half lock', o.steer); wheel.axes[0] = 0.3; check(near(go().steer, 1), '135 degrees right are full lock');
  wheel.axes[2] = -1; wheel.axes[1] = 0; o = go(); check(o.gas === 1 && near(o.clutch, 0.47) && o.brake === 0, 'full gas, the clutch half way', o);
  press(gate, 0); check(go().gear === 2, 'the stick in 1st'); for (let i = 0; i < 100; i++) o = go(); check(o.gear === 2, 'and 1.6 s later still');
  press(gate, 0, false); let bad = 0; for (let i = 0; i < 12; i++) if (go().gear !== 2 && go().gear !== -1) bad++; press(gate, 1); o = go(); check(!bad && o.gear === 3, '1st to 2nd passes no neutral', o.gear);
  press(gate, 1, false); let n = false; for (let i = 0; i < 60; i++) n ||= go().gear === 1; check(n, 'the stick left in the middle is neutral'); for (let i = 0; i < 60; i++) o = go(); check(o.gear === -1, 'said once, paddles work then');
  press(gate, 6); check(go().gear === 0, 'reverse'); }

// ---- pedals on one axis (old wheels): forward gas, back brake; a plain pad without the standard layout and without a set-up
{ const w = dev('Old Wheel', 0, 2, 8), r = new C.Reader(); const d = new C.Driver(keptOf({ wheel: { gas: ['old-wheel#a1:0:-1'], brake: ['old-wheel#a1:0:1'] } }));
  w.axes[1] = -0.5; r.read([w]); let o = d.drive(r, null, 0); check(near(o.gas, 0.47) && o.brake === 0, 'one axis for two pedals: gas', o); w.axes[1] = 1; r.read([w]); o = d.drive(r, null, 16); check(o.gas === 0 && o.brake === 1, 'and brake', o);
  const p = dev('USB Gamepad', 0, 4, 12), r2 = new C.Reader(), d2 = new C.Driver(keptOf({})); press(p, 7); press(p, 0); p.axes[0] = 1; r2.read([p]); o = d2.drive(r2, null, 0); check(o.gas === 1 && o.act === ACT.hand && o.steer === 1, 'a plain pad drives without a set-up', o); }

// ---- the keyboard
{ const d = new C.Driver(keptOf({ keyboard: { ...C.PRESETS[1].binds, clutch: ['KeyF'] }, preset: 'wasd' })), keys = new Set(['KeyW', 'KeyA', 'ShiftLeft', 'KeyF']);
  let o = d.drive(null, keys, 0); check(o.gas === 1 && o.steer === -1 && o.digital && o.act === ACT.up && o.clutch === 1, 'W, A, Shift = up, F = clutch', o);
  keys.delete('KeyF'); const v = []; for (let t = 100; t <= 500; t += 100) v.push(d.drive(null, keys, t).clutch); check(v[0] < 1 && v[0] > 0.6 && v[4] === 0, 'a clutch key comes up slowly', v);
  keys.add('Digit3'); check(d.drive(null, keys, 600).gear === 4, 'the key 3 = 3rd'); keys.delete('Digit3'); check(d.drive(null, keys, 700).gear === 4 && d.drive(null, keys, 1400).gear === -1, 'asked for a moment longer, then no more');
  keys.delete('ShiftLeft'); keys.add('Digit3'); d.drive(null, keys, 1410); keys.delete('Digit3'); keys.add('KeyE'); check(d.drive(null, keys, 1450).gear === -1, 'shifted up right after the key 3: that counts'); keys.delete('KeyE');
  keys.add('KeyD'); check(d.drive(null, keys, 1500).steer === 0, 'left and right together: straight on');
  check(d.menuKey('F1') === 'F1' && d.menuKey('Enter') === 'Enter', 'keys of the pause menu'); d.kept.keyboard = { ...d.kept.keyboard, hide: ['KeyV'] }; check(d.menuKey('KeyV') === 'F1' && d.menuKey('F1') === '', 'another key hides the menu'); }

{ const u = [[0x152, 'ArrowUp'], [0x153, 'ArrowDown'], [0x150, 'ArrowLeft'], [0x151, 'ArrowRight'], [0x154, 'Space'], [0x169, 'KeyA'], [0x16A, 'KeyZ'], [0x16C, 'KeyR'], [0x201, 'KeyB'], [0x205, 'KeyC']];
  check(C.fromGame(u) === undefined, 'the game\'s own keys, none changed: nothing to take over');
  const w = C.fromGame(u.map(([n, c]) => [n, { 0x152: 'KeyW', 0x153: 'KeyS', 0x150: 'KeyA', 0x151: 'KeyD', 0x169: 'KeyE', 0x16A: '' }[n] ?? c])); check(w.gas[0] === 'KeyW' && w.left[0] === 'KeyA' && w.up[0] === 'KeyE' && w.hand[0] === 'Space' && !w.lsig && !w.rsig && !w.down, 'changed there: taken over, an emptied one too', w);
  const d = new C.Driver(keptOf({ keyboard: C.PRESETS[0].binds })); check(d.drive(null, new Set(['Numpad8', 'Numpad4']), 0).gas === 1 && d.drive(null, new Set(['Numpad4']), 16).steer === -1, 'the numeric keypad drives like the arrows'); }

// ---- changing and keeping
{ const a = C.PRESETS[0].binds; let x = C.assign(a, 'gas', 0, 'KeyW'); check(x.taken === 'lsig' && x.binds.gas[0] === 'KeyW' && !x.binds.lsig && a.gas[0] === 'ArrowUp', 'W to the gas: the left signal has none', x);
  x = C.assign(a, 'gas', 1, 'KeyQ'); check(x.taken === '' && x.binds.gas.join() === 'ArrowUp,KeyQ', 'a second key'); x = C.assign(x.binds, 'gas', 0, ''); check(x.binds.gas.join() === ',KeyQ', 'the first one emptied', x.binds.gas);
  x = C.assign(C.PAD, 'll', 0, 'a0:0:-1'); check(x.taken === 'left' && !x.binds.left && x.binds.right[0] === 'a0:0:1', 'half an axis taken, the other half stays', x);
  check(C.parseKept('{{{').v === 1 && C.parseKept('{"pad":{"gas":["<img>"],"nope":["b1"],"brake":["b6","b999"]},"opt":{"sens":9999,"lock":"x"}}').opt.sens === 150, 'damaged storage does no harm');
  check(JSON.stringify(C.parseKept('{"pad":{"gas":["<img>"],"nope":["b1"],"brake":["b6","b999"]}}').pad) === '{"brake":["b6",""]}', 'only inputs come back');
  check(['b7', 'a0:0:-1', 'b12', 'a2:0:1'].map(i => C.inputName(i, 'pad')).join('|') === 'RT|Stick ←|Pad ↑|R stick →' && C.inputName('046d-c24f#a2:1:-1', 'wheel') === 'Pedal 3', 'names'); }

// ---- with the account (cloud/controls-sync.ts), and how a phone leans (touch-layout.ts)
const load = async f => import('data:text/javascript;base64,' + Buffer.from((await esbuild.build({ entryPoints: [path.join(HERE, f)], bundle: true, format: 'esm', write: false, platform: 'neutral' })).outputFiles[0].contents).toString('base64'));
{ const { merge } = await load('../src/cloud/controls-sync.ts'), wasd = C.PRESETS[1].binds, base = keptOf({ keyboard: C.PRESETS[0].binds, preset: 'arrows', pad: { gas: ['b7'] } });
  let m = merge(keptOf({ ...base, wheel: { gas: ['046d-c24f#a2:1:-1'] } }), keptOf({ ...base, keyboard: wasd, preset: 'wasd', opt: { lock: 50 } }), base); check(m.keyboard.gas[0] === 'KeyW' && m.preset === 'wasd' && m.wheel && m.opt.lock === 50 && m.pad, 'the wheel changed here, the keys and the lock on another device: both are kept', m);
  m = merge(keptOf({ ...base, opt: { sens: 120 } }), keptOf({ ...base, opt: { lock: 50 } }), base); check(m.opt.sens === 120 && m.opt.lock === 50, 'two options changed on two devices');
  m = merge(keptOf({ ...base, keyboard: { gas: ['KeyO'] } }), keptOf({ ...base, keyboard: wasd }), base); check(m.keyboard.gas[0] === 'KeyO', 'the same changed on both: this device');
  m = merge(keptOf({ keyboard: { gas: ['KeyO'] }, pad: { gas: ['b1'] }, opt: { sens: 80 } }), keptOf({ keyboard: wasd, opt: { lock: 50 } }), null); check(m.keyboard.gas[0] === 'KeyW' && m.pad.gas[0] === 'b1' && m.opt.lock === 50 && m.opt.sens === 80, 'the first time: the account\'s choices, and from here what it has not', m);
  m = merge(keptOf({}), keptOf({ touch: { steer: 'tilt', size: 120 } }), null); check(m.touch.steer === 'tilt' && m.touch.size === 120, 'a phone\'s choices come to another phone'); }
{ const { lean, leanSteer, layout } = await load('../src/touch-layout.ts');
  // upright in landscape (its top to the left: 90), turned clockwise by 20 degrees: beta, gamma of that pose; the same lying flat
  const pose = (g, a) => { const [x, y, z] = g; return lean(Math.asin(-y) * 180 / Math.PI, Math.atan2(x, -z) * 180 / Math.PI, a); }, s = Math.sin(20 * Math.PI / 180), c = Math.cos(20 * Math.PI / 180);
  check(near(pose([-c, -s, 0], 90), 20, 0.1) && near(pose([c, s, 0], 270), 20, 0.1) && near(pose([0, -s, -c], 90), 20, 0.1) && near(pose([s, -c, 0], 0), 20, 0.1) && near(pose([-c, s, 0], 90), -20, 0.1), 'the lean: upright, flat, both ways round, to the left');
  check(leanSteer(1.5) === 0 && leanSteer(28) === 1 && leanSteer(-90) === -1 && near(leanSteer(15), 0.5), 'the lean steers');
  // at the biggest size, on a wide screen: 100 units high at 100 %, 1.4 times fewer at 140 %; bottoms: from the bottom of the screen
  const bottom = s => s.top ? 100 / 1.4 - 2.5 - s.y - s.h : s.y, over = (a, b) => a.side === b.side && a.x < b.x + b.w && b.x < a.x + a.w && bottom(a) < bottom(b) + b.h && bottom(b) < bottom(a) + a.h;
  let bad = 0; for (const swap of [false, true]) for (const steer of ['stick', 'arrows', 'tilt']) { const l = layout({ ...C.TOUCH, swap, steer, horn: true, lights: true, signals: true, map: true }); for (const a of l) for (const b of l) if (a !== b && over(a, b)) bad++; } check(!bad, 'no two buttons of the screen lie over each other, at 140 % either', bad); }
console.log(failed ? `${failed} FAILED` : 'all passed'); process.exit(failed ? 1 : 0);
