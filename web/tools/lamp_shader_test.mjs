// FPS1: the lamps' light of two versions of the scene shader over random points, cars and lamps: node web/tools/lamp_shader_test.mjs
// <old renderer.ts> [<new renderer.ts>]. The largest difference in 8-bit steps of the picture and how many points differ by a tenth.
import { chromium } from 'playwright-core';
import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url));
const shader = f => { const s = fs.readFileSync(f, 'utf8'), a = s.indexOf('`', s.indexOf('const SHADER =')) + 1; return s.slice(a, s.indexOf('`', a)); };
const codes = [shader(process.argv[2]), shader(process.argv[3] ?? path.join(HERE, '../src/gpu/renderer.ts'))];
const srv = http.createServer((_, r) => { r.setHeader('Content-Type', 'text/html'); r.end('<!doctype html>'); }).listen(0, '127.0.0.1');
await new Promise(r => srv.on('listening', r));
const b = await chromium.launch({ executablePath: 'C:/Program Files/Google/Chrome/Application/chrome.exe', headless: true, args: ['--enable-unsafe-webgpu'] });
const page = await b.newPage(); await page.goto(`http://127.0.0.1:${srv.address().port}/`);
const res = await page.evaluate(async (codes) => {
  const N = 262144, d = await (await navigator.gpu.requestAdapter()).requestDevice(), errs = [];
  d.addEventListener('uncapturederror', e => errs.push(e.error.message));
  let seed = 1; const R = (a, b) => { seed = seed * 16807 % 2147483647; return a + (b - a) * seed / 2147483647; };
  const main = `
@group(3) @binding(0) var<storage, read> ip: array<vec4f>;
@group(3) @binding(1) var<storage, read_write> op: array<vec4f>;
@compute @workgroup_size(64) fn cmp(@builtin(global_invocation_id) id: vec3u) {
  let P = ip[2u * id.x].xyz; let n = normalize(ip[2u * id.x + 1u].xyz);
  let bl = botLamps(P, n);
  op[2u * id.x] = vec4f(headAt(P, n, -normalize(P), 0.0, 1.0).rgb + g_bt * bl, 0.0);
  op[2u * id.x + 1u] = headAt(P, n, -normalize(P), 4.0, 0.2);
}`;
  const pipes = [];
  for (const c of codes) pipes.push(await d.createComputePipelineAsync({ layout: 'auto', compute: { module: d.createShaderModule({ code: c + main }), entryPoint: 'cmp' } }));
  let worst = 0, over = 0, lit = 0, total = 0;
  for (let round = 0; round < 12; round++) {
    const u = new Float32Array(64), t = new Float32Array(320), p = new Float32Array(N * 8);
    // the axle 5 m ahead of the camera and 1 m under it, the car straight on (camera space: x right, y up, -z ahead)
    u.set([0, -1, -5, 1], 48); u.set([0, 0, -1, 1], 52); u.set([1, 0, 0, round % 3 ? 0 : 1], 56); u.set([0, 1, 0, 1], 60);
    t.set([2.5, 0, 38, 0.71, -0.006, 0.34, 0.022, 0.4, 0.32, 1.35, -1, 0.1, 0.63, 0.4, 0.74, 0.103, 1.75, 0.3, 0.8, 0, 0.45, 0.6, 0.6, 0], 0);
    const cars = round % 8, turn = () => { const a = R(-0.6, 0.6); return [Math.cos(a), 0, -Math.sin(a), Math.sin(a), 0, Math.cos(a)]; };
    t[24] = cars; t[220] = Math.min(6, cars); t[221] = 1.2;
    for (let k = 0; k < cars; k++) {
      const x = R(-6, 6), z = R(-3, 60), [ax, ay, az, fx, fy, fz] = turn();
      t.set([x, 0.3, z, 0.78, ax, ay, az, 0.5, 0, 1, 0, R(1.6, 3.9)], 28 + 12 * k);
      if (k < 6) t.set([x, 0.6, z, 2 - (k & 1), fx, fy, fz, 1, 0, 1, 0, 0xfff2a8], 224 + 12 * k);
    }
    for (let i = 0; i < N; i++) {
      const road = i & 1, z = R(0, 1) ** 2 * 150;
      p.set([R(-15, 15), road ? -1.3 + R(-0.1, 0.1) : R(-1.3, 6), -5 + 6 - z, 0, road ? R(-0.1, 0.1) : R(-1, 1), road ? 1 : R(-1, 1), R(-0.1, 1), 0], i * 8);
    }
    const buf = (a, usage) => { const x = d.createBuffer({ size: a.byteLength, usage: usage | GPUBufferUsage.COPY_DST }); d.queue.writeBuffer(x, 0, a); return x; };
    const ub = buf(u, GPUBufferUsage.UNIFORM), tb = buf(t, GPUBufferUsage.UNIFORM), pb = buf(p, GPUBufferUsage.STORAGE), outs = [];
    for (const pl of pipes) {
      const o = d.createBuffer({ size: N * 32, usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_SRC }), rb = d.createBuffer({ size: N * 32, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ });
      const e = d.createCommandEncoder(), c = e.beginComputePass(); c.setPipeline(pl);
      c.setBindGroup(0, d.createBindGroup({ layout: pl.getBindGroupLayout(0), entries: [{ binding: 0, resource: { buffer: ub } }, { binding: 1, resource: { buffer: tb } }] }));
      for (const g of [1, 2]) c.setBindGroup(g, d.createBindGroup({ layout: pl.getBindGroupLayout(g), entries: [] }));
      c.setBindGroup(3, d.createBindGroup({ layout: pl.getBindGroupLayout(3), entries: [{ binding: 0, resource: { buffer: pb } }, { binding: 1, resource: { buffer: o } }] }));
      c.dispatchWorkgroups(N / 64); c.end(); e.copyBufferToBuffer(o, 0, rb, 0, N * 32); d.queue.submit([e.finish()]);
      await rb.mapAsync(GPUMapMode.READ); outs.push(new Float32Array(rb.getMappedRange()));
    }
    for (let i = 0; i < N * 8; i++) { const a = outs[0][i], b2 = outs[1][i], x = Math.abs(a - b2) * 255; total++; if (a > 1 / 255) lit++; if (!(x <= worst)) worst = x; if (!(x < 0.1)) over++; }
  }
  return { worst, over, lit, total, errs };
}, codes);
await b.close(); srv.close();
console.log(`${res.total} values, ${res.lit} lit; largest difference ${res.worst.toFixed(4)} of 255, ${res.over} over 0.1`, res.errs.slice(0, 2).join('\n'));
process.exit(res.errs.length || res.over || !res.lit ? 1 : 0);
