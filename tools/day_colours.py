"""NIGHT4 (user 2026-12-18): a day for a night track of the game (Monte Carlo) in the "24 hours" mode.

The stock Monte Carlo circuits are night tracks: their CRP's `df` colours (one D3DCOLOR per triangle corner, the baked
light) are the night, street lamps and lit shop fronts. NIGHT1 (tools/night_colours.py, runtime/pu_night.c) blends a day
CRP's colours to a night sidecar's by the hour; this writes the other way round: the sidecar holds a made DAY and its
flags bit 0 says so, so the runtime blends from it (day) to the CRP's own colours (night). Nothing else changes: the CRP,
its textures and every race that is not a "24 hours" race stay as they are.

The day of a corner (every df part, every LOD; the corners of one part follow its pr parts' df rows):
  - the sky's light by the face's tilt, AMBIENT x (0.75 + 0.25 n.y), plus the sun's, SUN x max(0, n.L), L from the south
    west 50 degrees up (alpha-tested materials, fences and trees, two-sided: |n.L|);
  - in the sun's shadow (another opaque LOD 0 triangle on the ray to the sun) the sky's light only;
  - under a roof (a triangle straight above within 60 m: the tunnel, the arcades) the night's own colour (its lamps burn
    by day too), at least DIM x the sky's light;
  - normals per face, smoothed over the corners at one place whose faces turn less than 40 degrees apart.
The corner's alpha stays the CRP's. Also the cars' light (NIGHT2 'SLIC'): per slice of the road (the CENTRE articles), the
mean made day and the mean CRP night of the LOD 0 corners within 10 m across and 3 m up or down.

    python tools/day_colours.py monaco1 [--out <dir>] [--crp <installed crp>]

Sidecar: 'NCL1', u32 parts, u32 colours, u32 flags (1: the colours are the day), the parts (count, crc32 of the CRP's df
bytes), the colours, then 'SLIC' (tools/night_colours.py). Written remove-then-write (never through a hard link).
"""
import argparse, math, os, re, struct, sys, zlib

import numpy as np

PC = os.environ.get('NFS5_PC', 'M:/Games/nfspu_nglide')
DATA = os.environ.get('NFS5_DATA', 'M:/Games/nfs5_clean')
sys.path.insert(0, os.path.join(PC, '_mod', 'tools', 'track'))
import nfs5_crp as crp_reader     # noqa: E402

AMBIENT = np.array([88.0, 92.0, 102.0])     # df units (the stock day tracks: road ~160, shaded walls ~70..100)
SUN = np.array([95.0, 90.0, 80.0])
SUN_ELEV, SUN_AZIM = 50.0, 210.0             # degrees
DIM = 0.45
CENTRE_RE = re.compile(r'^RD(\d+)C\b')       # nfs5_track_mesh: the road's centre articles, one per slice


def sun_dir():
    e, a = math.radians(SUN_ELEV), math.radians(SUN_AZIM)
    return np.array([math.cos(e) * math.cos(a), math.sin(e), math.cos(e) * math.sin(a)])


def read_parts(k):
    """the df parts in the runtime's order, with every corner's position, face normal, two-sidedness and the CRP colour"""
    mats = {m['index']: m for m in k.misc() if m['tag'] == 'mt'}
    d = k.data
    dfs, tris = [], []                # tris: LOD 0 opaque triangles (3 x 3 floats) for the shadows
    for a in range(k.n_articles):
        parts = k.parts(a)
        arrays = {}
        for p in parts:
            if p['tag'] in ('vt', 'df'):
                arrays.setdefault((p['tag'], p['info'] & 0xFF), p)
        mine = {}
        for p in parts:
            if p['tag'] == 'df':
                n = p['length'] // 4
                e = dict(article=a, part=p, raw=bytes(d[p['data']:p['data'] + p['length']]),
                         pos=np.full((n, 3), np.nan), nrm=np.zeros((n, 3)), two=np.zeros(n, bool), lod=p['info'] & 0xFF)
                dfs.append(e)
                mine[id(p)] = e
        for p in parts:
            if p['tag'] != 'pr':
                continue
            lod = p['info'] >> 12
            vt, df = arrays.get(('vt', lod)), arrays.get(('df', lod))
            if vt is None or df is None or id(df) not in mine:
                continue
            t = k.triangles(p)
            n = p['count']
            if n == 0 or n % 3:
                continue
            rows = {r['level']: r for r in t['info_rows']}
            if 0 not in rows or 3 not in rows:
                continue
            vt_arr = np.frombuffer(d, '<f4', vt['count'] * 4, vt['data']).reshape(-1, 4)
            vt_base, df_base = rows[0]['data_offset'] // 16, rows[3]['data_offset'] // 4
            q = t['index_data']
            iv = np.arange(n, dtype=np.int64)
            for row in t['index_rows']:
                idx = np.frombuffer(d, '<u1', n, q).astype(np.int64)
                q += n
                if row['tag'] == 'Iv':
                    iv = idx
            e = mine[id(df)]
            if vt_base + iv.max() >= len(vt_arr) or df_base + n > len(e['pos']):
                continue
            pos = vt_arr[vt_base + iv, :3].astype(np.float64)
            tri = pos.reshape(-1, 3, 3)
            fn = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
            m = mats.get(t['material'])
            two = not (m and m.get('desc') == 'Opaque')
            e['pos'][df_base:df_base + n] = pos
            e['nrm'][df_base:df_base + n] = np.repeat(fn, 3, axis=0)       # area-weighted (unnormalised) face normal
            e['two'][df_base:df_base + n] = two
            if lod == 0 and not two:
                tris.append(tri)
    return dfs, (np.concatenate(tris) if tris else np.zeros((0, 3, 3)))


