// The start page (play.html): the PLAY button, and CLOUD1's account line and dialogs (docs/tasks/CLOUD1-cloud-saves.md "Pages").
// PLAY: signed in (or no cloud on this server, or "don't ask again"): straight to the game; else a chooser: a big
// "Play as guest", then "Create account" / "Sign in", which open the account form. Everything a server or a player typed is put on the page as
// text (textContent), never as markup.
import { api, ago, CloudError, deviceLabel, type Me } from './cloud/api';
import { HUD_SIZES, MODS, readHud, readMods, saveMods } from './mods';
import { zip } from './cloud/zip';
import { UPDATES, whatsNew } from './updates';
import { Driver, Reader, readKept } from './controls';
import { openControls, renewControls } from './controls-window';
import { ControlsSync } from './cloud/controls-sync';
import { downloadZip, filesOfZip, keepLocalBackup, localBackups, profilesIn, readLocal, readLocalBackup, restoreLocal, withGameLock } from './cloud/sync';

const $ = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;
const SAVE_DIR = 'save';
const NOASK = 'nfs5.cloud.noask';
const UPD_SEEN = 'nfs5.updates';         // UPD1: the newest block of the "Updates" window this browser opened
const store = {
  get: (k: string) => { try { return localStorage.getItem(k); } catch { return null; } },
  set: (k: string, v: string | null) => { try { if (v === null) localStorage.removeItem(k); else localStorage.setItem(k, v); } catch { /* private mode */ } },
};

// The game needs WebGPU and SharedArrayBuffer (the server sends the cross-origin isolation headers).
if (!('gpu' in navigator) || typeof SharedArrayBuffer === 'undefined') {
  const n = $('note');
  n.textContent = 'This browser cannot run the game: it needs WebGPU. Open this page in an up-to-date Chrome, Edge or Safari.';
  n.className = 'warn';
}

/** an element with attributes and children (strings become text) */
function el<K extends keyof HTMLElementTagNameMap>(tag: K, attrs: Record<string, string | boolean> = {}, ...kids: (Node | string | null)[]): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) { if (v === true) e.setAttribute(k, ''); else if (v !== false) e.setAttribute(k, v); }
  for (const k of kids) if (k !== null) e.append(k);
  return e;
}
function button(text: string, onClick: (b: HTMLButtonElement) => void | Promise<void>, cls = 'btn'): HTMLButtonElement {
  const b = el('button', { type: 'button', class: cls }, text);
  b.addEventListener('click', async () => {
    b.disabled = true;
    try { await onClick(b); } finally { b.disabled = false; }
  });
  return b;
}
function saveFile(name: string, data: Uint8Array | string, type: string) {
  const url = URL.createObjectURL(new Blob([data as BlobPart], { type }));
  const a = el('a', { href: url, download: name });
  document.body.append(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 30e3);
}
const day = (ms: number) => new Date(ms).toISOString().slice(0, 10);
const errText = (e: unknown) => e instanceof CloudError ? e.message : e instanceof TypeError ? 'Cannot reach the server, check your connection' : String(e instanceof Error ? e.message : e);
const plural = (n: number, one: string) => `${n} ${one}${n === 1 ? '' : 's'}`;

let controlsOf = () => { };               // the account is another one now, or none: the controls (below)
let me: Me | null | undefined;           // undefined: not known yet; null: no cloud saves on this server
async function refresh(): Promise<void> {
  try { me = await api.me(); } catch { me = undefined; }
  renderLine();
}
function renderLine() {
  controlsOf();
  const line = $('acct');
  line.replaceChildren();
  if (me === null) return;
  if (me === undefined) { line.append('Cloud saves: the server does not answer right now'); return; }
  if (me.user) {
    line.append('Signed in as ', el('b', {}, me.user));
    if (me.save) line.append(el('span', {}, `cloud save ${ago(me.save.at, me.now)}`));
    line.append(button('Account', () => openAccount(), 'link'));
  } else {
    line.append('Cloud saves: not signed in');
    line.append(button('Sign in or create an account', () => openSign('new'), 'link'));
    line.append(button('Saves on this device', () => openAccount(), 'link'));
  }
}

