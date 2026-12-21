"""AI racing line lab for the web game (Le Mans first): races side by side, sped up, each on its own line variant.

    python tools/line_lab.py install <name> <file.lsp>        # -> out/mod/GameData/Track/racer/work/linevar/<name>.lsp
    python tools/line_lab.py run <outdir> --vars a,b [--reps 3] [--par 8] [--car "turbo 3.6"] [--opp 3] [--laps 2]
                                         [--track "le mans"] [--scale 8] [--seconds 140]
    python tools/line_lab.py stats <outdir> [--seg 50]
    python tools/line_lab.py combine <out.lsp> --stats <outdir>[,<outdir>...] --base <variant> [--min-gain 0.15] [--ramp 12]

`run`: one headless race per (variant, rep) (web/tools/race_look.mjs on port 8300+k, a fresh browser each), the player AI-driven
with `--opp` opponents in the same car, env TIMESCALE (the game's clock, runtime/pu_ext.c), LSPVAR=<variant> (runtime/fileio.c:
the track's <track>0.lsp read from racer/work/linevar/<variant>.lsp) and PATHREC=2 (every racer's path, runtime/pu_paint.c).
Each race's log: <outdir>/<variant>_<rep>/game.log. `stats`: per variant, the cars' completed laps (lap 0 from the grid is
left out), lap times, per-segment times (slices / --seg), teleports (respawns) and stalls; then per segment which variant
is faster (median over its cars and runs).
"""
import argparse
import json
import os
import shutil
import statistics as st
import subprocess
import sys
import time
import urllib.parse

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
LINEVAR = os.path.join(ROOT, 'out', 'mod', 'GameData', 'Track', 'racer', 'work', 'linevar')
TICKS = 64.0
SEED = 'player.lst,5\u00ee\u00ef\u00f0\u00ef\u00f0\u00ee.sav,\u00ee\u00ef\u00f0\u00ef\u00f0\u00ee1.hud,\u00ee\u00ef\u00f0\u00ef\u00f0\u00ee2.hud'


def install(name, src):
    os.makedirs(LINEVAR, exist_ok=True)
    dst = os.path.join(LINEVAR, name + '.lsp')
    if os.path.exists(dst):
        os.remove(dst)              # never write through a hardlink
    shutil.copyfile(src, dst)
    print('installed', dst)


def race_cmd(port, out, var, a):
    env = ['NETTEST=quickrace', 'NETTEST_AI=1', 'NETTEST_OPP=%d' % a.opp,
           'NETTEST_PICK=' + urllib.parse.quote('zMergedList.Car=%s;OpponentCar.Car=same car;Track1.Track=%s' % (a.car, a.track)),
           'NETTEST_LAPS=%d' % a.laps, 'TIMESCALE=%g' % a.scale, 'PATHREC=2', 'LSPVAR=' + var]
    url = '/?log=1&nocloud=1&save=%s&seed=%s&env=%s' % (a.save, urllib.parse.quote(SEED, safe=''), ','.join(env))
    return ['node', os.path.join(ROOT, 'web', 'tools', 'race_look.mjs'), '--port', str(port), '--url', url,
            '--seconds', str(a.seconds), '--log', os.path.join(out, 'game.log')]


def run(a):
    jobs = [(v, r) for r in range(a.reps) for v in a.vars.split(',')]
    os.makedirs(a.outdir, exist_ok=True)
    json.dump(vars(a), open(os.path.join(a.outdir, 'lab.json'), 'w'), indent=1)
    live, k, t0 = [], 0, time.time()
    while jobs or live:
        while jobs and len(live) < a.par:
            v, r = jobs.pop(0)
            out = os.path.join(a.outdir, '%s_%d' % (v, r))
            os.makedirs(out, exist_ok=True)
            port = a.port0 + (k % 200)
            k += 1
            p = subprocess.Popen(race_cmd(port, out, v, a), cwd=ROOT, stdout=open(os.path.join(out, 'run.out'), 'w'),
                                 stderr=subprocess.STDOUT)
            live.append((p, v, r))
            time.sleep(6)           # launches apart (loading peaks: 3 of 12 starved at 3 s)
        for x in live[:]:
            if x[0].poll() is not None:
                live.remove(x)
                print('[%4.0f s] done %s_%d (exit %s)' % (time.time() - t0, x[1], x[2], x[0].returncode), flush=True)
        time.sleep(1)