def occluded(pts, tris, L, eps=0.25, cell=6.0, reach=60.0):
    """per point: does a triangle cross the ray pts + s L (s > 0)? Both sheared along L onto y = 0: the ray becomes the
    point, a triangle hides it when it covers the point there and lies higher (by more than eps) at it."""
    sx, sz = L[0] / L[1], L[2] / L[1]
    P = np.stack([pts[:, 0] - pts[:, 1] * sx, pts[:, 2] - pts[:, 1] * sz], 1)
    T = np.stack([tris[..., 0] - tris[..., 1] * sx, tris[..., 2] - tris[..., 1] * sz], -1)     # (nt, 3, 2)
    Ty = tris[..., 1]
    lo, hi = T.min(1), T.max(1)
    e1, e2 = T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]
    keep = ((hi - lo).max(1) < 400.0) & (np.abs(e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]) > 1e-4)
    T, Ty, lo, hi = T[keep], Ty[keep], lo[keep], hi[keep]
    x0, z0 = P[:, 0].min() - 1, P[:, 1].min() - 1
    pc = np.floor((P - [x0, z0]) / cell).astype(np.int64)
    W = int(pc[:, 0].max()) + 2
    key = pc[:, 1] * W + pc[:, 0]
    order = np.argsort(key)
    ks = key[order]
    out = np.zeros(len(pts), bool)
    c0 = np.floor((lo - [x0, z0]) / cell).astype(np.int64)
    c1 = np.floor((hi - [x0, z0]) / cell).astype(np.int64)
    # triangle -> cells (only cells holding points)
    have = set(np.unique(key).tolist())
    cells = {}
    for i in range(len(T)):
        for cz in range(max(c0[i, 1], 0), c1[i, 1] + 1):
            for cx in range(max(c0[i, 0], 0), min(c1[i, 0], W - 1) + 1):
                kk = cz * W + cx
                if kk in have:
                    cells.setdefault(kk, []).append(i)
    starts = np.searchsorted(ks, list(cells.keys()))
    ends = np.searchsorted(ks, list(cells.keys()), side='right')
    parts = ((ti, order[q:min(q + 512, e)]) for (kk, ti), s, e in zip(cells.items(), starts, ends) for q in range(s, e, 512))
    for ti, pi in parts:                                  # 512 points at a time: a busy cell took gigabytes
        ti = np.array(ti)
        p = P[pi][:, None, :]                            # (np, 1, 2)
        a, b, c = T[ti, 0][None], T[ti, 1][None], T[ti, 2][None]
        v0, v1, v2 = b - a, c - a, p - a
        d00 = (v0 * v0).sum(-1); d01 = (v0 * v1).sum(-1); d11 = (v1 * v1).sum(-1)
        d20 = (v2 * v0).sum(-1); d21 = (v2 * v1).sum(-1)
        den = d00 * d11 - d01 * d01
        v = (d11 * d20 - d01 * d21) / den
        w = (d00 * d21 - d01 * d20) / den
        u = 1.0 - v - w
        inside = (u >= -1e-4) & (v >= -1e-4) & (w >= -1e-4)
        y = u * Ty[ti, 0][None] + v * Ty[ti, 1][None] + w * Ty[ti, 2][None]
        hit = inside & (y > pts[pi, 1][:, None] + eps) & (y < pts[pi, 1][:, None] + reach)
        out[pi] |= hit.any(1)
    return out


