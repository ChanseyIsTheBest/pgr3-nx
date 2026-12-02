#!/usr/bin/env python3
"""pgr3-nx (2026-12-03, the user: "do PGO+LTO make sure you train on an actual race by driving"): the PGO training run's
config: the shipped renut.toml (dist/switch/pgr3-nx), the Playtime route into Tokyo's race (make_batch_ab_toml.py's),
the driving from 230 s: the accelerator (RT) in bursts with a short reverse (LT) after each (backing off a barrier),
the steering wandering from 236 s: the left stick's x only (input_script_sticks_axes 1), at a moderate amplitude
(input_script_sticks_amp), so the car keeps moving through the race, scraping the walls, while the AI races and the
city streams in. No A/B targets, no census: the paths a release runs.

    python tools/make_pgo_train_toml.py [--out out/pgo_train_tokyo.toml] [--drive-s 900] [--amp 20000]
                                        [--burst 10] [--reverse 3]
"""
import argparse
import os
import sys
import tomllib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_batch_ab_toml as ab  # noqa: E402
import make_pgr3_tomls as m  # noqa: E402


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(here, '..', 'out', 'pgo_train_tokyo.toml'))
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
    route = ab.ROUTE.rstrip('"') + ',' + ','.join(presses) + '"'
    keys = {
        'input_script': route,
        'input_script_sticks': '236',
        'input_script_sticks_axes': '1',
        'input_script_sticks_amp': str(a.amp),
    }
    text = m.apply(base, keys)
    tomllib.loads(text)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print(a.out)


if __name__ == '__main__':
    main()
