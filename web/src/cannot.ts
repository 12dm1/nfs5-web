// HINT1 (docs/tasks/HINT1-start-hints.md): the game cannot start, or its graphics card stopped: what the player can do about it, in words.
// The browser is looked at before anything is loaded; whatever fails later is matched by its text. The error reports carry the hint's id.
import { isMobile } from './quality';

/** the kind of system and browser, no versions of the system */
export function osName(): string {
  const u = navigator.userAgent, b = /(Firefox|FxiOS|CriOS|Edg|OPR|Chrome|Version)\/(\d+)/.exec(u.replace(/Chrome(?=.*(Edg|OPR)\/)/, ''));
  const name: Record<string, string> = { Version: 'Safari', FxiOS: 'Firefox', CriOS: 'Chrome' };
  return `${/Android/.test(u) ? 'Android' : /Windows/.test(u) ? 'Windows' : /iPhone|iPad/.test(u) || (/Macintosh/.test(u) && isMobile()) ? 'iOS' : /Mac/.test(u) ? 'macOS' : /CrOS/.test(u) ? 'ChromeOS' : 'Linux'}, ${b ? (name[b[1]] ?? b[1]) + ' ' + b[2] : '?'}`;
}

export type HintId = 'old' | 'strict' | 'window' | 'nogpu' | 'adapter' | 'gpu' | 'memory' | 'net' | 'files' | 'lost' | 'other';
export class CannotPlay extends Error { constructor(readonly hint: HintId, msg: string) { super(msg); this.name = 'Error'; } }

// the module's newest needs in one function: try_table with a caught exnref (Chrome 137, Firefox 131, Safari 18.4), a SIMD constant, a tail call
const NEEDS = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 0x60, 0, 0, 3, 2, 1, 0, 10, 36, 1, 34, 1, 1, 0x69,
  0x02, 0x40, 0x1f, 0x40, 1, 2, 0, 0x0b, 0x0b, 0xfd, 0x0c, ...new Array(16).fill(0), 0x1a, 0x12, 0, 0x0b]);

/** a browser new enough for the module: when it refuses it all the same, a security setting took its compiler away (seen in Edge 159 with
 * "enhanced security": the code runs in an interpreter that has no exnref) */
