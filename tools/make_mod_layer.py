#!/usr/bin/env python3
"""The data layer the server puts over the game folder (web/server.mjs --mod, default out/mod): the converted High Stakes
tracks of a PC mod install. Hard links where possible, so it takes no space. Stays local: nothing here goes into git.

    python tools/make_mod_layer.py --pc M:/Games/nfspu_nglide --art <nfs5-track-tools>/work/build/art [--out out/mod]
                                   [--extra <converter out> --extra-name "Le Mans"]

--art: a `convert_track.py --all --art-only --out <dir>` folder: its FEData/TrackArt (the loading and menu maps drawn like the
stock ones, ART1) replaces the PC install's, which still has the first, plainer drawings (without --art every rebuild put
those back, 2026-12-15).

--extra: a convert_track.py output folder (made without --install, e.g. a track built by build_frd.py) laid over the PC
install's tracks: its track files are added and its tracks are appended to nfs5.trk / nfs5ext.names with the next free
track and name ids (written as new files: the PC ones are hard-linked, never edit them in place).

--night: a `tools/night_colours.py --out <dir>/GameData/Track` folder (NIGHT1): its <track>.ncl night colours go next to
the layer's CRPs (runtime/pu_night.c blends them in the "24 hours" mode). Default: <nfs5-track-tools>/work/build/night
beside this repo, when it exists; --no-night leaves them out. A sidecar is laid only when its parts still fit the layer's
CRP (the per-part CRCs of the day colours; a rebuilt CRP needs its sidecar made again). NIGHT4: a stock night track's
day sidecar (tools/day_colours.py + day_textures.py: Monte Carlo) is checked against the clean install's CRP (NFS5_DATA,
default M:/Games/nfs5_clean; RefPack unpacked), and the folder's GameData/Track/Sky/<track>_day.bin / .fsh (tools/day_sky.py:
the day sky with the track's horizon ring and a day backdrop; a clear day only: a rainy day keeps the track's own sky)
go into the layer's Sky folder.
TOD1: the night sidecars of the stock day tracks (tools/stock_night.py: Autobahn, Alps ...) lie in the same folder, checked
against the clean install's CRPs too.
TOD2: tools/night_look/<track>.nlk, the values of each night tuned with the night tool, go next to the tracks.

The PC wrapper repoints the game at nfs5ext.trk, trackext.viv and zzzwzzz_mod.viv; here they simply take the stock names."""
import argparse, os, re, shutil

KEEP = {'crp', 'dtx', 'edg', 'env', 'fsh', 'jnc', 'map', 'tan', 'hsw', 'aispeed', 'aiprofile', 'scn', 'key', 'cop', 'bin', 'lsp', 'txt'}
ALIASES = {
    'FEData/Data/nfs5ext.trk': 'FEData/Data/nfs5.trk',
    'FEData/Data/nfs5ext.names': 'FEData/Data/nfs5ext.names',
    'GameData/Track/aiprofile_cars.txt': 'GameData/Track/aiprofile_cars.txt',
    'GameData/Sounds/trackext.viv': 'GameData/Sounds/track.viv',
    'GameData/Sounds/zzzwzzz_mod.viv': 'GameData/Sounds/zzzwzzz.viv',
    # GLOW1: the converted tracks' lamp glows (records the crps' ef markers name); missing here 2026-12-06..12-15, so the
    # local layer had no track glows (the site kept its copy)
    'GameData/Render/flare.dat': 'GameData/Render/flare.dat',
}
# PUR-W Hot Pursuit (runtime/pu_pur.c): the NFS4 sirens (regional), the radio banks and the menu entry's layouts
for _b in ['SND_cop', 'SND_cop_de', 'SND_cop_fr', 'SND_cop_uk', 'SND_cop_us']:
    ALIASES[f'GameData/Sounds/{_b}.bnk'] = f'GameData/Sounds/{_b}.bnk'
    ALIASES[f'GameData/Sounds/Lil{_b}.bnk'] = f'GameData/Sounds/Lil{_b}.bnk'
