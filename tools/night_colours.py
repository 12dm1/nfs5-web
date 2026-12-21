#!/usr/bin/env python3
"""NIGHT1: the night colours of a converted NFS4 track, for the "24 hours" mode's day/night cycle (runtime/pu_night.c).

Ten NFS4 tracks ship a night version tr*n*.frd next to tr.frd: the same geometry with night vertex shading (lamp pools,
dark verges, lit facades) plus a few night-only polygons (lit windows). The converter (convert_track.py, nfs4_geometry.py)
bakes the day shading into the CRP's per-corner `df` colours. This script writes a sidecar beside the installed CRP with
the night colour of every df corner, in the CRP's own order, so the runtime can blend day -> night in guest memory.

How: the converter itself builds the CRP twice into a scratch folder, once as it does for the install (the check: the df
layout must equal the installed CRP's) and once from a day track whose shading is the night FRD's, matched vertex by
vertex through the polygons the two files share. Same articles, same primitives, same corners: only the colours differ.
Nothing the converter writes elsewhere changes; nothing is installed.

    python tools/night_colours.py Germany [--crp <installed germany.crp>] [--out <dir>] [--reference <dir>] [--windows]
    python tools/night_colours.py Hometown --synthetic [--out <dir>]

--synthetic (the nine tracks without trn.frd): the night colours are generated instead: the day shading darkened and
blue-shifted like the authored nights far from lamps (SYN_FAR), lifted back towards each lamp's colour around the track's
light sources (their [track glows] in trn.ini / tr.ini, the lights the converter turns into glow markers).

--out: where <track>.ncl goes (default out/night/GameData/Track); --reference <dir>: also build the pure night CRP
(NIGHT_TRACKS, as the converter's night build) into <dir>/GameData/Track for comparison shots. Never install either.

--windows (prototype): NFS4's lit windows. The night track draws them as 370 orange planes (texture WIN2) about half a
metre inside the houses, seen through glass that only the night textures cut out (Germany: 17 wall textures gain alpha
holes at night; the day ones are opaque, which hides the planes). So: those day textures get the night ones' alpha
(day colours kept, cutout material like the converter's other holey textures), the planes go in as one article per block
(OBJECT<slice>_900, Opaque, no collision) with their texture appended to the FSH, and their df colour is a dark glass
by day (the mean of the day texels that became holes) and NFS4's lit window by night: the sidecar blends them with
everything else. The changed CRP and FSH are written to --out next to the sidecar, for a scratch layer only.

Sidecar (little endian):
    'NCL1', u32 parts, u32 colours, u32 flags (0)
    parts x { u32 count, u32 crc32 of the day df bytes }
    colours x u32 night colour (the df's own BGRA dword)
    'SLIC', u32 n, n x { f32 x, y, z (the vroad slice's reference point), u8 day r, g, b, u8 night r, g, b, 2 pad }: the mean
          shading of the track around each slice, day and night (NIGHT2: the cars' light, runtime/pu_night.c pu_night_car)
    'WMAP', u32 n, n x { char tag[4] (the day texture's FSH tag), u16 w, u16 h, w x h BGRA }: NIGHT3, the lit windows (only
          the tracks with NFS4 window planes: Coastal, France, Germany, Snowy). Per day wall texture whose night twin cuts
          holes for the windows: the lit window's colour (the night-only texture WIN2 / WIND x the planes' night shading) with
          alpha 255 on the texels that become holes at night. The web renderer lays it over the wall by lm_night() (r_web.c
          night windows, renderer.ts shade_): the panes glow and the CRP, the FSH and the day stay as they are.

    python tools/night_colours.py Germany --wmap [--out <dir>]    only (re)write the WMAP chunk (--slices: the SLIC one)
"""
import argparse, os, struct, sys, zlib, collections

PC = os.environ.get('NFS5_PC', 'M:/Games/nfspu_nglide')
TOOLS = os.path.join(PC, '_mod', 'tools', 'track')
sys.path.insert(0, TOOLS)
import nfs4_frd as frd            # noqa: E402
import ea_refpack as ea           # noqa: E402
import nfs5_crp as crp_reader     # noqa: E402
import convert_track as ct        # noqa: E402
import nfs4_geometry as geometry  # noqa: E402

HS = ct.HS


def usable(qfs):
    """the archive's entries as NFS4 numbers them for the FRD's texture ids (mirrored copies skipped)"""
    import nfs5_fsh as fsh
    data = ea.load_maybe_qfs(qfs)
    return fsh.usable_qfs_entries(data, ea.fsh_dir(data)[1])


