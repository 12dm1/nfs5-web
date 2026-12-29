// BUG1: the "Report a bug" window of the PLAY page (web/src/play.ts): POST /report, one small file per report.
// docs/tasks/BUG1-bug-report.md. dir = --reports (default: the cloud folder's reports/), files 0600 <id>.json:
//   { v, id, at, text, contact, account, version, facts: { browser, graphics, ... }, save: { profiles, size } }
// and <id>.zip beside it when the player ticked "Attach my save": the SaveData files of that browser, checked as a cloud save is.
// Kept: what the player typed, the account's name when signed in, and the facts the window lists. Not kept: the address (the log has it
// without its last byte). The same rules as cloud.mjs: the X-NFS5 header and the site's own Origin, limits per address and for the server.
//   node web/cloud/reports.mjs <folder> [how many, 20]      prints the newest ones (deploy/reports.sh does it on the site)
import crypto from 'node:crypto';
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { clientIp, HttpError, Limit } from './cloud.mjs';
import { checkZip, profileCount, ZipCheckError } from './zipcheck.mjs';

const MIN = 60e3, HOUR = 60 * MIN, DAY = 24 * HOUR;
const BODY_MAX = 24 << 10, TEXT_MAX = 4000, TEXT_MIN = 5, CONTACT_MAX = 120, FACTS_MAX = 16, FACT_MAX = 300;
const SAVE_MAX = 640 << 10, SAVE_CHARS = Math.ceil(SAVE_MAX / 3) * 4;      // the save comes in base64: with it a report stays under nginx's 1 MB
const ID_RE = /^\d{8}-\d{4}-[0-9a-f]{6}$/;

/** plain text of a player: no control characters (a terminal would obey them), no direction marks; line breaks only where wanted */
const plain = (v, max, lines = false) => String(typeof v === 'string' ? v : '').replace(/\r\n?/g, '\n')
  .replace(lines ? /[\u0000-\u0009\u000b-\u001f\u007f-\u009f\u200e\u200f\u202a-\u202e\u2066-\u2069]/g : /[\u0000-\u001f\u007f-\u009f\u200e\u200f\u202a-\u202e\u2066-\u2069]/g, ' ')
  .trim().slice(0, max);

/** identify(req): the account's name or null; version(): the build the server serves; maxFiles: then no more are taken; maxSaves: bytes of
 *  attached saves, then reports are taken without them */
