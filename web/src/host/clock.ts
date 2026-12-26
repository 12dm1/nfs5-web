// A 1 ms clock for the game threads' short sleeps in Firefox on Windows. Atomics.wait ends there on the OS timer's tick, 15.6 ms for a
// wait of 1 ms, while the browser's timers keep their time (Firefox 162, 2026-12-27): the menu came after 80 s, in Chrome after 11 s.
// It runs for the whole game: the coarse tick comes and goes with what else the browser does (a wait measured at the start took 4 ms,
// the same game's later ones 15). game-worker.ts sleepMs waits on the tick.
import { CTL_TICK, CTL_TICK_WAITERS } from './proto';
onmessage = (e: MessageEvent<SharedArrayBuffer>) => {
  const ctl = new Int32Array(e.data);
  // each timer is set from a message, not from a timer: a browser makes nested timers 4 ms long at least
  const ch = new MessageChannel();
  const tick = () => {
    if (Atomics.add(ctl, CTL_TICK, 1) === -1) Atomics.store(ctl, CTL_TICK, 1);      // 0 means no clock
    if (Atomics.load(ctl, CTL_TICK_WAITERS) > 0) Atomics.notify(ctl, CTL_TICK);
    ch.port2.postMessage(0);
  };
  ch.port1.onmessage = () => { setTimeout(tick, 1); };
  ch.port2.postMessage(0);
};
