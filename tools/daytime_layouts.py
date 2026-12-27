#!/usr/bin/env python3
"""TOD1 + TOD3 (user 2026-12-26): the time of day in the menus (runtime/pu_daytime.c).

Reads the stock layouts from the game folder and writes the changed ones into the data layer (never into git):
    python tools/daytime_layouts.py --game M:/Games/nfs5_clean --out out/mod

location.lay (quick race, hot pursuit, 24 hours), locationMP.lay (the online game's), locationQK.lay (quick knockout): a box
"time of day" (Track1.TimeOfDay) under "records...", the direction's own box mirrored.
locationsetup.lay (knockout): the same for the table's picked line (Knockout.TimeOfDay), under "records...", and a wider table.
QuickRace.lay, HotPursuit.lay, quickknockout.lay, creategame.lay (the online creator's page): a small box "time" beside "location".
udpip.lay (the list of online games): the location's column takes 22 of the game name's, for "Zone Industrielle (night)".
Every "location" box is wider, for "Country Woods (night)"; prerace.lay (the career's race info) too.

HotPursuit.lay is the PC mod's and creategame.lay is lobby_layouts.py's: both are taken from the layer. Every value is written
as it has to be, so a second run changes nothing."""
import argparse, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts_layouts import read_lay, get, put
from lobby_layouts import replace, find, add

SETUP = ['location.lay', 'locationMP.lay', 'locationQK.lay']
MAIN = ['QuickRace.lay', 'HotPursuit.lay', 'quickknockout.lay', 'creategame.lay']
FROM_LAYER = ['HotPursuit.lay', 'creategame.lay']
TRACKS = ['Track1.Track(SHORT)', 'LoopedTrack.Track(SHORT)', 'Knockout.Track(SHORT)', 'Tournament.RemainingTracks']
BOX = {'pos': '377,71', 'stemleftheight': '17', 'stemrightheight': '', 'selectionboxwidth': '162', 'transon': 'RIGHT',
       'glintybox': '1', 'accessor': 'Track1.TimeOfDay', 'stringID': '30124', 'helptext': '30125'}
SMALL = {'pos': '546,47', 'stemleftheight': '0', 'width': '86', 'selectionboxwidth': '86', 'accessor': 'Track1.TimeOfDay(SHORT)',
         'stringID': '30126', 'helptext': '30125'}
WIDE, LEFT = 210, 42       # a "location" box (stock 162); how much the knockout's table grows to the left


def location(secs):
    hit = [s for s in secs if get(s, 'accessor') in TRACKS]
    if len(hit) != 1: raise SystemExit(f'{len(hit)} boxes with a track, 1 expected')
    return hit[0]


def table(secs):
    """The knockout's table: the columns with the line's number and the track, the frame and the head, LEFT to the left."""
    def x(s, by):
        a, b = get(s, 'pos').split(','); put(s, 'pos', f'{int(a) - by},{b}')
    n = 0
    for s in secs:
        if re.fullmatch(r'Knockout\.TrackNumber\(\dTRACK(NAME|NUMBER)\)', get(s, 'accessor') or ''): x(s, LEFT); n += 1
        elif get(s, 'id') == 'NFS5.KNOCKOUTTRACKLIST':
            x(s, LEFT); w, h = get(s, 'size').split(','); put(s, 'size', f'{int(w) + LEFT},{h}'); n += 1
        elif get(s, 'pos') == '212,99': x(s, LEFT); n += 1
        elif get(s, 'pos') == '274,115': x(s, LEFT // 2); n += 1
    if n != 17: raise SystemExit(f'locationsetup.lay: {n} parts of the table, 17 expected')


# the list of games: the line before "#", the location's column, the heads "game name", "#", "location"
ROOMS = {('ID_RECTANGLE', '261,157'): '239,157', ('ID_TRACKPOS', '279,157'): '257,157', ('ID_LABEL', '179,146'): '168,146',
         ('ID_LABEL', '271,146'): '249,146', ('ID_LABEL', '336,146'): '325,146'}


def rooms(secs):
    n = 0
    for s in secs:
        to = ROOMS.get((get(s, 'name'), get(s, 'pos')))
        if to: put(s, 'pos', to); n += 1
    if n != len(ROOMS): raise SystemExit(f'udpip.lay: {n} parts of the list, {len(ROOMS)} expected')


def build(game, out):
    src, dst = os.path.join(game, 'FEData/Layouts'), os.path.join(out, 'FEData/Layouts')
    done = []
    for name in SETUP + MAIN + ['locationsetup.lay', 'prerace.lay']:
        path = os.path.join(dst if name in FROM_LAYER else src, name)
        if name in FROM_LAYER and not os.path.exists(path): print(f'note: no {name} in the layer'); continue
        secs = [s for s in read_lay(path) if not (name in FROM_LAYER and (get(s, 'accessor') or '').startswith('Track1.TimeOfDay'))]
        loc = location(secs)
        left = get(loc, 'stemrightheight') not in ('', None)                    # its stem on the right: it grows to the left
        if left: put(loc, 'pos', '104,47')
        elif get(loc, 'pos') != '326,47': raise SystemExit(f'{name}: location at {get(loc, "pos")}')
        put(loc, 'width', str(WIDE))
        if name in MAIN:
            box = list(loc)
            for k, v in SMALL.items(): put(box, k, v)
            add(secs, box, loc)
        elif name != 'prerace.lay':
            ko = name == 'locationsetup.lay'
            direction = find(secs, 'accessor', 'Knockout.Direction(SHORT)' if ko else 'Track1.Direction(SHORT)')
            assert get(direction, 'pos') == '101,71', name
            box = list(direction)
            for k, v in BOX.items(): put(box, k, v)
            if ko:
                table(secs)
                for k, v in {'pos': '479,119', 'stemleftheight': '26', 'width': '152', 'selectionboxwidth': '152',
                             'accessor': 'Knockout.TimeOfDay'}.items(): put(box, k, v)
            # the order of the file is the order of the keyboard: the new box comes after the left column's direction
            add(secs, box, find(secs, 'accessor', 'Knockout.Laps') if ko else direction)
        replace(os.path.join(dst, name), secs)
        done.append(name)
    secs = read_lay(os.path.join(src, 'udpip.lay'))
    rooms(secs)
    replace(os.path.join(dst, 'udpip.lay'), secs)
    return done + ['udpip.lay']


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', required=True); ap.add_argument('--out', default='out/mod')
    a = ap.parse_args()
    print('written:', ', '.join(build(a.game, a.out)))
