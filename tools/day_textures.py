"""NIGHT4 (user 2026-12-18): day versions of a night track's night-painted textures, and its night backdrop, for the
"24 hours" mode.

A stock Monte Carlo track paints its night into the textures of its self-lit materials (the CRP materials "FullAmbient"):
lit windows on dark towers, hotel fronts under lanterns, shop windows, neon signs, light cones of wall lamps, lamp globes.
By day those would still glow. This makes a day version of each (recipes below, the stock texture's alpha kept) and writes
them into the track's sidecar (tools/day_colours.py) as the DMAP chunk: the renderer takes the day texture for the stock one
by 1 - the night (runtime/web/r_web.c night maps, mode 1; renderer.ts shade_), lit like the texture. Also the WMAP chunk:
the stock night backdrop (Sky/<Track>.fsh `horz`), which the renderer lays over the day backdrop of Sky/<track>_day.fsh
(tools/day_sky.py) by the night, emissive like NIGHT3's lit windows.

Recipes (numpy, per texture; the textures tile, so every blur wraps):
  tower    dark towers with lit windows: the panes (the darkest level) day glass, the frames and floors (the next level)
           a light facade of the frames' own hue, the lit windows glass
  glass    lit (bright and warm) panes -> day glass (dark blue-grey, a little sky at the top, the pane's detail kept)
  flatten  the light of the lamps off the walls: the texture over its own blurred light, times the light's median
  shop     shop windows: the lit displays dimmed under a pale reflection of the sky
  neon     neon off: the white cores pale tubes of their colour, the coloured halo the sign's background
  lamp     lamp globes off: the brightest blobs frosted grey glass
  decast   floodlit gold: the colour cast taken out (white balance toward neutral)

Rainy day (the default; user 2026-12-18: "a rainy day: heavy fog, a dark sky, the track darker, the windows lit"): the
clear day version RAIN_DIM darker crossfaded with the night texture: RAIN_NIGHT of the night everywhere, all of it where
the night is lit (bright, a smooth ramp: windows, displays, lamps and the cores of their cones). Two whole pictures
crossfaded, so no blotches where an op and a mask disagree. The sidecar's flags get bit 1 (runtime/pu_night.c: the rain,
the fog, the darker day). --clear: the clear day (every light out, bit 1 cleared).

    python tools/day_textures.py monaco3 [--clear] [--preview <png>] [--ncl <sidecar>] [--out <dir>] [--mod <dir>]

The sidecar is rewritten remove-then-write (its WMAP / DMAP chunks replaced, the rest kept) in --out, and copied into
--mod (the web's mod layer) the same way.
"""
import argparse, os, struct, sys

import numpy as np
from PIL import Image, ImageDraw

PC = os.environ.get('NFS5_PC', 'M:/Games/nfspu_nglide')
DATA = os.environ.get('NFS5_DATA', 'M:/Games/nfs5_clean')
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PC, '_mod', 'tools', 'track'))
import ea_refpack          # noqa: E402
import nfs5_crp            # noqa: E402

OUT = 'M:/Games/nfs5-track-tools/work/build/night/GameData/Track'
GLASS_DARK = np.array([50.0, 60.0, 76.0])
GLASS_SKY = np.array([112.0, 128.0, 148.0])
REFLECT = np.array([150.0, 165.0, 182.0])
FROST = np.array([168.0, 170.0, 168.0])

