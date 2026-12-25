// FPS1: the picture's size controller (web/src/gpu/perf.ts AutoScale) against made-up machines: a GPU whose time goes with the pixels, a
// display's rate, a game thread. node web/tools/perf_scale_test.mjs
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import fs from 'node:fs';
import os from 'node:os';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const { build } = await import(pathToFileURL(path.join(HERE, '../node_modules/esbuild/lib/main.js')).href);
const out = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'perf-')), 'perf.mjs');
await build({ entryPoints: [path.join(HERE, '../src/gpu/perf.ts')], bundle: true, format: 'esm', outfile: out, logLevel: 'error' });
const { AutoScale, SCALES, lowFps } = await import(pathToFileURL(out).href);
let bad = 0;
/** gpu(t): ms at the full size; fixed: the part that does not go with the pixels */
function run({ gpu, thread = 5, hz = 60, clock = true, secs = 120, fixed = 0.15, seen = 1 }) {
  const a = new AutoScale(); a.begin(); const steps = [];
  let seed = 7; const rnd = () => (seed = seed * 16807 % 2147483647) / 2147483647;
  for (let t = 0; t < secs; t += 0.5) {
    const full = gpu(t), g = full * (fixed + (1 - fixed) * a.scale ** 2) * (0.95 + 0.1 * rnd());
    const frame = Math.max(1000 / hz, g * 1.03, thread);
    if (a.window(t, 0.5, frame, thread, clock ? g * seen : null)) steps.push([t, a.scale]);
  }
  return { scale: a.scale, steps };
}
const check = (name, r, ok) => { if (!ok) bad++; console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}: scale ${r.scale}, changes ${r.steps.map(s => s[0] + 's:' + s[1]).join(' ') || 'none'}`); };
let r;
r = run({ gpu: () => 6, hz: 144 }); check('a fast GPU at 144 Hz (6 ms)', r, r.steps.length === 0);
r = run({ gpu: () => 13, hz: 144 }); check('77 fps on a 144 Hz display is left alone', r, r.steps.length === 0);
r = run({ gpu: () => 6, thread: 25, hz: 60 }); check('the game thread is the limit', r, r.steps.length === 0);
r = run({ gpu: () => 6, thread: 25, hz: 60, clock: false }); check('the same without a GPU clock', r, r.steps.length === 0);
r = run({ gpu: () => 5, hz: 50 }); check('a 50 Hz display', r, r.steps.length === 0);
r = run({ gpu: () => 5, hz: 30 }); check('a browser held to 30 fps', r, r.steps.length === 0);
r = run({ gpu: () => 20 }); check('a GPU a little short (20 ms)', r, r.scale < 1 && r.scale >= 0.72 && r.steps.length <= 2 && r.steps[0][0] < 8);
r = run({ gpu: () => 45 }); check('a weak GPU (45 ms)', r, r.scale <= 0.6 && r.steps.length <= 3 && r.steps[0][0] < 8);
r = run({ gpu: () => 45, seen: 0.65 }); check('a weak GPU whose clock misses a third', r, r.scale <= 0.72);
r = run({ gpu: () => 45, clock: false }); check('a weak GPU without a clock', r, r.scale <= 0.6);
r = run({ gpu: t => t < 40 ? 20 : 7, secs: 200 }); check('a heavy part, then a light one: full size again', r, r.scale === 1);
r = run({ gpu: t => t % 30 < 15 ? 20 : 9, secs: 600 }); check('heavy and light parts in turn: few changes', r, r.steps.length <= 16);
const gaps = new Uint32Array(200); gaps[16] = 990; gaps[50] = 10;
const l = lowFps(gaps, 0.01); const lok = Math.abs(l - 1000 / 50.5) < 0.1; if (!lok) bad++; console.log(`${lok ? 'ok  ' : 'FAIL'} 1 % low ${l.toFixed(1)}`);
console.log(bad ? `${bad} FAILED` : 'all ok'); process.exit(bad ? 1 : 0);
