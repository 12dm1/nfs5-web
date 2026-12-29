// ERR2 (2026-12-28): what a browser hides behind "Script error.". Players on iPhones sent ten such reports without a file, a line or a text: a
// browser says no more about an exception of a script that is not of the page's own origin (an extension, the app the page is open in).
// A try/catch around the callback does see it. So in Safari and everything else on WebKit the callbacks given to addEventListener, the timers
// and requestAnimationFrame are wrapped: the exception is noted with its stack and thrown on as before. Other browsers are left as they are.
// Sent with it: whose scripts are in the page (how many, no names), the last thing the player did (its kind, no key or text), the
// app the browser is, and 5 s later whether the game still draws.
import { raceLine } from './gamestate';

const last = { what: '', at: 0 };
let caught: { where: string; text: string; at: number } | null = null;

/** an address inside an extension has an id of its own: it is of no use to us and could tell players apart */
const plain = (s: string) => s.replace(/[0-9a-f]{8}-[0-9a-f-]{20,}/gi, 'id').replace(/:\/\/[a-p]{32}\b/g, '://id').replace(/[?#][^\s:)]*/g, '');
const webkit = () => /AppleWebKit\//.test(navigator.userAgent) && !/Chrome\/|Android/.test(navigator.userAgent);

/** before the page attaches its own listeners */
export function startTrace(textOf: (e: unknown) => string): void {
  for (const ev of ['pointerdown', 'pointerup', 'touchstart', 'touchend', 'keydown', 'focus', 'blur', 'resize', 'pagehide', 'pageshow', 'orientationchange', 'gesturestart'])
    window.addEventListener(ev, () => { last.what = ev; last.at = performance.now(); }, { capture: true, passive: true });
  document.addEventListener('visibilitychange', () => { last.what = document.hidden ? 'hidden' : 'shown'; last.at = performance.now(); }, true);
  if (!webkit()) return;
  type Fn = (this: unknown, ...a: unknown[]) => unknown;
  const wrapped = new WeakMap<Fn, Fn>();
  // one wrapper per function: removeEventListener finds it, and the same listener added twice stays one
  const wrap = (fn: unknown, where: string): unknown => {
    if (typeof fn !== 'function') return fn;                                  // an object with handleEvent, a timer's string, null
    let w = wrapped.get(fn as Fn);
    if (!w) {
      w = function (this: unknown, ...a: unknown[]) {
        try { return (fn as Fn).apply(this, a); }
        catch (e) { caught = { where, text: textOf(e), at: performance.now() }; throw e; }
      };
      wrapped.set(fn as Fn, w);
    }
    return w;
  };
  const P = EventTarget.prototype, add = P.addEventListener, remove = P.removeEventListener;
  P.addEventListener = function (this: EventTarget, type: string, fn: unknown, o?: unknown) { return add.call(this, type, wrap(fn, type) as EventListener, o as AddEventListenerOptions); } as typeof add;
  P.removeEventListener = function (this: EventTarget, type: string, fn: unknown, o?: unknown) { return remove.call(this, type, (typeof fn === 'function' && wrapped.get(fn as Fn) || fn) as EventListener, o as EventListenerOptions); } as typeof remove;
  const g = globalThis as unknown as Record<string, (...a: unknown[]) => unknown>;
  for (const name of ['setTimeout', 'setInterval', 'requestAnimationFrame']) {
    const was = g[name].bind(globalThis);
    g[name] = (fn, ...a) => was(wrap(fn, name), ...a);
  }
}

/** ERR2: a crash of the game itself (a player's "error 134", 2026-12-28, of which nothing had reached us): the exception and the functions it went
 *  through, innermost first: the game's own by their address (sub_004d3d00), ours by name */
export function crashText(tid: number, msg: string, stack: string): string {
  const at: string[] = [];
  for (const l of stack.split('\n')) {
    // Chrome "at nfs5.wasm.NAME (url:wasm-function[12]:0x34)", Firefox "NAME@url:wasm-function[12]:0x34", Safari "<?>.wasm-function[NAME]@[wasm code]"
    if (!/wasm/.test(l)) continue;
    const name = /wasm-function\[([A-Za-z_][\w.]*)\]/.exec(l)?.[1] ?? /nfs5\.wasm\.([A-Za-z_][\w.]*)/.exec(l)?.[1] ?? /^\s*([A-Za-z_][\w.]*)@/.exec(l)?.[1], n = /wasm-function\[(\d+)\](?::(0x[0-9a-f]+))?/i.exec(l);
    if (name || n) at.push(name ? name.replace(/^sub_0*/, 's') : `f${n![1]}`);
  }
  return `thread ${tid}: ${msg}${at.length ? ' < ' + at.slice(0, 24).join(' < ') : ''}`;
}
/** the last things the game said about itself. Lines about saves and files are left out: they have the player's name in them */
const said: string[] = [];
let same = 1, box: string[] | null = null;
function say(s: string): void {
  if (said.length && said[said.length - 1].replace(/ x\d+$/, '') === s) { said[said.length - 1] = `${s} x${++same}`; return; }      // the same box a hundred times is one line
  same = 1; said.push(s); if (said.length > 5) said.shift();
}
/** a message box of the game (runtime/win32.c prints it, the player never sees it), its lines as one. Of one about a save only the function's name is kept */
function boxText(lines: string[]): string {
  const text = lines.filter(l => !/^\s*title: /.test(l)).map(l => l.replace(/^\s*text : /, '').trim()).filter(Boolean).join(' ');
  return 'box: ' + (/\.(sav|hud|lst|gho)\b|savedata/i.test(text) ? text.split(/ - |[\\/"':]/)[0] : text).slice(0, 150);
}
let onGuard: (line: string) => void = () => {};
/** ERR6: the module kept the game from a crash ("[guard] ..."): the page reports it all the same */
export const guardTo = (f: (line: string) => void): void => { onGuard = f; };
export function gameSaid(s: string): void {
  for (const l of s.split('\n')) {
    if (/^\*\*\* GUEST MESSAGEBOX/.test(l)) { box = []; continue; }
    if (box) {
      if (/^\*\*\*/.test(l) || box.length > 7) { say(boxText(box)); box = null; } else box.push(l);
      continue;
    }
    if (/^\s*\[race\] kind /.test(l)) raceLine(l);
    else if (/^\s*\[guard\] /.test(l)) onGuard(l.replace(/^\s*\[guard\] /, ''));
    else if (/^\*\*\*|^\s*\[(overlay|career|lastcar|daytime|watchdog|com|snd|mem)\] \w|\[guest\] (using track|Loading track|Sim De-init|FINAL)/.test(l) && !/sav(e|ing)|[\\/]\w+[\\/]/i.test(l)) say(l.trim().slice(0, 70));
  }
}
export const lastSaid = (): string => said.join(' | ').slice(-300);

/** the app around the page: every browser of an iPhone is WebKit, and an app's own window adds scripts of its own */
function app(): string {
  const u = navigator.userAgent, m = /(CriOS|FxiOS|EdgiOS|OPiOS|OPT|GSA|DuckDuckGo|Ddg|Brave|YaBrowser|FBAN|FBAV|Instagram|TikTok|musical_ly|Snapchat|Line|Discord|Telegram|Reddit)\b/.exec(u);
  return m ? m[1] : /Version\/.*Safari\//.test(u) ? 'Safari' : 'an app';
}
/** scripts and frames that the page did not bring */
function foreign(): string {
  const n: Record<string, number> = {};
  for (const s of document.querySelectorAll<HTMLScriptElement | HTMLIFrameElement>('script, iframe')) {
    const kind = s instanceof HTMLIFrameElement ? 'frame' : !s.src ? s.type && !/javascript|module/.test(s.type) ? '' : 'inline' : /^[\w-]*extension:/.test(s.src) ? 'extension' : new URL(s.src, location.href).origin === location.origin ? '' : 'other site';
    if (kind) n[kind] = (n[kind] ?? 0) + 1;
  }
  return Object.entries(n).map(([k, v]) => `${k} ${v}`).join(', ') || 'none';
}

/** an error event in words. (Thrown on by the wrapper, which is the page's own code, even an exception of a foreign script comes with its text in
 * Chrome; where a browser hides it all the same, the caught text is put in) */
export function errorParts(e: ErrorEvent, textOf: (e: unknown) => string): { msg: string; more: string } {
  const now = performance.now(), c = caught && now - caught.at < 50 ? caught : null, file = e.filename ? ` at ${plain(e.filename).replace(/.*\//, '')}:${e.lineno}` : '';
  caught = null;
  const hidden = !e.error && !file, ago = last.what ? `${last.what} ${Math.round(now - last.at)} ms before` : 'nothing yet';
  const text = e.error instanceof Error ? textOf(e.error) : c && hidden ? c.text : '';
  return { msg: plain(text ? hidden ? `${e.message} ${text}` : text : e.message + file),
    more: `${webkit() ? `${c ? `in ${c.where}` : 'not in a callback of the page'}; ${app()}; ` : ''}foreign scripts: ${foreign()}; player: ${ago}${document.hidden ? '; page hidden' : ''}` };
}
