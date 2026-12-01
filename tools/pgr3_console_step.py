#!/usr/bin/env python3
"""pgr3-nx (2026-12-02): interactive steps on the console while PGR3 runs (title 05B9FC688B8A9000): each argument a
press (`A`, `START`, `DDOWN`...; `hold:BTN:MS`), `wait:S`, or `shot:NAME` (out/console_runs/explore/NAME.jpg). Refuses
when the running title is not PGR3's. Only sys-botbase presses and screenshots; nothing on the card.

    python tools/pgr3_console_step.py wait:2 A wait:3 shot:menu1
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import switch_remote as sr  # noqa: E402

PGR3 = 0x05B9FC688B8A9000
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'out', 'console_runs', 'explore')


def main():
    os.makedirs(OUT, exist_ok=True)
    bot = sr.Bot(sr.host_of([]), timeout=15)
    words = bot.ask('getTitleID', timeout=8).split()
    t = int(words[-1], 16) if words and all(c in '0123456789abcdefABCDEF' for c in words[-1]) else 0
    if t != PGR3:
        bot.close()
        raise SystemExit('the running title is %016X, not PGR3: nothing pressed' % t)
    began = time.time()
    for step in sys.argv[1:]:
        if step.startswith('wait:'):
            time.sleep(float(step[5:]))
        elif step.startswith('shot:'):
            path = os.path.join(OUT, step[5:] + '.jpg')
            bot.shot(path)
            print('%.1f s shot %s' % (time.time() - began, step[5:]), flush=True)
        elif step.startswith('hold:'):
            _, btn, ms = step.split(':')
            bot.send('press ' + btn)
            time.sleep(int(ms) / 1000.0)
            bot.send('release ' + btn)
        else:
            bot.send('click ' + step)
            time.sleep(0.25)
    bot.close()


if __name__ == '__main__':
    main()
