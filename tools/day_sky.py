"""NIGHT4 (user 2026-12-18): the day sky of a night track (Monte Carlo) in the "24 hours" mode.

A night track's sky (Sky/<Track>.bin / .fsh / .txt) is a dark dome without fog, and its backdrop (the `horz` texture of
the .fsh, on the horizon ring the .bin lays out) is the night: a hillside town's lights over a black sea. The runtime
(runtime/pu_night.c pu_file_redirect) reads Sky/<track>_day.<ext> in place of the night sky in a "24 hours" race where
there is one, else the day sky NIGHT4_SKY (default Atlantic). This writes:

  <track>_day.bin  the day sky's .bin (dome, fog colour, sun) with the night sky's horizon ring (+04 angle, +08
                   tint rotation, +0C columns, +10 rows, +14 bottom, +18 top, +1C the 16 slots): the backdrop sits where
                   the track's own does; its fog keys along the track (+1A5C and the older table at +1DC, slice numbers of
                   the day track, whose fog banks would fall anywhere on this one) all at their thinnest: an even haze;
  <track>_day.fsh  the day sky's .fsh with a day backdrop as `horz` (SCALE x the night one, ARGB8888 without mips):
                   the night backdrop's outline (its alpha: the hill and the sea), a made town on the hill where the night
                   has its lights (rows of small pastel houses with roofs and windows, taller blocks on the waterfront,
                   trees, rock at the top), a hazy blue sea with the town's reflection; the hill softened (a blur, its
                   fine contrast lowered) and under the day sky's haze, as far away as it is; the
                   panels the ring repeats tile (a noise that repeats every panel, houses wrapped in the last panel).

Rainy day (the default; user 2026-12-18): first Autobahn's sky with rain keys; then "at night the original's atmosphere
broke (fast clouds, no smooth gradient): fog the sky, the backdrop and the track instead". So a rainy day writes nothing
(the track keeps its own sky; runtime/pu_lemans.c fogs it by the hour, runtime/pu_night.c makes the rain) and takes the
clear day's files away. --clear: the clear day below (Atlantic, the fog keys evened).

The backdrop carries a mark the renderer finds it by (the lowest blue bit of row 0's first 32 texels spells NHZ4; the sky's
textures come without a name). The .txt stays the day sky's (pu_file_redirect falls back to it). The night backdrop goes into the track's sidecar as the
WMAP `horz` map (tools/day_textures.py): by night the renderer lays the stock town's lights over the day backdrop.

    python tools/day_sky.py monaco3 [--clear] [--sky <Sky>] [--rain R] [--out <dir>] [--preview <png>] [--seed N]

Read from <mod>/GameData/Track/Sky (the web's mod layer) first, then <data>. Written remove-then-write.
"""
import argparse, os, struct, sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

DATA = os.environ.get('NFS5_DATA', 'M:/Games/nfs5_clean')
MOD = os.environ.get('NFS5_MOD', os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'out', 'mod'))
OUT = 'M:/Games/nfs5-track-tools/work/build/night/GameData/Track/Sky'
SCALE = 4
PANEL = 64                      # the night backdrop's panel width (4 columns, 1 row)
HAZE = np.array([176.0, 200.0, 224.0])
HAZE_K = 0.26                   # the hill's haze at the shore (+0.12 at the top)
SOFT, SOFT_K = 2.4, 0.5         # the hill's blur (px of the x4 backdrop) and what is left of its fine contrast


def sky_file(name):
    for root in (MOD, DATA):
        d = os.path.join(root, 'GameData', 'Track', 'Sky')
        if not os.path.isdir(d):
            continue
        for f in os.listdir(d):
            if f.lower() == name.lower():
                return os.path.join(d, f)
    raise SystemExit('no Sky/%s in %s or %s' % (name, MOD, DATA))


def fsh_entries(b):
    if b[:4] != b'SHPI':
        raise SystemExit('not an uncompressed FSH')
    n = struct.unpack_from('<I', b, 8)[0]
    return [(b[16 + i * 8:20 + i * 8].decode('latin1'), struct.unpack_from('<I', b, 20 + i * 8)[0]) for i in range(n)]


def fsh_image(b, tag):
    """the entry as RGBA (ARGB8888 only)"""
    for t, off in fsh_entries(b):
        if t == tag:
            if b[off] != 0x7D:
                raise SystemExit('%s: format %#x, only ARGB8888' % (tag, b[off]))
            w, h = struct.unpack_from('<HH', b, off + 4)
            return np.frombuffer(b, np.uint8, w * h * 4, off + 16).reshape(h, w, 4)[..., [2, 1, 0, 3]].copy()
    raise SystemExit('no %s' % tag)


