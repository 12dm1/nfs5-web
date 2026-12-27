// TOD2 (user 2026-12-26), the night tool: a panel over the game that sets the look of the night live (the brightness of the track, the
// surroundings and the cars, the sky, the clouds, the weather) and marks the places where the light is wrong. Only from a server
// started with --tune <folder> (web/server.mjs /night-look, /night-mark); the public site has none of it (a file of its own, dist/nighttool.js, that deploy/push-web.sh leaves out).
//
// The game's side is runtime/pu_nlook.c: one block in its memory with the values' table (JSON) and the values, read every frame; its
// address is in the renderer's ring. A track's values are kept on the server as <folder>/<track>.nlk, the format the game reads from
// GameData/Track, and come back at every start of a race on that track.
//
// F9 or the tab at the right edge opens the panel, F10 stops the picture for a mark. The keys stay the game's, except in the note.

type Def = { key: string; group: string; label: string; min: number; max: number; step: number; def: number };
type Spot = { x: number; y: number };
type Values = Record<string, number>;

const MAGIC = 0x324b4c4e;
const CLOUDS = 'cloudset';           // a line of the .nlk that is no slider: the Autobahn's clouds, read when a race loads
const OWN = 'track’s own';

const CSS = `
#nt-tab{position:fixed;right:0;top:38%;z-index:9998;writing-mode:vertical-rl;background:rgba(14,16,20,.8);color:#cfe3ff;border:1px solid #4a5568;border-right:0;
 border-radius:8px 0 0 8px;padding:12px 6px;font:12px system-ui,sans-serif;cursor:pointer;letter-spacing:.04em}
#nt{position:fixed;top:8px;right:8px;z-index:9999;width:318px;max-height:calc(100vh - 16px);overflow:auto;background:rgba(14,16,20,.9);color:#e8e8e8;
 font:12px/1.35 system-ui,sans-serif;border:1px solid #4a5568;border-radius:10px;padding:10px 12px;user-select:none}
#nt[hidden],#nt-tab[hidden],#nt-still[hidden]{display:none}
#nt h3{margin:0;font-size:13px;font-weight:600;flex:1}
#nt .top{display:flex;align-items:center;gap:8px;margin-bottom:6px}
#nt .x{background:none;border:0;color:#9aa4b2;font-size:16px;cursor:pointer;padding:0 4px;flex:0}
#nt h4{margin:10px 0 3px;font-size:11px;color:#8fbcff;text-transform:uppercase;letter-spacing:.06em}
#nt .r{display:grid;grid-template-columns:112px 1fr 58px;gap:6px;align-items:center;margin:2px 0}
#nt .r.on span:first-child{color:#ffd479}
#nt input[type=range]{width:100%;min-width:0}
#nt .v{text-align:right;font-variant-numeric:tabular-nums;color:#ffd479;cursor:pointer}
#nt .b{display:flex;gap:6px;margin-top:8px;flex-wrap:wrap}
#nt button,#nt-still button{background:#2a3140;color:#eee;border:1px solid #55607a;border-radius:6px;padding:5px 9px;cursor:pointer;font:12px system-ui,sans-serif}
#nt .b button{flex:1 1 45%}
#nt button.main,#nt-still button.main{background:#2f5fae;border-color:#4d83db}
#nt .hint{color:#9aa4b2;margin-top:6px}
#nt .warn{color:#ffcf6b;margin:4px 0}
#nt label.c{display:flex;gap:6px;align-items:center;margin:4px 0;cursor:pointer}
#nt-still{position:fixed;inset:0;z-index:10000;background:#000;display:flex;align-items:center;justify-content:center;font:13px/1.4 system-ui,sans-serif;color:#eee}
#nt-still .pic{position:relative;line-height:0}
#nt-still canvas{cursor:crosshair}
#nt-still .dot{position:absolute;width:26px;height:26px;margin:-13px 0 0 -13px;border:2px solid #ff5a5a;border-radius:50%;background:rgba(255,90,90,.18);color:#fff;font:600 12px/22px system-ui;
 text-align:center;pointer-events:none;box-shadow:0 0 0 1px #000}
#nt-still .bar{position:absolute;left:50%;bottom:16px;transform:translateX(-50%);width:min(680px,calc(100vw - 24px));background:rgba(14,16,20,.94);border:1px solid #4a5568;border-radius:10px;padding:10px 12px;line-height:1.4}
#nt-still .row{display:flex;gap:6px;flex-wrap:wrap;margin-top:8px;align-items:center}
#nt-still .row button.sel{background:#7a2f2f;border-color:#c25a5a}
#nt-still input{flex:1 1 200px;min-width:0;background:#10141c;color:#fff;border:1px solid #55607a;border-radius:6px;padding:6px 8px;font:13px system-ui}
`;