def smooth_normals(pos, nrm, cos_max=math.cos(math.radians(40))):
    """per corner: the sum of the face normals at its place that turn less than 40 degrees from its own"""
    unit = nrm / np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-12)
    key = np.round(pos * 100).astype(np.int64)
    _, inv = np.unique(key, axis=0, return_inverse=True)
    inv = inv.ravel()
    order = np.argsort(inv, kind='stable')
    bounds = np.flatnonzero(np.diff(inv[order])) + 1
    out = unit.copy()
    for g in np.split(order, bounds):
        if len(g) < 2:
            continue
        u = unit[g]
        close = (u @ u.T) > cos_max
        s = close.astype(float) @ nrm[g]
        out[g] = s / np.maximum(np.linalg.norm(s, axis=1, keepdims=True), 1e-12)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('track', help='the CRP name: monaco1 .. monaco5')
    ap.add_argument('--crp', help='default <data>/GameData/Track/<track>.crp')
    ap.add_argument('--out', default='M:/Games/nfs5-track-tools/work/build/night/GameData/Track')
    a = ap.parse_args()
    path = a.crp or os.path.join(DATA, 'GameData', 'Track', a.track + '.crp')
    k = crp_reader.read(path)
    dfs, tris = read_parts(k)
    allpos = np.concatenate([e['pos'] for e in dfs])
    known = ~np.isnan(allpos[:, 0])
    allnrm = np.concatenate([e['nrm'] for e in dfs])
    two = np.concatenate([e['two'] for e in dfs])
    night = np.concatenate([np.frombuffer(e['raw'], np.uint8).reshape(-1, 4) for e in dfs]).astype(np.float64)  # BGRA
    print('%s: %d df parts, %d corners (%d placed), %d opaque LOD 0 triangles' % (a.track, len(dfs), len(allpos), known.sum(), len(tris)))
    # winding: the road faces up
    fn = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    flip = -1.0 if fn[:, 1].sum() < 0 else 1.0
    n = np.zeros_like(allpos)
    n[known] = flip * smooth_normals(allpos[known], allnrm[known])
    L = sun_dir()
    pk = allpos[known] + 0.3 * n[known]          # off its own surface: a wall's foot is not under its own roof
    shade = occluded(pk, tris, L)
    roof = occluded(pk, tris, np.array([0.0, 1.0, 0.0]))
    print('in the sun\'s shadow %.1f %%, under a roof %.1f %%' % (100 * shade.mean(), 100 * roof.mean()))
    nk, tk = n[known], two[known]
    ndl = nk @ L
    ndl = np.where(tk, np.abs(ndl), np.maximum(ndl, 0.0))
    ny = np.where(tk, np.abs(nk[:, 1]), nk[:, 1])
    rgb = AMBIENT[None] * (0.75 + 0.25 * ny)[:, None] + SUN[None] * (ndl * ~shade)[:, None]
    nrgb = night[known][:, [2, 1, 0]]
    rgb = np.where(roof[:, None], np.maximum(nrgb, DIM * AMBIENT[None] * (0.75 + 0.25 * ny)[:, None]), rgb)
    day = night.copy()
    day[known, 2], day[known, 1], day[known, 0] = rgb[:, 0], rgb[:, 1], rgb[:, 2]
    day = np.clip(np.round(day), 0, 255).astype(np.uint8)
    lum = lambda c: 0.299 * c[:, 2] + 0.587 * c[:, 1] + 0.114 * c[:, 0]
    print('luminance: night %s -> day %s (pct 5 / 50 / 95)' % (np.percentile(lum(night[known]), [5, 50, 95]).round(0),
                                                                np.percentile(lum(day[known].astype(float)), [5, 50, 95]).round(0)))
    blob = bytearray(b'NCL1' + struct.pack('<3I', len(dfs), len(day), 1))
    for e in dfs:
        blob += struct.pack('<2I', len(e['raw']) // 4, zlib.crc32(e['raw']) & 0xFFFFFFFF)
    blob += day.tobytes()
    # the cars' light
    lod0 = np.concatenate([np.full(len(e['pos']), e['lod'] == 0) for e in dfs]) & known
    P0, D0, N0 = allpos[lod0], day[lod0].astype(float), night[lod0]
    rows = []
    for ai in range(k.n_articles):
        m = CENTRE_RE.match(k.name(ai) or '')
        b = k.base(ai) if m else None
        if b:
            rows.append((int(m.group(1)), np.array(b['centre'])))
    rows.sort(key=lambda r: r[0])
    sl = bytearray(b'SLIC' + struct.pack('<I', len(rows)))
    for _s, c in rows:
        dh = np.hypot(P0[:, 0] - c[0], P0[:, 2] - c[2])
        near = (dh < 10.0) & (np.abs(P0[:, 1] - c[1]) < 3.0)
        if near.sum() < 3:
            near = dh < np.sort(dh)[min(20, len(dh) - 1)]
        dm, nm = D0[near][:, [2, 1, 0]].mean(0), N0[near][:, [2, 1, 0]].mean(0)
        sl += struct.pack('<3f6B2x', *(float(x) for x in c), *(int(min(255, max(0, round(x)))) for x in list(dm) + list(nm)))
    print('slices %d (the cars\' light)' % len(rows))
    blob += sl
    out = os.path.join(a.out, a.track + '.ncl')
    os.makedirs(a.out, exist_ok=True)
    if os.path.exists(out):
        os.remove(out)
    with open(out, 'wb') as f:
        f.write(blob)
    print('wrote %s (%d bytes)' % (out, len(blob)))


if __name__ == '__main__':
    main()