// ---------------------------------------------------------------------------------------------- PLAY ----
const play = $<HTMLAnchorElement>('play');
const go = () => { location.href = '/game'; };
play.addEventListener('click', async ev => {
  if (ev.button !== 0 || ev.ctrlKey || ev.metaKey || ev.shiftKey) return;       // a new tab: just the game
  ev.preventDefault();
  if (me === undefined) await Promise.race([refresh(), new Promise(r => setTimeout(r, 3000))]);
  if (me && !me.user && store.get(NOASK) !== '1') openSign('new', go, true);
  else go();
});

// ---------------------------------------------------------------------------------------------- mods ----
// MODS1: the "Mods" button beside PLAY: a switch for each thing in mods.ts, kept with Save; the game reads them when it starts
{
  const dlg = $<HTMLDialogElement>('dlg-mods'), list = $('mods-list'), open = $('mods'), err = $('mods-err');
  const switches = new Map<string, HTMLInputElement>();
  for (const m of MODS) {
    const input = el('input', { type: 'checkbox', role: 'switch', id: `mod-${m.id}`, 'aria-describedby': `mod-${m.id}-t` });
    switches.set(m.id, input);
    input.addEventListener('change', depend);
    list.append(el('label', { class: 'sw', for: `mod-${m.id}` }, el('span', {}, el('b', {}, m.name), el('small', { id: `mod-${m.id}-t` }, m.text)), input));
  }
  const hud = el('select', { id: 'mod-hud', 'aria-describedby': 'mod-hud-t' });
  for (const h of HUD_SIZES) hud.append(el('option', { value: h.id }, h.name));
  list.append(el('label', { class: 'sw', for: 'mod-hud' }, el('span', {}, el('b', {}, 'HUD size'),
    el('small', { id: 'mod-hud-t' }, 'The numbers in a race: speed, laps, times, the gaps to the other cars. Larger is easier to read on a small or distant screen.')), hud));
  /** a mod that shows nothing without another one waits, greyed, while that one is off (its own setting stays) */
  function depend() {
    for (const m of MODS) {
      const base = m.needs ? MODS.find(x => x.id === m.needs)! : null, waits = !!base && !switches.get(base.id)!.checked;
      switches.get(m.id)!.disabled = waits;
      $(`mod-${m.id}-t`).textContent = waits ? `Needs "${base!.name}".` : m.text;
    }
  }
  const label = () => {
    const on = readMods(), off = MODS.filter(m => !on[m.id]).length;
    $('mods-n').textContent = off ? `${off} off` : '';
  };
  open.addEventListener('click', () => {
    const on = readMods();
    for (const [id, s] of switches) s.checked = on[id];
    hud.value = readHud().id;
    err.textContent = '';
    depend();
    dlg.showModal();
  });
  $('mods-form').addEventListener('submit', ev => {
    ev.preventDefault();
    if (!saveMods(Object.fromEntries([...switches].map(([id, s]) => [id, s.checked])), hud.value)) {
      err.textContent = 'This browser keeps no settings for this page (a private window?).';
      return;
    }
    dlg.close();
    label();
  });
  label();
}

// ------------------------------------------------------------------------------------------- updates ----
// UPD1: "Updates" beside PLAY: the list of updates.ts. Its lamp: lit at a first visit and after a release with a new block, until the window opens
{
  const dlg = $<HTMLDialogElement>('dlg-upd'), open = $('upd'), list = $('upd-list'), { marks } = whatsNew(store.get(UPD_SEEN));
  const lamp = (lit: boolean) => { $('upd-lamp').hidden = !lit; if (lit) open.setAttribute('aria-label', 'Updates, there is something new'); else open.removeAttribute('aria-label'); };
  list.replaceChildren(...UPDATES.flatMap(({ n, items }) => items.map(t => {
    const hot = t.startsWith('* '), c = [hot ? 'hot' : '', n > marks ? 'fresh' : ''].filter(Boolean).join(' ');
    return el('li', { class: c || false }, hot ? el('b', {}, t.slice(2)) : t);
  })));
  open.addEventListener('click', () => {
    store.set(UPD_SEEN, String(UPDATES[0].n));
    lamp(false);
    dlg.showModal();
    list.scrollTop = 0;
  });
  // a click beside the window shuts it (its own edge is the dialog element, too)
  dlg.addEventListener('click', ev => {
    const r = dlg.getBoundingClientRect();
    if (ev.target === dlg && (ev.clientX < r.left || ev.clientX > r.right || ev.clientY < r.top || ev.clientY > r.bottom)) dlg.close();
  });
  const look = () => lamp(whatsNew(store.get(UPD_SEEN)).lit);
  addEventListener('storage', ev => { if (ev.key === UPD_SEEN) look(); });          // opened in another tab
  look();
}

