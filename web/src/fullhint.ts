// FULL1 (user 2026-12-28): on a computer a small line says at every start how to get full screen: with the browser's own key, which the
// game leaves alone (input.ts key()). No button: from the page's own full screen Esc leaves, and Esc is the game's pause. Phones have a button (touchbar.ts).
import { touchScreen } from './touch';

const CSS = `
#fullhint { position: fixed; left: 50%; bottom: 28px; transform: translateX(-50%); z-index: 12; pointer-events: none; white-space: nowrap; border-radius: 4px; padding: 8px 14px;
  background: rgba(20, 20, 22, .92); color: #e8e6e3; font: 14px system-ui, sans-serif; opacity: 0; transition: opacity .4s; }
#fullhint.on { opacity: 1; }
#fullhint kbd { display: inline-block; margin: 0 2px; padding: 1px 7px; border: 1px solid #6b6967; border-radius: 4px; background: #2a2a2d; font: 700 13px system-ui, sans-serif; }
`;

export function fullScreenHint(ms = 9000) {
  const mode = matchMedia('(display-mode: fullscreen)');
  const full = () => mode.matches || !!document.fullscreenElement || (innerWidth >= screen.width && innerHeight >= screen.height);
  if (touchScreen.on || full()) return;
  const style = document.createElement('style'); style.textContent = CSS; document.head.appendChild(style);
  const box = document.createElement('div'); box.id = 'fullhint'; box.setAttribute('role', 'status');
  document.body.appendChild(box);
  const keys = /Mac/.test(navigator.platform) ? ['Control', 'Command', 'F'] : ['F11'];
  box.append('Press ', ...keys.flatMap((k, i) => { const b = document.createElement('kbd'); b.textContent = k; return i ? [' + ', b] : [b]; }), ' for full screen');
  const away = () => { if (!box.isConnected) return; box.classList.remove('on'); removeEventListener('resize', look); setTimeout(() => { box.remove(); style.remove(); }, 500); };
  const look = () => { if (full()) away(); };
  addEventListener('resize', look);
  requestAnimationFrame(() => requestAnimationFrame(() => box.classList.add('on')));
  setTimeout(away, ms);
}
