#!/usr/bin/env python3
"""pgr3-nx (2026-12-02, the per-draw batch): the in-run A/B's halves per target from a renut log's "[renut A/B]" lines
(banjo_renut_ab_targets; each 10 s report gives every target's whole on / off periods since the last report), added up
over the windows where both halves drew at least --min-draws a frame (the standing grid, not the menus or the load).

Per target: fps, the render thread's ms a frame and us a draw, the GPU's ms a frame, each on against off (seconds-
weighted), the difference in % (on against off: negative render or GPU time, or positive fps, is the item saving),
and how many windows had the on half lower in render time (the sign test's count). The control target (1, a key that
does nothing on the Switch) shows the noise.

    python tools/pgr3_ab_sum.py LOG [--min-draws 3000] [--sort render]
"""
import argparse
import re

HALF = (r'([0-9.]+) fps, render thread ([0-9.]+) ms a frame, GPU ([0-9.]+) ms a frame \(([0-9.]+) s\)'
        r'(?:, CPU [0-9.]+ ms a frame \(all threads\))?(?:, main thread [0-9.]+ ms a frame)?(?:, stage(?: thread)? [0-9.]+ ms a frame)?'
        r'(?:, ([0-9.]+) draws a frame, render thread ([0-9.]+) us a draw)?')
PAT = re.compile(r'\[renut A/B\] (.*?) \(target (\d+)(?:, banjo_renut_ab_targets)?\): on ' + HALF + '; off ' + HALF)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--min-draws', type=float, default=3000.0)
    ap.add_argument('--sort', default='render', choices=['render', 'draw', 'fps', 'gpu', 'target'])
    a = ap.parse_args()
    acc = {}
    for line in open(a.log, encoding='utf-8', errors='replace'):
        m = PAT.search(line)
        if not m:
            continue
        name, target = m.group(1), int(m.group(2))
        on = [float(x) if x else 0.0 for x in m.groups()[2:8]]
        off = [float(x) if x else 0.0 for x in m.groups()[8:14]]
        if on[3] <= 0 or off[3] <= 0 or on[4] < a.min_draws or off[4] < a.min_draws:
            continue
        t = acc.setdefault(target, {'name': name, 'n': 0, 'lower': 0, 'on': [0.0] * 6, 'off': [0.0] * 6})
        t['n'] += 1
        t['lower'] += on[1] < off[1]
        for h, v in (('on', on), ('off', off)):
            s = v[3]
            for i in (0, 1, 2, 4, 5):
                t[h][i] += v[i] * s
            t[h][3] += s

    def avg(h, i):
        return h[i] / h[3] if h[3] else 0.0

    rows = []
    for target, t in acc.items():
        on, off = t['on'], t['off']
        d = lambda i: 100.0 * (avg(on, i) - avg(off, i)) / avg(off, i) if avg(off, i) else 0.0  # noqa: E731
        rows.append((target, t, d(0), d(1), d(5), d(2)))
    key = {'render': lambda r: r[3], 'draw': lambda r: r[4], 'fps': lambda r: -r[2], 'gpu': lambda r: r[5],
           'target': lambda r: r[0]}[a.sort]
    rows.sort(key=key)
    print('target  windows  on-lower  fps on/off (%)        render ms on/off (%)     us a draw on/off (%)    '
          'GPU ms on/off (%)       draws  name')
    for target, t, dfps, drender, ddraw, dgpu in rows:
        on, off = t['on'], t['off']
        print('%6d  %7d  %8s  %5.2f/%5.2f (%+5.2f)  %5.2f/%5.2f (%+5.2f)  %5.2f/%5.2f (%+5.2f)  %5.2f/%5.2f (%+5.2f)  '
              '%5.0f  %s' % (target, t['n'], '%d/%d' % (t['lower'], t['n']), avg(on, 0), avg(off, 0), dfps,
                             avg(on, 1), avg(off, 1), drender, avg(on, 5), avg(off, 5), ddraw, avg(on, 2),
                             avg(off, 2), dgpu, avg(on, 4), t['name'][:70]))


if __name__ == '__main__':
    main()