def read_runs(d):
    """-> [{car: [(tick, slice, x, z, kmh)]}] per race of one log (a finished race restarts: "# race" splits them)."""
    races, cars = [], None
    for line in open(os.path.join(d, 'game.log'), encoding='latin1', errors='replace'):
        if '[pathrec] # race' in line:
            cars = {}
            races.append(cars)
            continue
        i = line.find('[pathrec] S,')
        if i < 0 or cars is None:
            continue
        p = line[i + 12:].split(',')
        try:
            t, c, s = int(p[0]), int(p[1]), int(p[2])
            x, z, v = float(p[3]), float(p[5]), float(p[6])
        except (ValueError, IndexError):
            continue
        cars.setdefault(c, []).append((t, s, x, z, v))
    return races


def laps_of(rows, n):
    """Completed laps after the first wrap: [(t_start, t_end, rows)], plus teleports (a step far longer than the speed allows:
    a respawn) and stall rows (< 25 km/h) per lap."""
    wraps = [i for i in range(1, len(rows)) if rows[i][1] < rows[i - 1][1] - n // 2]
    out = []
    for a, b in zip(wraps, wraps[1:]):
        seg = rows[a:b + 1]
        tele = 0
        for p, q in zip(seg, seg[1:]):
            dt = max(q[0] - p[0], 1) / TICKS
            dist = ((q[2] - p[2]) ** 2 + (q[3] - p[3]) ** 2) ** 0.5
            if dist > max(p[4], q[4]) / 3.6 * dt * 1.5 + 8.0:
                tele += 1
        stall = sum(1 for p in seg if p[4] < 25.0)
        out.append({'t0': rows[a][0], 't1': rows[b][0], 'rows': seg, 'tele': tele, 'stall_rows': stall})
    return out


def seg_times(lap, n, seg):
    """Tick of the first row at or past each segment start -> per segment duration (s)."""
    first = {}
    for t, s, *_ in lap['rows']:
        k = s // seg
        if k not in first:
            first[k] = t
    ks = sorted(first)
    nseg = (n + seg - 1) // seg
    out = {}
    for k in range(nseg):
        a = first.get(k)
        b = first.get(k + 1, lap['t1'] if k == nseg - 1 else None)
        if a is not None and b is not None and b > a:
            out[k] = (b - a) / TICKS
    return out


def stats(a):
    n = a.slices
    res = {}
    for d in sorted(os.listdir(a.outdir)):
        p = os.path.join(a.outdir, d)
        if not os.path.isfile(os.path.join(p, 'game.log')):
            continue
        var = d.rsplit('_', 1)[0]
        for race in read_runs(p):
            for c, rows in race.items():
                for lap in laps_of(rows, n):
                    res.setdefault(var, []).append({'run': d, 'car': c, 'time': (lap['t1'] - lap['t0']) / TICKS,
                                                    'tele': lap['tele'], 'stall': lap['stall_rows'], 'seg': seg_times(lap, n, a.seg)})
    if not res:
        print('no completed laps')
        return
    print('variant      laps  median lap  best    teleports  stall rows')
    for v, L in sorted(res.items()):
        ts = [x['time'] for x in L]
        print('%-12s %4d  %9.2f  %7.2f  %9d  %10d' % (v, len(L), st.median(ts), min(ts), sum(x['tele'] for x in L),
                                                      sum(x['stall'] for x in L)))
    nseg = (n + a.seg - 1) // a.seg
    vs = sorted(res)
    med = {v: {} for v in vs}
    for v in vs:
        for k in range(nseg):
            xs = [x['seg'][k] for x in res[v] if k in x['seg']]
            if xs:
                med[v][k] = st.median(xs)
    print('\nsegment (slices)  ' + '  '.join('%9s' % v[:9] for v in vs) + '  best')
    pick = {}
    for k in range(nseg):
        row = [med[v].get(k) for v in vs]
        ok = [(t, v) for t, v in zip(row, vs) if t is not None]
        best = min(ok)[1] if ok else '-'
        pick[k] = best
        print('%5d-%-5d       ' % (k * a.seg, min(n, (k + 1) * a.seg) - 1) +
              '  '.join('%9s' % ('%.2f' % t if t is not None else '-') for t in row) + '  ' + best)
    json.dump({'pick': pick, 'seg': a.seg, 'median': med}, open(os.path.join(a.outdir, 'stats.json'), 'w'), indent=1)


def read_lsp(path):
    import struct
    d = open(path, 'rb').read()
    n = (len(d) - 4) // 8
    return struct.unpack_from('<I', d, 0)[0], [struct.unpack_from('<2f', d, 4 + 8 * i) for i in range(n)]


def write_lsp(path, head, pts):
    import struct
    if os.path.exists(path):
        os.remove(path)
    with open(path, 'wb') as f:
        f.write(struct.pack('<I', head))
        for x, z in pts:
            f.write(struct.pack('<2f', x, z))


def combine(a):
    """Per segment the variant whose median segment time beats the base by > min_gain s (summed over the stats dirs given);
    the variants' lines mixed with weights ramped over --ramp slices at each change."""
    med, seg = {}, None
    for d in a.stats.split(','):
        j = json.load(open(os.path.join(d, 'stats.json')))
        seg = j['seg']
        for v, m in j['median'].items():
            for k, t in m.items():
                med.setdefault(v, {}).setdefault(int(k), []).append(t)
    lines = {v: read_lsp(os.path.join(LINEVAR, v + '.lsp')) for v in med}
    head, base = lines[a.base]
    n = len(base)
    choice = []
    for k in range((n + seg - 1) // seg):
        b = med[a.base].get(k)
        best, gain = a.base, 0.0
        for v in med:
            t = med[v].get(k)
            if b and t and len(t) == len(b) and sum(b) - sum(t) > gain and sum(b) - sum(t) > a.min_gain * len(b):
                best, gain = v, sum(b) - sum(t)
        choice.append(best)
        if best != a.base:
            print('slices %d-%d: %s (%.2f s faster than %s)' % (k * seg, min(n, (k + 1) * seg) - 1, best, gain / len(med[a.base][k]), a.base))
    # per-slice weights, box-ramped over the ring
    W = {v: [1.0 if choice[min(i // seg, len(choice) - 1)] == v else 0.0 for i in range(n)] for v in med}
    r = max(1, a.ramp)
    for v in W:
        w = W[v]
        W[v] = [sum(w[(i + o) % n] for o in range(-r, r + 1)) / (2 * r + 1) for i in range(n)]
    out = []
    for i in range(n):
        tw = sum(W[v][i] for v in W)
        x = sum(W[v][i] * lines[v][1][i][0] for v in W) / tw
        z = sum(W[v][i] * lines[v][1][i][1] for v in W) / tw
        out.append((x, z))
    write_lsp(a.out, head, out)
    print('wrote', a.out)


def main():
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='cmd', required=True)
    i = sp.add_parser('install'); i.add_argument('name'); i.add_argument('src')
    r = sp.add_parser('run'); r.add_argument('outdir'); r.add_argument('--vars', required=True)
    r.add_argument('--reps', type=int, default=3); r.add_argument('--par', type=int, default=10)
    r.add_argument('--car', default='turbo 3.6'); r.add_argument('--opp', type=int, default=3)
    r.add_argument('--laps', type=int, default=2); r.add_argument('--track', default='le mans')
    r.add_argument('--scale', type=float, default=8); r.add_argument('--seconds', type=int, default=140)
    r.add_argument('--save', default='lm2'); r.add_argument('--port0', type=int, default=8300)
    s = sp.add_parser('stats'); s.add_argument('outdir'); s.add_argument('--seg', type=int, default=50)
    s.add_argument('--slices', type=int, default=2968)
    c = sp.add_parser('combine'); c.add_argument('out'); c.add_argument('--stats', required=True); c.add_argument('--base', required=True)
    c.add_argument('--min-gain', type=float, default=0.15); c.add_argument('--ramp', type=int, default=12)
    a = ap.parse_args()
    if a.cmd == 'install':
        install(a.name, a.src)
    elif a.cmd == 'run':
        run(a)
    elif a.cmd == 'combine':
        combine(a)
    else:
        stats(a)


if __name__ == '__main__':
    main()
