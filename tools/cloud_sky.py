"""TOD2 (user 2026-12-26: "clouds as on the Autobahn"): a track's own night sky with the Autobahn's clouds.

A track's sky is three files: Sky/<Track>.bin (the dome, the backdrop's ring, fog, sun, weather), .fsh (pictures: st1a the sky's own
colours, sc1a / sc2a the clouds' colours, cc1a / cm1a the clouds' shape, hzcl / horz / hor0.. the backdrop) and .txt (which pictures
make the dome's layers, their scale, wind and warp).  The Autobahn has two layers of clouds that go at different speeds, most tracks
one, some none.  This writes, beside the track's own files, which stay as they are:

    Sky/<track>_ab.fsh   the track's pictures, the clouds' (CLOUDS) the Autobahn's; its own sky colours and backdrop
    Sky/<track>_ab.txt   the Autobahn's layers

runtime/pu_night.c pu_file_redirect reads them in a race at night when the night tool asks for these clouds (pu_nlook.c cloudset).

    python tools/cloud_sky.py [track ...] [--out <mod>/GameData/Track/Sky]        default: the eight stock tracks with a made night

Game pictures: never into git."""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from day_colours import crp_reader                     # noqa: E402,F401  (puts the PC mod's tools on the path: ea_refpack)
from ea_refpack import load_maybe_qfs                  # noqa: E402

DATA = os.environ.get('NFS5_DATA', 'M:/Games/nfs5_clean')
OUT = 'M:/Games/nfs5-track-tools/work/build/night/GameData/Track/Sky'
TRACKS = 'autobahn alps canyon castle coastal farmland foothills forest'.split()
CLOUDS = ('sc1a', 'sc2a', 'cc1a', 'cc2a', 'cm1a', 'cm2a', 'sc1b', 'sc2b', 'cc1b', 'cc2b')
LIKE = 'autobahn'


def sky(name):
    d = os.path.join(DATA, 'GameData', 'Track', 'Sky')
    for f in os.listdir(d):
        if f.lower() == name.lower():
            return os.path.join(d, f)
    raise SystemExit('no Sky/%s' % name)


def blocks(b):
    if b[:4] != b'SHPI':
        raise SystemExit('not an FSH')
    n = struct.unpack_from('<I', b, 8)[0]
    ents = [(b[16 + i * 8:20 + i * 8].decode('latin1'), struct.unpack_from('<I', b, 20 + i * 8)[0]) for i in range(n)]
    ends = sorted(o for _, o in ents) + [len(b)]
    return [(t, b[o:next(e for e in ends if e > o)]) for t, o in ents]


def compose(own, like):
    """the track's blocks, its clouds' pictures out, the other's in"""
    got = dict(blocks(like))
    out = [(t, d) for t, d in blocks(own) if t not in CLOUDS] + [(t, d) for t, d in blocks(like) if t in CLOUDS]
    have = {t for t, _ in out}
    out += [(t, got[t]) for t in ('st1b',) if t not in have and t in got and 'st1a' not in have]
    if 'st1b' not in have and 'st1a' in have:          # the layers' second weather asks for it: the track's own sky
        out.append(('st1b', dict(out)['st1a']))
    return out


def write_fsh(ents, tail):
    b = bytearray((16 + len(ents) * 8 + 15) & ~15)
    struct.pack_into('<4sII4s', b, 0, b'SHPI', 0, len(ents), tail)
    for i, (t, d) in enumerate(ents):
        struct.pack_into('<4sI', b, 16 + i * 8, t.encode('latin1'), len(b))
        b += d + b'\0' * (-len(d) % 16)
    struct.pack_into('<I', b, 4, len(b))
    return bytes(b)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('tracks', nargs='*', default=TRACKS)
    ap.add_argument('--out', default=OUT)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    like = load_maybe_qfs(sky(LIKE + '.fsh'))
    txt = open(sky(LIKE + '.txt'), 'rb').read()
    for t in a.tracks:
        if t == LIKE:
            continue
        own = load_maybe_qfs(sky(t + '.fsh'))
        ents = compose(own, like)
        for name, data in ((t + '_ab.fsh', write_fsh(ents, own[12:16])), (t + '_ab.txt', txt)):
            p = os.path.join(a.out, name)
            if os.path.exists(p):
                os.remove(p)
            with open(p, 'wb') as f:
                f.write(data)
        print('%s: %s' % (t, ' '.join(x for x, _ in ents)))


if __name__ == '__main__':
    main()