# the recipes of Monte Carlo 3's self-lit textures (the others stay): a list of (op, params)
R_SHOP = [('flatten', dict(s=0.8, div=10, down=True)), ('shop', dict(thr=120))]
F_POOL = ('pools', {})                                       # the lamps' cones and pools on a wall
RAIN_DIM = 0.85                                              # a rainy day: the clear day's picture this much darker
RAIN_NIGHT = 0.4                                             # and this much of the night everywhere
RAIN_LIT = (100.0, 175.0)                                    # all of the night where it is this bright (a smooth ramp)
RECIPES = {
    'bld1': [('tower', {})], 'bld2': [('tower', {})], 'bld3': [('tower', {})], 'bld4': [('tower', {})],
    'bld5': [('tower', {})], 'bld8': [('tower', {})],
    'win1': [('glass', dict(thr=70, warm=0))], 'win4': [('glass', dict(thr=70, warm=0))],
    'htl1': [('glass', dict(thr=110, warm=20)), ('lamp', dict(thr=215)), F_POOL],
    'htl2': [('glass', dict(thr=110, warm=20)), ('lamp', dict(thr=215)), F_POOL],
    'htl3': [('glass', dict(thr=110, warm=20)), ('lamp', dict(thr=215)), F_POOL],
    'htl4': [('glass', dict(thr=110, warm=20)), ('lamp', dict(thr=215)), F_POOL],
    'htl5': [('glass', dict(thr=110, warm=20)), ('lamp', dict(thr=215)), F_POOL],
    'casa': [('decast', dict(k=0.5)), F_POOL],
    'casc': [('decast', dict(k=0.6)), F_POOL],
    'casb': [('decast', dict(k=0.5))], 'casd': [('decast', dict(k=0.6))],
    'gnbf': R_SHOP, 'gnbg': R_SHOP, 'gnbl': R_SHOP, 'gnbm': R_SHOP, 'wbca': R_SHOP, 'wbcb': R_SHOP, 'wbcc': R_SHOP,
    'wwaa': R_SHOP, 'wwag': R_SHOP, 'wwba': R_SHOP, 'wwbb': R_SHOP, 'wwbe': R_SHOP, 'wwbf': R_SHOP, 'wwbg': R_SHOP,
    'wwbh': R_SHOP,
    'shp1': [('flatten', dict(s=1.0)), ('shop', dict(thr=140))], 'shp2': [('flatten', dict(s=1.0)), ('shop', dict(thr=140))],
    'shp3': [('flatten', dict(s=1.0)), ('shop', dict(thr=140))], 'shp4': [('flatten', dict(s=1.0)), ('shop', dict(thr=140))],
    'shp5': [('pools', dict(win=0.35)), ('lamp', dict(thr=200)), ('pools', dict(win=0.35))],
    'shp6': [('glass', dict(thr=110, warm=20)), ('lamp', dict(thr=200)), F_POOL],
    'shp7': [('lamp', dict(thr=235)), F_POOL, F_POOL],
    'shp8': [('pools', dict(win=0.45)), ('pools', dict(win=0.45)), ('glass', dict(thr=110, warm=10))],
    'neo1': [('neon', {})], 'neo2': [('neon', {})], 'neo4': [('neon', {})], 'neo5': [('neon', {})], 'neo6': [('neon', {})],
    'lyte': [('lamp', dict(thr=0))], 'ovre': [('lamp', dict(thr=0))],
    'trl1': [('glass', dict(thr=150, warm=-255, frost=True))], 'trl2': [('glass', dict(thr=150, warm=-255, frost=True))],
    'trl5': [('glass', dict(thr=150, warm=-255, frost=True))], 'trl4': [('lamp', dict(thr=180))],
    'inlp': [('glass', dict(thr=140, warm=-255, frost=True))],
    # Monte Carlo 1, 2, 4, 5 (their textures in monaco5.fsh)
    'lux1': [('glass', dict(thr=70, warm=12)), ('pools', dict(win=0.3))],
    'lux2': [('glass', dict(thr=70, warm=12)), ('pools', dict(win=0.3))],
    'lux3': [('glass', dict(thr=70, warm=12)), ('pools', dict(win=0.3))],
    'lux4': [('glass', dict(thr=50, warm=5))],
    'lux5': [('pools', dict(win=0.35))],
    'lux6': [('glass', dict(thr=70, warm=12)), ('pools', dict(win=0.3))],
    'lux7': [('glass', dict(thr=70, warm=12)), ('pools', dict(win=0.3))],
    'lux8': [('glass', dict(thr=70, warm=12)), ('pools', dict(win=0.3))],
    'wbcd': R_SHOP, 'wbce': R_SHOP, 'wbcf': R_SHOP, 'wbcg': R_SHOP, 'wbch': R_SHOP, 'wwwc': R_SHOP, 'wwwd': R_SHOP,
    'win5': [('glass', dict(thr=70, warm=0))],
}


# ---------------------------------------------------------------- helpers ---

def lum(c):
    return c[..., 0] * 0.299 + c[..., 1] * 0.587 + c[..., 2] * 0.114


def blur(x, s):
    """a gaussian of sigma s pixels that wraps (the textures tile); x 2-D or 3-D"""
    if s <= 0:
        return x
    h, w = x.shape[:2]
    fy = np.fft.fftfreq(h)[:, None]
    fx = np.fft.fftfreq(w)[None, :]
    g = np.exp(-2.0 * (np.pi * s) ** 2 * (fx ** 2 + fy ** 2))
    if x.ndim == 2:
        return np.real(np.fft.ifft2(np.fft.fft2(x) * g))
    return np.stack([np.real(np.fft.ifft2(np.fft.fft2(x[..., k]) * g)) for k in range(x.shape[2])], axis=-1)


