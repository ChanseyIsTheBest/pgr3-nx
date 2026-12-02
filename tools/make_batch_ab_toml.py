#!/usr/bin/env python3
"""pgr3-nx (2026-12-02): the per-draw batch's console A/B config: the shipped renut.toml (dist/switch/pgr3-nx) with
Tokyo's start-grid route (the car standing on the grid: the steadiest heavy scene, ~3,390 draws a frame, the render
thread the limit), an in-run A/B list rotating 4 s halves, and the batch's census. Two keys that are off by default
(slower on banjo-nx's console) are on here so that their own A/B halves say what they do for PGR3.

    python tools/make_batch_ab_toml.py [--out out/con_batch_ab.toml] [--targets "410,411,..."]
"""
import argparse
import os
import sys
import tomllib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_pgr3_tomls as m  # noqa: E402

ROUTE = ('"20:A@4r,24:A@4r,28:A@4r,32:A@4r,36:A@4r,44:B@4r,46:B@4r,48:B@4r,50:B@4r,52:B@4r,54:B@4r,62:START@4r,'
         '74:A@4r,84:DOWN@4r,92:A@4r,102:A@4r,112:A@4r,124:A@4r,136:A@4r,150:START@4r,165:START@4r,180:START@4r,'
         '195:A@4r"')
# pgr3-nx (2026-12-02): the three STARTs skip the intro and leave the grid running only while loading is slow enough that
# the first lands in the intro; faster builds (con71, con72) had the intro over by 150 s, so they paused, unpaused and
# paused again (Gotham TV's pause menu over the grid). The A at 195 s takes "CONTINUE EVENT" (the selected line) when
# paused and is one tap on a car standing at the start when not: the grid running either way.
# The batch's new items (410-412); the render thread's existing per-draw switches that are on (their off halves: what
# each saves PGR3); two that are off by default, on here (65 host packets, 53 texture slot skip); 1, a do-nothing control.
TARGETS = ('410,411,412,28,30,31,32,36,37,38,39,41,42,62,63,71,72,81,82,84,172,177,178,186,187,232,235,237,239,240,'
           '401,53,65,1')


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=os.path.join(here, '..', 'out', 'con_batch_ab.toml'))
    ap.add_argument('--targets', default=TARGETS)
    ap.add_argument('--half', default='4')
    ap.add_argument('--no-census', action='store_true', help='pgr3_draw_census off (a count a draw: ~0.7 %%)')
    ap.add_argument('--counts', action='store_true',
                    help='banjo_renut_draw_counts on (the 10 s report\'s per-draw statistics; a release, '
                         'log_level "off", never counts them: off by default since con72)')
    a = ap.parse_args()
    base = open(os.path.join(here, '..', 'dist', 'switch', 'pgr3-nx', 'renut.toml'), encoding='utf-8').read()
    m.COMMENTS.clear()  # (the shipped file has its comments already)
    m.AFTER.clear()
    keys = {
        'input_script': ROUTE,
        'banjo_renut_ab_targets': '"%s"' % a.targets,
        'banjo_renut_ab_s': a.half,
        'pgr3_draw_census': 'false' if a.no_census else 'true',
        'pgr3_inflate_verify': '0',
        # pgr3-nx (2026-12-02): the logs kept for the A/B lines, the statistics counting off as in a release
        'banjo_renut_draw_counts': 'true' if a.counts else 'false',
    }
    listed = set(a.targets.split(','))
    if '65' in listed:  # off by default: on for the run so that its A/B measures it
        keys['banjo_renut_host_packets'] = 'true'
    if '53' in listed:
        keys['banjo_renut_texture_slot_skip'] = 'true'
    text = m.apply(base, keys)
    tomllib.loads(text)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print(a.out, len(a.targets.split(',')), 'targets')


if __name__ == '__main__':
    main()