def fsh_replace(b, tag, rgba):
    """the FSH with `tag` an ARGB8888 block of rgba without mips; every other block byte for byte"""
    ents = fsh_entries(b)
    ends = sorted(o for _, o in ents) + [len(b)]
    blocks = []
    for t, off in ents:
        if t == tag:
            h, w = rgba.shape[:2]
            blk = bytearray((16 + w * h * 4 + 15) & ~15)
            blk[:16] = b[off:off + 16]
            blk[0] = 0x7D
            blk[1:4] = b'\0\0\0'
            struct.pack_into('<HH', blk, 4, w, h)
            blk[15] = 0
            blk[16:16 + w * h * 4] = rgba[..., [2, 1, 0, 3]].tobytes()
        else:
            blk = b[off:next(o for o in ends if o > off)]
        blocks.append(bytes(blk))
    out = bytearray((16 + len(ents) * 8 + 15) & ~15)
    struct.pack_into('<4sII4s', out, 0, b'SHPI', 0, len(ents), b[12:16])
    for i, ((t, _), blk) in enumerate(zip(ents, blocks)):
        struct.pack_into('<4sI', out, 16 + i * 8, t.encode('latin1'), len(out))
        out += blk
    struct.pack_into('<I', out, 4, len(out))
    return bytes(out)


def periodic_noise(rng, h, period, octaves=((8, 1.0), (16, 0.5), (32, 0.25), (64, 0.125)), ycells=None):
    """value noise of h rows, repeating every `period` columns (bicubic up from a coarse grid wrapped in x)"""
    acc = np.zeros((h, period))
    for cells, amp in octaves:
        gy = max(2, int(round(h * cells / period))) if ycells is None else ycells
        g = rng.random((gy, cells))
        g = np.concatenate([g, g, g], axis=1)              # wrap
        im = Image.fromarray((g * 255).astype(np.uint8)).resize((period * 3, h), Image.BICUBIC)
        acc += amp * (np.asarray(im, np.float64)[:, period:2 * period] / 255.0 - 0.5)
    return acc