def tex_map(src):
    """night texture id -> day texture id (None: night only), from the two archives' tag lists"""
    day_q, night_q = os.path.join(src, 'tr0.qfs'), os.path.join(src, 'trn0.qfs')
    if not os.path.exists(night_q):
        return lambda t: t, []
    td, tn = [e['tag'] for e in usable(day_q)], [e['tag'] for e in usable(night_q)]
    # aligned by tag: the night list is the day list with night-only tags inserted (Germany WIN2, Coastal/France WIND)
    # and a few day-only ones left out (France AF01 BAL1-4, Coastal LRAY)
    import difflib
    m, extra = {}, []
    day_at = {t: i for i, t in enumerate(td)} if len(set(td)) == len(td) else {}
    for op, a0, a1, b0, b1 in difflib.SequenceMatcher(None, td, tn, autojunk=False).get_opcodes():
        for k, j in enumerate(range(b0, b1)):
            if op == 'equal':
                m[j] = a0 + k
            elif tn[j] in day_at:
                m[j] = day_at[tn[j]]
            else:
                m[j] = None; extra.append((j, tn[j]))
    if sum(1 for v in m.values() if v is not None) < len(td) * 0.9:
        raise SystemExit('texture lists do not align: %d of %d day tags matched' % (
            sum(1 for v in m.values() if v is not None), len(td)))
    return (lambda t: m.get(t, t)), extra


def poly_key(poly, verts, tex):
    return tuple(verts[i] for i in poly['vertex'] if i < len(verts)), tex


class Stats(collections.Counter):
    pass


def night_shading_for_block(day, night, b, tmap, st, ratio=None):
    vd, vn = day.vertices(b), night.vertices(b)
    sd, sn = day.shading(b), night.shading(b)
    vmap = {}
    for ch in range(11):
        pd, pn = day.polygons(b, ch), night.polygons(b, ch)
        pool = collections.defaultdict(list)
        for p in pn:
            t = tmap(p['texture_id'])
            if t is None:
                st['night_only_polys'] += 1
                st['night_only_tex_%d' % p['texture_id']] += 1
                continue
            pool[poly_key(p, vn, t)].append(p)
        for p in pd:
            k = poly_key(p, vd, p['texture_id'])
            lst = pool.get(k)
            if not lst:
                st['day_polys_unmatched'] += 1
                continue
            q = lst.pop(0)
            st['day_polys_matched'] += 1
            for a, c in zip(p['vertex'], q['vertex']):
                if a < len(vd) and c < len(vn):
                    if a in vmap and sn[vmap[a]] != sn[c]:
                        st['vertex_conflicts'] += 1
                    vmap.setdefault(a, c)
        st['night_polys_left'] += sum(len(v) for v in pool.values())
    pos = {}
    for i, v in enumerate(vn):
        pos.setdefault(v, i)
    out, kept = [], []
    for i, v in enumerate(vd):
        if i in vmap:
            out.append(sn[vmap[i]]); st['verts_by_poly'] += 1
        elif v in pos:
            out.append(sn[pos[v]]); st['verts_by_pos'] += 1
        else:
            out.append(None); kept.append(i)
    # the rest (a few % on France / Snowy, where the night mesh differs): the nearest night vertex within NEAR_M, else the
    # day colour times this block's night/day ratio (never the day colour itself: a bright patch at night)
    sums = [[0.0] * 3, [0.0] * 3]
    for i, c in enumerate(out):
        if c is not None:
            for k in range(3):
                sums[0][k] += (sd[i] >> (16 - 8 * k)) & 255
                sums[1][k] += (c >> (16 - 8 * k)) & 255
    if ratio is not None:
        for k in range(3):
            ratio[0][k] += sums[0][k]; ratio[1][k] += sums[1][k]
    if kept:
        import numpy as np
        nv = np.array(vn, dtype=float) if vn else np.zeros((0, 3))
        r = [min(1.5, sums[1][k] / sums[0][k]) if sums[0][k] > 0 else FALLBACK_RATIO[k] for k in range(3)]
        for i in kept:
            if len(nv):
                d2 = ((nv - np.array(vd[i], dtype=float)) ** 2).sum(1)
                j = int(d2.argmin())
                if d2[j] <= NEAR_M * NEAR_M and j < len(sn):
                    out[i] = sn[j]; st['verts_by_near'] += 1
                    continue
            out[i] = darken(sd[i], r); st['verts_darkened'] += 1
    return out


NEAR_M = 1.5
FALLBACK_RATIO = (0.45, 0.5, 0.7)    # night / day far from lamps, roughly the authored nights' (Germany, Hills, Uk)


def darken(argb, r):
    c = [min(255, int(((argb >> (16 - 8 * k)) & 255) * r[k] + 0.5)) for k in range(3)]
    return (argb & 0xFF000000) | c[0] << 16 | c[1] << 8 | c[2]


