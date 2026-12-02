#!/usr/bin/env python3
"""pgr3-nx (2026-12-03, the user: "do PGO+LTO make sure you train on an actual race by driving"): the PGO training run's
config: the shipped renut.toml (dist/switch/pgr3-nx), the Playtime route into a city's street race (make_batch_ab_toml.py's
route; --city, the user: "Make sure you train on multiple tracks"), the driving from 230 s: the accelerator (RT) in
bursts with a short reverse (LT) after each (backing off a barrier), the steering wandering from 236 s: the left stick's
x only (input_script_sticks_axes 1), at a moderate amplitude (input_script_sticks_amp), so the car keeps moving through
the race (1 lap, no opponents), scraping the walls, while the city streams in. No A/B targets, no census: the paths a
release runs.

    python tools/make_pgo_train_toml.py [--city tokyo|vegas|newyork|london|nurburgring] [--out FILE]
                                        [--drive-s 900] [--amp 20000] [--burst 10] [--reverse 3]
"""
import argparse
import os
import sys
import tomllib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_batch_ab_toml as ab  # noqa: E402
import make_pgr3_tomls as m  # noqa: E402

CITY_DOWNS = {'tokyo': 0, 'vegas': 1, 'newyork': 2, 'london': 3, 'nurburgring': 4}


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    # pgr3-nx (2026-12-03, the user: "Make sure you train on multiple tracks"): the Playtime street race's city, chosen
    # with DOWNs after "Choose City" (tools/pgr3_city_compare.sh's order; the earlier London training's presses).
    ap.add_argument('--city', default='tokyo', choices=list(CITY_DOWNS))
    ap.add_argument('--out', default=None, help='default: out/pgo_train_<city>.toml')
    ap.add_argument('--drive-s', type=int, default=900, help='seconds of driving, from 230 s')
    ap.add_argument('--amp', type=int, default=20000, help='the steering wander amplitude (of 32767)')
    # (con79: the accelerator held throughout pinned the car against the first turn's barrier at 0 mph from ~300 s.)
    ap.add_argument('--burst', type=int, default=10, help='seconds of accelerator (RT) in each cycle')
    ap.add_argument('--reverse', type=int, default=3, help='seconds of brake / reverse (LT) after each burst')
    a = ap.parse_args()
    base = open(os.path.join(here, '..', 'dist', 'switch', 'pgr3-nx', 'renut.toml'), encoding='utf-8').read()
    m.COMMENTS.clear()
    m.AFTER.clear()
    presses = []
    t = 230
    while t < 230 + a.drive_s:
        presses.append('%d:RT@%d' % (t, a.burst))
        presses.append('%d:LT@%d' % (t + a.burst, a.reverse))
        t += a.burst + a.reverse
    # The city: its DOWNs between "Choose City" (112 s) and the route's A (124 s), two seconds apart from 115 s.
    route = ab.ROUTE
    downs = ','.join('%d:DOWN@4r' % (115 + 2 * i) for i in range(CITY_DOWNS[a.city]))
    if downs:
        assert '112:A@4r,124:A@4r' in route, 'the route changed: place the city DOWNs again'
        route = route.replace('112:A@4r,124:A@4r', '112:A@4r,%s,124:A@4r' % downs)
    route = route.rstrip('"') + ',' + ','.join(presses) + '"'
    out = a.out or os.path.join(here, '..', 'out', 'pgo_train_%s.toml' % a.city)
    keys = {
        'input_script': route,
        'input_script_sticks': '236',
        'input_script_sticks_axes': '1',
        'input_script_sticks_amp': str(a.amp),
    }
    text = m.apply(base, keys)
    tomllib.loads(text)
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print(out)


if __name__ == '__main__':
    main()
