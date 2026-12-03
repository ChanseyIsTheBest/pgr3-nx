#!/usr/bin/env python3
"""pgr3-nx (2026-12-03): console runs of the same scripted drive (tools/pgr3_console_run.py with one toml's
input_script: every press at the same second from the game's start) compared 10 s window by 10 s window: Renut's
"10.0 s:" lines (fps, the render thread's and the GPU's ms a frame), each window by its end's seconds since the
log's first line, and the GPU profile's passes (renut_gpu_profile with banjo_renut_diag_gpu_shaders) summed over a span
of seconds. Reads only.

    python tools/pgr3_run_compare.py RUN_A.log RUN_B.log [...] [--from S] [--to S] [--top 15]
"""
import argparse
import collections
import datetime
import re

LINE = re.compile(r'^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+)\]')
WIN = re.compile(r'\] 10\.0 s: (\d+) game frames \(([0-9.]+) fps\), render thread busy ([0-9.]+) ms a frame '
                 r'\(\d+ frames\), GPU ([0-9.]+) ms a frame \(\d+ frames\); (\d+) draws')
PROF = re.compile(r'GPU profile: ([0-9.]+) ms per frame over (\d+) frames')
PASS = re.compile(r'^\s+([0-9.]+) ms\s+(.*?)(?:\s+\(([0-9.]+) draws a frame\))?\s*$')


def stamp(s):
    return datetime.datetime.strptime(s, '%Y-%m-%d %H:%M:%S.%f')


def read(path):
    lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
    t0 = None
    wins, profs = [], []
    i = 0
    while i < len(lines):
        ln = lines[i]
        m = LINE.match(ln)
        if m:
            t = stamp(m.group(1))
            if t0 is None:
                t0 = t
            sec = (t - t0).total_seconds()
            w = WIN.search(ln)
            if w:
                wins.append((sec, int(w.group(1)), float(w.group(2)), float(w.group(3)), float(w.group(4)),
                             int(w.group(5))))
            p = PROF.search(ln)
            if p:
                n = int(p.group(2))
                passes = collections.Counter()
                i += 1
                while i < len(lines) and PASS.match(lines[i]):
                    pm = PASS.match(lines[i])
                    key = pm.group(2).split(' | ')[0] if pm.group(2).startswith('draws') else pm.group(2)
                    if ' | PS ' in pm.group(2):
                        key = 'PS ' + pm.group(2).split(' | PS ')[1].split()[0] + ' @ ' + pm.group(2).split(' | ')[0][6:]
                    passes[key] += float(pm.group(1))
                    i += 1
                profs.append((sec, n, float(p.group(1)), passes))
                continue
        i += 1
    return wins, profs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('logs', nargs='+')
    ap.add_argument('--from', dest='t0', type=float, default=0.0)
    ap.add_argument('--to', dest='t1', type=float, default=1e9)
    ap.add_argument('--top', type=int, default=15)
    a = ap.parse_args()
    runs = [read(p) for p in a.logs]
    names = [p.replace('\\', '/').split('/')[-2] for p in a.logs]
    print('window(s) ' + ' | '.join(f'{n[:22]:>22}' for n in names) + '   (fps / render ms / GPU ms)')
    keys = sorted(set(round(w[0] / 10) * 10 for r in runs for w in r[0]))
    tot = [[0.0, 0.0, 0.0, 0] for _ in runs]
    for k in keys:
        if not a.t0 <= k <= a.t1:
            continue
        cells = []
        for j, (wins, _) in enumerate(runs):
            w = next((w for w in wins if abs(w[0] - k) < 5), None)
            if w:
                cells.append(f'{w[2]:5.1f} {w[3]:5.1f} {w[4]:5.1f}')
                t = tot[j]
                t[0] += w[1]
                t[1] += w[3] * w[1]
                t[2] += w[4] * w[1]
                t[3] += 1
            else:
                cells.append(' ' * 17)
        print(f'{k:6.0f}    ' + ' | '.join(f'{c:>22}' for c in cells))
    # windows where every run drew the same number of draws: the same work (a deterministic stretch), the fair compare
    same = []
    for k in keys:
        if not a.t0 <= k <= a.t1:
            continue
        ws = [next((w for w in r[0] if abs(w[0] - k) < 5), None) for r in runs]
        if all(ws) and ws[0][5] > 1000 and max(w[5] for w in ws) - min(w[5] for w in ws) <= 0.005 * ws[0][5]:
            same.append(ws)
    if same and len(runs) > 1:
        print(f'{len(same)} windows with the same draw count (within 0.5 %) in every run (the same work):')
        for j, n in enumerate(names):
            fr = sum(ws[j][1] for ws in same)
            rr = sum(ws[j][3] * ws[j][1] for ws in same)
            gg = sum(ws[j][4] * ws[j][1] for ws in same)
            print(f'   {n}: render {rr / fr:.2f} ms, GPU {gg / fr:.2f} ms a frame')
    for j, n in enumerate(names):
        fr, rr, gg, c = tot[j]
        if fr:
            print(f'{n}: {c} windows, {fr} frames: render {rr / fr:.2f} ms, GPU {gg / fr:.2f} ms a frame')
    for j, n in enumerate(names):
        acc = collections.Counter()
        frames = 0
        ms = 0.0
        for sec, cnt, total, passes in runs[j][1]:
            if a.t0 <= sec <= a.t1:
                frames += cnt
                ms += total * cnt
                for k2, v in passes.items():
                    acc[k2] += v * cnt
        if frames:
            print(f'== {n}: GPU profile {ms / frames:.2f} ms a frame over {frames} frames')
            for k2, v in acc.most_common(a.top):
                print(f'   {v / frames:7.3f} ms  {k2}')


if __name__ == '__main__':
    main()