def night_objects(dobjs, nobjs, tmap, st, label, r=FALLBACK_RATIO):
    """day objects with the night shading of their night twin (same index, same mesh); what has no twin is darkened by r"""
    out = []
    for i, o in enumerate(dobjs):
        o = dict(o)
        n = nobjs[i] if i < len(nobjs) else None
        if n is not None and len(n['verts']) == len(o['verts']) and n['verts'] == o['verts'] \
                and len(n['shading']) == len(o['shading']):
            o['shading'] = list(n['shading']); st[label + '_matched'] += 1
        elif n is not None and o['verts']:
            pos = {}
            for k, v in enumerate(n['verts']):
                pos.setdefault(v, k)
            sh = []
            for k, v in enumerate(o['verts']):
                sh.append(n['shading'][pos[v]] if v in pos and pos[v] < len(n['shading']) else darken(o['shading'][k], r))
            o['shading'] = sh; st[label + '_by_pos'] += 1
        else:
            o['shading'] = [darken(c, r) for c in o['shading']]; st[label + '_darkened'] += 1
        out.append(o)
    if len(nobjs) > len(dobjs):
        st[label + '_night_only'] += len(nobjs) - len(dobjs)
    return out


def hybrid_track(src, st):
    """the day FRD with the night FRD's shading"""
    day = frd.read(os.path.join(src, 'tr.frd'))
    night = frd.read(os.path.join(src, 'trn.frd'))
    if day.n_blocks != night.n_blocks or day.n_vroad != night.n_vroad:
        raise SystemExit('day and night FRD differ in blocks / slices')
    tmap, extra = tex_map(src)
    st['night_only_textures'] = len(extra)
    acc = [[0.0] * 3, [0.0] * 3]
    shading = [night_shading_for_block(day, night, b, tmap, st, acc) for b in range(day.n_blocks)]
    r = tuple(min(1.5, acc[1][k] / acc[0][k]) if acc[0][k] > 0 else FALLBACK_RATIO[k] for k in range(3))
    st['ratio_x100_r'], st['ratio_x100_g'], st['ratio_x100_b'] = (int(v * 100) for v in r)
    objects = [night_objects(day.objects(b), night.objects(b), tmap, st, 'objects', r) for b in range(day.n_blocks)]
    hyb = frd.read(os.path.join(src, 'tr.frd'))
    hyb.shading = lambda b: list(shading[b])
    hyb.objects = lambda b: [dict(o) for o in objects[b]]
    hyb.global_objects = [night_objects(dc, nc, tmap, st, 'global', r)
                          for dc, nc in zip(day.global_objects, night.global_objects)]
    return hyb, extra


# --synthetic: a generated night for the tracks NFS4 has none for (Hometown and 8 more): the day shading darkened and
# blue-shifted like the authored nights far from lamps, lifted back towards the lamp's colour around each light source of
# the track (its [track glows] in trn.ini / tr.ini, nfs4_glows.py; the same lights the converter turns into glow markers).
SYN_FAR = (0.40, 0.46, 0.72)    # night / day far from lamps (the authored nights: Germany .31 .42 .68, Hills .54 .45 .82, Uk .51 .51 .57)
SYN_NEAR = 0.25, 0.85           # night / day at a lamp: SYN_NEAR[0] + SYN_NEAR[1] x the lamp colour (0..1, brightest channel 1)
SYN_RADIUS = 2.6, 6.0           # m per HS glow size unit (Germany's 6.5-size lamps light about 17 m), at least


def synthetic_track(src, st):
    """the day FRD with generated night shading"""
    import numpy as np
    import nfs4_glows as glows_mod
    day = frd.read(os.path.join(src, 'tr.frd'))
    ini = glows_mod.glow_ini(src)
    glows = glows_mod.track_glows(ini) if os.path.exists(ini) else {}
    pos, near, rad = [], [], []
    for b in range(day.n_blocks):
        for (x, y, z, s) in day.lights(b):
            g = glows_mod.light_glow(glows, s & 0xFFFFFFFF)
            if g is None:
                st['lights_without_glow'] += 1
                continue
            a, r, gg, bb, blink, size = g
            top = max(r, gg, bb, 1)
            pos.append((x / 65536.0, y / 65536.0, z / 65536.0))
            near.append([SYN_NEAR[0] + SYN_NEAR[1] * c / top for c in (r, gg, bb)])
            rad.append(max(SYN_RADIUS[1], SYN_RADIUS[0] * size) * (0.5 if blink else 1.0))
            st['lamps'] += 1
    pos, near, rad = np.array(pos).reshape(-1, 3), np.array(near).reshape(-1, 3), np.array(rad)
    far = np.array(SYN_FAR)

    def shade(verts, shading, offset=(0.0, 0.0, 0.0)):
        if not len(verts):
            return list(shading)
        v = np.array(verts, dtype=float)[:len(shading)] + np.array(offset, dtype=float)
        ratio = np.tile(far, (len(v), 1))
        if len(pos):
            d = np.sqrt(((v[:, None, :] - pos[None, :, :]) ** 2).sum(2))          # verts x lamps
            w = np.clip(1.0 - (d / rad[None, :]) ** 2, 0.0, 1.0) ** 2
            ratio = ratio + (w[:, :, None] * (near[None, :, :] - far[None, None, :])).sum(1)
            st['verts_lit'] += int((w.max(1) > 0.05).sum())
        ratio = np.clip(ratio, 0.0, 1.1)
        out = [darken(c, ratio[i]) for i, c in enumerate(shading[:len(v)])]
        return out + [darken(c, far) for c in shading[len(v):]]

    shading = [shade(day.vertices(b), day.shading(b)) for b in range(day.n_blocks)]

    def objs(lst):
        out = []
        for o in lst:
            o = dict(o)
            o['shading'] = shade(o['verts'], o['shading'], o.get('pt', (0.0, 0.0, 0.0)))
            out.append(o)
        return out
    objects = [objs(day.objects(b)) for b in range(day.n_blocks)]
    hyb = frd.read(os.path.join(src, 'tr.frd'))
    hyb.shading = lambda b: list(shading[b])
    hyb.objects = lambda b: [dict(o) for o in objects[b]]
    hyb.global_objects = [objs(g) for g in day.global_objects]
    st['verts'] = sum(len(x) for x in shading)
    return hyb, []