def lit_mask(c, thr, warm):
    L = lum(c)
    m = (L > thr) & ((c[..., 0] - c[..., 2]) > warm)
    m = blur(m.astype(np.float64), 0.6)
    return np.clip(m * 1.6, 0, 1)


def day_glass(c, m, frost=False):
    h, w = c.shape[:2]
    L = lum(c)
    detail = (L - blur(L, 1.5)) * 0.25
    v = np.linspace(1.0, 0.0, h)[:, None]                          # a little sky at the top of the texture's panes
    v = np.clip(0.35 + 0.4 * v + blur(np.random.default_rng(h * 31 + w).random((h, w)), 2.0) * 0.6 - 0.3, 0, 1)
    if frost:
        g = FROST[None, None, :] * (0.92 + 0.08 * v[..., None])
    else:
        g = GLASS_DARK * (1 - v[..., None]) + GLASS_SKY * v[..., None]
    g = g + detail[..., None]
    return c * (1 - m[..., None]) + g * m[..., None]


# ---------------------------------------------------------------- recipes ---

def op_tower(c, a):
    L = lum(c)
    pane, frame = np.percentile(L, 25), np.percentile(L, 75)
    frame = max(frame, pane + 4.0)
    lit = lit_mask(c, max(frame + 12.0, 50.0), -255)
    wall = np.clip((L - pane - 1.0) / (frame - pane), 0, 1) * (1 - lit)
    fr = (L > frame - 1) & (lit < 0.1)
    hue = c[fr].mean(axis=0) if fr.any() else np.array([40.0, 40.0, 40.0])
    hue = hue / max(lum(hue[None, :])[0], 1.0)
    facade = hue * 178.0
    facade = facade * 0.6 + np.array([180.0, 176.0, 168.0]) * 0.4
    detail = np.clip((L - blur(L, 2.0)) * 1.2, -30, 30) * (1 - lit)
    g = day_glass(np.zeros_like(c), np.ones(L.shape))
    out = g * (1 - wall[..., None]) + (facade + detail[..., None]) * wall[..., None]
    return out


def op_glass(c, a, thr, warm, frost=False):
    return day_glass(c, lit_mask(c, thr, warm), frost)


def op_flatten(c, a, s, div=7.0, down=False):
    """down: only the lit pools darken (the rest keeps its own light)"""
    h, w = c.shape[:2]
    L = lum(c) + 4.0
    il = blur(L, max(h, w) / div)
    target = np.percentile(il, 45)
    r = np.clip((target / il) ** s, 0.3, 3.0)
    if down:
        r = np.minimum(r, 1.0)
    return c * r[..., None]


def op_pools(c, a, win=0.2, pct=35.0, s=1.0):
    """the lamps' cones and pools: smooth light above the wall's own level (per row, a low percentile of the columns
    around) darkened to it; sharp detail (frames, ornaments) is spared"""
    from numpy.lib.stride_tricks import sliding_window_view
    h, w = c.shape[:2]
    L = lum(c)
    Ls = blur(L, 2.5)
    k = max(4, int(w * win))
    pad = np.concatenate([Ls[:, -k:], Ls, Ls[:, :k]], axis=1)
    base = np.percentile(sliding_window_view(pad, 2 * k + 1, axis=1), pct, axis=2)[:, :w]
    base = blur(base, 3.0)
    smooth = blur(1 - np.clip(np.abs(L - blur(L, 1.2)) / 14.0, 0, 1), 2.0)
    r = np.clip((base + 4.0) / (Ls + 4.0), 0.2, 1.0) ** s
    r = 1 - (1 - r) * smooth
    return c * r[..., None]


def op_shop(c, a, thr):
    L = lum(c)
    m = blur((L > thr).astype(np.float64), 1.0)
    m = np.clip(m * 1.4, 0, 1)
    dim = c * 0.55 * 0.65 + REFLECT * 0.35
    return c * (1 - m[..., None]) + dim * m[..., None]


def op_neon(c, a):
    L = lum(c)
    mx, mn = c.max(axis=-1), c.min(axis=-1)
    sat = (mx - mn) / np.maximum(mx, 1)
    core = np.clip((L - 170.0) / 50.0, 0, 1)
    halo = np.clip((L - 45.0) / 60.0, 0, 1) * (1 - core) * np.clip(sat * 2.0, 0, 1)
    bgm = (L < 45) & ((a > 128) if a is not None else True)
    bg = np.median(c[bgm], axis=0) if bgm.sum() > 16 else np.array([46.0, 46.0, 50.0])
    hue = blur(c * (halo + core)[..., None], 1.5) / np.maximum(blur(halo + core, 1.5), 1e-3)[..., None]
    tube = hue / np.maximum(lum(hue), 1.0)[..., None] * 120.0 * 0.6 + 150.0 * 0.4
    out = c * (1 - halo - core)[..., None] + bg * halo[..., None] + tube * core[..., None]
    return out