for _b in ['SND_radio', 'SND_radio_uk', 'SND_radio_de', 'SND_radio_fr']:
    ALIASES[f'GameData/Sounds/{_b}.bnk'] = f'GameData/Sounds/{_b}.bnk'
for _l in ['HotPursuit.lay']:   # singleplayer.lay: endurance_layouts.py (LM2) writes it from the install's
    ALIASES[f'FEData/Layouts/{_l}'] = f'FEData/Layouts/{_l}'

def put(src, out, rel):
    dst = os.path.join(out, rel)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.exists(dst): os.remove(dst)
    try: os.link(src, dst)
    except OSError: shutil.copy2(src, dst)

TRK_STRIDE, STOCK_TRACKS = 0x4A8, 15
FREE_TRACK_IDS = [15, 17, 19, 20, 21, 22, 23, 24, 27, 28, 31, 33] + list(range(35, 64))   # nfs5_frontend.py
# Lap records of an --extra track (8 places at +0x1B0, stride 0x4C, time at +0x48 in 1/64 s: the game's ticks; monaco1's
# place 1 5440 shows as 1:25.00, TRK2-5 took it for 1/100 s and its NFS4 ladders show 1.5625 x slower). The public converter
# gives it monaco1's ladder; as TRK2-5 meant to do for the converted NFS4 tracks: place 1 = 0.92 x an AI 911 GT1's lap (one lap
# from a standing start, against 5 similar cars, web quick race), names, cars and gaps from a stock ladder (2026-12-15)
RECORDS_AT, RECORD_STRIDE, RECORD_PLACES, RECORD_TIME = 0x1B0, 0x4C, 8, 0x48
# Le Mans: an AI 911 GT1 among the "similar" opponents of a 911 Turbo 3.6 lapped in 4:21.65 (the Turbo 4:59.03). Nurburgring:
# the AI Turbo 3.6 laps in ~8:19.5 (2nd at 8:19.45, the winner 8:18.96) x 0.89, the GT1 / Turbo 3.6 ratio of Raceway
# (105.4 / 117.2 = 0.90) and Le Mans (0.875). Place 1: Le Mans 4:00.72, Nurburgring 6:49.40
EXTRA_AI_LAP_GT1_S = {'lemans': 261.65, 'nurburg': 445.0}
EXTRA_LADDER = {'lemans': 'castle', 'nurburg': 'alps'}   # the stock track whose ladder (names, cars, gaps) each copies