WINDOW_N = 900      # the window article's object number in its slice (OBJECT<slice>_900)


def window_objects(src, tex_id, colour=None):
    """the night FRD's night-only polygons (the lit windows), one object per block (extra_objects items for
    geometry.convert), where NFS4 has them; colour: one ARGB for every corner (the day glass), else NFS4's night shading"""
    night = frd.read(os.path.join(src, 'trn.frd'))
    tmap, _extra = tex_map(src)
    items = []
    for b in range(night.n_blocks):
        polys = [dict(p, texture_id=tex_id) for ch in range(11) for p in night.polygons(b, ch)
                 if tmap(p['texture_id']) is None]
        if not polys:
            continue
        verts = night.vertices(b)
        shading = [colour] * len(verts) if colour is not None else night.shading(b)
        items.append(dict(name='OBJECT%d_%d' % (b * 8, WINDOW_N), surface=geometry.SURFACE_NONE,
                          object=dict(polygons=polys, verts=verts, shading=shading, type=4)))
    return items


def glass_textures(src, fdata):
    """the day textures whose night twins have alpha holes: {day id: (w, h, day BGRA with the night alpha)} and the
    mean day colour of the texels that become holes (R, G, B)"""
    from PIL import Image
    import nfs5_fsh as fsh
    day_q = os.path.join(src, 'tr0.qfs')
    night_q = os.path.join(src, 'trn0.qfs')
    tmap, _extra = tex_map(src)
    # the converter's own texture processing (colour keys become alpha), indexed by texture id
    cn = fsh.converted_textures(night_q)
    cd = fsh.converted_textures(day_q)
    if len(cn) != len(usable(night_q)) or len(cd) != len(usable(day_q)):
        raise SystemExit('--windows: the converted texture lists are not the archives\' directories')
    _h, ed = ea.fsh_dir(fdata)
    by_tag = {e['tag']: e for e in ed}
    clear = lambda b: sum(1 for i in range(3, len(b), 4) if b[i] == 0)
    pairs = []
    for i, (_t, w, h, b) in enumerate(cn):  # night holes beyond the day ones (a day texture may have a few already)
        d = tmap(i)
        if d is None or i < fsh.LANE_PLACEHOLDER_SLOTS:
            continue
        if clear(b) - clear(cd[d][3]) > (w * h) // 100:
            pairs.append((d, i))
    out, acc, cnt = {}, [0, 0, 0], 0
    for d, n in pairs:
        e = by_tag[fsh.index_tag(d)]
        w, h = e['w'], e['h']
        o = e['off'] + 16
        day = bytearray(fdata[o:o + w * h * 4])
        _t, nw, nh, nb = cn[n]
        alpha = Image.frombytes('RGBA', (nw, nh), bytes(nb)).getchannel('A').resize((w, h), Image.NEAREST).tobytes()
        for i in range(w * h):
            if alpha[i] == 0:
                acc[0] += day[i * 4 + 2]; acc[1] += day[i * 4 + 1]; acc[2] += day[i * 4]; cnt += 1
            day[i * 4 + 3] = 0 if alpha[i] == 0 else day[i * 4 + 3]
        out[d] = (w, h, day)
    glass = tuple(int(c / max(1, cnt)) for c in acc)
    return out, glass


def night_textures(src):
    """the night-only textures of trn0.qfs as (w, h, BGRA)"""
    _f, extra = tex_map(src)
    import nfs5_fsh as fsh
    cn = fsh.converted_textures(os.path.join(src, 'trn0.qfs'))
    return [cn[j][1:] for j, _tag in extra]


