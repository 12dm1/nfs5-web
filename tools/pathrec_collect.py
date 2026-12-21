"""PATHREC: cut the player's recorded laps out of a log into recordings for the PC line tool.

    python tools/pathrec_collect.py <log> [--out DIR]

<log>: the web server's stdout (the game page opened with ?log=1&env=PATHREC=1) or a test's game.log. The runtime
(runtime/pu_paint.c pu_pathrec) writes "[pathrec] # race <k> track=<name>" at each race's start and "[pathrec] S,..." rows
in the PC wrapper's race-trace format. Each race longer than 30 s becomes <DIR>/<yyyymmdd-hhmmss>_<track>_<k>/dx11z_trace.csv
(DIR default: M:/Games/nfspu_nglide/_mod/reports/line_record), which
`python -m _mod.tools.atmo_editor.ai_record make <track> --rec <that dir>` turns into the AI line.
"""
import argparse
import os
import re
import time

TICKS = 64.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--out', default='M:/Games/nfspu_nglide/_mod/reports/line_record')
    ap.add_argument('--min-s', type=float, default=30.0)
    a = ap.parse_args()
    races, cur = [], None
    for line in open(a.log, encoding='latin1', errors='replace'):
        i = line.find('[pathrec] ')
        if i < 0:
            continue
        body = line[i + 10:].rstrip('\r\n')
        if body.startswith('# race'):
            m = re.search(r'track=(\S+)', body)
            cur = {'track': (m.group(1) if m else 'unknown').lower(), 'rows': [], 'first': None, 'last': 0}
            races.append(cur)
        elif body.startswith('S,') and cur is not None:
            t = int(body.split(',', 2)[1])
            cur['first'] = t if cur['first'] is None else cur['first']
            cur['last'] = t
            cur['rows'].append(body)
    stamp = time.strftime('%Y%m%d-%H%M%S', time.localtime(os.path.getmtime(a.log)))
    n = 0
    for k, r in enumerate(races):
        dur = (r['last'] - (r['first'] or 0)) / TICKS
        if dur < a.min_s:
            continue
        d = os.path.join(a.out, '%s_%s_%d' % (stamp, r['track'], k))
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, 'dx11z_trace.csv'), 'w', encoding='latin1') as f:
            f.write('# race track=%s\n' % r['track'])
            f.write('\n'.join(r['rows']) + '\n')
        print('%s: %s, %.0f s, %d rows' % (d, r['track'], dur, len(r['rows'])))
        n += 1
    if not n:
        print('no race longer than %.0f s with [pathrec] rows in %s' % (a.min_s, a.log))


if __name__ == '__main__':
    main()