export interface NightToolHost {
  canvas: HTMLCanvasElement;
  memory: WebAssembly.Memory;
  /** the renderer's ring (its address): word 40 is the block's */
  ring: number;
  shot: () => Promise<{ px: ArrayBuffer; w: number; h: number }>;
  toast: (s: string) => void;
}

const el = <K extends keyof HTMLElementTagNameMap>(tag: K, cls = '', text = '') => {
  const e = document.createElement(tag); if (cls) e.className = cls; if (text) e.textContent = text; return e;
};
const fmt = (v: number) => (Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2)).replace(/\.?0+$/, '') || '0';

export async function startNightTool(host: NightToolHost) {
  const sab = host.memory.buffer as unknown as SharedArrayBuffer;
  const at = new Uint32Array(sab, host.ring, 41)[40];
  if (!at) return;
  const u32 = new Uint32Array(sab, at, 16), f32 = new Float32Array(sab, at, 76), bytes = new Uint8Array(sab, at, 560);
  if (u32[0] !== MAGIC) return;
  const text = (a: Uint8Array) => { const c = a.slice(); const n = c.indexOf(0); return new TextDecoder().decode(n < 0 ? c : c.subarray(0, n)); };
  const defs = JSON.parse(text(new Uint8Array(sab, u32[2], u32[3]))) as Def[];
  const V = 16, CAR = 48, CAM = 52, LIST = 0x130;
  const track = () => text(bytes.subarray(0x20, 0x40)).replace(/[^\w-]/g, '');
  const isOwn = (d: Def, v: number) => d.def < 0 && v < 0;

  // the server's saved values: { <track>: values }; "night" = every track without a value of its own
  let saved: Record<string, Values> = {};
  let marks = 0;
  try { const j = await (await fetch('/night-look', { cache: 'no-store' })).json() as { looks: Record<string, Values>; marks: number }; saved = j.looks; marks = j.marks; } catch { /* none yet */ }

  const listClouds = () => {                 // for the next race's load: the tracks with the Autobahn's clouds
    const all = Object.keys(saved).filter(t => t !== 'night' && (saved[t][CLOUDS] ?? 0) > 0.5).join(',').slice(0, 255);
    bytes.fill(0, LIST, LIST + 256); bytes.set(new TextEncoder().encode(all), LIST);
  };
  listClouds();

  let cur = '', race = -1, compare = false;
  const value = (d: Def) => saved[cur]?.[d.key] ?? saved.night?.[d.key] ?? d.def;
  const push = () => { defs.forEach((d, i) => { f32[V + i] = compare ? d.def : value(d); }); u32[4]++; };

  let timer: ReturnType<typeof setTimeout> | undefined;
  const send = (name: string) => fetch('/night-look', { method: 'POST', body: JSON.stringify({ track: name, values: saved[name] ?? {} }) })
    .then(r => { if (!r.ok) throw new Error(); state.textContent = `Saved for ${name}.`; }, () => { throw new Error(); })
    .catch(() => { state.textContent = 'Not saved: no answer from the server.'; });
  const save = () => { const name = cur; state.textContent = 'Saving…'; clearTimeout(timer); timer = setTimeout(() => void send(name), 400); };

  // ---- the panel
  const st = el('style'); st.textContent = CSS; document.head.appendChild(st);
  const tab = el('div', '', 'Night tool (F9)'); tab.id = 'nt-tab';
  const box = el('div'); box.id = 'nt'; box.hidden = true;
  const top = el('div', 'top'), title = el('h3', '', 'Night tool'), close = el('button', 'x', '✕');
  top.append(title, close); box.appendChild(top);
  const warn = el('div', 'warn'); box.appendChild(warn);
  const bMark = el('button', 'main', 'Mark a bad spot (F10)');
  const bar0 = el('div', 'b'); bar0.append(bMark); box.appendChild(bar0);
  const rows = new Map<string, () => void>();
  let group = '';
  for (const d of defs) {
    if (d.group !== group) { group = d.group; box.appendChild(el('h4', '', group)); }
    const r = el('div', 'r'), name = el('span', '', d.label), inp = el('input'), out = el('span', 'v');
    inp.type = 'range'; inp.min = String(d.min); inp.max = String(d.max); inp.step = String(d.step); inp.tabIndex = -1;
    out.title = 'Click: back to the default';
    const show = () => { const v = value(d); inp.value = String(v); out.textContent = isOwn(d, v) ? OWN : fmt(v); r.classList.toggle('on', v !== d.def); };
    const set = (v: number | null) => {
      if (!cur) return;
      const mine = saved[cur] ??= {};
      if (v === null || (v === d.def && saved.night?.[d.key] === undefined)) delete mine[d.key]; else mine[d.key] = v;
      show(); push(); save();
    };
    inp.addEventListener('input', () => { const v = Number(inp.value); set(d.def < 0 && v < 0 ? d.def : v); });
    inp.addEventListener('pointerup', () => inp.blur());
    inp.addEventListener('keydown', e => e.preventDefault());        // the arrows stay the game's
    out.addEventListener('click', () => set(null));
    r.append(name, inp, out); box.appendChild(r); rows.set(d.key, show);
    if (d.key === 'wind') {                                           // the clouds' picture itself: with the next race
      const l = el('label', 'c'), c = el('input'); c.type = 'checkbox'; c.tabIndex = -1;
      c.addEventListener('change', () => { if (!cur) return; const mine = saved[cur] ??= {}; if (c.checked) mine[CLOUDS] = 1; else delete mine[CLOUDS]; listClouds(); save(); c.blur(); host.toast('The clouds change when the next race loads.'); });
      l.append(c, document.createTextNode('clouds like on the Autobahn (from the next race)')); box.appendChild(l);
      rows.set(CLOUDS, () => { c.checked = (saved[cur]?.[CLOUDS] ?? 0) > 0.5; });
    }
  }
  const bar = el('div', 'b');
  const bCmp = el('button', '', 'Hold: before'), bReset = el('button', '', 'Reset this track'), bAll = el('button', '', 'Use for all tracks');
  bar.append(bCmp, bReset, bAll); box.appendChild(bar);
  const state = el('div', 'hint'); box.appendChild(state);
  const count = el('div', 'hint'); box.appendChild(count);
  document.body.append(tab, box);
  const showAll = () => { for (const f of rows.values()) f(); count.textContent = `Marks sent: ${marks}. F9 hides the panel, a click on a value resets it.`; };

  const cmp = (on: boolean) => { if (compare === on) return; compare = on; push(); };
  bCmp.addEventListener('pointerdown', () => cmp(true));
  for (const ev of ['pointerup', 'pointerleave', 'pointercancel']) bCmp.addEventListener(ev, () => cmp(false));
  bReset.addEventListener('click', () => { bReset.blur(); if (!cur) return; delete saved[cur]; listClouds(); push(); showAll(); save(); });
  bAll.addEventListener('click', () => {
    bAll.blur(); if (!cur) return;
    const v: Values = {}; for (const d of defs) { const x = value(d); if (x !== d.def) v[d.key] = x; }
    saved.night = v; push(); showAll(); void send('night');
  });

  const open = (on: boolean) => { box.hidden = !on; tab.hidden = on; if (on) showAll(); };
  tab.addEventListener('click', () => open(true)); close.addEventListener('click', () => open(false));
  // the game must not see the panel's clicks as its own
  for (const n of [tab, box]) for (const ev of ['mousedown', 'pointerdown', 'mouseup', 'click', 'touchstart', 'touchend', 'wheel']) n.addEventListener(ev, e => e.stopPropagation());

  // a race: its track's values go in as soon as it is loaded
  setInterval(() => {
    const t = track();
    if (u32[7] !== race || t !== cur) { race = u32[7]; if (t !== cur) { cur = t; } push(); showAll(); }
    title.textContent = cur ? `Night tool: ${cur}` : 'Night tool';
    const night = u32[6] === 1;
    warn.textContent = !cur ? 'Start a race at night.' : night ? '' : 'It is day here: the values show only at night (Time of day: Night).';
    warn.hidden = !warn.textContent;
  }, 250);

  // ---- marks: the picture stands still, the bad places are clicked
  let still: HTMLDivElement | null = null, busy = false;
  const KINDS = ['too dark', 'too bright', 'wrong colour', 'sky or backdrop', 'other'];
  const mark = async () => {
    if (still || busy) return;
    busy = true;
    const where = { track: cur, race: u32[7], frame: u32[5], night: u32[6], seconds: f32[51], car: [...f32.slice(CAR, CAR + 3)], cam: [...f32.slice(CAM, CAM + 24)],
      values: Object.fromEntries(defs.map((d, i) => [d.key, f32[V + i]])) };
    let s: { px: ArrayBuffer; w: number; h: number };
    try { s = await host.shot(); } catch { busy = false; host.toast('No picture from the game.'); return; }
    busy = false;
    const cv = el('canvas'), shown = host.canvas.getBoundingClientRect(); cv.width = s.w; cv.height = s.h;
    cv.style.width = shown.width + 'px'; cv.style.height = shown.height + 'px';      // the picture's own shape is not the shown one
    const px = new Uint8ClampedArray(s.px); for (let i = 3; i < px.length; i += 4) px[i] = 255;
    const cx = cv.getContext('2d')!; cx.putImageData(new ImageData(px, s.w, s.h), 0, 0);
    still = el('div'); still.id = 'nt-still';
    const pic = el('div', 'pic'), b = el('div', 'bar'), help = el('div', '', 'Click every bad place in the picture, say what is wrong, save.');
    pic.appendChild(cv); b.appendChild(help);
    const spots: Spot[] = []; const dots: HTMLElement[] = [];
    cv.addEventListener('click', e => {
      const r = cv.getBoundingClientRect(); const p = { x: (e.clientX - r.left) / r.width, y: (e.clientY - r.top) / r.height };
      if (spots.length >= 20) return;
      spots.push(p); const d = el('div', 'dot', String(spots.length)); d.style.left = p.x * 100 + '%'; d.style.top = p.y * 100 + '%'; pic.appendChild(d); dots.push(d);
    });
    let kind = '';
    const kr = el('div', 'row');
    for (const k of KINDS) { const c = el('button', '', k); c.addEventListener('click', () => { kind = kind === k ? '' : k; for (const o of kr.children) o.classList.toggle('sel', o.textContent === kind); c.blur(); }); kr.appendChild(c); }
    const row = el('div', 'row'), note = el('input'); note.placeholder = 'A note (any language)'; note.maxLength = 500;
    const undo = el('button', '', 'Undo a point'), cancel = el('button', '', 'Cancel'), ok = el('button', 'main', 'Save the mark');
    row.append(note, undo, cancel, ok); b.append(kr, row); still.append(pic, b); document.body.appendChild(still);
    const end = () => { still?.remove(); still = null; };
    undo.addEventListener('click', () => { spots.pop(); dots.pop()?.remove(); undo.blur(); });
    cancel.addEventListener('click', end);
    const done = async () => {
      if (!spots.length) { help.textContent = 'Click at least one place in the picture first.'; return; }
      ok.disabled = true;
      try {
        const blob = await new Promise<Blob>((res, rej) => cv.toBlob(x => x ? res(x) : rej(new Error()), 'image/jpeg', 0.92));
        const head = new TextEncoder().encode(JSON.stringify({ ...where, w: s.w, h: s.h, spots, kind, note: note.value }));
        const len = new Uint32Array([head.length]);
        const r = await fetch('/night-mark', { method: 'POST', body: new Blob([len, head, blob]) });
        if (!r.ok) throw new Error();
        marks = (await r.json() as { marks: number }).marks; showAll(); end(); host.toast(`Mark ${marks} saved.`);
      } catch { ok.disabled = false; help.textContent = 'Not saved: no answer from the server. Try again.'; }
    };
    ok.addEventListener('click', () => void done());
    for (const ev of ['mousedown', 'pointerdown', 'mouseup', 'click', 'touchstart', 'touchend', 'wheel']) still.addEventListener(ev, e => e.stopPropagation());
    // the note's keys are not the game's
    for (const ev of ['keydown', 'keyup', 'keypress'] as const) still.addEventListener(ev, e => {
      e.stopPropagation();
      if (ev === 'keydown' && e.key === 'Escape') { e.preventDefault(); end(); }
      if (ev === 'keydown' && e.key === 'Enter' && e.target === note) void done();
    });
    note.focus();
  };
  bMark.addEventListener('click', () => { bMark.blur(); void mark(); });
  addEventListener('keydown', e => {
    if (e.key === 'F9' || e.key === 'F10') { e.preventDefault(); e.stopImmediatePropagation(); if (e.repeat || still) return; if (e.key === 'F9') open(box.hidden); else void mark(); }
  }, true);
  addEventListener('keyup', e => { if (e.key === 'F9' || e.key === 'F10') e.stopImmediatePropagation(); }, true);
}
