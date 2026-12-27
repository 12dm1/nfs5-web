// The browser's storage for the game's files (OPFS). It is there; or it is refused (Firefox: a private window, "Never
// remember history" or blocked cookies: SecurityError at the first call); or it says nothing (seen on the site
// 2026-12-27: Firefox, the page loaded again while the game ran); or it fails some other way. Without it the game plays
// from memory: cfg.saves 'memory' (io-worker.ts "playing without saving").
export type NoStorage = 'refused' | 'broken' | 'late';
export type Saves = { root: FileSystemDirectoryHandle; dir: FileSystemDirectoryHandle } | { why: NoStorage; error: string };

const AGAIN_MS = 15_000, LATE_MS = 40_000;       // asked a second time, given up. Long: whoever plays without saving loses his progress
const text = (e: unknown) => e instanceof Error ? `${e.name}: ${e.message}` : String(e);

/** the save folder, made if it is not there; never throws, answers within LATE_MS */
export function openSaves(saveDir: string, note: (s: string) => void = () => {}): Promise<Saves> {
  const open = async () => { const root = await navigator.storage.getDirectory(); return { root, dir: await root.getDirectoryHandle(saveDir, { create: true }) }; };
  return new Promise(res => {
    let tries = 0, done = false;
    const end = (s: Saves) => { if (done) return; done = true; clearTimeout(again); clearTimeout(late); res(s); };
    const attempt = () => {
      tries++;
      // whichever attempt answers first; a SecurityError is final, anything else gets one more try
      open().then(end, e => { if (done) return;
        if ((e as Error)?.name === 'SecurityError') end({ why: 'refused', error: text(e) });
        else if (tries > 1) end({ why: 'broken', error: text(e) });
        else { note(`[save] the browser's storage: ${text(e)}, once more`); clearTimeout(again); again = setTimeout(attempt, 1000); } });
    };
    let again = setTimeout(() => { note(`[save] the browser's storage has not answered for ${AGAIN_MS / 1000} s, asked again`); attempt(); }, AGAIN_MS);
    const late = setTimeout(() => end({ why: 'late', error: `no answer in ${LATE_MS / 1000} s` }), LATE_MS);
    attempt();
  });
}
