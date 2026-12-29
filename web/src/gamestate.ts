// ERR6 (docs/findings/ERR6-damaged-game-memory.md): what a crash report says about the game itself: the race it was in (the module's own line,
// runtime/pu_cars.c), which race of this visit it was, and how full the game's memory pools are. The memory is still there after a crash.
const POOLS = 0x6B4F20;        // 16 addresses of the game's memory pools (00531CA0); a pool: +0 its name, +8 .. +0Ch its extent, +20h the first free block
const FREE_END = 0x4253;       // a free block: +4 its size, +10h the next one; the list ends in a block with this mark
let race = '', races = 0;

/** the module's line about a race that begins to load: "[race] kind 1 mode 0 cars 4 own 993 no 157 with 996 gt3 964" */
export function raceLine(l: string): void { race = l.replace(/^\s*\[race\] /, '').trim().slice(0, 190); races++; }

/** free memory of each pool in MB, with its largest piece; "broken" where the list of free blocks leads nowhere */
export function poolsText(memory: WebAssembly.Memory): string {
  const v = new DataView(memory.buffer), out: string[] = [], seen = new Set<number>(), end = 0x28000000;
  const ok = (a: number) => a >= 0x10000 && a < end - 64 && (a & 3) === 0, mb = (n: number) => (n / 1048576).toFixed(1);
  for (let i = 0; i < 16; i++) {
    const p = v.getUint32(POOLS + 4 * i, true);
    if (!ok(p) || seen.has(p)) continue;
    seen.add(p);
    let c = v.getUint32(p + 0x20, true), n = 0, free = 0, most = 0;
    while (ok(c) && n < 20000 && v.getUint16(c, true) !== FREE_END) { const z = v.getUint32(c + 4, true); free += z; most = Math.max(most, z); n++; c = v.getUint32(c + 0x10, true); }
    out.push(`${i}: ${mb(free)} of ${mb(v.getUint32(p + 0xC, true) - v.getUint32(p + 8, true))} free, largest ${mb(most)}${!ok(c) || n === 20000 ? ' broken' : ''}`);
  }
  return out.join('; ');
}

export function gameState(memory: WebAssembly.Memory | null): string {
  let pools = ''; try { if (memory) pools = poolsText(memory); } catch { /* the report goes without it */ }
  return [race && `race ${races} of the visit, ${race}`, pools && `MB ${pools}`].filter(Boolean).join(' / ').slice(0, 400);
}
