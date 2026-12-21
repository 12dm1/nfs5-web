#!/usr/bin/env python3
"""LM2: the "24 hours..." entry of the Single Player menu (docs/tasks/LM1-le-mans-endurance.md).

Reads the install's layouts and writes the changed ones into the data layer (never into git):
    python tools/endurance_layouts.py --game M:/Games/nfspu_nglide --out out/mod

singleplayer.lay: the install's (with PUR-W's "hot pursuit..." at y 326) gets a button "24 hours..." (strings 30104/30105,
command SETTYPEENDURANCE, screen "endurance"); Quick Race, Quick Knockout, Knockout and Hot Pursuit move up one row
(24 px: 230, 254, 278, 302), the new button takes 326, Back stays at 351. Quick Race stays the file's last button
(the menu opens on it; a new last button looks half lit).
Endurance.lay: QuickRace.lay with the header "24 hours" (30106); runtime/ext/pur_hot_pursuit_menu.cpp filters its track
list. The files in the layer are replaced, not written through: make_mod_layer.py hardlinks the install's files."""
import argparse, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts_layouts import read_lay, write_lay, get, put

ROWS = {'SETTYPEQUICKRACE': 230, 'SETTYPEQUICKKNOCKOUT': 254, 'SETTYPEKNOCKOUT': 278, 'SETTYPEHOTPURSUIT': 302}
NEW_Y = 326


def replace(path, secs):
    if os.path.lexists(path): os.remove(path)   # a hardlink to the install's file: never write through it
    write_lay(path, secs)


def build(game, out):
    src = os.path.join(game, 'FEData/Layouts')
    dst = os.path.join(out, 'FEData/Layouts')
    sp = read_lay(os.path.join(src, 'singleplayer.lay'))
    buttons = {get(s, 'callback'): s for s in sp if get(s, 'id') == 'NFS5.GOTOBUTTON'}
    if 'SETTYPEENDURANCE' in buttons:
        raise SystemExit('singleplayer.lay already has SETTYPEENDURANCE')
    hp = buttons.get('SETTYPEHOTPURSUIT')
    if hp is None:
        raise SystemExit('singleplayer.lay has no hot pursuit button (PUR-W): the 24 hours button copies it')
    for cb, y in ROWS.items():
        if cb in buttons:
            x = get(buttons[cb], 'pos').split(',')[0]
            put(buttons[cb], 'pos', f'{x},{y}')
    new = list(hp)
    for k, v in (('pos', f"{get(hp, 'pos').split(',')[0]},{NEW_Y}"), ('stringID', '30104'), ('helptext', '30105'),
                 ('destination', 'endurance'), ('callback', 'SETTYPEENDURANCE'), ('transon', 'LEFT')):
        put(new, k, v)
    # right after Hot Pursuit, never last: the last button of the file is the one the menu opens on, drawn half lit (the
    # user saw "24 hours..." half grey, 2026-12-15, as with Hot Pursuit on 2026-12-02); Quick Race stays last
    at = sp.index(hp) + 1
    secs = sp[:at] + [new] + sp[at:]
    for i, s in enumerate(secs): s[0] = f'[section.{i}]'
    replace(os.path.join(dst, 'singleplayer.lay'), secs)

    qr = read_lay(os.path.join(src, 'QuickRace.lay'))
    heads = [s for s in qr if get(s, 'id') == 'NFS5.HEADER']
    if len(heads) != 1:
        raise SystemExit('QuickRace.lay: expected one header')
    put(heads[0], 'stringID', '30106')
    replace(os.path.join(dst, 'Endurance.lay'), qr)
    return ['FEData/Layouts/singleplayer.lay', 'FEData/Layouts/Endurance.lay']


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--game', required=True, help='the game folder with FEData/Layouts (the PC install)')
    ap.add_argument('--out', required=True, help='the data layer')
    a = ap.parse_args()
    for f in build(a.game, a.out): print('wrote', f)