def op_lamp(c, a, thr):
    L = lum(c)
    if thr <= 0:
        m = np.ones(L.shape)
    else:
        m = np.clip((L - thr) / 30.0, 0, 1)
        m = np.clip(blur(m, 1.0) * 1.5, 0, 1)
    detail = (L - blur(L, 1.5)) * 0.2
    g = FROST * 0.85 + detail[..., None]
    return c * (1 - m[..., None]) + g * m[..., None]


def op_decast(c, a, k):
    m = c.reshape(-1, 3).mean(axis=0)
    gain = lum(m[None, :])[0] / np.maximum(m, 1.0)
    return c * (1 + (gain - 1) * k)[None, None, :]


OPS = dict(tower=op_tower, glass=op_glass, flatten=op_flatten, pools=op_pools, shop=op_shop, neon=op_neon, lamp=op_lamp,
           decast=op_decast)


def day_of(rgba, recipe, rain=False):
    c = rgba[..., :3].astype(np.float64)
    a = rgba[..., 3]
    for name, kw in recipe:
        c = OPS[name](c, a, **kw)
    if rain:
        n = rgba[..., :3].astype(np.float64)
        t = np.clip((blur(lum(n), 0.7) - RAIN_LIT[0]) / (RAIN_LIT[1] - RAIN_LIT[0]), 0, 1)
        m = (RAIN_NIGHT + (1 - RAIN_NIGHT) * t * t * (3 - 2 * t))[..., None]
        c = c * RAIN_DIM * (1 - m) + n * m
    out = rgba.copy()
    out[..., :3] = np.clip(c, 0, 255).astype(np.uint8)
    return out


# ---------------------------------------------------------------- files ---

def fsh_textures(path):
    b = open(path, 'rb').read()
    if (b[0] & 0xFE) == 0x10 and b[1] == 0xFB:
        b = ea_refpack.refpack_decompress(b)
    if b[:4] != b'SHPI':
        raise SystemExit('%s: not an FSH' % path)
    n = struct.unpack_from('<I', b, 8)[0]
    out = {}
    for i in range(n):
        tag = b[16 + i * 8:20 + i * 8].decode('latin1')
        off = struct.unpack_from('<I', b, 20 + i * 8)[0]
        w, h = struct.unpack_from('<HH', b, off + 4)
        if b[off] == 0x7D:
            out[tag] = np.frombuffer(b, np.uint8, w * h * 4, off + 16).reshape(h, w, 4)[..., [2, 1, 0, 3]].copy()
    return out


def find(name, sub):
    for root in (os.path.join(ROOT, 'out', 'mod'), DATA):
        d = os.path.join(root, 'GameData', 'Track', *sub)
        if os.path.isdir(d):
            for f in os.listdir(d):
                if f.lower() == name.lower():
                    return os.path.join(d, f)
    raise SystemExit('no %s' % name)


def chunk(tag, maps):
    out = bytearray(tag + struct.pack('<I', len(maps)))
    for t, rgba in maps:
        h, w = rgba.shape[:2]
        out += t.encode('latin1') + struct.pack('<HH', w, h) + rgba[..., [2, 1, 0, 3]].tobytes()
    return bytes(out)


def slic_roofs(block, crp):
    """the SLIC rows' first pad byte: how much of the road about the slice is under a roof (the tunnel: no rain there,
    runtime/pu_night.c), 255 = all; five points 1.2 m over the slice's centre and 3 m around it, a triangle above them
    within 60 m (tools/day_colours.py occluded)"""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import day_colours as dc
    n = struct.unpack_from('<I', block, 4)[0]
    c = np.array([struct.unpack_from('<3f', block, 8 + i * 20) for i in range(n)])
    _, tris = dc.read_parts(dc.crp_reader.read(crp))
    offs = np.array([[0, 1.2, 0], [3, 1.2, 0], [-3, 1.2, 0], [0, 1.2, 3], [0, 1.2, -3]])
    pts = (c[:, None, :] + offs[None]).reshape(-1, 3)
    roof = dc.occluded(pts, tris, np.array([0.0, 1.0, 0.0])).reshape(n, len(offs)).mean(1)
    out = bytearray(block)
    for i in range(n):
        out[8 + i * 20 + 18] = int(round(roof[i] * 255))
    return bytes(out), roof


