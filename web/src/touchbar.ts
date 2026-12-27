// The buttons at the top of the screen of phones and tablets: the on-screen keyboard (softkb.ts) and full screen on every screen of
// the game, the loading too, and in the menus how many players are ready and games open (online.ts: its panel opens from there). A mouse
// user never sees them (touch.ts touchScreen). A tap on them never reaches the game, and the page's focus stays where it is.
// Full screen: the browser's API where a page has it (Android, iPad), with the screen turned to landscape where that can be
// locked. An iPhone may have none: there the game goes on the Home Screen, from where it opens without the browser's bars
// (index.html's apple-mobile-web-app tags); the button says so, and it is gone when the game was opened from there.
import { touchScreen } from './touch';
import type { SoftKeyboard } from './softkb';

const CSS = `
#touchbar { position: fixed; z-index: 15; top: max(3px, env(safe-area-inset-top)); left: 50%; transform: translateX(-50%); display: none; gap: 6px;
  user-select: none; -webkit-user-select: none; -webkit-touch-callout: none; touch-action: none; -webkit-tap-highlight-color: transparent; }
#touchbar.on { display: flex; }
#touchbar div { width: 46px; height: clamp(26px, 8.4vh, 34px); box-sizing: border-box; display: flex; align-items: center; justify-content: center; border-radius: 5px;
  background: rgba(16, 17, 20, .8); border: 1px solid rgba(255, 255, 255, .4); color: #fff; opacity: .6; }
#touchbar div.lit { background: #c8102e; border-color: #fff; }
#touchbar #bar-online { width: auto; padding: 0 10px 0 8px; gap: 5px; font: 700 16px system-ui, sans-serif; }
#touchbar #bar-online.gold { opacity: 1; background: linear-gradient(#ffc93a, #eda30b); border-color: #1a0201; color: #17140a; }
#touchbar svg { width: 24px; height: 24px; fill: none; stroke: currentColor; stroke-width: 2; stroke-linecap: round; pointer-events: none; }
body.touchbar #toast, body.touchbar #notice { top: calc(44px + env(safe-area-inset-top)) !important; }
`;
const KEYBOARD = '<rect x="2" y="5" width="20" height="14" rx="2"/><path d="M6 9.5h.01M10 9.5h.01M14 9.5h.01M18 9.5h.01M6 13h.01M10 13h.01M14 13h.01M18 13h.01M8 16h8"/>';
export const PERSON = '<circle cx="12" cy="8" r="4"/><path d="M4 20c1-4.5 4-6 8-6s7 1.5 8 6"/>';
const FULL = '<path d="M3 9V4h6M15 4h6v5M21 15v5h-6M9 20H3v-5"/>', SMALL = '<path d="M9 4v5H3M21 9h-6V4M15 20v-5h6M3 15h6v5"/>';

/** act() for a finger's tap or a mouse's click on b. A finger: touchend, as a click comes only for a finger alone on the screen (another
 * one may hold the gas), and full screen is not allowed from pointerdown */
export function onTap(b: HTMLElement, act: () => void) {
  b.addEventListener('touchstart', e => { e.preventDefault(); b.classList.add('down'); }, { passive: false });
  b.addEventListener('touchcancel', () => b.classList.remove('down'));
  b.addEventListener('touchend', e => {
    e.preventDefault(); b.classList.remove('down');
    const t = e.changedTouches[0], r = b.getBoundingClientRect();
    if (t.clientX > r.left - 12 && t.clientX < r.right + 12 && t.clientY > r.top - 12 && t.clientY < r.bottom + 12) act();
  });
  b.addEventListener('click', act);
}

/** the buttons, from the page's start on; give(keyboard) when the game takes keys */
export function attachTouchBar(canvas: HTMLElement, tell: (s: string) => void) {
  const style = document.createElement('style'); style.textContent = CSS; document.head.appendChild(style);
  const bar = document.createElement('div'); bar.id = 'touchbar';
  let keyboard: SoftKeyboard | null = null;
  const button = (id: string, name: string, icon: string, act: () => void) => {
    const b = document.createElement('div');
    b.id = id; b.setAttribute('role', 'button'); b.setAttribute('aria-label', name); b.innerHTML = `<svg viewBox="0 0 24 24">${icon}</svg>`;
    onTap(b, act);
    b.addEventListener('mousedown', e => e.preventDefault());
    b.addEventListener('contextmenu', e => e.preventDefault());
    bar.appendChild(b);
    return b;
  };
  const kb = button('bar-keyboard', 'Keyboard', KEYBOARD, () => keyboard?.toggle());
  kb.style.display = 'none';

  const page = document.documentElement;
  const can = !!page.requestFullscreen && document.fullscreenEnabled !== false;
  const installed = () => (navigator as unknown as { standalone?: boolean }).standalone === true || matchMedia('(display-mode: standalone), (display-mode: fullscreen)').matches;
  const full = button('bar-full', 'Full screen', FULL, () => {
    if (!can) { tell('For full screen: Share, then Add to Home Screen, and open the game from its icon.'); return; }
    if (document.fullscreenElement) { void document.exitFullscreen().catch(() => { }); return; }
    page.requestFullscreen({ navigationUI: 'hide' }).then(() => {
      const o = screen.orientation as unknown as { lock?: (k: string) => Promise<void> } | undefined;
      return o?.lock?.('landscape').catch(() => { });
    }, () => tell('The browser refused full screen.'));
  });
  if (!can && installed()) full.style.display = 'none';
  document.addEventListener('fullscreenchange', () => {
    const on = !!document.fullscreenElement;
    full.classList.toggle('lit', on);
    full.setAttribute('aria-label', on ? 'Leave full screen' : 'Full screen');
    full.innerHTML = `<svg viewBox="0 0 24 24">${on ? SMALL : FULL}</svg>`;
    if (canvas.isConnected) canvas.focus({ preventScroll: true });
  });
  const people = button('bar-online', 'Online players', PERSON, () => online.act()), count = document.createElement('span');
  people.append(count); people.style.display = 'none';
  /** the button of the online overlay: there or not, the number on it, yellow while "Join when possible" is on */
  const online = {
    act: () => { },
    show(on: boolean, n: string, gold: boolean) { people.style.display = on ? '' : 'none'; count.textContent = n; people.classList.toggle('gold', gold); },
  };
  document.body.appendChild(bar);

  // an open keyboard keeps its button, whatever moved
  const show = () => { const on = touchScreen.on || !!keyboard?.open; bar.classList.toggle('on', on); document.body.classList.toggle('touchbar', on); };
  touchScreen.changed.push(show);
  show();
  return {
    online,
    give(k: SoftKeyboard) { keyboard = k; kb.style.display = ''; },
    changed() { kb.classList.toggle('lit', !!keyboard?.open); show(); },
  };
}