// ------------------------------------------------------------------------------------------ controls ----
// CTRL1: the same window as in the game; the game page reads what it kept when it starts
{
  const host = { reader: new Reader(), driver: new Driver(readKept()), open: false, use(k: ReturnType<typeof readKept>) { host.driver.kept = k; } };
  $('controls').addEventListener('click', () => { host.driver.kept = readKept(); openControls(host); });
  // signed in: the account's come here, and what is changed here goes there
  const sync = new ControlsSync(readKept, k => { host.use(k); renewControls(); });
  controlsOf = () => { if (me?.user) void sync.start(); else sync.stop(); };
}

// ---------------------------------------------------------------------------------------------- bugs ----
// BUG1: "Report a bug" beside PLAY: the player's words, an optional contact and the facts the window lists, to web/cloud/reports.mjs
{
  const dlg = $<HTMLDialogElement>('dlg-bug'), text = $<HTMLTextAreaElement>('bug-text'), contact = $<HTMLInputElement>('bug-contact');
  const err = $('bug-err'), send = $<HTMLButtonElement>('bug-go');
  const save = $<HTMLInputElement>('bug-save'), SAVE_MAX = 640 << 10;             // as web/cloud/reports.mjs
  let facts: Record<string, string> = {}, packed: Uint8Array | null = null;
  /** the graphics card as WebGL names it ("ANGLE (NVIDIA, NVIDIA GeForce ...)"), else what WebGPU tells */
  async function graphics(): Promise<string> {
    try {
      const gl = document.createElement('canvas').getContext('webgl'), x = gl?.getExtension('WEBGL_debug_renderer_info');
      const name = gl && String(gl.getParameter(x ? x.UNMASKED_RENDERER_WEBGL : gl.RENDERER) ?? '');
      gl?.getExtension('WEBGL_lose_context')?.loseContext();
      if (name) return name;
    } catch { /* no WebGL */ }
    try {
      const g = (navigator as unknown as { gpu?: { requestAdapter(): Promise<{ info?: Record<string, string> } | null> } }).gpu, i = (await g?.requestAdapter())?.info;
      if (i) return [i.vendor, i.architecture, i.device, i.description].filter(Boolean).join(' ');
    } catch { /* no WebGPU */ }
    return 'unknown';
  }
  async function collect() {
    const n = navigator as Navigator & { deviceMemory?: number }, on = readMods(), off = MODS.filter(m => !on[m.id]).map(m => m.name);
    facts = {
      device: deviceLabel(),
      browser: n.userAgent,
      graphics: await graphics(),
      screen: `${screen.width} x ${screen.height}, scale ${Math.round(devicePixelRatio * 100) / 100}`,
      processor: `${n.hardwareConcurrency || '?'} threads${n.deviceMemory ? `, ${n.deviceMemory} GB or more memory` : ''}`,
      mods: (off.length ? `off: ${off.join(', ')}` : 'all on') + (readHud() === HUD_SIZES[0] ? '' : `, HUD size: ${readHud().name}`),
    };
    list();
  }
  function list() {
    const all = { ...facts, 'game version': 'added by the server', ...(me?.user ? { account: me.user } : {}), ...(save.checked ? { save: $('bug-save-note').textContent ?? '' } : {}) };
    $('bug-facts').replaceChildren(...Object.entries(all).flatMap(([k, v]) => [el('dt', {}, k), el('dd', {}, v)]));
  }
  /** the saves of this browser, packed when the window opens: the switch is there only when there is a profile to send. Never on by itself */
  async function pack() {
    packed = null;
    try {
      const files = await readLocal(SAVE_DIR), n = profilesIn(files), z = n ? await zip(files) : null;
      if (z && z.length <= SAVE_MAX) {
        packed = z;
        $('bug-save-note').textContent = `${plural(n, 'player')} from this browser, ${Math.ceil(z.length / 1024)} KB: names, careers, garages, settings`;
      }
    } catch { /* no saves to be read here */ }
    if (!packed) save.checked = false;
    $('bug-save-row').hidden = !packed;
    if (facts.device) list();
  }
  const base64 = (b: Uint8Array) => { let s = ''; for (let i = 0; i < b.length; i += 0x8000) s += String.fromCharCode(...b.subarray(i, i + 0x8000)); return btoa(s); };
  save.addEventListener('change', list);
  const view = (done: boolean) => { $('bug-form').hidden = done; $('bug-done').hidden = !done; };
  $('bug').addEventListener('click', () => {
    err.textContent = '';
    view(false);
    dlg.showModal();                       // what was typed before a Close is still there
    text.focus();
    void collect(); void pack();
  });
  $('bug-ok').addEventListener('click', () => dlg.close());
  $('bug-form').addEventListener('submit', async ev => {
    ev.preventDefault();
    err.textContent = '';
    if (text.value.trim().length < 5) { err.textContent = 'Please write what went wrong.'; text.focus(); return; }
    send.disabled = true;
    try {
      if (!facts.device) await collect();
      const wanted = save.checked && packed, r = await api.report(text.value, contact.value, facts, wanted ? base64(wanted) : undefined);
      $('bug-id').textContent = r.id;
      $('bug-saved').textContent = !wanted ? '' : r.save ? ' Your save is attached.' : ' Your save could not be kept this time.';
      text.value = ''; save.checked = false;
      view(true);
      $('bug-ok').focus();
    } catch (e) { err.textContent = errText(e); }
    finally { send.disabled = false; }
  });
}