def rewrite_sidecar(path, new_chunks, rain=False, crp=None):
    s = open(path, 'rb').read()
    if s[:4] != b'NCL1':
        raise SystemExit('%s: not a sidecar' % path)
    parts, cols, flags = struct.unpack_from('<3I', s, 4)
    body = 16 + parts * 8 + cols * 4
    keep = bytearray(s[:body])
    struct.pack_into('<I', keep, 12, (flags | 2) if rain else (flags & ~2))
    at = body
    while at + 8 <= len(s):
        tag, n = s[at:at + 4], struct.unpack_from('<I', s, at + 4)[0]
        if tag == b'SLIC':
            end = at + 8 + n * 20
        elif tag in (b'WMAP', b'DMAP'):
            end = at + 8
            for _ in range(n):
                w, h = struct.unpack_from('<HH', s, end + 4)
                end += 8 + w * h * 4
        else:
            raise SystemExit('%s: unknown chunk %r' % (path, tag))
        if tag == b'SLIC':
            blk = s[at:end]
            if crp:
                blk, roof = slic_roofs(blk, crp)
                cov = [i for i, r in enumerate(roof) if r >= 0.5]
                print('slices under a roof (no rain): %d of %d %s' % (len(cov), len(roof), cov))
            keep += blk
        at = end
    for c in new_chunks:
        keep += c
    return bytes(keep), flags


def write(path, data):
    if os.path.exists(path):
        os.remove(path)
    with open(path, 'wb') as f:
        f.write(data)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('track')
    ap.add_argument('--out', default=OUT)
    ap.add_argument('--mod', default=os.path.join(ROOT, 'out', 'mod', 'GameData', 'Track'))
    ap.add_argument('--preview')
    ap.add_argument('--only', help='comma list of tags (tests)')
    ap.add_argument('--clear', action='store_true', help='the clear day (every light out) instead of the rainy one')
    a = ap.parse_args()
    tex = {}
    for name in [a.track] + ['monaco5', 'monaco3', 'monaco1']:
        try:
            for t, im in fsh_textures(find(name + '.fsh', ())).items():
                tex.setdefault(t, im)
        except SystemExit:
            pass
    k = nfs5_crp.read(find(a.track + '.crp', ()))
    selflit = sorted(set(m['fsh_tag'] for m in k.misc() if m['tag'] == 'mt' and m['desc'].startswith('FullAmb')))
    rain = not a.clear
    tags = [t for t in selflit if t in RECIPES and t in tex]
    if a.only:
        tags = [t for t in tags if t in a.only.split(',')]
    maps = [(t, day_of(tex[t], RECIPES[t], rain)) for t in tags]
    kept = [t for t in selflit if t not in tags]
    night = fsh_textures(find(a.track + '.fsh', ('Sky',)))['horz'].copy()
    night[..., 3] = 255
    ncl = os.path.join(a.out, a.track + '.ncl')
    # a rainy day keeps the track's own (night) sky: its backdrop is the stock one, no night map over a day one
    chunks = [chunk(b'DMAP', maps)] if rain else [chunk(b'WMAP', [('horz', night)]), chunk(b'DMAP', maps)]
    data, flags = rewrite_sidecar(ncl, chunks, rain,
                                  find(a.track + '.crp', ()))
    if not flags & 1:
        raise SystemExit('%s: not a day sidecar (flags %d)' % (ncl, flags))
    write(ncl, data)
    if a.mod:
        write(os.path.join(a.mod, a.track + '.ncl'), data)
    print('%s: %s day: %d self-lit textures, %d day versions, %d kept (%s); the night backdrop %dx%d; sidecar %d bytes'
          % (a.track, 'rainy' if rain else 'clear', len(selflit), len(maps), len(kept), ' '.join(kept), night.shape[1],
             night.shape[0], len(data)))
    if a.preview:
        S, C = 128, 6
        rows = (len(maps) + C - 1) // C
        sh = Image.new('RGB', (C * 2 * S, rows * (S + 12)), (40, 0, 40))
        d = ImageDraw.Draw(sh)
        for i, (t, day) in enumerate(maps):
            x, y = (i % C) * 2 * S, (i // C) * (S + 12)
            for j, im in enumerate((tex[t], day)):
                p = Image.fromarray(im, 'RGBA')
                bg = Image.new('RGBA', p.size, (255, 0, 255, 255))
                bg.alpha_composite(p)
                q = bg.convert('RGB').resize((S, S if im.shape[0] == im.shape[1] else max(8, S * im.shape[0] // im.shape[1])))
                sh.paste(q, (x + j * S, y + 12))
            d.text((x + 2, y), t, fill=(255, 255, 255))
        sh.save(a.preview)


if __name__ == '__main__':
    main()
