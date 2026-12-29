#!/usr/bin/env python3
"""The online room's pages (user 2026-12-25): the damage setting on the room's own page.

Reads the stock layouts from the game folder and writes the changed ones into the data layer (never into git):
    python tools/lobby_layouts.py --game M:/Games/nfs5_clean --out out/mod

creategame.lay: a "damage" box on the right under MODE, where the left side has "eject player" (settingsMP.lay's own box).
  A "cars" box on the left under "eject player" (CARRULE, runtime/pu_carrule.c).
settingsMP.lay: its damage box is hidden, the setting is in one place; "private lobby" is where it was (ON3, runtime/pu_online.c).
joingame.lay: a line "damage:" under "mode:" in the joiner's list of the race's settings (runtime/pu_lobby.c has the text),
  "cars:" above it (CARRULE)."""
import argparse, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts_layouts import read_lay, write_lay, get, put


def replace(path, secs):
    if os.path.lexists(path): os.remove(path)   # a hardlink to the install's file: never write through it
    write_lay(path, secs)


def find(secs, key, value):
    hit = [s for s in secs if get(s, key) == value]
    if len(hit) != 1: raise SystemExit(f'{key}={value}: {len(hit)} sections, 1 expected')
    return hit[0]


def add(secs, sec, after):
    """A new section behind `after`; the numbers follow the order."""
    secs.insert(secs.index(after) + 1, sec)
    for i, s in enumerate(secs): s[0] = f'[section.{i}]'


def build(game, out):
    src, dst = os.path.join(game, 'FEData/Layouts'), os.path.join(out, 'FEData/Layouts')
    settings = read_lay(os.path.join(src, 'settingsMP.lay'))
    damage = find(settings, 'accessor', 'Game.Damage')

    create = read_lay(os.path.join(src, 'creategame.lay'))
    mode = find(create, 'accessor', 'Comms.Positional')
    box = list(damage)
    for k, v in {'pos': '456,110', 'stemleftheight': '15', 'width': '152', 'selectionboxwidth': '152', 'glintybox': '1'}.items(): put(box, k, v)
    add(create, box, mode)
    cars = list(find(create, 'stringID', '11614'))                                     # the creator's own car box: its stem is on the right
    for k, v in {'pos': '8,131', 'stemrightheight': '21', 'width': '152', 'selectionboxwidth': '152', 'accessor': 'Comms.CarRule',
                 'stringID': '30171', 'helptext': '30172'}.items(): put(cars, k, v)
    add(create, cars, find(create, 'stringID', '11608'))
    replace(os.path.join(dst, 'creategame.lay'), create)

    private = list(damage)
    for k, v in {'accessor': 'Comms.PrivateLobby', 'stringID': '30143', 'helptext': '30144'}.items(): put(private, k, v)
    add(settings, private, damage)
    put(damage, 'state', 'hidden')
    replace(os.path.join(dst, 'settingsMP.lay'), settings)

    join = read_lay(os.path.join(src, 'joingame.lay'))
    value, label = find(join, 'accessor', 'Comms.Data(POSITIONALUPDATES)'), find(join, 'stringID', '13118')
    v2, l2 = list(value), list(label)
    put(v2, 'accessor', 'Comms.Data(TRACKTRAFFIC)'); put(l2, 'stringID', '30195')
    put(value, 'pos', '277,109'); put(label, 'pos', '270,109')                          # "mode:" is short: the settings button's stem is there
    add(join, v2, value); add(join, l2, label)
    v3, l3 = list(value), list(label)
    put(v3, 'accessor', 'Comms.Data(CARRULE)'); put(l3, 'stringID', '30173')
    put(v3, 'pos', '277,97'); put(l3, 'pos', '270,97')
    add(join, v3, value); add(join, l3, label)
    for s in join:                                                      # the light strips behind the lines: two lines more
        if get(s, 'id') == 'NFS5.GOURAUDBOX' and get(s, 'pos') in ('273,120', '60,120'):
            put(s, 'pos', get(s, 'pos').replace(',120', ',96')); put(s, 'size', get(s, 'size').replace(',48', ',72'))
    replace(os.path.join(dst, 'joingame.lay'), join)
    return ['creategame.lay', 'settingsMP.lay', 'joingame.lay']


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', required=True); ap.add_argument('--out', default='out/mod')
    a = ap.parse_args()
    print('written:', ', '.join(build(a.game, a.out)))