// ------------------------------------------------------------------------------- sign in / create ----
const sign = $<HTMLDialogElement>('dlg-sign');
const form = $<HTMLFormElement>('sign-form');
const fUser = $<HTMLInputElement>('f-user'), fPass = $<HTMLInputElement>('f-pass'), fPass2 = $<HTMLInputElement>('f-pass2');
const fErr = $('f-err'), fGo = $<HTMLButtonElement>('f-go');
let mode: 'new' | 'old' = 'new';
let afterSign: () => void = go;
function setMode(m: 'new' | 'old') {
  mode = m;
  $('tab-new').setAttribute('aria-selected', String(m === 'new'));
  $('tab-old').setAttribute('aria-selected', String(m === 'old'));
  $('f-pass2-row').hidden = m === 'old';
  $('f-user-hint').hidden = m === 'old';
  $('f-warn').hidden = m === 'old';
  fPass.autocomplete = m === 'new' ? 'new-password' : 'current-password';
  fGo.textContent = m === 'new' ? 'Create account and play' : 'Sign in and play';
  fErr.textContent = '';
}
let fromPlay = false;
/** the chooser ("Play as guest" has the focus: no phone keyboard pops up) or the account form (Back when PLAY opened it) */
function view(v: 'choose' | 'form') {
  $('choose').hidden = v !== 'choose';
  $('account').hidden = v !== 'form';
  $('f-back').hidden = !fromPlay;
  sign.setAttribute('aria-label', v === 'choose' ? 'Play' : 'Cloud saves');
  (v === 'choose' ? $('f-guest') : fUser).focus();
}
/** guest: opened by PLAY, so the chooser comes first; else ("Sign in or create an account") straight to the form */
function openSign(m: 'new' | 'old', then: () => void = go, guest = false) {
  afterSign = then;
  fromPlay = guest;
  setMode(m);
  $<HTMLInputElement>('f-noask').checked = store.get(NOASK) === '1';
  if (!sign.open) sign.showModal();
  view(guest ? 'choose' : 'form');
}
$('c-new').addEventListener('click', () => { setMode('new'); view('form'); });
$('c-old').addEventListener('click', () => { setMode('old'); view('form'); });
$('f-back').addEventListener('click', () => view('choose'));
$('tab-new').addEventListener('click', () => setMode('new'));
$('tab-old').addEventListener('click', () => setMode('old'));
$('f-guest').addEventListener('click', () => {
  store.set(NOASK, $<HTMLInputElement>('f-noask').checked ? '1' : null);
  sign.close();
  go();
});
for (const d of document.querySelectorAll('dialog')) d.querySelector('[data-close]')?.addEventListener('click', () => (d as HTMLDialogElement).close());