function newEnough(): boolean {
  const u = navigator.userAgent, v = (re: RegExp) => +(re.exec(u)?.[1] ?? 0);
  return v(/Chrome\/(\d+)/) >= 137 || v(/Firefox\/(\d+)/) >= 131 || (!/Chrome\//.test(u) && v(/Version\/(\d+)/) >= 26);
}

/** throws CannotPlay when this browser cannot run the game: before 6 MB of it are loaded */
export async function checkBrowser(): Promise<void> {
  if (typeof WebAssembly !== 'object' || !WebAssembly.validate(NEEDS))
    throw newEnough() ? new CannotPlay('strict', 'the browser refuses the WebAssembly of the game') : new CannotPlay('old', 'this browser does not know the WebAssembly of the game');
  if (!crossOriginIsolated) throw new CannotPlay('window', 'the page is not cross-origin isolated (COOP/COEP headers)');
  if (!navigator.gpu) throw new CannotPlay('nogpu', 'this browser has no WebGPU');
  if (!await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' })) throw new CannotPlay('adapter', 'no WebGPU adapter');
}

const KINDS: [RegExp, HintId][] = [
  [/Wasm interpreter/i, 'strict'],
  [/could not allocate memory|out of memory/i, 'memory'],
  [/Network ?error|Failed to fetch|Load failed|extends past end|Response body|HTTP status code|did not load/i, 'net'],
  [/invalid opcode|not enabled|SIMD unsupported|doesn't parse|CompileError/i, 'old'],
  [/no WebGPU adapter/i, 'adapter'], [/has no WebGPU/i, 'nogpu'], [/not cross-origin isolated/i, 'window'],
  [/did not open in/i, 'files'],
  [/requestDevice|GPUAdapter|GPUDevice|dxil/i, 'gpu'],
];
export function hintOf(e: unknown, text: string): HintId {
  return e instanceof CannotPlay ? e.hint : KINDS.find(([re]) => re.test(text))?.[1] ?? 'other';
}

const GOOD = 'Chrome or Edge 137, Firefox 141, Safari 26, or newer';
/** the title and what to do; the first line is the most likely help */
function words(id: HintId, adapter: string): [string, string[]] {
  const u = navigator.userAgent, [os, browser] = osName().split(', '), kind = browser.split(' ')[0], windows7 = /Windows NT 6\./.test(u);
  const settings = kind === 'Edg' ? 'edge://settings/system' : kind === 'OPR' ? 'opera://settings/system' : 'chrome://settings/system';
  const update = windows7 ? ['Browsers for Windows 7 and 8 no longer get updates and are too old for the game. It needs Windows 10 or newer.']
    : os === 'iOS' ? ['The game needs iOS 26 or iPadOS 26: Settings > General > Software Update. Every browser on an iPhone or iPad depends on it.']
    : os === 'macOS' && kind === 'Safari' ? ['Update macOS to get Safari 26 or newer, or open the page in Chrome.']
    : [`Update the browser and open the page again. The game needs ${GOOD}.`,
      ...(os === 'macOS' ? ['If the browser finds no update, this macOS is too old for it: update to macOS 12 or newer.'] : [])];
  switch (id) {
    case 'old': return ['Your browser is too old for this game', update];
    case 'strict': return kind === 'Edg' ? ['Edge’s enhanced security stops this game', ['With enhanced security on, Edge runs the game in a slow mode that cannot play it.',
      'Click “Added security” beside the address, then “Enhance security for this site”, turn it off and reload the page.', 'Or open the page in Chrome or Firefox.']]
      : kind === 'Safari' ? ['Lockdown Mode stops this game', ['Safari takes away what the game needs while Lockdown Mode is on.', 'It can be turned off for this site alone in the page’s settings in Safari.']]
      : ['A security setting stops this game', ['The browser runs pages without its compiler (JIT, “V8 optimizer”), the game cannot run so.', 'Allow it for this site in the browser’s settings, or open the page in another browser.']];
    case 'window': return ['The game cannot run in this window', [`Open the page in a tab of its own in an up-to-date browser (${GOOD}), not inside another app, a messenger or another site.`]];
    case 'nogpu': return ['Your browser cannot draw this game', os === 'Linux' && kind === 'Firefox' ? ['Firefox on Linux has no WebGPU yet. Try the page in Chrome.']
      : os === 'Android' && kind === 'Firefox' ? ['Firefox on Android has no WebGPU yet. Open the page in Chrome.']
      : os === 'macOS' && kind === 'Firefox' ? ['Firefox has no WebGPU on a Mac with an Intel processor.', 'Open the page in an up-to-date Chrome (it needs macOS 12 or newer), or in Safari on macOS 26 or newer.'] : update];
    case 'adapter': return ['The browser gives the game no graphics card',
      os === 'Android' ? ['The game needs Android 12 or newer and a graphics chip that Chrome supports. On some phones it does not work yet.', 'Update Chrome and try again, or play on a computer.']
      : os === 'Linux' ? ['On Linux, browsers give WebGPU only to some graphics cards so far.', 'Update the browser and the graphics driver, or play on another system.']
      : os === 'iOS' ? update
      : [kind === 'Firefox' ? 'In Settings > General > Performance, turn on hardware acceleration and restart the browser.'
          : `Open ${settings}, turn on “Use graphics acceleration when available” and restart the browser.`,
        ...(os === 'Windows' ? ['Update Windows and the driver of your graphics card.', 'If nothing helps, the card is too old: the game needs one with DirectX 12.'] : ['Update the system and the browser.'])]];
    case 'gpu': return ['The graphics card did not start', ['Close the browser completely and open the page again.', 'If it happens again, update the browser and the driver of your graphics card.']];
    case 'memory': return ['Not enough memory for the game', ['Close other tabs and programs and reload the page. The game needs about 1 GB.']];
    case 'net': return ['The download broke off', ['Check the internet connection and reload the page.']];
    case 'files': return ['The game’s files did not open', ['Close the other tabs of the game and reload the page.', 'If it happens again, restart the browser.']];
    case 'lost': return ['The graphics card stopped answering', ['Reload the page to go on. What the game has already saved is kept.',
      ...(os === 'Windows' ? [`If it happens again, update the driver of your ${/^intel/i.test(adapter) ? 'Intel graphics' : 'graphics card'}.`] : [])]];
    default: return ['The game did not start', ['Reload the page.', 'If it happens again, tell us with “Report a bug” on the start page.']];
  }
}

let shown = false;
/** the window over the page, once: the first trouble is the cause of the others */
export function showHint(id: HintId, detail: string, adapter = ''): void {
  if (shown) return; shown = true;
  const [title, lines] = words(id, adapter);
  const el = (tag: string, text = '', cls = '') => { const e = document.createElement(tag); e.textContent = text; if (cls) e.className = cls; return e; };
  const box = el('div'), inner = el('div'); box.id = 'cannot'; box.setAttribute('role', 'alertdialog'); box.setAttribute('aria-labelledby', 'cannot-title');
  const h = el('h1', title); h.id = 'cannot-title';
  const steps = lines.map(l => el('p', l)), foot = el('div', '', 'buttons');
  const reload = el('button', 'Reload') as HTMLButtonElement, back = el('a', 'Start page') as HTMLAnchorElement;
  reload.onclick = () => location.reload(); back.href = '/';
  foot.append(reload, back);
  inner.append(h, ...steps, foot, el('p', `${detail.split('\n')[0].slice(0, 160)} (${osName()})`, 'detail'));
  box.append(inner);
  for (const ev of ['pointerdown', 'mousedown', 'mouseup', 'mousemove', 'touchstart', 'touchmove', 'keydown', 'keyup', 'wheel']) box.addEventListener(ev, e => e.stopPropagation());      // not the game's
  try { document.exitPointerLock?.(); } catch { /* none */ }
  document.getElementById('status')!.textContent = '';
  document.body.append(box); reload.focus();
}