export function createReports({ dir, log = () => {}, identify = null, version = () => '', maxFiles = 5000, maxSaves = 300 << 20 }) {
  fs.mkdirSync(dir, { recursive: true, mode: 0o700 });
  let count = 0, saved = 0;
  for (const f of fs.readdirSync(dir)) { if (f.endsWith('.json')) count++; else if (f.endsWith('.zip')) saved += fs.statSync(path.join(dir, f)).size; }
  const perHour = new Limit(5, HOUR), perDay = new Limit(15, DAY), all = new Limit(300, DAY), tries = new Limit(60, HOUR);
  const pruner = setInterval(() => { for (const l of [perHour, perDay, all, tries]) l.prune(); }, MIN);
  pruner.unref?.();

  function body(req) {
    return new Promise((resolve, reject) => {
      const max = BODY_MAX + SAVE_CHARS;
      if (+req.headers['content-length'] > max) { reject(new HttpError(413, 'too-big', 'This report is too long')); return; }
      const parts = []; let n = 0;
      req.on('data', d => { n += d.length; if (n > max) reject(new HttpError(413, 'too-big', 'This report is too long')); else parts.push(d); });
      req.on('end', () => resolve(Buffer.concat(parts).toString('utf8')));
      req.on('error', reject); req.on('close', () => reject(new HttpError(400, 'aborted', 'Aborted')));
    });
  }
  const enough = ip => { if (perHour.over(ip) || perDay.over(ip)) throw new HttpError(429, 'rate', 'Thank you, that is a lot of reports. Please send the next one later', { retry: perHour.retryAfter(ip) }); };
  /** the attached save's zip, or null; a zip that is not a save is refused, so that the player knows */
  function saveOf(v) {
    if (v === undefined || v === null) return null;
    const no = why => { log(`[reports] a save not taken: ${why}`); throw new HttpError(400, 'save', 'Your save could not be attached. Untick it and send the report without it'); };
    if (typeof v !== 'string' || !/^[A-Za-z0-9+/]+={0,2}$/.test(v)) no('not base64');
    const zip = Buffer.from(v, 'base64');
    if (zip.length > SAVE_MAX) no('too big');
    try { const profiles = profileCount(checkZip(zip)); if (!profiles) no('no profile in it'); return { zip, profiles }; }
    catch (e) { if (e instanceof ZipCheckError) no(e.message); throw e; }
  }
  const sameOrigin = req => { const o = req.headers.origin; if (o === undefined) return true; try { return new URL(o).host === (req.headers.host || ''); } catch { return false; } };

  async function take(req) {
    if (req.method !== 'POST') throw new HttpError(405, 'method', 'POST only');
    if (req.headers['x-nfs5'] !== '1' || !sameOrigin(req)) throw new HttpError(403, 'origin', 'Refused');
    if (!/^application\/json\b/i.test(req.headers['content-type'] || '')) throw new HttpError(415, 'type', 'JSON expected');
    const ip = clientIp(req);
    if (!tries.take(ip)) throw new HttpError(429, 'rate', 'Too many tries, please come back later', { retry: tries.retryAfter(ip) });
    enough(ip);                              // before up to a megabyte is read
    let b, size; try { const s = await body(req); size = s.length; b = JSON.parse(s); } catch (e) { if (e instanceof HttpError) throw e; throw new HttpError(400, 'json', 'Bad request'); }
    if (!b || typeof b !== 'object' || Array.isArray(b)) throw new HttpError(400, 'json', 'Bad request');
    if (size - (typeof b.save === 'string' ? b.save.length : 0) > BODY_MAX) throw new HttpError(413, 'too-big', 'This report is too long');
    const text = plain(b.text, TEXT_MAX, true);
    if (text.length < TEXT_MIN) throw new HttpError(400, 'empty', 'Please write what went wrong');
    let save = saveOf(b.save);
    enough(ip);
    if (save && saved + save.zip.length > maxSaves) { log('[reports] no room for more saves'); save = null; }
    if (all.over('all') || count >= maxFiles) { log('[reports] no more are taken'); throw new HttpError(503, 'full', 'No more reports can be taken today, please try again tomorrow'); }
    perHour.add(ip); perDay.add(ip); all.add('all'); count++;
    const facts = {};
    for (const [k, v] of Object.entries(b.facts && typeof b.facts === 'object' && !Array.isArray(b.facts) ? b.facts : {}).slice(0, FACTS_MAX))
      if (/^[a-z]{2,16}$/.test(k)) facts[k] = plain(v, FACT_MAX);
    const now = new Date(), id = `${now.toISOString().slice(0, 16).replace(/[-:]/g, '').replace('T', '-')}-${crypto.randomBytes(3).toString('hex')}`;
    const account = identify ? await Promise.resolve(identify(req)).catch(() => null) : null;
    const r = { v: 1, id, at: now.toISOString(), text, contact: plain(b.contact, CONTACT_MAX), account: account || null, version: version(), facts, ...(save ? { save: { profiles: save.profiles, size: save.zip.length } } : {}) };
    const tmp = path.join(dir, `${id}.tmp`), zip = path.join(dir, `${id}.zip`);
    if (save) saved += save.zip.length;
    try { if (save) await fsp.writeFile(zip, save.zip, { mode: 0o600, flag: 'wx' }); await fsp.writeFile(tmp, JSON.stringify(r, null, 1), { mode: 0o600, flag: 'wx' }); await fsp.rename(tmp, path.join(dir, `${id}.json`)); }
    catch (e) { count--; if (save) { saved -= save.zip.length; await fsp.rm(zip, { force: true }).catch(() => {}); } await fsp.rm(tmp, { force: true }).catch(() => {}); log(`[reports] not written: ${e.message}`); throw new HttpError(503, 'disk', 'The report could not be kept, please try again later'); }
    log(`[reports] ${id}: ${text.length} characters${save ? `, a save of ${save.zip.length} bytes` : ''} (${ip.includes('::/64') ? ip : ip.replace(/\.\d+$/, '.0')})`);
    return { id, save: !!save };
  }
  return {
    async handle(req, res) {
      let status = 200, out, more = {};
      try { out = await take(req); }
      catch (e) {
        if (!(e instanceof HttpError)) throw e;
        status = e.status; out = { error: e.code, message: e.message };
        if (e.extra.retry) more['Retry-After'] = String(e.extra.retry);
        if (status === 413) more.Connection = 'close';
      }
      const b = Buffer.from(JSON.stringify(out));
      res.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8', 'Content-Length': b.length, 'Cache-Control': 'no-store', ...more });
      res.end(b);
    },
    close() { clearInterval(pruner); },
  };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [dir, n = '20'] = process.argv.slice(2);
  if (!dir) { console.log('node web/cloud/reports.mjs <folder> [how many]'); process.exit(2); }
  const list = [];
  for (const f of fs.readdirSync(dir)) {
    if (!f.endsWith('.json') || !ID_RE.test(f.slice(0, -5))) continue;
    try { list.push(JSON.parse(fs.readFileSync(path.join(dir, f), 'utf8'))); } catch (e) { console.log(`${f}: ${e.message}`); }
  }
  list.sort((x, y) => x.at < y.at ? -1 : x.at > y.at ? 1 : 0);       // the number has the minute only
  console.log(`${list.length} reports`);
  for (const r of list.slice(-Math.max(1, +n || 20))) {
    console.log(`\n== ${r.id}  ${r.account ? `account ${r.account}` : 'guest'}${r.contact ? `, contact: ${r.contact}` : ''}  (build ${r.version || '?'})`);
    console.log(r.text.split('\n').map(l => '   ' + l).join('\n'));
    for (const [k, v] of Object.entries(r.facts)) console.log(`   - ${k}: ${v}`);
    if (r.save) console.log(`   - save: ${r.id}.zip, ${r.save.profiles} profile${r.save.profiles === 1 ? '' : 's'}, ${Math.ceil(r.save.size / 1024)} KB`);
  }
}