def fsh_rebuild(data, replace, append):
    """an SHPI with some entries replaced and some appended, as ARGB8888 (the converter's encoding); the others are
    copied as they are. replace: {tag: (w, h, BGRA)}, append: [(tag, w, h, BGRA)]"""
    import nfs5_fsh as fsh
    _size, n, dirid = struct.unpack_from('<II4s', data, 4)
    entries = [struct.unpack_from('<4sI', data, 16 + i * 8) for i in range(n)]
    ends = sorted(o for _t, o in entries) + [len(data)]
    end_of = {o: ends[i + 1] for i, o in enumerate(ends[:-1])}

    def block(tag, w, h, bgra):
        one = fsh.write_fsh([(tag, w, h, bgra)])
        _hh, (e,) = ea.fsh_dir(one)
        return one[e['off']:]
    rows = [(t, block(t.decode('latin1'), *replace[t.decode('latin1')]) if t.decode('latin1') in replace
             else data[o:end_of[o]]) for t, o in entries]
    rows += [(t.encode('latin1'), block(t, w, h, bgra)) for t, w, h, bgra in append]
    out = bytearray((16 + len(rows) * 8 + 15) & ~15)
    for i, (t, blk) in enumerate(rows):
        struct.pack_into('<4sI', out, 16 + i * 8, t, len(out))
        out += blk
        out += bytes((-len(out)) % 16)
    struct.pack_into('<4sII4s', out, 0, b'SHPI', len(out), len(rows), dirid)
    return bytes(out)


SLICE_R, SLICE_DY = 10.0, 3.0   # m: the road's light around a slice (a lamp's pool is 10-17 m across)


