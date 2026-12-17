#!/usr/bin/env python3
"""pgr3-nx (2026-12-01; rr6-nx's tools/console_run.py of 2026-11-05, credit the RR6 port): one test run on the console,
unattended, through tools/switch_remote.py's sys-botbase and ftp, only in this port's folder on the card.

    python tools/pgr3_console_run.py NAME --title HEX [--toml FILE] [--nro FILE] [--shaders FILE]
                                     [--put LOCAL=REMOTE ...] [--shots 30,60,...] [--until SECONDS] [--no-kill]

Uploads the toml as pgr3.toml (the only one the NRO reads), the NRO as pgr3-nx.nro and the DKSH cache as
deko3d_shaders.bin when given; reads a screenshot of the Home menu and presses A only if the game is not running (the
PGR3 tile must be the selected one: check `shot` first); then the running title must be --title within 10 s, else no
more presses. Screenshots at the --shots seconds (pixelPeek stalls the game ~250 ms: keep them out of measured windows),
the game closed at --until (HOME, X, A), the newest renut_NNN.log, deko3d.log and logs/rex/* fetched into
out/console_runs/NAME. The game's own presses come from the toml's input_script (exact times from its start).
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import switch_remote as sr  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def put(host, local, remote):
    """One file into the port's folder, its size on the card checked (switch_remote's ftp_put_file, with retries)."""
    began = time.time()
    sr.ftp_put_file(host, local, sr.sd_path(remote))
    print('put %s -> %s (%.1f MB in %.0f s)' % (os.path.basename(local), remote, os.path.getsize(local) / 1048576.0,
                                               time.time() - began), flush=True)


def title_of(bot):
    words = bot.ask('getTitleID', timeout=8.0).split()
    t = words[-1] if words else ''
    return int(t, 16) if t and all(c in '0123456789abcdefABCDEF' for c in t) else 0


def close_game(bot, want):
    # 2026-12-14: up to four times: after a long run without a press the virtual controller is asleep and the first press
    # (or the one after HOME) is lost; what follows then only resumes the game, and the next round closes it.
    for _ in range(4):
        bot.send('click HOME')
        time.sleep(3.0)
        bot.send('click X')
        time.sleep(2.0)
        bot.send('click A')
        for _ in range(16):
            time.sleep(0.5)
            if title_of(bot) != want:
                time.sleep(1.5)
                return 'closed'
    return 'STILL RUNNING (not killed: look at the console)'


def fetch(host, out):
    got = []
    try:
        logs = sr.ftp_sizes(host, sr.sd_path('logs'))
        top = sr.ftp_sizes(host, sr.sd_path())
        rex = sr.ftp_sizes(host, sr.sd_path('logs/rex'))
        newest = sorted(n for n in logs if n.startswith('renut_') and n.endswith('.log'))[-1:]
        items = [(sr.sd_path('logs/' + n), os.path.join(out, n), logs[n]) for n in newest]
        if 'deko3d.log' in top:
            items.append((sr.sd_path('deko3d.log'), os.path.join(out, 'deko3d.log'), top['deko3d.log']))
        os.makedirs(os.path.join(out, 'rex'), exist_ok=True)
        for n, size in rex.items():
            if n.endswith('.log'):
                items.append((sr.sd_path('logs/rex/' + n), os.path.join(out, 'rex', n), size))
        failed = sr.ftp_get_many(host, items)
        got = [i[1] for i in items if i[0] not in failed]
    except Exception as e:
        print('log fetch stopped:', e, flush=True)
    return got


def main():
    a = argparse.ArgumentParser()
    a.add_argument('name')
    a.add_argument('--title', required=True)
    a.add_argument('--toml')
    a.add_argument('--nro')
    a.add_argument('--shaders')
    a.add_argument('--put', action='append', default=[])
    a.add_argument('--shots', default='')
    # pgr3-nx (2026-12-03, the race start's one-frame pink flashes: a screenshot cannot catch them): the Capture button
    # held at these seconds, the console's own video of the last ~30 s saved to the Album (album-get fetches it).
    a.add_argument('--captures', default='')
    a.add_argument('--until', type=float, default=180)
    a.add_argument('--no-kill', action='store_true')
    args = a.parse_args()
    want = int(args.title, 16)
    host = sr.host_of(sys.argv)
    sr.SD_ROOT = sr.root_of(sys.argv)
    if not sr.SD_ROOT or not sr.SD_ROOT.startswith('/switch/pgr3-nx'):
        raise SystemExit('the card folder is not /switch/pgr3-nx: nothing done')
    out = os.path.join(ROOT, 'out', 'console_runs', args.name)
    os.makedirs(out, exist_ok=True)
    bot = sr.Bot(host, timeout=15)
    now = title_of(bot)
    if now:
        print('a title is running (%016X): stopping, nothing sent' % now)
        sys.exit(1)
    if args.toml:
        put(host, args.toml, 'pgr3.toml')
    if args.nro:
        put(host, args.nro, 'pgr3-nx.nro')
    if args.shaders:
        put(host, args.shaders, 'deko3d_shaders.bin')
    for spec in args.put:
        local, remote = spec.split('=', 1)
        put(host, local, remote)
    bot.shot(os.path.join(out, 'home.jpg'))
    bot.send('click A')
    start = None
    for _ in range(20):
        time.sleep(0.5)
        t = title_of(bot)
        if t == want:
            start = time.time()
            break
        if t:
            print('WRONG TITLE %016X: stopping, no more presses' % t)
            sys.exit(1)
    if start is None:
        print('the game did not start: stopping, no more presses')
        sys.exit(1)
    print('started', time.strftime('%H:%M:%S'), flush=True)
    events = [(float(x), 'shot') for x in args.shots.split(',') if x.strip()]
    events += [(float(x), 'capture') for x in args.captures.split(',') if x.strip()]
    for s, kind in sorted(events):
        if s > args.until:
            break
        wait = start + s - time.time()
        if wait > 0:
            time.sleep(wait)
        try:
            if kind == 'capture':
                bot.send('press CAPTURE')
                time.sleep(1.5)
                bot.send('release CAPTURE')
                print('capture held at %d s (%s)' % (s, time.strftime('%H:%M:%S')), flush=True)
            else:
                bot.shot(os.path.join(out, 'shot_%04d.jpg' % int(s)))
                print('shot at %d s' % s, flush=True)
        except (OSError, ValueError) as e:
            print(kind, s, 'failed:', e, flush=True)
    wait = start + args.until - time.time()
    if wait > 0:
        time.sleep(wait)
    alive = title_of(bot) == want
    print('running at the end:', alive, time.strftime('%H:%M:%S'), flush=True)
    if alive and not args.no_kill:
        print('closing:', close_game(bot, want), flush=True)
    bot.close()
    if not args.no_kill:
        fetch(host, out)
    print('out', os.path.normpath(out))


if __name__ == '__main__':
    main()
