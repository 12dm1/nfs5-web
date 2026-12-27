// UP1: how the pictures reach the graphics card (web/src/gpu/upload.ts, runtime/web/r_web.c upload_chain), in headless Chrome.
//   node web/tools/upload_test.mjs [--case pixels|walk|same|race|lost] [--port 8250] [--wasm out/web_hp] [--mod out/mod_on3] [--shots <folder>]
// pixels: Uploads against queue.writeTexture, every texel of textures of many sizes read back.  walk: from the first menu into a race, every
// copy aligned, never more than 64 in a submit, nothing by writeTexture, no error of the card.  same: the menus' textures with the skip of
// unchanged pictures and without it (TEXSAME=0) hold the same, also after another colour and another car.  race: the same in
// a race (--track, --time night, --opp).  lost: the card lost in the menu, while a race loads and in it: the report says where.
import { chromium } from 'playwright-core';
import { build } from 'esbuild';
import { spawn } from 'node:child_process';
import fs from 'node:fs'; import os from 'node:os'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const HERE = path.dirname(fileURLToPath(import.meta.url)), ROOT = path.resolve(HERE, '../..'), arg = (n, d) => { const i = process.argv.indexOf('--' + n); return i >= 0 ? process.argv[i + 1] : d; };
const CASE = arg('case', 'walk'), PORT = +arg('port', 8250), SHOTS = arg('shots', ''), TMP = fs.mkdtempSync(path.join(os.tmpdir(), 'nfs5-upload-')), ERRORS = path.join(TMP, 'error.log');
let bad = 0; const check = (ok, what) => { console.log(`${ok ? 'PASS' : 'FAIL'}  ${what}`); if (!ok) bad++; };
const lines = [], sleep = ms => new Promise(r => setTimeout(r, ms));
const srv = spawn(process.execPath, [path.join(HERE, '../server.mjs'), '--port', String(PORT), '--cloud', 'off', '--wasm', path.resolve(ROOT, arg('wasm', 'out/web_hp')), '--mod', path.resolve(ROOT, arg('mod', 'out/mod_on3')),
  '--addons', arg('addons', 'M:/Games/nfs5-web/out/addon_cars'), '--error-log', ERRORS], { stdio: ['ignore', 'pipe', 'pipe'] });
