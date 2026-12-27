"""TOD1 (user 2026-12-26): a night for the stock day tracks (Autobahn, Alps, Coastal, Castle, Canyon, Farmland, Forest, Foothills).

"Darken them with sense: where there is a light source, a lamp post of the Autobahn, or a tunnel, the track stays lit."  The
stock tracks carry one light, the day's, in their CRP's `df` colours (one D3DCOLOR per triangle corner).  As for the NFS4
tracks (NIGHT1, tools/night_colours.py, runtime/pu_night.c) this writes a sidecar with the night colour of every corner; the
CRP stays as it is, the runtime blends to the sidecar by the hour.

The night of a corner:
  - the moon: the day's colour, its contrast of sun and shade softened (SOFT) and its sunny hue taken back (HUE), x FAR;
  - the lamps: every light the game draws a glow for (the CRP's `ef` type 2 markers, LAMPS: lamp posts, wall lamps, tunnel and
    house lights; not road works, flares, arrows) lights what lies in its reach and faces it, in its glow's colour;
  - a tunnel (a stretch of road TUNNEL_M or longer under a roof of the game's tunnel pieces, or a roof with lamps under it) keeps the day's own light
    where its road is in sight, near its lamps: the day is baked there as their light. A tunnel without lamps is darker
    than the night outside (user 2026-12-26).  A bridge over the road is dark below, as
    the road beside it.
The corner's alpha stays the CRP's.  Also the cars' light ('SLIC', NIGHT2): per slice of the road the mean day and night.

    python tools/stock_night.py autobahn [--out <dir>] [--stats]

Sidecar: tools/night_colours.py 'NCL1', flags 0 (the colours are the night); 'KIND' after 'SLIC': which corners are in a tunnel.  Written remove-then-write."""
import argparse, math, os, re, struct, sys, zlib

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from day_colours import DATA, crp_reader, read_parts, occluded, smooth_normals   # noqa: E402

ROAD_RE = re.compile(r'^RD\d+')            # the road's own articles
TUNNEL_RE = re.compile(r'TUN|SHAFT')       # the game's tunnels by name (an overpass or a covered bridge is dark below)
FAR = np.array([0.30, 0.37, 0.52])       # night / day under the moon: the NFS4 nights (.40 .46 .72, night_colours.py SYN_FAR) were blue on these warm textures
SOFT, MID, HUE = 0.50, 130.0, 0.40       # the day's contrast at night: (c / MID) ^ SOFT, and how much of its (sunny) colour
LUM = np.array([0.299, 0.587, 0.114])
ROOF_H, TUNNEL_M, LAMP_UNDER = 14.0, 45.0, 22.0
LAMP_NEAR, LAMP_FAR, CAVE = 26.0, 48.0, 0.70      # a tunnel's day light: whole up to here from a lamp under its roof, gone here; without
# the glow's name: reach (m), light (df units close by, straight on), colour (r, g, b; the lamps of 2000: sodium, mercury),
# the distance where half of the light is left (a post hangs high over the road it lights)
LAMPS = {
    b'stry': (42.0, 230.0, (1.00, 0.76, 0.45), 28.0),   # lamp posts (Autobahn)
    b'tuno': (18.0, 170.0, (1.00, 0.74, 0.40), 9.0),    # orange tunnel lamps
    b'tuny': (18.0, 170.0, (1.00, 0.78, 0.45), 9.0),    # yellow ones (Alps)
    b'tunb': (18.0, 150.0, (0.75, 0.80, 1.00), 9.0),    # bluish ones
    b'helw': (14.0, 120.0, (0.80, 0.86, 1.00), 9.0),    # small white ones (Autobahn tunnels)
    b'swht': (18.0, 170.0, (0.85, 0.92, 1.00), 9.0),
    b'lmpy': (17.0, 200.0, (1.00, 0.72, 0.38), 9.0),    # wall lamps (Castle)
    b'bldy': (17.0, 180.0, (1.00, 0.74, 0.42), 9.0),    # house and dome lights (Coastal, Foothills)
    b'cant': (17.0, 180.0, (1.00, 0.78, 0.45), 9.0),    # Canyon's tunnels
    b'lpol': (26.0, 220.0, (1.00, 0.80, 0.62), 9.0),
    b'strg': (26.0, 220.0, (0.85, 1.00, 0.90), 9.0),
}


def lamps(k):
    d, pos, reach, power, col, half, names = k.data, [], [], [], [], [], []
    for a in range(k.n_articles):
        for p in k.parts(a):
            if p['tag'] != 'ef' or p['length'] < 44:
                continue
            raw = bytes(d[p['data']:p['data'] + 44])
            if struct.unpack_from('<I', raw)[0] != 2:
                continue
            name = raw[36:40][::-1]
            if name in LAMPS:
                r, i, c, h = LAMPS[name]
                pos.append(struct.unpack_from('<3f', raw, 8)); reach.append(r); power.append(i); col.append(c); half.append(h); names.append(name)
    return np.array(pos, float).reshape(-1, 3), np.array(reach), np.array(power), np.array(col, float).reshape(-1, 3), np.array(half), names


