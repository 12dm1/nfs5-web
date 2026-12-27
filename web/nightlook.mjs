// TOD2, the night tool's side of the server (web/src/nighttool.ts): only with --tune <folder>, never on the public site.
//   GET  /night-look   { looks: { <track>: { <key>: value } }, marks: n }
//   POST /night-look   { track, values }  -> <folder>/<track>.nlk, lines of "<key> <value>": the file the game reads as
//                      GameData/Track/<track>.nlk ("night" = every track); no values = the file goes
//   POST /night-mark   u32 n, n bytes of JSON (the places, the camera, a note), a JPEG  -> <folder>/marks/<number>-<track>.json, .jpg
//                      (tools/night_marks.py names the track's polygons at the places)
import fs from 'node:fs';
import path from 'node:path';

const MARK_MAX = 12 << 20, LOOK_MAX = 16 << 10, MARKS = 2000;

export function createNightLook(dir) {
  const marksDir = path.join(dir, 'marks');
  fs.mkdirSync(marksDir, { recursive: true });
  const numbers = () => fs.readdirSync(marksDir).map(f => /^(\d+)-.*\.json$/.exec(f)).filter(Boolean).map(m => +m[1]);
  const trackOk = t => typeof t === 'string' && /^[a-z0-9_-]{1,24}$/.test(t);
  const looks = () => {
    const o = {};
    for (const f of fs.readdirSync(dir)) {
      if (!f.endsWith('.nlk') || !trackOk(f.slice(0, -4))) continue;
      const v = {};
      for (const l of fs.readFileSync(path.join(dir, f), 'utf8').split(/\r?\n/)) { const m = /^([a-z]{2,16})\s+(-?\d+(?:\.\d+)?)\s*$/.exec(l); if (m) v[m[1]] = +m[2]; }
      o[f.slice(0, -4)] = v;
    }
    return o;
  };
  const body = (req, max) => new Promise((res, rej) => {
    const parts = []; let n = 0;
    req.on('data', d => { n += d.length; if (n > max) { rej(new Error('too big')); req.destroy(); } else parts.push(d); });
    req.on('end', () => res(Buffer.concat(parts))); req.on('error', rej);
  });
  const sameOrigin = req => { const o = req.headers.origin; if (o === undefined) return true; try { return new URL(o).host === req.headers.host; } catch { return false; } };
  const json = (res, code, v) => { res.writeHead(code, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify(v)); };
  async function handle(p, req, res) {
    if (p === '/night-look' && req.method === 'GET') return json(res, 200, { looks: looks(), marks: numbers().length });
    if (req.method !== 'POST' || !sameOrigin(req)) return json(res, 403, {});
    if (p === '/night-look') {
      const j = JSON.parse((await body(req, LOOK_MAX)).toString('utf8'));
      if (!trackOk(j.track)) return json(res, 400, {});
      const lines = Object.entries(j.values ?? {}).filter(([k, v]) => /^[a-z]{2,16}$/.test(k) && Number.isFinite(v)).slice(0, 64).map(([k, v]) => `${k} ${+v.toFixed(4)}`);
      const f = path.join(dir, j.track + '.nlk');
      if (lines.length) { fs.writeFileSync(f + '.tmp', `# TOD2 the night of ${j.track} (runtime/pu_nlook.c)\n${lines.join('\n')}\n`); fs.renameSync(f + '.tmp', f); }
      else fs.rmSync(f, { force: true });
      return json(res, 200, {});
    }
    const b = await body(req, MARK_MAX), n = b.length > 4 ? b.readUInt32LE(0) : 0;
    if (n < 2 || n > 32768 || 4 + n > b.length) return json(res, 400, {});
    const j = JSON.parse(b.toString('utf8', 4, 4 + n)), have = numbers();
    if (have.length >= MARKS) return json(res, 507, {});
    const id = String(Math.max(0, ...have) + 1).padStart(3, '0') + '-' + (trackOk(j.track) ? j.track : 'none');
    if (b[4 + n] === 0xff && b[5 + n] === 0xd8) fs.writeFileSync(path.join(marksDir, id + '.jpg'), b.subarray(4 + n));
    fs.writeFileSync(path.join(marksDir, id + '.json'), JSON.stringify({ at: new Date().toISOString(), ...j }, null, 1));
    return json(res, 200, { marks: have.length + 1 });
  }
  return { is: p => p === '/night-look' || p === '/night-mark',
    handle: (p, req, res) => { handle(p, req, res).catch(e => { console.log(`[night] ${e.message}`); if (!res.headersSent) json(res, 400, {}); }); } };
}