def day_backdrop(night, seed):
    """the day `horz` (SCALE x the night one) from the night one's alpha and lights"""
    rng = np.random.default_rng(seed)
    H0, W0 = night.shape[:2]
    H, W, P = H0 * SCALE, W0 * SCALE, PANEL * SCALE
    a0 = night[..., 3].astype(np.float64)
    # the sea line: the first opaque row at the left (the sea panel)
    col = a0[:, :PANEL // 2].mean(axis=1)
    sea0 = int(np.argmax(col > 128))
    sea = sea0 * SCALE
    # the outline, smooth: the alpha bicubic up, a sharp ramp
    A = np.asarray(Image.fromarray(night[..., 3]).resize((W, H), Image.BICUBIC), np.float64)
    A = np.clip((A - 128.0) * 3.0 + 128.0, 0, 255)
    A[sea:, :] = 255.0
    hill = (A > 8) & (np.arange(H)[:, None] < sea + 2)
    # the ridge per column (first opaque row), the hill's height there
    top = np.where(hill.any(axis=0), np.argmax(hill, axis=0), sea)
    ridge_min = top.min()
    # the night lights: brighter than their surroundings -> the town's density
    lum = night[..., :3].astype(np.float64) @ np.array([0.299, 0.587, 0.114])
    base = np.asarray(Image.fromarray(lum.astype(np.uint8)).filter(ImageFilter.GaussianBlur(3)), np.float64)
    lit = np.clip(lum - base - 4.0, 0, None) * (a0 > 128)
    lit[sea0 + 6:, :] = 0
    dens = np.asarray(Image.fromarray(np.clip(lit * 4, 0, 255).astype(np.uint8)).resize((W, H), Image.BILINEAR)
                      .filter(ImageFilter.GaussianBlur(10)), np.float64)
    dens /= max(np.percentile(dens[hill], 92), 1e-3)
    yy = np.arange(H)[:, None].astype(np.float64)
    t = np.clip((sea - yy) / max(sea - ridge_min, 1), 0, 1)                 # 0 at the shore, 1 at the top
    t = np.broadcast_to(t, (H, W))
    dens = np.clip(dens, 0, 1.2) * np.clip(1.2 - t * 1.35, 0.03, 1.0)       # the town thins out up the hill
    n1 = periodic_noise(rng, H, P)
    n2 = periodic_noise(rng, H, P, ((32, 1.0), (64, 0.6), (128, 0.3)))
    tile = lambda f: np.tile(f, (1, W // P))
    N1, N2 = tile(n1), tile(n2)

    # the ground: rock at the top, maquis below, soil and gardens in the town
    rock = np.array([150.0, 142.0, 124.0])
    green = np.array([84.0, 108.0, 58.0])
    dark = np.array([50.0, 72.0, 40.0])
    soil = np.array([150.0, 132.0, 102.0])
    wr = np.clip((t - 0.72) * 2.6 + N1 * 1.8, 0, 0.85)[..., None]
    wg = np.clip(0.5 + N2 * 2.0, 0, 1)[..., None]
    ground = (1 - wr) * ((1 - wg) * green + wg * dark) + wr * rock
    ws = np.clip(dens * 0.6, 0, 0.6)[..., None]
    ground = (1 - ws) * ground + ws * soil
    # relief: light from the upper left over a noise height
    hgt = N1 * 3.0 + N2 * 1.5
    shade = 1.0 + np.clip((np.roll(hgt, 1, axis=1) - hgt) * 6.0 + (np.roll(hgt, 1, axis=0) - hgt) * 6.0, -0.35, 0.35)
    img = ground * shade[..., None]

    # the town: houses on terraces where the night has its lights, drawn from the top down (the lower ones in front)
    pic = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(pic)
    walls = [(236, 226, 198), (240, 236, 228), (228, 196, 148), (226, 176, 152), (238, 216, 164), (210, 208, 202),
             (222, 206, 182), (244, 240, 232)]
    roofs = [(168, 92, 62), (152, 84, 60), (184, 110, 74), (128, 120, 112)]
    trees = [(54, 84, 44), (66, 98, 52), (46, 72, 40)]

    def wrap_rects(x0, y0, x1, y1):
        """a rectangle in the last panel wraps inside it (the ring repeats that panel)"""
        out = [(x0, y0, x1, y1)]
        if x1 >= W:
            out.append((x0 - P, y0, x1 - P, y1))
        return out

    def house(x, y, w, h, wall, roof, tall=False):
        for (a, b, c, e) in wrap_rects(x, y, x + w - 1, y + h - 1):
            d.rectangle((a, b, c, e), fill=wall)
            sh = tuple(int(v * 0.78) for v in wall)
            d.rectangle((c - max(1, w // 4), b, c, e), fill=sh)                      # the shaded side
            if roof is not None:
                d.rectangle((a - 1, b, c + 1, b + (1 if h < 7 else 2)), fill=roof)
            # windows: dark dots in rows
            gy = 3 if tall else 3
            for wy in range(b + (3 if roof is not None else 2), e - 1, gy):
                for wx in range(a + 1, c - 1, 3):
                    if rng.random() < 0.8:
                        d.point((wx, wy), fill=(62, 66, 78))
                        if tall:
                            d.point((wx + 1, wy), fill=(72, 78, 92))

    cell = 5
    for y in range(int(ridge_min), sea, cell):
        terr = y + int(rng.integers(-1, 2))
        for x in range(0, W, cell):
            yy0, xx0 = min(max(terr, 0), H - 1), min(x, W - 1)
            if not hill[yy0, xx0] or yy0 < top[xx0] + 3:
                continue
            p = dens[yy0, xx0]
            if rng.random() < p * 0.8:
                w, h = int(rng.integers(5, 11)), int(rng.integers(4, 8))
                house(x + int(rng.integers(-2, 3)), terr - h + 2, w, h, walls[rng.integers(len(walls))],
                      roofs[rng.integers(len(roofs))] if rng.random() < 0.75 else None)
            elif t[yy0, xx0] < 0.8 and rng.random() < 0.3 + 0.3 * min(p, 1):
                r = int(rng.integers(2, 5))
                cx, cy = x + int(rng.integers(0, cell)), terr - int(rng.integers(0, 3))
                for (a, b, c, e) in wrap_rects(cx - r, cy - r, cx + r, cy + r):
                    d.ellipse((a, b, c, e), fill=trees[rng.integers(len(trees))])
    # the waterfront: taller blocks along the shore where the night is brightest
    shore = dens[sea - 4 * SCALE:sea, :].mean(axis=0)
    x = 0
    while x < W:
        if hill[sea - 3, min(x, W - 1)] and shore[min(x, W - 1)] > 0.35 and rng.random() < 0.55:
            w, h = int(rng.integers(8, 18)), int(rng.integers(12, 34))
            house(x, sea - h + 1, w, h, walls[rng.integers(len(walls))], None if rng.random() < 0.6 else roofs[3], tall=True)
            x += w + int(rng.integers(0, 4))
        else:
            x += int(rng.integers(3, 9))
    img = np.asarray(pic, np.float64)

    # the sea: hazy at the horizon, deeper below, waves, the town's reflection
    ys = np.clip((yy - sea) / max(H - sea, 1), 0, 1)
    near = np.array([150.0, 182.0, 206.0])
    deep = np.array([38.0, 86.0, 132.0])
    wsea = np.clip(ys * 2.2, 0, 1) ** 0.7
    seac = (1 - wsea)[..., None] * near + wsea[..., None] * deep
    waves = tile(periodic_noise(rng, H, P, ((8, 1.0), (16, 0.7), (32, 0.4)), ycells=H // 2))
    seac = seac * (1.0 + waves * 0.16)[..., None]
    seac = np.broadcast_to(seac, (H, W, 3)).copy()
    # reflection: the shore's colours mirrored down, broken by the waves
    rows = np.arange(sea, H)
    src = np.clip(2 * sea - rows, 0, H - 1)
    refl = img[src, :, :]
    fade = np.clip(1.0 - (rows - sea) / (24.0 * SCALE), 0, 1)[:, None]
    hillcol = hill[src, :]
    wob = np.clip(0.5 + waves[sea:, :] * 3.0, 0, 1)
    k = (0.38 * fade * hillcol * wob)[..., None]
    seac[sea:] = seac[sea:] * (1 - k) + refl * k
    out = img.copy()
    out[sea:] = seac[sea:]
    # a thin quay and its shadow at the waterline under the town
    under = hill[sea - 2, :]
    out[sea, under] = out[sea, under] * 0.55
    out[sea - 1, under] = np.array([205.0, 200.0, 188.0])
    # the distance (user 2026-12-18: "blur it, or a little fog over it"): the hill softened (a blur of SOFT px, its fine
    # contrast lowered to SOFT_K), then the haze (more up the hill)
    hm = np.asarray(Image.fromarray((hill * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(2)), np.float64)[..., None] / 255.0
    soft = np.asarray(Image.fromarray(np.clip(out, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(SOFT)), np.float64)
    broad = np.asarray(Image.fromarray(np.clip(out, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(10)), np.float64)
    soft = broad + (soft - broad) * SOFT_K
    out = out * (1 - hm) + soft * hm
    hz = (HAZE_K + 0.12 * t)[..., None]
    hz = np.where(hill[..., None], hz, 0.22)
    out = out * (1 - hz) + HAZE * hz
    rgba = np.zeros((H, W, 4), np.uint8)
    rgba[..., :3] = np.clip(out, 0, 255).astype(np.uint8)
    rgba[..., 3] = A.astype(np.uint8)
    # the mark the renderer knows it by (r_web.c horz_marked: the sky's textures come without a name): the lowest blue bit
    # of row 0's first 32 texels (transparent sky) spells NHZ4
    if rgba[0, :32, 3].max() > 0:
        raise SystemExit('row 0 of the backdrop is not transparent: no room for the mark')
    for k in range(32):
        rgba[0, k, 2] = (rgba[0, k, 2] & 0xFE) | ((0x4E485A34 >> k) & 1)
    return rgba, sea


def even_fog(buf, off):
    """the fog keys at off (0x30 bytes each, slice < 0 ends): their three densities (+4, +8, +C) each at its minimum"""
    keys = []
    for i in range(400):
        if struct.unpack_from('<i', buf, off + i * 0x30)[0] < 0:
            break
        keys.append(off + i * 0x30)
    if not keys:
        return 0
    lo = [min(struct.unpack_from('<f', buf, k + 4 + 4 * j)[0] for k in keys) for j in range(3)]
    for k in keys:
        struct.pack_into('<3f', buf, k + 4, *lo)
    return len(keys)


def rain_keys(buf, off, rain):
    """the weather keys at off: no fog (+4, +8, +C densities 0), the rain (+18) at `rain`, no thunder (+1C), no snow"""
    n = 0
    for i in range(400):
        k = off + i * 0x30
        if struct.unpack_from('<i', buf, k)[0] < 0:
            break
        struct.pack_into('<3f', buf, k + 4, 0.0, 0.0, 0.0)
        struct.pack_into('<3f', buf, k + 0x18, rain, 0.0, 0.0)
        n += 1
    return n


def write(path, data):
    if os.path.exists(path):
        os.remove(path)
    with open(path, 'wb') as f:
        f.write(data)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('track', help='monaco1 .. monaco5')
    ap.add_argument('--clear', action='store_true', help='the clear day (Atlantic, no rain) instead of the rainy one')
    ap.add_argument('--sky', help='the day sky (Sky/<name>.bin, .fsh, .txt); default Autobahn, Atlantic with --clear')
    ap.add_argument('--rain', type=float, default=0.55, help='the rain on every weather key (rainy day; user 2026-12-18: '
                    '0.8 was 1.5 x too much)')
    ap.add_argument('--out', default=OUT)
    ap.add_argument('--preview', help='a PNG of the day backdrop over the day sky colour, the night one beside it')
    ap.add_argument('--seed', type=int, default=5)
    a = ap.parse_args()
    if not a.clear:
        # user 2026-12-18: "at night the original's atmosphere broke (fast clouds, no smooth gradient): fog the sky, the
        # backdrop and the track instead". The rainy day keeps the track's own sky (runtime/pu_night.c pu_file_redirect
        # reads the sidecar's bit 1): nothing to write, the clear day's files are taken away
        for e in ('bin', 'fsh', 'txt'):
            f = os.path.join(a.out, '%s_day.%s' % (a.track, e))
            if os.path.exists(f):
                os.remove(f)
        print('%s: a rainy day keeps the track\'s own sky (the clear day: --clear)' % a.track)
        return
    a.sky = a.sky or 'Atlantic'
    nbin = open(sky_file(a.track + '.bin'), 'rb').read()
    nfsh = open(sky_file(a.track + '.fsh'), 'rb').read()
    dbin = bytearray(open(sky_file(a.sky + '.bin'), 'rb').read())
    dfsh = open(sky_file(a.sky + '.fsh'), 'rb').read()
    if len(nbin) != len(dbin) or struct.unpack_from('<I', nbin, 0x0C)[0] != 4:
        raise SystemExit('the two .bin files differ in size or columns')
    dbin[0x04:0x3C] = nbin[0x04:0x3C]
    if a.clear:
        nk = even_fog(dbin, 0x1A5C) + even_fog(dbin, 0x1DC)
    else:
        nk = rain_keys(dbin, 0x1A5C, a.rain) + rain_keys(dbin, 0x1DC, a.rain)
    night = fsh_image(nfsh, 'horz')
    day, sea = day_backdrop(night, a.seed)
    os.makedirs(a.out, exist_ok=True)
    write(os.path.join(a.out, a.track + '_day.bin'), bytes(dbin))
    write(os.path.join(a.out, a.track + '_day.fsh'), fsh_replace(dfsh, 'horz', day))
    txt = os.path.join(a.out, a.track + '_day.txt')
    if a.clear:
        if os.path.exists(txt):
            os.remove(txt)                 # the runtime falls back to NIGHT4_SKY's (Atlantic)
    else:
        write(txt, open(sky_file(a.sky + '.txt'), 'rb').read())
    rows, = struct.unpack_from('<i', nbin, 0x10)
    print('%s: the ring of %s (rows %d, slots %s), %d fog keys %s, day backdrop %dx%d (sea line %d) in %s.fsh -> %s'
          % (a.track, a.track, rows, ' '.join('%x' % v for v in struct.unpack_from('<16H', nbin, 0x1C)), nk,
             'evened' if a.clear else 'without fog, rain %.2f' % a.rain,
             day.shape[1], day.shape[0], sea, a.sky, a.out))
    if a.preview:
        bg = np.zeros_like(day[..., :3]) + np.array([120, 160, 215], np.uint8)
        al = day[..., 3:4] / 255.0
        pv = (day[..., :3] * al + bg * (1 - al)).astype(np.uint8)
        nv = np.asarray(Image.fromarray(night[..., :3]).resize(day.shape[1::-1], Image.NEAREST))
        Image.fromarray(np.concatenate([pv, nv], axis=1)).save(a.preview)


if __name__ == '__main__':
    main()
