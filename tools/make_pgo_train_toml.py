#!/usr/bin/env python3
"""pgr3-nx (2026-12-03, the user: "do PGO+LTO make sure you train on an actual race by driving"): the PGO training run's
config: the shipped renut.toml (dist/switch/pgr3-nx), the Playtime route into Tokyo's race (make_batch_ab_toml.py's),
the accelerator (RT) held from 230 s for the rest of the run, and the steering wandering from 236 s: the left stick's x
only (input_script_sticks_axes 1), at a gentle amplitude (input_script_sticks_amp), so the car drives on through the
race, scraping the walls rather than spinning, while the AI races and the city streams in. No A/B targets, no census:
the paths a release runs.

    python tools/make_pgo_train_toml.py [--out out/pgo_train_tokyo.toml] [--drive-s 900] [--amp 12000]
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
    ap.add_argument('--drive-s', type=int, default=900, help='seconds the accelerator is held, from 230 s')
    ap.add_argument('--amp', type=int, default=12000, help='the steering wander amplitude (of 32767)')
    a = ap.parse_args()
    base = open(os.path.join(here, '..', 'dist', 'switch', 'pgr3-nx', 'renut.toml'), encoding='utf-8').read()
    m.COMMENTS.clear()
    m.AFTER.clear()
    route = ab.ROUTE.rstrip('"') + ',230:RT@%d"' % a.drive_s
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
