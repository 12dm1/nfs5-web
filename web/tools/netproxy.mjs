// netproxy.mjs: a TCP proxy between one game page and the server's /lan, with a bad network inside (both directions).
//   const p = await makeProxy(targetPort); p.port -> the page's ?lan=ws://127.0.0.1:<port>/lan
//   p.set({ up:{ms,jitter,loss,kbps}, down:{...} })   ms = one way delay; loss = % of ~1400 byte segments that are lost: everything
//        behind them waits until the resend arrives (a TCP stream): rto ms later (default max(200, 2*rtt) for a thin stream)
//   p.freeze(s)    nothing passes in either direction for s seconds, the connection stays (radio gone, phone in a tunnel); then all of
//                  it arrives in one burst, as TCP does
//   p.cut()        the connection is reset (both sides see it), new ones are let through
//   p.dead(s)      as when the player's address changes or the laptop sleeps: neither side is told, nothing passes for ever on the
//                  old connection; new connections are refused for s seconds
//   p.refuse(s)    new connections are refused for s seconds
//   p.stats        { up:{bytes,chunks}, down:{bytes,chunks,queued,maxQueued,maxLag} }
import net from 'node:net';
const none = () => ({ ms: 0, jitter: 0, loss: 0, kbps: 0, rto: 0 });
export async function makeProxy(targetPort, host = '127.0.0.1') {
  const conns = new Set();
  let refuseUntil = 0;
  const p = { prof: { up: none(), down: none() }, stats: { up: { bytes: 0, chunks: 0 }, down: { bytes: 0, chunks: 0, queued: 0, maxQueued: 0, maxLag: 0 } }, log: [] };
  const srv = net.createServer(a => {
    if (Date.now() < refuseUntil) { a.resetAndDestroy(); return; }
    const b = net.connect(targetPort, host);
    a.setNoDelay(true); b.setNoDelay(true);
    const c = { a, b, frozenUntil: 0, dead: false };
    conns.add(c);
    const pipe = (from, to, dir, first) => {
      const q = []; let ready = 0, timer = null, bytes = 0;
      const pump = () => {
        timer = null;
        const now = performance.now();
        while (q.length) {
          if (c.dead) { q.length = 0; return; }
          const at = Math.max(q[0].at, c.frozenUntil);
          if (at > now + 0.5) { timer = setTimeout(pump, at - now); return; }
          const d = q.shift(); bytes -= d.b.length;
          if (dir === 'down') { p.stats.down.queued = bytes; p.stats.down.maxLag = Math.max(p.stats.down.maxLag, now - d.t); }
          if (!to.destroyed) to.write(d.b);
          if (from.isPaused() && bytes < 65536) from.resume();
        }
      };
      from.on('data', d => {
        if (c.dead) return;
        if (first) { first = false;                         // the server checks the page's Origin against the Host
          const s = d.toString('latin1'); d = Buffer.from(s.replace(/^Host: .*$/mi, () => 'Host: ' + (/^Origin: https?:\/\/(.*?)\r?$/mi.exec(s)?.[1] ?? `127.0.0.1:${targetPort}`)), 'latin1'); }
        const f = p.prof[dir], now = performance.now();
        p.stats[dir].bytes += d.length; p.stats[dir].chunks++;
        let t = now + f.ms + Math.random() * f.jitter;
        if (f.kbps) t = Math.max(t, ready) + d.length * 8 / f.kbps;
        for (let k = 0; k < d.length; k += 1400) if (Math.random() * 100 < f.loss) t += f.rto || Math.max(200, 2 * (p.prof.up.ms + p.prof.down.ms));
        ready = Math.max(ready, t);
        q.push({ b: d, at: ready, t: now }); bytes += d.length;
        if (dir === 'down') { p.stats.down.queued = bytes; p.stats.down.maxQueued = Math.max(p.stats.down.maxQueued, bytes); }
        if (bytes > 262144) from.pause();                    // a receive window
        if (!timer) timer = setTimeout(pump, Math.max(0, Math.max(q[0].at, c.frozenUntil) - now));
      });
      const end = () => { if (c.dead) return; setTimeout(() => { if (!c.dead) to.destroy(); }, Math.max(0, Math.max(ready, c.frozenUntil) - performance.now())); };
      from.on('close', end); from.on('error', () => {});
    };
    pipe(a, b, 'up', true); pipe(b, a, 'down', false);
    a.on('close', () => { if (!c.dead) conns.delete(c); });
  });
  await new Promise(r => srv.listen(0, '127.0.0.1', r));
  p.port = srv.address().port;
  p.set = o => { for (const d of ['up', 'down']) if (o[d]) p.prof[d] = { ...none(), ...o[d] }; };
  p.net = (ms, jitter = 0, loss = 0, kbps = 0) => p.set({ up: { ms, jitter, loss, kbps }, down: { ms, jitter, loss, kbps } });
  p.freeze = s => { for (const c of conns) c.frozenUntil = performance.now() + s * 1000; };
  p.cut = () => { for (const c of conns) { c.a.resetAndDestroy(); c.b.resetAndDestroy(); } };
  p.dead = s => { for (const c of conns) c.dead = true; refuseUntil = Date.now() + s * 1000; };
  // the browser does learn that its network changed: page side reset, the server side silent
  p.half = s => { for (const c of conns) { c.dead = true; c.a.resetAndDestroy(); } refuseUntil = Date.now() + s * 1000; };
  p.refuse = s => { refuseUntil = Date.now() + s * 1000; };
  p.open = () => conns.size;
  p.close = () => { for (const c of conns) { c.a.destroy(); c.b.destroy(); } srv.close(); };
  return p;
}