def slices(track, road):
    """a point every ~6 m of the road: the game's racing line (GameData/Track/racer/work/<track>0.lsp: u32, then x, z per
    slice; the side roads are in it too), its height from the road's nearest corners (road: n x 3, LOD 0, facing up). Where
    two roads cross, the height that goes on from the slice before."""
    raw = open(os.path.join(DATA, 'GameData/Track/racer/work', track + '0.lsp'), 'rb').read()
    xz = np.frombuffer(raw, '<f4', (len(raw) - 4) // 4, 4).reshape(-1, 2).astype(float)
    g, out, last = grid(road[:, [0, 2]], 12.0), [], None
    for x, z in xz:
        cx, cz = int(x // 12), int(z // 12)
        ix = np.array([i for a in (-1, 0, 1) for b in (-1, 0, 1) for i in g.get((cx + a, cz + b), ())], int)
        if not len(ix):
            last = None; continue
        d = np.hypot(road[ix, 0] - x, road[ix, 2] - z)
        y = road[ix[np.argsort(d)[:12]], 1]
        far = last is None or math.hypot(x - last[0], z - last[2]) > 40.0
        h = float(np.median(y)) if far else float(y[np.argmin(np.abs(y - last[1]))])
        last = (x, h, z); out.append(last)
    return np.array(out)


def moonlight(day):
    grey = np.maximum(day @ LUM, 1.0)[:, None]
    return np.minimum(np.power(grey / MID, SOFT - 1.0) * (HUE * day + (1.0 - HUE) * grey) * FAR, day)


def blocked(p, to, tris):
    """per point: does a triangle cross the way p .. p + to (its ends left out)?"""
    a, e1, e2 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
    out = np.zeros(len(p), bool)
    for s in range(0, len(p), 256):
        o, v = p[s:s + 256, None], to[s:s + 256, None]
        h = np.cross(v, e2[None]); det = (e1[None] * h).sum(-1); det = np.where(np.abs(det) < 1e-9, np.nan, det)
        t0 = o - a[None]; u = (t0 * h).sum(-1) / det
        q = np.cross(t0, e1[None]); w = (v * q).sum(-1) / det; t = (e2[None] * q).sum(-1) / det
        out[s:s + 256] = ((u > 0) & (w > 0) & (u + w < 1) & (t > 0.04) & (t < 0.97)).any(1)
    return out


def grid(points, cell):
    """points by cell of x, z: lookup(x, z) -> indices in the 9 cells around"""
    cells = {}
    for i, (x, z) in enumerate(points):
        cells.setdefault((int(x // cell), int(z // cell)), []).append(i)
    return cells


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('track'); ap.add_argument('--crp')
    ap.add_argument('--out', default='M:/Games/nfs5-track-tools/work/build/night/GameData/Track')
    ap.add_argument('--stats', action='store_true', help='write nothing')
    a = ap.parse_args()
    k = crp_reader.read(a.crp or os.path.join(DATA, 'GameData', 'Track', a.track + '.crp'))
    dfs, tris = read_parts(k)
    pos = np.concatenate([e['pos'] for e in dfs])
    known = ~np.isnan(pos[:, 0])
    raw = np.concatenate([np.frombuffer(e['raw'], np.uint8).reshape(-1, 4) for e in dfs])          # BGRA
    day = raw[known][:, [2, 1, 0]].astype(float)
    two = np.concatenate([e['two'] for e in dfs])[known]
    area = 0.5 * np.linalg.norm(np.concatenate([e['nrm'] for e in dfs])[known], axis=1)       # of the corner's triangle, m2
    fn = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    n = smooth_normals(pos[known], np.concatenate([e['nrm'] for e in dfs])[known]) * (-1.0 if fn[:, 1].sum() < 0 else 1.0)
    P = pos[known]
    roof = occluded(P + 0.3 * n, tris, np.array([0.0, 1.0, 0.0]), reach=ROOF_H)
    lp, lr, li, lc, lh, names = lamps(k)
    lod0 = np.concatenate([np.full(len(e['pos']), e['lod'] == 0) for e in dfs])[known]
    road = np.concatenate([np.full(len(e['pos']), bool(ROAD_RE.match(k.name(e['article']) or ''))) for e in dfs])[known]
    named = np.concatenate([np.full(len(e['pos']), bool(TUNNEL_RE.search(k.name(e['article']) or ''))) for e in dfs])[known]
    C = slices(a.track, P[lod0 & road & (n[:, 1] > 0.7)])
    step = np.median(np.linalg.norm(np.diff(C, axis=0), axis=1))
    under = occluded(lp - [0.0, 1.0, 0.0], tris, np.array([0.0, 1.0, 0.0]), reach=ROOF_H) if len(lp) else np.zeros(0, bool)
    # ---- the road under a roof, slice by slice: the tunnels
    g = grid(P[lod0][:, [0, 2]], 12.0); P0, R0, N0t = P[lod0], roof[lod0], named[lod0]
    near = []
    for c in C:
        cx, cz = int(c[0] // 12), int(c[2] // 12)
        ix = np.array([i for x in (-1, 0, 1) for z in (-1, 0, 1) for i in g.get((cx + x, cz + z), ())], int)
        if len(ix):
            dh = np.hypot(P0[ix, 0] - c[0], P0[ix, 2] - c[2])
            sel = ix[(dh < 10.0) & (np.abs(P0[ix, 1] - c[1]) < 3.0)]
            ix = sel if len(sel) >= 3 else ix[np.argsort(dh)[:20]]
        near.append(ix)
    sroof = np.array([R0[ix].mean() if len(ix) else 0.0 for ix in near])
    stun = np.array([bool(len(ix)) and N0t[ix].any() for ix in near])
    tunnel = np.zeros(len(C), bool)
    i = 0
    while i < len(C):
        j = i
        while j < len(C) and sroof[j] > 0.5: j += 1
        if j > i:
            leg = np.linalg.norm(np.diff(C[max(i - 1, 0):j + 1], axis=0), axis=1)
            length = leg[leg < 40.0].sum()
            lit = under.any() and (np.linalg.norm(C[i:j, None] - lp[None, under], axis=2) < LAMP_UNDER).any()
            if lit or (length >= TUNNEL_M and stun[i:j].mean() > 0.4): tunnel[i:j] = True
        i = max(j, i + 1)
    # ---- a corner keeps the day's light: under a roof, turned to a tunnel's road and in sight of it (the rock face over a
    # tunnel's mouth is under a roof too); not brighter than the middle of its tunnel (daylight comes in at the mouths)
    keep, cap = np.zeros(len(P)), np.full(len(P), 255.0)
    if tunnel.any():
        T = C[tunnel] + [0.0, 2.5, 0.0]; run = np.cumsum(np.diff(np.flatnonzero(tunnel), prepend=-9) > 1)
        tg = grid(T[:, [0, 2]], 30.0); tc = tris.mean(1); trig = grid(tc[:, [0, 2]], 30.0)
        big = np.flatnonzero(np.ptp(tris, axis=1).max(1) > 60.0)
        ur = np.flatnonzero(roof); of = np.full(len(P), -1)
        cells = np.floor(P[ur][:, [0, 2]] / 30.0).astype(int)
        around = lambda g, key: [t for x in (-1, 0, 1) for z in (-1, 0, 1) for t in g.get((key[0] + x, key[1] + z), ())]
        for key in {tuple(c) for c in cells}:
            ti = around(tg, key)
            if not ti: continue
            sel = ur[(cells == key).all(1)]; tt = T[ti]
            d = np.linalg.norm(P[sel][:, None] - tt[None], axis=2)
            near4 = np.argsort(d, axis=1)[:, ::max(1, min(len(ti), 12) // 4)][:, :4]
            wall = tris[np.unique(np.concatenate([np.array(around(trig, key), int), big]))]
            seen = np.zeros(len(sel), bool)
            for q in range(near4.shape[1]):
                to = tt[near4[:, q]] - P[sel]
                ok = (d[np.arange(len(sel)), near4[:, q]] < 28.0) & (two[sel] | ((n[sel] * to).sum(1) > 0)) & ~seen
                if ok.any():
                    w = np.flatnonzero(ok); seen[w] = ~blocked(P[sel[w]], to[w], wall)
            keep[sel] = seen; of[sel] = run[np.array(ti)[near4[:, 0]]]
        lum_day = day @ LUM
        for t in np.unique(of[keep > 0]):
            m = (of == t) & (keep > 0); ends = T[run == t]
            deep = np.minimum(np.linalg.norm(P[m] - ends[0], axis=1), np.linalg.norm(P[m] - ends[-1], axis=1)) > 25.0
            cap[m] = max(60.0, 1.35 * np.median(lum_day[m][deep] if deep.sum() > 50 else lum_day[m]))
    # ---- the moon and the lamps
    moon = moonlight(day)
    add = np.zeros_like(day)
    ny = np.where(two[:, None], np.nan, n)
    order = np.argsort(P[:, 0]); xs = P[order, 0]
    for q in range(len(lp)):
        lo, hi = np.searchsorted(xs, [lp[q, 0] - lr[q], lp[q, 0] + lr[q]])
        ix = order[lo:hi]
        v = lp[q] - P[ix]; d = np.linalg.norm(v, axis=1)
        m = d < lr[q]; ix, v, d = ix[m], v[m], d[m]
        if not len(ix): continue
        face = (ny[ix] * v).sum(1) / np.maximum(d, 0.3)
        face = np.where(np.isnan(face), 0.6, np.maximum(face, 0.0))
        fall = (1.0 - (d / lr[q]) ** 2) ** 2 * 1.0 / (1.0 + (d / lh[q]) ** 2)
        add[ix] += (li[q] * fall * (0.12 + 0.88 * face))[:, None] * lc[q]
    # a surface dark by day (bark, tar) takes less of a lamp too; lamps add up to the day's light at most
    tone = np.clip(day.mean(1) / MID, 0.35, 1.25)[:, None]
    # one corner of a big terrain triangle by a lamp would light all of it: less, the bigger it is
    add *= tone * np.minimum(1.0, 150.0 / np.maximum(area, 1.0))[:, None] ** 2
    lit = moon + add
    top = np.maximum(day.max(1), 190.0)[:, None]
    lit = np.where(lit > top, top, lit)
    inside = day * np.minimum(1.0, cap / np.maximum(day @ LUM, 1.0))[:, None]
    # by the lamps under its roof; a tunnel without lamps, or a stretch of one far from them, is dark, the moon does not reach it
    lampy = np.zeros(len(P))
    if under.any():
        for q in range(0, len(P), 4096):
            d = np.sqrt(((P[q:q + 4096, None] - lp[None, under]) ** 2).sum(2)).min(1)
            lampy[q:q + 4096] = np.clip((LAMP_FAR - d) / (LAMP_FAR - LAMP_NEAR), 0.0, 1.0)
    lampy = (lampy * lampy * (3.0 - 2.0 * lampy))[:, None]
    night_rgb = np.where(keep[:, None] > 0, inside * lampy + np.maximum(CAVE * moon, np.minimum(add, day)) * (1.0 - lampy), lit)
    # corners no triangle was found for (their place is not known): the moon
    every = raw[:, [2, 1, 0]].astype(float)
    dark = moonlight(every)
    night = raw.copy()
    night[:, :3] = np.clip(np.round(dark[:, ::-1]), 0, 255).astype(np.uint8)
    bgr = np.clip(np.round(night_rgb[:, ::-1]), 0, 255).astype(np.uint8)
    kix = np.flatnonzero(known)
    night[kix, 0], night[kix, 1], night[kix, 2] = bgr[:, 0], bgr[:, 1], bgr[:, 2]
    lum = lambda c: c @ LUM
    print('%s: %d corners, %d lamps %s, slices %d every %.1f m, tunnels %d slices, under them %.1f %% of the corners, by a lamp %.1f %%; '
          'day %s night %s (5 / 50 / 95 %%)' % (a.track, len(P), len(lp), {x.decode(): names.count(x) for x in sorted(set(names))}, len(C), step,
          tunnel.sum(), 100 * keep.mean(), 100 * (add.max(1) > 15).mean(), np.percentile(lum(day), [5, 50, 95]).round(), np.percentile(lum(night_rgb), [5, 50, 95]).round()))
    if a.stats: return
    blob = bytearray(b'NCL1' + struct.pack('<3I', len(dfs), len(night), 0))
    for e in dfs:
        blob += struct.pack('<2I', len(e['raw']) // 4, zlib.crc32(e['raw']) & 0xFFFFFFFF)
    blob += night.tobytes()
    D0, N0 = day[lod0], night_rgb[lod0]
    blob += b'SLIC' + struct.pack('<I', len(C))
    for c, ix, rf in zip(C, near, sroof):
        dm, nm = (D0[ix].mean(0), N0[ix].mean(0)) if len(ix) else (day.mean(0), moon.mean(0))
        blob += struct.pack('<3f8B', *(float(x) for x in c), *(int(min(255, max(0, round(x)))) for x in [*dm, *nm]), int(round(rf * 255)), 0)
    # TOD2, for the night tool (runtime/pu_night.c night_look): a corner in a tunnel is 1 + 254 x near its lamps, outside 0
    kind = np.zeros(len(night), np.uint8)
    kind[kix] = np.where(keep > 0, 1 + np.round(254.0 * lampy[:, 0]), 0).astype(np.uint8)
    blob += b'KIND' + struct.pack('<I', len(kind)) + kind.tobytes() + b'\0' * (-len(kind) % 4)
    out = os.path.join(a.out, a.track + '.ncl')
    os.makedirs(a.out, exist_ok=True)
    if os.path.exists(out): os.remove(out)
    with open(out, 'wb') as f: f.write(blob)
    print('wrote %s (%d bytes)' % (out, len(blob)))


if __name__ == '__main__':
    main()
