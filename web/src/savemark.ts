// SAVE1 (user 2026-12-29): a small see-through floppy disk at the upper left when the player's profile has been written (the write itself
// takes some 0.07 s, so it says "Saved", not "Saving"), and a red one that stays longer when the browser did not take it. Under the menu's
// title, which has the corner itself; the other corner is the online overlay's. It takes no clicks. On a touch screen the disk alone.
// Not for the game's own profile of defaults (XXDefXX), which it writes at every start.
import { touchScreen } from './touch';

const SHOWN_MS = 1100, FAILED_MS = 10000;
const CSS = `
#savemark { position: fixed; z-index: 8; display: flex; align-items: center; gap: .4em; color: #fff; font: 600 var(--f, 15px)/1 system-ui, sans-serif; white-space: nowrap; pointer-events: none;
  filter: drop-shadow(0 0 2px #000c) drop-shadow(0 1px 3px #0008); opacity: 0; transition: opacity .5s; }
#savemark.on { opacity: .6; transition-duration: .15s; }
#savemark.bad { color: #ff4a38; }
#savemark.bad.on { opacity: 1; }
#savemark svg { width: 1.9em; height: 1.9em; fill: none; stroke: currentColor; stroke-width: 2; stroke-linejoin: round; }
#savemark.small:not(.bad) span { display: none; }
`;
const DISK = '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M3.5 3.5h13.5l3.5 3.5v13.5h-17z M8 3.5v5.5h7.5v-5.5 M7 20.5v-7h10v7"/></svg><span></span>';

/** called for every file the game has written into its save folder (path relative to it), or could not write */
export function saveMark(canvas: HTMLCanvasElement): (path: string, kept: boolean) => void {
  let box: HTMLElement | null = null, timer: ReturnType<typeof setTimeout> | undefined, badUntil = 0;
  const lay = () => {
    if (!box) return;
    const r = canvas.getBoundingClientRect();
    box.style.setProperty('--f', Math.max(9.6, Math.min(17.6, r.width * .0116)) + 'px');
    box.style.left = `max(${r.left + r.width * .013}px, env(safe-area-inset-left))`;
    box.style.top = `${r.top + r.height * .078}px`;
  };
  return (path, kept) => {
    if (!/^savedata\/[^/]+\.sav$/i.test(path) || /xxdefxx\.sav$/i.test(path)) return;
    if (kept && performance.now() < badUntil && box?.dataset.path === path) badUntil = 0;      // the same file, written after all
    if (kept && performance.now() < badUntil) return;
    if (!box) {
      const style = document.createElement('style'); style.textContent = CSS; document.head.appendChild(style);
      box = document.createElement('div'); box.id = 'savemark'; box.setAttribute('role', 'status'); box.innerHTML = DISK;
      document.body.appendChild(box); addEventListener('resize', lay);
      void box.offsetWidth;                                                                   // laid out once unseen, or it does not fade in
    }
    box.dataset.path = path;
    if (!kept) badUntil = performance.now() + FAILED_MS;
    box.classList.toggle('bad', !kept); box.classList.toggle('small', touchScreen.on);
    box.lastElementChild!.textContent = kept ? 'Saved' : 'Not saved';
    lay(); box.classList.add('on');
    clearTimeout(timer); timer = setTimeout(() => box!.classList.remove('on'), kept ? SHOWN_MS : FAILED_MS);
  };
}
