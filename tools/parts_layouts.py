#!/usr/bin/env python3
"""PARTS1: the parts shop (parts.lay) and the car setup page (carsetup.lay) with a 3D preview of the car on the right,
like the used-car page's (usedcardamage.lay: NFS5.3DCAR positiontype=3).  The preview shows the car with what is
highlighted in the list and what is in the shopping list (runtime/pu_parts.c).

Reads the stock layouts from the game folder and writes the changed ones into the data layer (never into git):
    python tools/parts_layouts.py --game M:/Games/nfs5_clean --out out/mod

parts.lay: both lists, their buttons and frames move into x 48..358; the preview box is 364..598 x 118..432.
carsetup.lay: the setup sliders stay; the inventory list (bottom) moves into x 48..358 as in parts.lay, the preview
box is 364..598 x 281..433.  runtime/pu_parts.c has the two boxes too (SHOP_BOX, SETUP_BOX).

BEST1 (runtime/pu_best.c shows them, greys them and does the work): "buy best" and "sell all" lie over "buy" and "sell", and
the setup page's two buttons under the list make room for "install best" between them.  They are hidden in the layout: a
module from before them leaves them so."""
import argparse, os, re

def read_lay(path):
    text = open(path, 'rb').read().decode('latin1').replace('\r\n', '\n')
    secs = []
    for block in re.split(r'\n\s*\n', text.strip('\n')):
        lines = [l for l in block.split('\n') if l.strip()]
        if lines and lines[0].startswith('[section.'): secs.append(lines)
    return secs

def write_lay(path, secs):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if os.path.lexists(path): os.remove(path)    # the layers share files by hard links: never write through one
    open(path, 'wb').write(('\r\n\r\n'.join('\r\n'.join(s) for s in secs) + '\r\n').encode('latin1'))

def get(sec, key):
    for l in sec[1:]:
        if l.split('=', 1)[0] == key: return l.split('=', 1)[1]
    return None

def put(sec, key, value):
    for i, l in enumerate(sec):
        if i and l.split('=', 1)[0] == key: sec[i] = f'{key}={value}'; return
    sec.append(f'{key}={value}')

def xy(v):
    """'100,263' or '440+8,175+8' -> numbers (the sums are evaluated)."""
    return [eval(p, {}) for p in v.split(',')]

def move(sec, fx, keep_small=8):
    """Map a section's x / width through fx (x -> x').  Widths of 8 or less (shade strips, 1 px lines) stay."""
    pos = get(sec, 'pos')
    if pos is None: return
    x, y = xy(pos)
    for key in ('size', 'width'):
        v = get(sec, key)
        if v is None: continue
        if key == 'size':
            w, h = xy(v)
            nw = w if w <= keep_small else round(fx(x + w) - fx(x))
            put(sec, 'size', f'{nw},{h}')
        else:
            w = xy(v)[0]
            if w > keep_small: put(sec, 'width', str(round(fx(x + w) - fx(x))))
    put(sec, 'pos', f'{round(fx(x))},{y}')

def preview_box(n0, x0, y0, w, h):
    """The used car page's 3D car box (usedcardamage.lay sections 19-24, 32, 33, 80) at x0,y0 size w x h; Owned car."""
    common = ['state=normal', 'transon=FADE', 'transoff=SAME']
    def box(name_id, pos, size, extra):
        return [f'[section.{n0 + len(out)}]', f'id={name_id}', 'name=' + ('ID_GOURAUDBOX' if name_id == 'NFS5.GOURAUDBOX' else 'ID_RECTANGLE'),
                *common[:1], f'pos={pos[0]},{pos[1]}', f'size={size[0]},{size[1]}', *extra, *common[1:]]
    def grad(pos, size, ul, ur, bl, br, offs, swoff=''):
        keys = ['ULoffX', 'ULoffY', 'URoffX', 'URoffY', 'BLoffX', 'BLoffy', 'BRoffX', 'BRoffY']
        return box('NFS5.GOURAUDBOX', pos, size, [f'cUL={ul}', f'cUR={ur}', f'cBL={bl}', f'cBR={br}',
                   *[f'{k}={offs.get(k, "")}' for k in keys], f'swrenderoff={swoff}'])
    out = []
    # drawn first = in front: the car, then the frame, the box's own shading, the background last (as in the used car page)
    out.append([f'[section.{n0}]', 'id=NFS5.3DCAR', 'name=ID_Parts3DCar', 'state=normal', f'pos={x0 + 3},{y0 + 2}',
                f'size={w - 5},{h - 4}', 'color=0x8000ff00', 'accessor=OwnedCars.Car', 'transon=FADE', 'transoff=SAME',
                'positiontype=3', 'damage=1'])
    out.append(box('NFS5.Rectangle', (x0 - 1, y0), (1, h + 1), ['color=0xff000000']) + ['swrenderoff=0'])
    out.append(box('NFS5.OutlineRectangle', (x0, y0), (w, h), ['color=0x00ffffff']) + ['swrenderoff=0'])
    out[-1][2] = 'name=ID_OUTLINERECTANGLE'
    out.append(grad((x0 + w - 7, y0 + 1), (6, h - 2), '0x0082a8b0', '0x8082a8b0', '0x0082a8b0', '0x8082a8b0', {'ULoffY': 6, 'BLoffy': -6}))
    out.append(grad((x0, y0 + h - 7), (w - 1, 6), '0x0082a8b0', '0x0082a8b0', '0x8082a8b0', '0x8082a8b0', {'ULoffX': 6, 'URoffX': -6}))
    out.append(grad((x0, y0 + 1), (6, h - 3), '0x80000000', '0x00000000', '0x80000000', '0x00000000', {'URoffY': 6, 'BRoffY': -6}))
    out.append(grad((x0, y0 + 1), (w - 1, 6), '0x80000000', '0x80000000', '0x00000000', '0x00000000', {'BLoffX': 6, 'BRoffX': -6}))
    out.append(grad((x0 + w + 1, y0 - 4), (3, h + 7), '0x80ffffff', '0x19ffffff', '0xccffffff', '0x19ffffff', {'ULoffY': 3, 'BLoffy': -3}, '1'))
    out.append(grad((x0, y0), (w, h), '0xff184258', '0xff184258', '0xff0b1e28', '0xff0b1e28',
                    {k: 0 for k in ['ULoffX', 'ULoffY', 'URoffX', 'URoffY', 'BLoffX', 'BLoffy', 'BRoffX', 'BRoffY']}, '1'))
    for i, s in enumerate(out): s[0] = f'[section.{n0 + i}]'
    return out