def slice_light(src, hyb):
    """NIGHT2: per road slice (vroad) its reference point and the mean day and night shading of the road surface's vertices
    (chunk 4) within SLICE_R across and SLICE_DY up or down: the light under the cars there (a lit wall beside the road
    made a car by a house as bright as the wall)"""
    import numpy as np
    day = frd.read(os.path.join(src, 'tr.frd'))
    per = geometry.SLICES_PER_BLOCK
    rgb = lambda lst: np.array([((c >> 16) & 255, (c >> 8) & 255, c & 255) for c in lst], dtype=float).reshape(-1, 3)
    blocks = []
    for b in range(day.n_blocks):
        v, d, nt = np.array(day.vertices(b), dtype=float).reshape(-1, 3), rgb(day.shading(b)), rgb(hyb.shading(b))
        m = min(len(v), len(d), len(nt))
        road = sorted({i for p in day.polygons(b, 4) for i in p['vertex'] if i < m})   # chunk 4: the road surface
        blocks.append((v[road], d[road], nt[road]))
    rows, last = [], None
    for i in range(day.n_vroad):
        p = np.array(day.vroad(i)['ref'], dtype=float)
        b0 = min(i // per, day.n_blocks - 1)
        sd, sn, n = np.zeros(3), np.zeros(3), 0
        for b in (b0 - 1, b0, b0 + 1):
            v, d, nt = blocks[b % day.n_blocks]
            m = min(len(v), len(d), len(nt))
            if not m:
                continue
            v, d, nt = v[:m], d[:m], nt[:m]
            k = (((v[:, 0] - p[0]) ** 2 + (v[:, 2] - p[2]) ** 2) < SLICE_R * SLICE_R) & (np.abs(v[:, 1] - p[1]) < SLICE_DY)
            sd += d[k].sum(0); sn += nt[k].sum(0); n += int(k.sum())
        if n:
            last = (sd / n, sn / n)
        rows.append((p,) + (last if last else (np.full(3, 255.0), np.full(3, 255.0))))   # none around: the previous slice's
    return rows


def slice_table(src, hyb):
    rows = slice_light(src, hyb)
    out = bytearray(b'SLIC' + struct.pack('<I', len(rows)))
    for p, d, n in rows:
        out += struct.pack('<3f6B2x', *(float(x) for x in p), *(int(min(255, max(0, round(x)))) for x in list(d) + list(n)))
    lit = sum(1 for _p, d, n in rows if n.mean() > 0.8 * d.mean())
    print('slices %d (the cars\' light): night / day mean %.2f, %d slices at 0.8 of the day or more (lamps)' % (
        len(rows), sum(n.mean() / max(d.mean(), 1.0) for _p, d, n in rows) / max(1, len(rows)), lit))
    return bytes(out)


WINDOW_TAGS = ('WIN2', 'WIND')   # NFS4's window planes' night-only texture (Gt3's night-only BEAM is light beams)
WMAP_MAX_SHARE = 0.5   # a night texture cut away over half its texels is no wall with windows (France 0040, Snowy 0025)


def window_colour(src):
    """NIGHT3: a lit window as NFS4 draws it at night: the night-only texture's opaque texels (WIN2, WIND) x the window
    planes' night shading (their mean over every corner), RGB"""
    texs = night_textures(src)
    if len(texs) != 1:
        raise SystemExit('window colour: %d night-only textures (one expected)' % len(texs))
    _w, _h, bgra = texs[0]
    opaque = [i for i in range(0, len(bgra), 4) if bgra[i + 3] >= 128] or list(range(0, len(bgra), 4))
    tex = [sum(bgra[i + 2 - c] for i in opaque) / len(opaque) for c in range(3)]
    night = frd.read(os.path.join(src, 'trn.frd'))
    tmap, _extra = tex_map(src)
    acc, n = [0, 0, 0], 0
    for b in range(night.n_blocks):
        sh = night.shading(b)
        for ch in range(11):
            for p in night.polygons(b, ch):
                if tmap(p['texture_id']) is None:
                    for i in p['vertex']:
                        c = sh[i]
                        acc[0] += (c >> 16) & 255; acc[1] += (c >> 8) & 255; acc[2] += c & 255; n += 1
    df = [a / max(1, n) for a in acc] if n else [255.0, 255.0, 255.0]
    return tuple(int(round(tex[c] * df[c] / 255.0)) for c in range(3)), tex, df, n // 4


def window_maps(src):
    """NIGHT3: [(tag, w, h, BGRA)]: every day wall texture whose night twin cuts window holes, as a window map of its own
    size: the lit window's colour everywhere, alpha 255 on the texels that are holes at night and opaque by day, 0 elsewhere"""
    from PIL import Image
    import nfs5_fsh as fsh
    tmap, _extra = tex_map(src)
    cn = fsh.converted_textures(os.path.join(src, 'trn0.qfs'))
    cd = fsh.converted_textures(os.path.join(src, 'tr0.qfs'))
    colour, tex, df, planes = window_colour(src)
    print('lit windows: colour RGB %s (night-only texture %s x the %d planes\' night shading %s)' % (
        colour, tuple(int(x) for x in tex), planes, tuple(int(x) for x in df)))
    out = []
    for i, (_t, w, h, b) in enumerate(cn):
        d = tmap(i)
        if d is None or i < fsh.LANE_PLACEHOLDER_SLOTS:
            continue
        _dt, dw, dh, db = cd[d]
        alpha = Image.frombytes('RGBA', (w, h), bytes(b)).getchannel('A')
        if (w, h) != (dw, dh):
            alpha = alpha.resize((dw, dh), Image.NEAREST)
        alpha = alpha.tobytes()
        n = dw * dh
        new = [k for k in range(n) if alpha[k] == 0 and db[k * 4 + 3] != 0]
        gained = sum(1 for k in range(n) if alpha[k] == 0) - sum(1 for k in range(n) if db[k * 4 + 3] == 0)
        if len(new) <= n // 100 or gained <= n // 100:     # Germany 0067: the same fence, upside down at night
            continue
        if len(new) > n * WMAP_MAX_SHARE:
            print('   %s: %d of %d texels cut away at night: no windows, left out' % (fsh.index_tag(d), len(new), n))
            continue
        m = bytearray(bytes((colour[2], colour[1], colour[0], 0)) * n)
        for k in new:
            m[k * 4 + 3] = 255
        out.append((fsh.index_tag(d), dw, dh, bytes(m)))
    print('lit windows: %d wall textures: %s' % (len(out), ' '.join('%s (%d)' % (t, sum(1 for k in range(3, len(m), 4) if m[k]))
                                                                  for t, _w, _h, m in out)))
    return out


def wmap_chunk(src):
    """'WMAP', u32 n, n x { char tag[4], u16 w, u16 h, w x h BGRA }"""
    maps = window_maps(src)
    out = bytearray(b'WMAP' + struct.pack('<I', len(maps)))
    for tag, w, h, m in maps:
        out += tag.encode('latin1')[:4].ljust(4, b'\0') + struct.pack('<2H', w, h) + m
    return bytes(out)


def sidecar_chunks(blob):
    """a sidecar's header, parts and colours, then its chunks after them: (head, [(tag, bytes)])"""
    if blob[:4] != b'NCL1':
        raise SystemExit('no NCL1 sidecar')
    parts, total = struct.unpack_from('<2I', blob, 4)
    at = 16 + parts * 8 + total * 4
    head, chunks = blob[:at], []
    while at + 8 <= len(blob):
        tag, n = blob[at:at + 4], struct.unpack_from('<I', blob, at + 4)[0]
        if tag == b'SLIC':
            end = at + 8 + n * 20
        elif tag == b'WMAP':
            end = at + 8
            for _i in range(n):
                w, h = struct.unpack_from('<2H', blob, end + 4)
                end += 8 + w * h * 4
        else:
            raise SystemExit('unknown sidecar chunk %r at %d' % (tag, at))
        if end > len(blob):
            raise SystemExit('sidecar chunk %r cut short' % tag)
        chunks.append((tag, blob[at:end]))
        at = end
    return head, chunks


def write_sidecar(out, blob):
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if os.path.exists(out):
        os.remove(out)                      # never through a hard link
    with open(out, 'wb') as f:
        f.write(blob)
    print('wrote %s (%d bytes)' % (out, len(blob)))


def df_parts(path):
    """[(article, part index, type byte, bytes)] of every df part, in the archive's table order (the runtime's order)"""
    k = crp_reader.read(path)
    out = []
    for a in range(k.n_articles):
        for j, p in enumerate(k.parts(a)):
            if p['tag'] == 'df':
                out.append((a, j, p['type_byte'], k.data[p['data']:p['data'] + p['length']]))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('track', help='NFS4 track folder name (Germany, Coastal, ...)')
    ap.add_argument('--crp', help='the installed CRP to match (default <PC>/GameData/Track/<dir>.crp)')
    ap.add_argument('--out', default=os.path.join(os.path.dirname(__file__), '..', 'out', 'night', 'GameData', 'Track'))
    ap.add_argument('--scratch', default=os.path.join(os.path.dirname(__file__), '..', 'out', 'night', 'scratch'))
    ap.add_argument('--reference', help='also build the pure night CRP here (<dir>/GameData/Track/<dir>.crp)')
    ap.add_argument('--synthetic', action='store_true', help='a track without trn.frd: a generated night (see synthetic_track)')
    ap.add_argument('--windows', action='store_true', help='prototype: the night-only polygons as extra articles (see above)')
    ap.add_argument('--slices', action='store_true', help='only (re)write the slice table (NIGHT2) of the sidecar in --out')
    ap.add_argument('--wmap', action='store_true', help='only (re)write the lit window maps (NIGHT3) of the sidecar in --out')
    a = ap.parse_args()
    name = a.track
    src = os.path.join(HS, name)
    directory = ct.track_directory(name)
    synthetic = not os.path.exists(os.path.join(src, 'trn.frd'))
    if synthetic and not a.synthetic:
        raise SystemExit('%s has no trn.frd (NFS4 has no night for it): --synthetic makes one' % name)
    if synthetic and (a.windows or a.reference):
        raise SystemExit('--windows / --reference need an NFS4 night (trn.frd)')
    installed = a.crp or os.path.join(PC, 'GameData', 'Track', '%s.crp' % directory)

    if a.slices or a.wmap:                  # NIGHT2 / NIGHT3: one chunk of a sidecar made before, the others kept
        out = os.path.join(a.out, '%s.ncl' % directory)
        head, chunks = sidecar_chunks(open(out, 'rb').read())
        have = dict(chunks)
        if a.slices:
            hyb, _extra = synthetic_track(src, Stats()) if synthetic else hybrid_track(src, Stats())
            have[b'SLIC'] = slice_table(src, hyb)
        if a.wmap:
            if synthetic or not any(t in WINDOW_TAGS for _j, t in tex_map(src)[1]):
                raise SystemExit('%s: NFS4 has no night-only window texture here: no lit windows' % name)
            have[b'WMAP'] = wmap_chunk(src)
        write_sidecar(out, head + b''.join(have[t] for t in (b'SLIC', b'WMAP') if t in have))
        return

    # 1. the day CRP, as the converter builds it for the install
    day_root = os.path.join(a.scratch, 'day')
    day_crp = ct.convert_crp_only(name, day_root)
    same = open(day_crp, 'rb').read() == open(installed, 'rb').read()
    print('day CRP %s: %s the installed %s' % (day_crp, 'byte-equal to' if same else 'DIFFERENT from', installed))

    windows = night_windows = ()
    real_cutout = geometry.cutout_texture_ids
    if a.windows:
        import nfs5_fsh as fsh
        day_fsh = os.path.join(os.path.dirname(installed), '%s.fsh' % directory)
        fdata = ea.load_maybe_qfs(day_fsh)
        _h, fe = ea.fsh_dir(fdata)
        tex_id = len(fe)
        texs = night_textures(src)
        if len(texs) != 1:
            raise SystemExit('--windows: %d night-only textures (one expected)' % len(texs))
        glass, glass_rgb = glass_textures(src, fdata)
        w, h, bgra = texs[0]
        w2, h2, bgra2 = fsh.ensure_square_pot(w, h, bgra)
        win_rgb = [sum(bgra2[i + 2 - c] for i in range(0, len(bgra2), 4)) / (len(bgra2) // 4) for c in range(3)]
        df = [min(255, int(glass_rgb[c] * 255 / max(1.0, win_rgb[c]))) for c in range(3)]
        day_colour = 0xFF000000 | df[0] << 16 | df[1] << 8 | df[2]
        windows = window_objects(src, tex_id, day_colour)
        night_windows = window_objects(src, tex_id)
        os.makedirs(a.out, exist_ok=True)
        out_fsh = os.path.join(a.out, '%s.fsh' % directory)
        if os.path.exists(out_fsh):
            os.remove(out_fsh)
        open(out_fsh, 'wb').write(fsh_rebuild(fdata, {fsh.index_tag(d): v for d, v in glass.items()},
                                              [(fsh.index_tag(tex_id), w2, h2, bytearray(bgra2))]))
        holey = set(glass)
        geometry.cutout_texture_ids = lambda *a_, **k_: set(real_cutout(*a_, **k_)) | holey
        win_crp = os.path.join(a.out, '%s.crp' % directory)
        if os.path.exists(win_crp):
            os.remove(win_crp)
        atmo, _src = ct.atmosphere.atmosphere_for(directory, src, frd.read(os.path.join(src, 'tr.frd')).n_vroad)
        tinted = any(tuple(k.light_tint) != (1.0, 1.0, 1.0) for k in atmo.keys)
        geometry.convert(src, win_crp, ct.TEMPLATE_CRP, name=directory, extra_objects=windows,
                         light_tint=(lambda s_: ct.atmosphere.tint_at(atmo, s_)) if tinted else None)
        print('windows: %d articles, %d polygons, texture %s, day glass RGB %s (df %s); %d wall textures with the night '
              'alpha: %s' % (len(windows), sum(len(x['object']['polygons']) for x in windows), fsh.index_tag(tex_id),
                             glass_rgb, df, len(glass), ' '.join(fsh.index_tag(d) for d in sorted(glass))))
        print('   day CRP + windows %s, FSH %s' % (win_crp, out_fsh))
        installed = win_crp

    # 2. the same build from the day geometry with the night shading (no day atmosphere tint)
    st = Stats()
    hyb, extra = synthetic_track(src, st) if synthetic else hybrid_track(src, st)
    real_read = frd.read
    day_frd = os.path.normcase(os.path.abspath(os.path.join(src, 'tr.frd')))
    frd.read = lambda p: hyb if os.path.normcase(os.path.abspath(p)) == day_frd else real_read(p)
    try:
        night_root = os.path.join(a.scratch, 'nightcol', 'GameData', 'Track')
        os.makedirs(night_root, exist_ok=True)
        night_crp = os.path.join(night_root, '%s.crp' % directory)
        geometry.convert(src, night_crp, ct.TEMPLATE_CRP, name=directory, night=False, light_tint=None,
                         extra_objects=night_windows)
    finally:
        frd.read = real_read
        geometry.cutout_texture_ids = real_cutout
    for k in sorted(st):
        print('   %-28s %d' % (k, st[k]))
    print('   night-only textures: %s' % ', '.join('%d %s' % e for e in extra))

    # 3. the sidecar: the installed CRP's df parts in order, each with the night twin's colours
    inst, night_p = df_parts(installed), df_parts(night_crp)
    if [(x[0], x[1], len(x[3])) for x in inst] != [(x[0], x[1], len(x[3])) for x in night_p]:
        raise SystemExit('the df layout of the installed CRP and of the night build differ: rebuild from the same converter')
    changed = sum(1 for x, y in zip(inst, night_p) if x[3] != y[3])
    lum = lambda b: sum(b[i + 2] * 0.299 + b[i + 1] * 0.587 + b[i] * 0.114 for i in range(0, len(b), 4)) / max(1, len(b) // 4)
    total = sum(len(x[3]) // 4 for x in inst)
    print('df parts %d, colours %d, parts with night colours %d; mean luminance day %.1f night %.1f' % (
        len(inst), total, changed, sum(lum(x[3]) * len(x[3]) for x in inst) / (4 * total),
        sum(lum(y[3]) * len(y[3]) for y in night_p) / (4 * total)))
    os.makedirs(a.out, exist_ok=True)
    out = os.path.join(a.out, '%s.ncl' % directory)
    blob = bytearray(b'NCL1' + struct.pack('<3I', len(inst), total, 0))
    for x in inst:
        blob += struct.pack('<2I', len(x[3]) // 4, zlib.crc32(x[3]) & 0xFFFFFFFF)
    for y in night_p:
        blob += y[3]
    lit = b''
    if not synthetic and not a.windows and any(t in WINDOW_TAGS for _j, t in extra):
        lit = wmap_chunk(src)               # NIGHT3: the lit windows (Gt3's night-only BEAM is no window)
    write_sidecar(out, bytes(blob) + slice_table(src, hyb) + lit)

    # 4. optional: the pure night CRP as the converter's night build makes it (reference shots only, never installed)
    if a.reference:
        keep = set(ct.NIGHT_TRACKS)
        ct.NIGHT_TRACKS.clear(); ct.NIGHT_TRACKS.add(name.lower())
        try:
            ref = ct.convert_crp_only(name, a.reference)
        finally:
            ct.NIGHT_TRACKS.clear(); ct.NIGHT_TRACKS.update(keep)
        print('reference night CRP: %s' % ref)
    return 0


if __name__ == '__main__':
    sys.exit(main())