def extra_records(r, directory, recs):
    """the 8 lap record places of an extra track: a stock ladder scaled so place 1 = 0.92 x the AI GT1 lap"""
    import struct
    lap = EXTRA_AI_LAP_GT1_S.get(directory)
    want = EXTRA_LADDER.get(directory)
    ladder = next((x for x in recs if x[8:28].split(b'\0')[0].decode('latin1').lower() == want), None)
    if not lap or ladder is None:
        return
    t0 = struct.unpack_from('<I', ladder, RECORDS_AT + RECORD_TIME)[0]
    for k in range(RECORD_PLACES):
        o = RECORDS_AT + k * RECORD_STRIDE
        r[o:o + RECORD_STRIDE] = ladder[o:o + RECORD_STRIDE]
        t = struct.unpack_from('<I', ladder, o + RECORD_TIME)[0]
        struct.pack_into('<I', r, o + RECORD_TIME, int(round(lap * 0.92 * 64 * t / t0)))
    t1 = struct.unpack_from('<I', r, RECORDS_AT + RECORD_TIME)[0]
    print('extra track %s: lap records from %s, place 1 %d:%05.2f' % (directory, want, t1 // 3840, t1 % 3840 / 64))

def replace_file(path, data):
    """Write a new file in place of a hard link (the PC install's file must not change)."""
    if os.path.exists(path): os.remove(path)
    with open(path, 'wb') as f: f.write(data)

def add_extra(src, out, display):
    import struct
    track = os.path.join(src, 'GameData/Track')
    keys = sorted(f[:-4].lower() for f in os.listdir(track) if f.lower().endswith('.hsw'))
    own = re.compile('^(' + '|'.join(map(re.escape, keys)) + r')([a-z0-9_]*)\.([a-z0-9]+)$', re.I)
    n = 0
    for d, _, files in [w for r in (track, os.path.join(src, 'FEData/TrackArt')) for w in os.walk(r)]:
        rel = os.path.relpath(d, src).replace(chr(92), '/')
        for f in files:
            m = own.match(f)
            if m and m.group(3).lower() in KEEP:
                put(os.path.join(d, f), out, rel + '/' + f); n += 1
    trk_path = os.path.join(out, 'FEData/Data/nfs5.trk')
    names_path = os.path.join(out, 'FEData/Data/nfs5ext.names')
    trk = open(trk_path, 'rb').read()
    names = open(names_path, encoding='latin1').read().rstrip('\n').split('\n')
    recs = [trk[i:i + TRK_STRIDE] for i in range(0, len(trk), TRK_STRIDE)]
    used = {struct.unpack_from('<I', r, 0)[0] for r in recs}
    dirs = {r[8:28].split(b'\0')[0].decode('latin1').lower() for r in recs}
    taken = {int(l.split('\t')[0]) for l in names if l[:1].isdigit()}
    extra = open(os.path.join(src, 'FEData/Data/nfs5ext.trk'), 'rb').read()
    rows = {int(l.split('\t')[0]): l.split('\t') for l in open(os.path.join(src, 'FEData/Data/nfs5ext.names'),
                                                                encoding='latin1') if l[:1].isdigit()}
    for i in range(STOCK_TRACKS, len(extra) // TRK_STRIDE):
        r = bytearray(extra[i * TRK_STRIDE:(i + 1) * TRK_STRIDE])
        directory = r[8:28].split(b'\0')[0].decode('latin1').lower()
        if directory in dirs:
            raise SystemExit('extra track %r is already in nfs5.trk' % directory)
        track_id = next(t for t in FREE_TRACK_IDS if t not in used)
        used.add(track_id)
        old_name = struct.unpack_from('<I', r, 4)[0]
        next_name = name_id_free(taken)
        taken.add(next_name)
        struct.pack_into('<II', r, 0, track_id, next_name)
        extra_records(r, directory, recs)
        recs.append(bytes(r))
        label = display or rows[old_name][1]
        names.append('%d\t%s\t%s\t%s\t%s' % (next_name, label, label.upper(), label, label.upper()))
        print('extra track %s: track id %d, name id %d, "%s"' % (directory, track_id, next_name, label))
    replace_file(trk_path, b''.join(recs))
    replace_file(names_path, ('\n'.join(names) + '\n').encode('latin1'))
    return n

NAME_VARIANTS = (0, 0x14, 0x28, 0x3C)   # the game asks for a track name's display, CAPS, short and SHORT CAPS at these offsets

def name_id_free(taken):
    """the next name id whose four variants are none of the taken names' variants (21 names from 0x2000 would give the
    21st the id of the first one's CAPS: Nurburgring showed as Aquatica's selected name, 2026-12-21)"""
    used = {t + o for t in taken for o in NAME_VARIANTS}
    n = max(taken) + 1
    while any(n + o in used for o in NAME_VARIANTS):
        n += 1
    return n

def ncl_fit(crp, ncl, pc=None):
    """(parts whose day colours match, parts) of a NIGHT1 sidecar against a CRP: the df parts in the archive's table
    order, as runtime/pu_night.c finds them (a RefPack CRP unpacked first, as the game's read does)"""
    import struct, sys, zlib
    b, s = open(crp, 'rb').read(), open(ncl, 'rb').read()
    if len(b) > 2 and (b[0] & 0xFE) == 0x10 and b[1] == 0xFB and pc:
        sys.path.insert(0, os.path.join(pc, '_mod', 'tools', 'track'))
        import ea_refpack
        b = ea_refpack.refpack_decompress(b)
    if b[:4] != b'karT' or s[:4] != b'NCL1':
        return 0, -1
    rd = lambda o: struct.unpack_from('<I', b, o)[0]
    na, at, size, parts = rd(4) >> 5, rd(12) * 16, len(b), []
    for i in range(na):
        e = at + i * 16
        np_, t = rd(e + 8), e + struct.unpack_from('<i', b, e + 12)[0] * 16
        if np_ > 4096 or t < 0 or t + np_ * 16 > size:
            continue
        for j in range(np_):
            r = t + j * 16
            if b[r + 3:r + 1:-1] != b'df':
                continue
            ln = b[r + 5] | b[r + 6] << 8 | b[r + 7] << 16
            d = t + j * 16 + struct.unpack_from('<i', b, r + 12)[0] if b[r + 4] & 2 else rd(r + 12)
            if 0 <= d and d + ln <= size:
                parts.append(b[d:d + ln])
    n, cols = struct.unpack_from('<II', s, 4)
    if n != len(parts) or cols != sum(len(p) // 4 for p in parts):
        return 0, len(parts)
    ok = sum(1 for i, p in enumerate(parts) if struct.unpack_from('<II', s, 16 + i * 8) == (len(p) // 4, zlib.crc32(p)))
    return ok, len(parts)

def add_night(night, out, pc=None):
    """NIGHT1: the sidecars that fit the layer's CRPs; NIGHT4: the day sidecars of the clean install's night tracks and
    their day skies"""
    src = os.path.join(night, 'GameData/Track')
    data = os.environ.get('NFS5_DATA', 'M:/Games/nfs5_clean')
    n = 0
    for f in sorted(os.listdir(src)):
        if not f.lower().endswith('.ncl'):
            continue
        crp = os.path.join(out, 'GameData/Track', f[:-4] + '.crp')
        if not os.path.exists(crp):
            crp = os.path.join(data, 'GameData/Track', f[:-4] + '.crp')
        if not os.path.exists(crp):
            print('night colours %s: no %s in the layer or %s, left out' % (f, os.path.basename(crp), data)); continue
        ok, total = ncl_fit(crp, os.path.join(src, f), pc)
        if total <= 0 or ok * 4 < total * 3:
            print('night colours %s: %d of %d parts fit the CRP, left out (run tools/night_colours.py again)' % (f, ok, total))
            continue
        put(os.path.join(src, f), out, 'GameData/Track/' + f); n += 1
        if ok < total:
            print('night colours %s: %d of %d parts fit (the others keep the day colours)' % (f, ok, total))
    print('%d night colour sidecars from %s' % (n, night))
    sky = os.path.join(src, 'Sky')
    if os.path.isdir(sky):
        days = [f for f in sorted(os.listdir(sky)) if re.match(r'^[a-z0-9]+_day\.(bin|fsh|txt)$', f, re.I)]
        for f in days:
            put(os.path.join(sky, f), out, 'GameData/Track/Sky/' + f); n += 1
        print('%d day sky files (NIGHT4) from %s' % (len(days), sky))
    return n

def add_looks(src, out):
    """TOD2: the look of a track's night (runtime/pu_nlook.c), the values tuned with the night tool"""
    n = 0
    for f in sorted(os.listdir(src)):
        if re.match(r'^[a-z0-9_-]+\.nlk$', f):
            dst = os.path.join(out, 'GameData/Track', f)                      # a copy, no link into the repo
            if os.path.exists(dst): os.remove(dst)
            shutil.copyfile(os.path.join(src, f), dst); n += 1
    print('%d night looks (TOD2) from %s' % (n, src))
    return n

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pc', required=True, help='the PC mod install')
    ap.add_argument('--out', default='out/mod')
    ap.add_argument('--extra', action='append', default=[], help='converter output folder to lay over (repeatable)')
    ap.add_argument('--art', action='append', default=[], help='convert_track.py --art-only output: TrackArt over the PC one')
    ap.add_argument('--extra-name', action='append', default=[], help='display name of each --extra track, in order')
    ap.add_argument('--looks', help='the nights\' values (*.nlk, web/server.mjs --tune <folder>); default tools/night_look')
    ap.add_argument('--night', help='tools/night_colours.py output (<dir>/GameData/Track/*.ncl); default '
                    '<nfs5-track-tools>/work/build/night when it exists')
    ap.add_argument('--no-night', action='store_true', help='no night colour sidecars')
    a = ap.parse_args()
    track = os.path.join(a.pc, 'GameData/Track')
    keys = sorted(f[:-4].lower() for f in os.listdir(track) if f.lower().endswith('.hsw'))
    # a track's own names: "aquatica.crp", "aquatica_audio.scn", "aquatica0.lsp"; backups have more dots
    own = re.compile('^(' + '|'.join(map(re.escape, keys)) + r')([a-z0-9_]*)\.([a-z0-9]+)$', re.I)
    n = size = 0
    for d, _, files in [w for r in (track, os.path.join(a.pc, 'FEData/TrackArt')) for w in os.walk(r)]:
        rel = os.path.relpath(d, a.pc).replace(chr(92), '/')
        for f in files:
            m = own.match(f)
            if not m or m.group(3).lower() not in KEEP: continue
            src = os.path.join(d, f)
            put(src, a.out, rel + '/' + f); n += 1; size += os.path.getsize(src)
    for s, t in ALIASES.items():
        src = os.path.join(a.pc, s)
        if os.path.exists(src): put(src, a.out, t); n += 1; size += os.path.getsize(src)
        else: print('missing', s)
    n_art = 0
    for art in a.art:
        d = os.path.join(art, 'FEData/TrackArt')
        for f in sorted(os.listdir(d)):
            m = own.match(f)
            if m and m.group(3).lower() in KEEP:
                put(os.path.join(d, f), a.out, 'FEData/TrackArt/' + f); n_art += 1
    if not a.art:
        print('note: no --art: the loading maps of the converted tracks are the PC install\'s first drawings')
    else:
        print('%d TrackArt files from %s' % (n_art, ', '.join(a.art)))
    for i, extra in enumerate(a.extra):
        n += add_extra(extra, a.out, a.extra_name[i] if i < len(a.extra_name) else None)
    # NIGHT1: NFS4's night colours for the "24 hours" mode (after --extra: they are checked against the layer's own CRPs)
    night = a.night or os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
                                    'nfs5-track-tools', 'work', 'build', 'night')
    if not a.no_night and os.path.isdir(os.path.join(night, 'GameData/Track')):
        n += add_night(night, a.out, a.pc)
    elif not a.no_night:
        print('note: no night colours (%s): the "24 hours" night stays a plain dimming' % night)
    n += add_looks(a.looks or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'night_look'), a.out)
    # PARTS1: the parts shop and car setup pages with the car preview (made from the install's stock layouts)
    import sys; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import parts_layouts
    n += len(parts_layouts.build(a.pc, a.out))
    # LM2: "24 hours..." in the Single Player menu (singleplayer.lay + Endurance.lay from the install's)
    import endurance_layouts
    n += len(endurance_layouts.build(a.pc, a.out))
    # the online room's pages: the damage setting on the room's own page
    import lobby_layouts
    n += len(lobby_layouts.build(a.pc, a.out))
    # TOD1: the time of day on the track screens
    import daytime_layouts
    n += len(daytime_layouts.build(a.pc, a.out))
    print(f'{len(keys)} tracks, {n} files, {size / 1e6:.0f} MB -> {a.out}')
    print(' '.join(keys))

main()
