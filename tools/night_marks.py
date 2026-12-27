"""TOD2: what the marks of the night tool point at (web/src/nighttool.ts, saved by web/nightlook.mjs).

A mark is a still picture with the places the user clicked, the camera and a note.  For every place this goes from the camera through
the pixel to the track's triangles (its CRP) and prints what was hit: the article's name, the distance, the place in the world, the
triangle's size, its corners' colours by day and by night (the sidecar <track>.ncl) and whether they are in a tunnel.

    python tools/night_marks.py <the --tune folder> [mark number ...] [--night <folder with the .ncl files>]"""
import argparse, glob, json, os, re, struct, sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from day_colours import DATA, crp_reader, read_parts          # noqa: E402
from ea_refpack import load_maybe_qfs                         # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find(name, roots):
    for r in roots:
        if os.path.isdir(r):
            for f in os.listdir(r):
                if f.lower() == name.lower():
                    return os.path.join(r, f)
    return None


def load(track, night):
    crp = find(track + '.crp', [os.path.join(ROOT, 'out', 'mod', 'GameData', 'Track'), os.path.join(DATA, 'GameData', 'Track')])
    if not crp:
        return None
    k = crp_reader.Crp(load_maybe_qfs(crp))
    dfs, _ = read_parts(k)
    pos = np.concatenate([e['pos'] for e in dfs])
    day = np.concatenate([np.frombuffer(e['raw'], np.uint8).reshape(-1, 4)[:, 2::-1] for e in dfs]).astype(int)
    art = np.concatenate([np.full(len(e['pos']), e['article']) for e in dfs])
    lod = np.concatenate([np.full(len(e['pos']), e['lod']) for e in dfs])
    ngt = kind = None
    s = find(track + '.ncl', [night, os.path.join(ROOT, 'out', 'mod_tod', 'GameData', 'Track'), os.path.join(ROOT, 'out', 'mod', 'GameData', 'Track')])
    if s:
        b = open(s, 'rb').read()
        parts, cols = struct.unpack_from('<2I', b, 4)
        if cols == len(pos):
            at = 16 + parts * 8
            ngt = np.frombuffer(b, np.uint8, cols * 4, at).reshape(-1, 4)[:, 2::-1].astype(int)
            at += cols * 4
            while at + 8 <= len(b):
                tag, n = b[at:at + 4], struct.unpack_from('<I', b, at + 4)[0]
                if tag == b'SLIC':
                    at += 8 + n * 20
                elif tag == b'KIND':
                    kind = np.frombuffer(b, np.uint8, n, at + 8); break
                else:
                    break
    # triangles: three corners in a row, LOD 0 and 1 (what stands near the camera)
    ix = np.arange(len(pos) // 3 * 3).reshape(-1, 3)
    # a part's corners start at a multiple of 3 of its own, not of the whole: by part
    out, base = [], 0
    for e in dfs:
        n = len(e['pos']) // 3
        out.append(base + np.arange(n * 3).reshape(-1, 3)); base += len(e['pos'])
    ix = np.concatenate(out)
    # the game's movable things (people, traffic, cones) lie about the origin in the archive
    ok = np.isfinite(pos[ix]).all((1, 2)) & (lod[ix[:, 0]] <= 1)
    static = np.array([bool(re.match(r'RD\d|CNK|OBJ|WOBJ|TERRAIN|MESH|Ltree', k.name(i) or '', re.I)) or abs(pos[art == i][:, [0, 2]][np.isfinite(pos[art == i][:, 0])]).mean() > 30 if (art == i).any() else False for i in range(k.n_articles)])
    ok &= static[art[ix[:, 0]]]
    return dict(k=k, pos=pos, day=day, art=art, ngt=ngt, kind=kind, ix=ix[ok])


def ray(cam, x, y):
    """the pixel's ray (x, y 0 .. 1 of the picture): runtime/web/r_web.c r_look_camera, wheel_corners"""
    p, R, U, F = (np.array(cam[i:i + 3]) for i in (0, 3, 6, 9))
    pr, vp, (w, h) = cam[12:16], cam[16:20], cam[20:22]
    su, sv = (x * w - vp[0]) / vp[2], (y * h - vp[1]) / vp[3]
    d = R * ((su - pr[2]) / pr[0]) - U * ((sv - pr[3]) / pr[1]) + F
    return p, d / np.linalg.norm(d)


def hits(t, o, d, count=3):
    a, b, c = (t['pos'][t['ix'][:, i]] for i in range(3))
    e1, e2 = b - a, c - a
    h = np.cross(d, e2); det = (e1 * h).sum(1)
    with np.errstate(divide='ignore', invalid='ignore'):
        f = 1.0 / det; s = o - a; u = f * (s * h).sum(1)
        q = np.cross(s, e1); v = f * (q @ d); z = f * (e2 * q).sum(1)
    ok = np.flatnonzero((np.abs(det) > 1e-9) & (u >= 0) & (v >= 0) & (u + v <= 1) & (z > 0.3))
    return [(z[i], i) for i in ok[np.argsort(z[ok])][:count]]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('folder'); ap.add_argument('marks', nargs='*', type=int); ap.add_argument('--night', default='')
    a = ap.parse_args()
    tracks = {}
    for f in sorted(glob.glob(os.path.join(a.folder, 'marks', '*.json'))):
        n = int(re.match(r'\d+', os.path.basename(f)).group())
        if a.marks and n not in a.marks:
            continue
        m = json.load(open(f, encoding='utf8'))
        own = {k: v for k, v in m['values'].items() if v not in (1, 1.0) and v >= 0}
        print('\n#%d %s at %.1f s, car %s: %s%s%s' % (n, m['track'], m['seconds'], ' '.join('%.0f' % v for v in m['car']), m['kind'] or '-',
              ', "%s"' % m['note'] if m['note'] else '', ', values %s' % own if own else ''))
        if m['cam'][23] != 1:
            print('   no camera'); continue
        if m['track'] not in tracks:
            tracks[m['track']] = load(m['track'], a.night)
        t = tracks[m['track']]
        for i, s in enumerate(m['spots'], 1):
            o, d = ray(m['cam'], s['x'], s['y'])
            got = hits(t, o, d) if t else []
            if not got:
                print('   %d. the sky, the backdrop or a car (up %.0f deg)' % (i, np.degrees(np.arcsin(d[1])))); continue
            for z, j in got[:2]:
                c = t['ix'][j]; P = t['pos'][c]
                size = np.linalg.norm(np.cross(P[1] - P[0], P[2] - P[0])) / 2
                line = '   %d. %s, %.0f m away at %s, %.0f m2, day %s' % (i, t['k'].name(int(t['art'][c[0]])), z, ' '.join('%.0f' % v for v in o + d * z), size,
                                                                       ' '.join('%d,%d,%d' % tuple(v) for v in t['day'][c]))
                if t['ngt'] is not None:
                    line += ', night ' + ' '.join('%d,%d,%d' % tuple(v) for v in t['ngt'][c])
                if t['kind'] is not None and t['kind'][c].any():
                    line += ', tunnel %s' % t['kind'][c]
                print(line)


if __name__ == '__main__':
    main()