def add_button(secs, like, name, text, helptext, callback, **changes):
    """A hidden button right behind the one named `like`, a copy of it; the sections are numbered anew."""
    at = [i for i, s in enumerate(secs) if get(s, 'name') == like]
    if len(at) != 1: raise SystemExit(f'{like}: {len(at)} sections, 1 expected')
    b = list(secs[at[0]])
    for k, v in {'name': name, 'state': 'hidden', 'stringID': text, 'helptext': helptext, 'callback': callback, **changes}.items(): put(b, k, str(v))
    secs.insert(at[0] + 1, b)
    for i, s in enumerate(secs): s[0] = f'[section.{i}]'

def parts_lay(secs):
    add_button(secs, 'ID_BUYPARTBUTTON', 'ID_BUYBESTBUTTON', 30200, 30203, 'BUYBESTCALLBACK')
    add_button(secs, 'ID_SELLPARTBUTTON', 'ID_SELLALLBUTTON', 30201, 30204, 'SELLALLCALLBACK')
    k = 310 / 440
    fx = lambda x: 48 + (x - 100) * k
    for s in secs[1:]:
        if get(s, 'pos') is None: continue
        x, y = xy(get(s, 'pos'))
        if get(s, 'id') == 'NFS5.PICTURE':          # the brackets left and right of the boxes
            put(s, 'pos', f'{x - 52 if x < 100 else 598},{y}'); continue
        move(s, fx)
    return secs + preview_box(200, 364, 118, 234, 314)

def carsetup_lay(secs):
    # three buttons in a row as in parts.lay: 100 + 147, 246 + 148, 393 + 147
    for s in secs:
        if get(s, 'name') in ('ID_INSTALLBUTTON', 'ID_UNINSTALLBUTTON'): put(s, 'width', '147')
        if get(s, 'name') == 'ID_PARTSDESC': put(s, 'pos', '393,422'); put(s, 'width', '147')
    add_button(secs, 'ID_INSTALLBUTTON', 'ID_INSTALLBESTBUTTON', 30202, 30205, 'INSTALLBESTPARTS', pos='246,422', width='148', glintybox='1')
    k = 310 / 440
    fx = lambda x: 48 + (x - 100) * k
    for s in secs[1:]:
        if get(s, 'pos') is None: continue
        x, y = xy(get(s, 'pos'))
        if y < 274: continue                         # the setup sliders and gear ratios stay
        if get(s, 'id') == 'NFS5.PICTURE':
            put(s, 'pos', f'{x - 52 if x < 100 else 598},{y}'); continue
        move(s, fx)
    return secs + preview_box(200, 364, 281, 234, 152)

def build(game, out):
    """Write the two layouts from <game>/FEData/Layouts into <out>/FEData/Layouts; returns the files written."""
    done = []
    for name, fn in (('parts.lay', parts_lay), ('carsetup.lay', carsetup_lay)):
        src = os.path.join(game, 'FEData/Layouts', name)
        if not os.path.exists(src): print('missing', src); continue
        dst = os.path.join(out, 'FEData/Layouts', name)
        write_lay(dst, fn(read_lay(src)))
        done.append(dst)
    return done

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', default='M:/Games/nfs5_clean')
    ap.add_argument('--out', default='out/mod')
    a = ap.parse_args()
    for f in build(a.game, a.out): print('wrote', f)
