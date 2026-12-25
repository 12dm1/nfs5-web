// A new version came out while this page is open (the server's answer to /here names another build): a bar with "Reload" over the menus,
// never over a race. "Later" puts it away for ten minutes. Online the server lets a page with an older race format in no more
// (web/online/netgather.mjs FORMAT); everything else goes on as it is until the page is reloaded.
const LATER = 10 * 60e3;
let racing = () => false, bar: HTMLElement | null = null, until = 0;
/** main.ts: whether a race runs now */
export function raceState(f: () => boolean) { racing = f; }
export function newVersion(): void {
  if (bar) return;
  bar = document.createElement('div');
  bar.id = 'update'; bar.setAttribute('role', 'alert'); bar.hidden = true;
  const text = document.createElement('span'); text.textContent = 'A new version of the game is out. Reload the page to get it and to play online.';
  const button = (name: string, on: () => void) => {
    const b = document.createElement('button'); b.textContent = name;
    for (const ev of ['pointerdown', 'mousedown', 'touchstart']) b.addEventListener(ev, e => e.stopPropagation());      // not the game's click
    b.addEventListener('click', on); return b;
  };
  bar.append(text, button('Reload', () => location.reload()), button('Later', () => { until = Date.now() + LATER; show(); document.getElementById('game')?.focus(); }));
  document.body.append(bar);
  const show = () => { bar!.hidden = racing() || Date.now() < until; };
  show(); setInterval(show, 1000);
}