form.addEventListener('submit', async ev => {
  ev.preventDefault();
  fErr.textContent = '';
  const user = fUser.value.trim(), pw = fPass.value;
  if (mode === 'new') {
    if (!/^[A-Za-z0-9][A-Za-z0-9_-]{2,14}$/.test(user)) { fErr.textContent = 'The login is 3 to 15 letters, digits, _ or -, starting with a letter or digit.'; fUser.focus(); return; }
    if (pw.length < 8) { fErr.textContent = 'The password needs at least 8 characters.'; fPass.focus(); return; }
    if (pw !== fPass2.value) { fErr.textContent = 'The two passwords are not the same.'; fPass2.focus(); return; }
  } else if (!user || !pw) { fErr.textContent = 'Type your login and password.'; return; }
  fGo.disabled = true;
  try {
    me = mode === 'new' ? await api.register(user, pw) : await api.login(user, pw);
    // Chrome and Edge: offer to save the password now (other browsers see the form's submit)
    const PC = (window as unknown as { PasswordCredential?: new (d: { id: string; password: string; name: string }) => Credential }).PasswordCredential;
    if (PC) void navigator.credentials.store(new PC({ id: me.user!, password: pw, name: me.user! })).catch(() => {});
    store.set(NOASK, null);
    sign.close();
    renderLine();
    if (mode === 'new') {
      $('done-name').textContent = me.user;
      const done = $<HTMLDialogElement>('dlg-done');
      $('done-file').onclick = () => saveFile(`nfs5-reforged-login-${me!.user}.txt`,
        `NFS5 Reforged cloud saves (${location.origin}/)\r\nLogin: ${me!.user}\r\nPassword: ${pw}\r\n\r\nThere is no password recovery. Keep this file private.\r\n`, 'text/plain');
      $('done-play').onclick = () => { done.close(); afterSign(); };
      done.showModal();
    } else afterSign();
    fPass.value = fPass2.value = '';
  } catch (e) {
    fErr.textContent = errText(e);
  } finally {
    fGo.disabled = false;
  }
});

// ------------------------------------------------------------------------------------------ account ----
const acct = $<HTMLDialogElement>('dlg-acct'), body = $('acct-body');
async function openAccount() {
  await refresh();
  await renderAccount();
  if (!acct.open) acct.showModal();
}
function section(title: string, ...kids: (Node | string | null)[]) { return el('div', {}, el('h3', {}, title), ...kids); }
function row(text: string | Node, ...actions: HTMLElement[]) { return el('div', { class: 'row' }, el('span', {}, text), el('span', { class: 'inline' }, ...actions)); }
const status = el('p', { class: 'ok', role: 'status' });
const failure = el('p', { class: 'err', role: 'alert' });
function say(ok: string, err = '') { status.textContent = ok; failure.textContent = err; }

/** the cloud's zip again as a SaveData folder's zip (the layout of every download here) */
async function asFolderZip(flat: Uint8Array) { return downloadZip(await filesOfZip(flat)); }