let buf = ''; const feed = d => { buf += d; let i; while ((i = buf.indexOf('\n')) >= 0) { lines.push(buf.slice(0, i).trimEnd()); buf = buf.slice(i + 1); } }; srv.stdout.on('data', feed); srv.stderr.on('data', feed);
const until = async (f, s, what) => { for (const t = Date.now(); ; await sleep(100)) { const v = await f(); if (v) return v; if (Date.now() - t > s * 1000) throw new Error('waited in vain: ' + what); } };
await until(() => lines.some(l => /nfs5-web on/.test(l)), 10, 'the server');
const browser = await chromium.launch({ executablePath: arg('chrome', 'C:/Program Files/Google/Chrome/Application/chrome.exe'), headless: true,
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan,WebGPU', '--use-angle=d3d11', '--mute-audio', '--autoplay-policy=no-user-gesture-required'] });

/** counts every way into a texture; every game texture can be read back */
const hook = () => {
  localStorage.setItem('nfs5.online', JSON.stringify({ yes: false }));
  const c = globalThis.up = { direct: 0, copies: 0, skew: 0, most: 0, textures: new Set(), device: null };
  const Q = GPUQueue.prototype, D = GPUDevice.prototype, E = GPUCommandEncoder.prototype, own = new WeakMap(), wt = Q.writeTexture, ct = D.createTexture, bt = E.copyBufferToTexture, td = GPUTexture.prototype.destroy;
  Q.writeTexture = function () { c.direct++; return wt.apply(this, arguments); };
  D.createTexture = function (d) { c.device = this; const game = d.format === 'rgba8unorm' && d.mipLevelCount > 1; const t = ct.call(this, game ? { ...d, usage: d.usage | GPUTextureUsage.COPY_SRC } : d); if (game) c.textures.add(t); return t; };
  GPUTexture.prototype.destroy = function () { c.textures.delete(this); return td.call(this); };
  E.copyBufferToTexture = function (s) { c.copies++; if ((s.offset ?? 0) % 512 || s.bytesPerRow % 256) c.skew++; const n = (own.get(this) ?? 0) + 1; own.set(this, n); c.most = Math.max(c.most, n); return bt.apply(this, arguments); };
};
class Game {
  static async open(env = '') {
    const g = new Game(), from = lines.length;
    g.tag = 't' + from; g.page = await (await browser.newContext({ viewport: { width: 1280, height: 960 } })).newPage();
    await g.page.addInitScript(hook);
    await g.page.goto(`http://127.0.0.1:${PORT}/?log=1&tag=${g.tag}&seed=${encodeURIComponent('8NetHost.sav,NetHost1.hud,NetHost2.hud,player.lst')}${env && '&env=' + encodeURIComponent(env)}`);
    return g;
  }
  log(re) { return lines.filter(l => l.startsWith(`[${this.tag}]`) && re.test(l)); }
  find(c) { return this.page.evaluate(c => { const t = globalThis.nfs5TextFields?.(true).find(x => x.cmd === c && x.w > 0), i = globalThis.nfs5Focus?.().page?.items.find(x => x.command === c);
    return i ? [i.x + i.width / 2, i.y + i.height / 2] : t ? [t.x + t.w / 2, t.y + t.h / 2] : null; }, c).catch(() => null); }
  items() { return this.page.evaluate(() => globalThis.nfs5Focus?.().page?.items ?? []).catch(() => []); }
  async has(c) { return (await this.items()).some(x => x.command === c); }
  async at(x, y) { const b = await this.page.locator('canvas').boundingBox(); await this.page.mouse.move(b.x + x / 640 * b.width - 3, b.y + y / 480 * b.height); await this.page.mouse.click(b.x + x / 640 * b.width, b.y + y / 480 * b.height, { delay: 200 }); }
  /** a button is pressed until `then`: a click while a menu fades in is lost */
  async press(c, then) { const p = await until(() => this.find(c), 45, c); await sleep(900); for (let k = 0; k < 5; k++) { await this.at(...p); for (let i = 0; i < 20; i++) { if (await then()) return; await sleep(120); } } throw new Error(c + ' does nothing'); }
  async mainMenu() { await this.press('SETNAMETHENBACK', () => this.has('OPTIONS')); await sleep(2500); }
  async quickRace() {
    const single = await until(async () => (await this.items()).find(x => x.kind === 'button' && x.x === 152 && x.y === 47), 15, 'the single player button');
    for (let k = 0; k < 5 && !await this.has('SETTYPEQUICKRACE'); k++) { await this.at(single.x + single.width / 2, single.y + single.height / 2); await sleep(1400); }
    await this.press('SETTYPEQUICKRACE', async () => (await this.items()).length > 6 && !await this.has('SETTYPEQUICKRACE')); await sleep(3000);
  }
  mode() { return this.page.evaluate(() => globalThis.stats?.where()); }
  async go() { for (let k = 0; k < 6; k++) { await this.at(355, 464); for (let i = 0; i < 25; i++) { if ((await this.mode()).stage !== 'menu') return; await sleep(100); } } throw new Error('the race does not load'); }
  /** what was counted since the last call */
  count() { return this.page.evaluate(() => { const { direct, copies, skew, most } = globalThis.up; Object.assign(globalThis.up, { direct: 0, copies: 0, skew: 0, most: 0 }); return { direct, copies, skew, most }; }); }
  /** the level 0 of every texture of the game now, each as its size and a sum */
  textures() { return this.page.evaluate(async () => {
    const d = globalThis.up.device, out = [];
    for (const t of [...globalThis.up.textures]) {
      const row = Math.ceil(t.width * 4 / 256) * 256, b = d.createBuffer({ size: row * t.height, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ }), e = d.createCommandEncoder();
      try { e.copyTextureToBuffer({ texture: t }, { buffer: b, bytesPerRow: row }, [t.width, t.height]); d.queue.submit([e.finish()]); await b.mapAsync(GPUMapMode.READ); } catch { continue; }
      const px = new Uint32Array(b.getMappedRange()); let h = 7; for (let y = 0; y < t.height; y++) for (let x = 0; x < t.width; x++) h = Math.imul(h ^ px[y * row / 4 + x], 16777619) ^ h >>> 13;
      out.push(`${t.width}x${t.height}:${h >>> 0}`); b.destroy();
    }
    return out; }); }
  async shot(n) { if (SHOTS) { fs.mkdirSync(SHOTS, { recursive: true }); await this.page.locator('canvas').screenshot({ path: path.join(SHOTS, n + '.png') }); } }
}

/** the textures of a (with the skip) and b (without) now */
const comparer = (a, b) => async (what, share = 0.6) => { const [x, y] = await Promise.all([a.textures(), b.textures()]), [ca, cb] = await Promise.all([a.count(), b.count()]), X = new Set(x), Y = new Set(y), only = x.filter(t => !Y.has(t)), lack = y.filter(t => !X.has(t));
  // what moves by itself: textures of the page without the skip that change while nothing happens
  const later = new Set(); for (let k = 0; k < 4; k++) { await sleep(300); for (const t of await b.textures()) later.add(t); }
  const moving = [...later].filter(t => !Y.has(t)).length;
  check(x.length > 60 && only.length <= (moving && 2) && lack.length <= (moving && 2), `${what}: ${x.length} and ${y.length} textures, only with the skip ${only.length}, only without ${lack.length}; pictures that came by themselves without it in a second: ${moving} ${[...later].filter(t => !Y.has(t)).slice(0, 3).join(' ')} | ${only.concat(lack).slice(0, 4).join(' ')}`);
  check(ca.copies <= cb.copies * share, `${what}: ${ca.copies} pictures sent instead of ${cb.copies}`); };

const CASES = {
  async pixels() {
    const js = (await build({ entryPoints: [path.join(HERE, '../src/gpu/upload.ts')], bundle: true, format: 'iife', globalName: 'M', write: false })).outputFiles[0].text;
    const page = await (await browser.newContext()).newPage(); await page.goto(`http://127.0.0.1:${PORT}/test-dev.json`);
    const r = await page.evaluate(async js => {
      const { Uploads } = new Function(js + ';return M')(), dev = await (await navigator.gpu.requestAdapter()).requestDevice(), errors = [];
      dev.addEventListener('uncapturederror', e => errors.push(e.error.message));
      const U = GPUTextureUsage, src = new Uint8Array(new SharedArrayBuffer(24 << 20)); for (let i = 0; i < src.length; i += 65536) crypto.getRandomValues(new Uint8Array(65536)).forEach((v, k) => { src[i + k] = v; });
      const read = async (t, w, h, bpp, level) => { const row = Math.ceil(w * bpp / 256) * 256, b = dev.createBuffer({ size: row * h, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ }), e = dev.createCommandEncoder();
        e.copyTextureToBuffer({ texture: t, mipLevel: level }, { buffer: b, bytesPerRow: row }, [w, h]); dev.queue.submit([e.finish()]); await b.mapAsync(GPUMapMode.READ);
        const m = new Uint8Array(b.getMappedRange()), o = new Uint8Array(w * h * bpp); for (let y = 0; y < h; y++) o.set(m.subarray(y * row, y * row + w * bpp), y * w * bpp); b.destroy(); return o; };
      const up = new Uploads(dev), jobs = []; let ofs = 0, wrong = 0, texels = 0, seed = 1; const rnd = n => (seed = Math.imul(seed, 1103515245) + 12345 >>> 0) % n;
      const sizes = [[1, 1], [2, 1], [3, 7], [63, 5], [64, 64], [65, 33], [127, 9], [128, 128], [256, 256], [300, 200], [512, 512], [1024, 1024], [2048, 1500], [1, 300]];
      for (let k = 0; k < 260; k++) {                             // more than four submits, then a picture larger than a batch's share
        const [w, h] = sizes[k < sizes.length ? k : rnd(11)], bpp = rnd(4) ? 4 : 2, levels = bpp === 4 && w > 4 && h > 4 ? 3 : 1;
        const mk = () => dev.createTexture({ size: [w, h], format: bpp === 4 ? 'rgba8unorm' : 'rg8unorm', mipLevelCount: levels, usage: U.COPY_DST | U.COPY_SRC | U.TEXTURE_BINDING }), a = mk(), b = mk();
        for (let l = 0; l < levels; l++) {
          const lw = Math.max(1, w >> l), lh = Math.max(1, h >> l), part = l === 0 && k % 5 === 4 && w > 8 && h > 8, put = (x, y, pw, ph) => {
            if (ofs + pw * ph * bpp > src.length) ofs = 0;
            up.write(a, l, x, y, pw, ph, bpp, src, ofs); dev.queue.writeTexture({ texture: b, mipLevel: l, origin: [x, y] }, src, { offset: ofs, bytesPerRow: pw * bpp, rowsPerImage: ph }, [pw, ph]); ofs += pw * ph * bpp; };
          put(0, 0, lw, lh); if (part) put(3, 5, w >> 1, h >> 1);          // a part over it, as the menus' text
          jobs.push([a, b, lw, lh, bpp, l]);
        }
      }
      up.flush();
      for (const [a, b, w, h, bpp, l] of jobs) { const x = await read(a, w, h, bpp, l), y = await read(b, w, h, bpp, l); texels += w * h; if (x.length !== y.length || x.some((v, i) => v !== y[i])) wrong++; }
      return { n: jobs.length, wrong, texels, errors, recent: up.recent() };
    }, js);
    check(r.wrong === 0 && r.n > 400, `${r.n} pictures, ${(r.texels / 1e6).toFixed(1)} million texels: each as writeTexture puts it (${r.wrong} differ)`);
    check(!r.errors.length, `no error of the card ${r.errors.slice(0, 2).join(' | ')}`); check(/^\d+ in 8 s, most \d+$/.test(r.recent), `the count for a report: ${r.recent}`);
  },
  async walk() {
    const g = await Game.open(), sum = { direct: 0, copies: 0, skew: 0, most: 0 };
    const part = async what => { const c = await g.count(); sum.direct += c.direct; sum.copies += c.copies; sum.skew += c.skew; sum.most = Math.max(sum.most, c.most); console.log(`      ${what}: ${c.copies} pictures`); return c; };
    await until(() => g.find('SETNAMETHENBACK'), 45, 'the first menu'); await part('the start'); await g.mainMenu(); await part('to the main menu'); await sleep(1500); await g.shot('menu'); await part('1.5 s of it'); await g.quickRace(); await part('to the quick race'); await g.shot('quick');
    await g.go(); await until(async () => (await g.mode()).stage === 'race', 40, 'the race'); await sleep(5000); await part('the race loaded'); await g.shot('race');
    check(sum.direct === 0, 'nothing by writeTexture'); check(sum.copies > 3000 && sum.skew === 0, `${sum.copies} copies, all aligned`); check(sum.most <= 64, `at most ${sum.most} in a submit`);
    check(!g.log(/\[gpu\] (error|device lost)|pageerror|TRAP/).length, `no error ${g.log(/\[gpu\] (error|device lost)|pageerror|TRAP/).slice(0, 2).join(' | ')}`);
  },
  async same() {
    const [a, b] = await Promise.all([Game.open(), Game.open('TEXSAME=0')]);
    const compare = comparer(a, b);
    await Promise.all([a.mainMenu(), b.mainMenu()]); await compare('the main menu'); await Promise.all([a.quickRace(), b.quickRace()]); await compare('the quick race menu');
    // another colour, another car: their pages are written into the same textures again
    const both = async (what, ...clicks) => { for (const [x, y] of clicks) { await Promise.all([a.at(x, y), b.at(x, y)]); await sleep(1300); } await sleep(1500); await Promise.all([a.shot(what + '_skip'), b.shot(what + '_all')]); await compare(what, 1); };       // new pictures: nothing to leave out
    await both('colour', [200, 79], [200, 118]); await both('car', [250, 55], [250, 118]);
  },
  async race() {
    const track = arg('track', 'lostcany'), pick = `Track1.Track=${track}${arg('time', '') && ';Track1.TimeOfDay=' + arg('time', '')}`, env = `NETTEST=quickrace,NETTEST_AI=1,NETTEST_OPP=${arg('opp', 0)},NETTEST_PICK=${pick}`;
    const [a, b] = await Promise.all([Game.open(env), Game.open(env + ',TEXSAME=0')]), racing = async g => (await g.mode())?.stage === 'race';
    await until(async () => await racing(a) && await racing(b), 50, 'both races'); await sleep(+arg('secs', 9) * 1000);
    await Promise.all([a.shot('race_' + track + '_skip'), b.shot('race_' + track + '_all')]); await comparer(a, b)(`${track} ${arg('time', '')}`, 1);
    for (const g of [a, b]) check((await g.mode()).stage === 'race' && !g.log(/\[gpu\] (error|device lost)|pageerror|TRAP/).length, 'the race goes on, no error');
  },
  async lost() {
    const last = async n => (await until(() => { try { const l = fs.readFileSync(ERRORS, 'utf8').trim().split('\n'); return l.length >= n && l; } catch { return null; } }, 10, 'the report')).map(l => JSON.parse(l)).filter(x => x.kind === 'gpu-lost').at(-1);
    const lose = g => g.page.evaluate(() => { globalThis.up.device.destroy(); });
    const [a, b] = await Promise.all([Game.open(), Game.open()]);
    await Promise.all([a.mainMenu(), b.mainMenu()]); await lose(a); const m = await last(1); console.log('      ' + JSON.stringify(m));
    check(m?.stage === 'menu' && !m.track && m.secs > 3 && /^\d+ in 8 s, most \d+$/.test(m.up) && m.frames > 100, 'lost in the menu: said so');
    await a.page.close(); const c = arg('stage', 'loading'); await b.quickRace(); await b.go();
    if (c === 'race') { await until(async () => (await b.mode()).stage === 'race', 40, 'the race'); await sleep(1500); } else await until(async () => (await b.mode()).stage === 'loading', 10, 'the loading');
    await lose(b); const r = await last(2); console.log('      ' + JSON.stringify(r));
    check(r?.stage === c && (c !== 'race' || /^\w+$/.test(r.track)), c === 'race' ? 'lost in a race: said so, with the track' : 'lost while a race loads: said so');
  },
};
try { await CASES[CASE](); } catch (e) { check(false, `${CASE}: ${e.message}`); console.log(lines.filter(l => !/about ->|\[perf|\[fps\]/.test(l)).slice(-12).join('\n').slice(0, 1800)); }
await browser.close(); srv.kill(); fs.rmSync(TMP, { recursive: true, force: true });
console.log(bad ? `${CASE}: ${bad} FAILED` : `${CASE}: all passed`); process.exit(bad ? 1 : 0);