async function renderAccount() {
  say('');
  const user = me?.user ?? null;
  $('acct-h').textContent = user ? `Account ${user}` : 'Saves on this device';
  const parts: (Node | null)[] = [];
  if (user && me) {
    const s = me.save;
    parts.push(section('Cloud save',
      s ? row(`${plural(s.profiles, 'profile')}, saved ${ago(s.made ?? s.at, me.now)} on ${s.dev}`,
        button('Download', async () => { try { saveFile(`nfs5-saves-${user}-${day(s.at)}.zip`, await asFolderZip(await api.download()), 'application/zip'); } catch (e) { say('', errText(e)); } }))
        : el('p', { class: 'dim' }, 'Nothing yet: your saves are sent when you play.')));
    if (me.backups?.length) parts.push(section('Older cloud versions',
      el('p', { class: 'dim' }, 'Kept by the server when a version is replaced (from another device, or once a day).'),
      ...me.backups.map(b => row(`${ago(b.made ?? b.at, me!.now)}, ${b.dev}, ${plural(b.profiles, 'profile')}`,
        button('Download', async () => { try { saveFile(`nfs5-saves-${user}-${day(b.at)}.zip`, await asFolderZip(await api.download(b.id)), 'application/zip'); } catch (e) { say('', errText(e)); } })))));
  }
  const here = await readLocal(SAVE_DIR).catch(() => []);
  parts.push(section('Saves on this device',
    row(here.length ? `${plural(profilesIn(here), 'profile')}` : 'None yet',
      ...(here.length ? [button('Download', async () => saveFile(`nfs5-saves-this-device-${day(Date.now())}.zip`, await downloadZip(here), 'application/zip'))] : []),
      button('Restore from a file...', () => $<HTMLInputElement>('restore-file').click())),
    el('p', { class: 'dim' }, 'A downloaded zip (or a SaveData folder of the PC game, zipped). It replaces the saves here; what was here is kept below.' +
      (user ? ' The next game sends it to the cloud.' : ''))));
  const kept = await localBackups().catch(() => []);
  if (kept.length) parts.push(section('Replaced on this device',
    ...kept.map(b => row(`${ago(b.at)} (${(b.size / 1024).toFixed(0)} KB)`,
      button('Download', async () => { const z = await readLocalBackup(b.name); if (z) saveFile(`nfs5-saves-replaced-${day(b.at)}.zip`, await asFolderZip(z), 'application/zip'); })))));
  if (user) {
    const old = el('input', { type: 'password', autocomplete: 'current-password', maxlength: '128' });
    const neu = el('input', { type: 'password', autocomplete: 'new-password', maxlength: '128' });
    const del = el('input', { type: 'password', autocomplete: 'current-password', maxlength: '128' });
    parts.push(section('Password',
      el('label', {}, 'Current password', old), el('label', {}, 'New password (8 or more characters)', neu),
      el('div', { class: 'inline' }, button('Change password', async () => {
        try { await api.changePassword(old.value, neu.value); old.value = neu.value = ''; say('Password changed. Other devices sign in again.'); }
        catch (e) { say('', errText(e)); }
      })), el('p', { class: 'dim' }, 'Other devices are signed out when the password changes.')));
    parts.push(section('Sign out',
      el('div', { class: 'inline' }, button('Sign out on this device', async () => {
        try { me = await api.logout(); renderLine(); acct.close(); } catch (e) { say('', errText(e)); }
      })), el('p', { class: 'dim' }, 'The saves stay here and in the cloud.')));
    parts.push(section('Delete account',
      el('p', { class: 'dim' }, `Deletes ${user} and its cloud saves for good. The saves on this device stay.`),
      el('label', {}, 'Password', del),
      el('div', { class: 'inline' }, button('Delete account', async () => {
        try { me = await api.remove(del.value); renderLine(); acct.close(); } catch (e) { say('', errText(e)); }
      }, 'btn danger'))));
  } else if (me) {
    parts.push(el('p', {}, button('Sign in or create an account', async () => { acct.close(); openSign('new', () => { void openAccount(); }); }, 'link')));
  }
  body.replaceChildren(status, failure, ...parts.filter((x): x is Node => x !== null));
}

$<HTMLInputElement>('restore-file').addEventListener('change', async ev => {
  const input = ev.target as HTMLInputElement, f = input.files?.[0];
  input.value = '';
  if (!f) return;
  try {
    if (f.size > 64 << 20) throw new Error('This file is too big for saves');
    const files = await filesOfZip(new Uint8Array(await f.arrayBuffer()));
    if (!profilesIn(files)) throw new Error('No career profile (.sav) in this zip');
    const done = await withGameLock(async () => {
      const here = await readLocal(SAVE_DIR);
      await keepLocalBackup(here, 'restore');
      await restoreLocal(SAVE_DIR, files);
    });
    if (!done) throw new Error('The game is open in another tab: close it first');
    await renderAccount();
    say(`Restored ${plural(profilesIn(files), 'profile')}. Start the game to play them${me?.user ? ' (and to send them to the cloud)' : ''}.`);
  } catch (e) { say('', e instanceof Error ? e.message : String(e)); }
});
void refresh();

// NOW1: playing now / online / last online race (web/server.mjs /now.json), every 30 s while the page is shown
{
  const ago = (s: number) => s < 90 ? 'just now' : s < 5400 ? `${Math.round(s / 60)} min ago`
    : s < 172800 ? `${Math.round(s / 3600)} h ago` : `${Math.round(s / 86400)} days ago`;
  // NOW2 (user 2026-12-28): over "open rooms" and "online races in progress", with a mouse, a finger or the keyboard: which rooms, who is in them,
  // the track and the mode
  type Room = { racing: boolean; mode: string; n: number; bots: number; priv?: boolean; players?: string[]; track?: string | null; night?: boolean; back?: boolean };
  const MODES: Record<string, string> = { quick: 'Race', 'quick+bots': 'Race with bots', career: 'Career', pursuit: 'Hot Pursuit', '24h': '10 min race (day-night cycle)' };
  const lists = ['now-open', 'now-race'].map(id => {
    const w = $(id).parentElement!, box = el('div', { class: 'rooms', role: 'tooltip', id: `${id}-list` });
    let rooms: Room[] = [];
    const open = (on: boolean) => {
      box.classList.toggle('on', on && rooms.length > 0);
      box.style.setProperty('--dx', '0px');
      if (!box.classList.contains('on')) return;
      const r = box.getBoundingClientRect(), dx = r.left < 12 ? 12 - r.left : r.right > document.documentElement.clientWidth - 12 ? document.documentElement.clientWidth - 12 - r.right : 0;
      box.style.setProperty('--dx', `${Math.round(dx)}px`);
    };
    const isOpen = () => box.classList.contains('on');
    w.append(box);
    w.addEventListener('pointerenter', e => { if (e.pointerType === 'mouse') { open(true); void show(); } });
    w.addEventListener('pointerleave', e => { if (e.pointerType === 'mouse' && document.activeElement !== w) open(false); });
    w.addEventListener('pointerup', e => { if (e.pointerType !== 'mouse') { open(!isOpen()); void show(); } });
    w.addEventListener('focus', () => { if (w.matches(':focus-visible')) { open(true); void show(); } });
    w.addEventListener('blur', () => open(false));
    addEventListener('keydown', e => { if (e.key === 'Escape') open(false); });
    addEventListener('pointerdown', e => { if (!w.contains(e.target as Node)) open(false); });
    const line = (r: Room) => {
      const mode = MODES[r.mode] ?? 'Race', where = r.track ? `${r.track}${r.night ? ' (night)' : ''}${r.back ? ', reversed' : ''}` : '';
      const who = r.priv ? plural(r.n, 'player') : (r.players ?? []).join(', ');
      return el('div', { class: 'room' }, el('strong', {}, where || (r.priv ? 'Private room' : mode)), ...(where ? [' ', el('em', {}, mode)] : []),
        el('p', {}, who + (r.bots ? ` + ${plural(r.bots, 'bot')}` : '')));
    };
    return (all: Room[]) => {
      const was = isOpen();
      rooms = all.filter(r => r.racing === (id === 'now-race'));
      w.classList.toggle('has', rooms.length > 0);
      if (rooms.length) { w.tabIndex = 0; w.setAttribute('aria-describedby', box.id); } else { w.removeAttribute('tabindex'); w.removeAttribute('aria-describedby'); }
      box.replaceChildren(...rooms.map(line));
      open(was || rooms.length > 0 && w.matches(':hover') && matchMedia('(hover: hover)').matches);
    };
  });
  const show = async () => {
    if (document.hidden) return;
    try {
      const r = await fetch('/now.json', { cache: 'no-store' });
      if (!r.ok) return;
      const v = await r.json() as { playing: number; online: number | null; ready?: number | null; open?: number | null; racing?: number | null; rooms?: Room[]; lastRace: number | null };
      $('now-play').textContent = String(v.playing);
      $('now-play').parentElement!.classList.toggle('live', v.playing > 0);
      $('now-on').textContent = v.online === null ? '-' : String(v.online);
      $('now-on').parentElement!.classList.toggle('live', (v.online ?? 0) > 0);
      for (const [id, n] of [['now-ready', v.ready], ['now-open', v.open], ['now-race', v.racing]] as const) {
        const w = $(id).parentElement!;
        w.hidden = n === null || n === undefined;
        $(id).textContent = String(n ?? 0); w.classList.toggle('live', (n ?? 0) > 0);
      }
      $('now-open-s').hidden = v.open === 1; $('now-race-s').hidden = v.racing === 1;        // 1 open room, 1 online race
      for (const f of lists) f(v.rooms ?? []);
      $('now-on').parentElement!.hidden = typeof v.ready === 'number';           // an older online server: how many are signed in, in place of the two
      $('now-last-w').hidden = v.lastRace === null;
      if (v.lastRace !== null) $('now-last').textContent = ago(v.lastRace);
      $('now-last-w').classList.toggle('live', v.lastRace !== null && v.lastRace < 600);
      $('now').hidden = false;
    } catch { /* the block stays hidden */ }
  };
  void show(); setInterval(show, 30e3);
  document.addEventListener('visibilitychange', () => { void show(); });
}
