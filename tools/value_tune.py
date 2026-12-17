#!/usr/bin/env python3
"""pgr3-nx (2026-12-15, pointer guessing): the rules of tools/value_guess.py from a recording, by the cache model the prefetch
rules are found with (tools/miss_replay.cpp, its `guess` rule: what goes through a guessed pointer does not wait for the pointer's
own load, a wrong guess costs 15 cycles from the moment that load is there, every guess 2).

  python value_tune.py --replay miss_replay.exe --sites sites.tsv --stats stats.tsv --prefetch app/src/cpu/hot/prefetch_ahead.txt
                       --train T1.bin T2.bin ... --test TEST.bin --out value_guess.txt [--least 0.99] [--visits 500]

sites.tsv: tools/value_sites.py (the recording's sites as guest instructions). stats.tsv: tools/value_replay.cpp --out (how often
each 32-bit load has the value it had the last time). The game's prefetch rules are in every set: a guess is judged on top of them.

1. The census of the model with the prefetch rules: the cycles each thread stood behind a pointer, by the load that fetched it.
2. Candidates: such loads into a register that come out the same at least --least of the time; by the cycles stood behind them.
3. The first 10, 25, 50, ... candidates as sets; the best one, then each of its rules left out in turn: a rule the model is not
   slower without goes.
4. That set on the test recording, which the search never saw.
"""
import argparse, collections, os, re, subprocess, sys, tempfile

def replay(a, sets, traces, census=None):
    """[(all cycles, {thread: (cycles, waited)})] per set."""
    path = os.path.join(a.tmp, 'sets_%d.txt' % replay.n); replay.n += 1
    with open(path, 'w') as f:
        for k, rules in enumerate(sets):
            f.write('set s%d\n' % k + ''.join('%d %s\n' % r for r in rules))
    cmd = [a.replay] + traces + ['--sets', path] + a.model.split()
    if census: cmd += ['--census', a.names, census]
    r = subprocess.run(cmd, capture_output=True, text=True)
    out = []
    for l in r.stdout.splitlines():
        w = l.split()
        if len(w) >= 3 and re.fullmatch(r's\d+', w[0]):
            out.append((int(w[1]), {int(x.split(':')[0]): tuple(int(v) for v in x.split(':')[1:3]) for x in w[3:]}))
    if census: return out
    if len(out) != len(sets): sys.exit('value_tune: the replay failed: ' + (r.stderr or r.stdout)[-400:])
    return out
replay.n = 0

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--replay', required=True); ap.add_argument('--sites', required=True); ap.add_argument('--stats', required=True)
    ap.add_argument('--names', required=True, help="the recording's logs/miss_trace_sites.txt")
    ap.add_argument('--prefetch', default=''); ap.add_argument('--train', nargs='+', required=True); ap.add_argument('--test', nargs='*', default=[])
    ap.add_argument('--out', required=True); ap.add_argument('--least', type=float, default=0.99); ap.add_argument('--visits', type=int, default=500)
    ap.add_argument('--model', default='', help='more arguments for the replay'); ap.add_argument('--most', type=int, default=0)
    a = ap.parse_args()
    a.tmp = tempfile.mkdtemp()
    site, by_pc = {}, collections.defaultdict(list)
    for l in open(a.sites, encoding='utf-8'):
        p = l.rstrip('\n').split('\t')
        s = dict(id=int(p[0]), func=int(p[3], 16), pc=int(p[4], 16), reg=p[5], used=int(p[8]))
        site[s['id']] = s
        if s['pc']: by_pc[s['pc']].append(s)
    stats = {}
    for n, l in enumerate(open(a.stats)):
        if n:
            p = l.split('\t'); stats[int(p[0])] = (int(p[4]), int(p[5]))   # visits, the same as the last time
    base = []
    if a.prefetch and os.path.isfile(a.prefetch):
        for l in open(a.prefetch, encoding='utf-8'):
            w = l.split('#', 1)[0].split()
            if len(w) >= 2 and w[1] not in ('trail', 'fan', 'rel', 'guess'):
                for s in by_pc.get(int(w[0], 16), []):
                    if w[1] in ('ahead', 'logat') or s['reg']: base.append((s['id'], ' '.join(w[1:])))
    print('value_tune: %d prefetch rules of the game in every set (as %s)' % (len(base), os.path.basename(a.prefetch) if base else 'none'))
    census = os.path.join(a.tmp, 'census.txt').replace('\\', '/')
    replay(a, [base], a.train, census)        # (writes the census, prints no set)
    b0 = replay(a, [base], a.train)[0]
    behind, stall = {}, {}
    for l in open(census, encoding='utf-8', errors='replace'):
        if l.startswith('#'): continue
        head, _, tail = l.partition(' | ')
        w = head.split()
        if len(w) < 5 or not w[0].isdigit(): continue
        stall[int(w[0])] = int(w[-2])
        t = tail.split()
        if len(t) >= 3: behind[int(w[0])] = int(t[2])
    tot = sum(v[0] for v in b0[1].values()); wait = sum(v[1] for v in b0[1].values())
    print('value_tune: without guesses %d M cycles, %.1f %% of them waiting for loads; by thread: %s' % (b0[0] // 1000000, 100 * wait / max(1, tot),
          ', '.join('%d: %d M, %.0f %%' % (t, v[0] // 1000000, 100 * v[1] / max(1, v[0])) for t, v in sorted(b0[1].items(), key=lambda x: -x[1][0])[:8])))
    allb = sum(behind.values())
    cand = []
    for sid, bh in sorted(behind.items(), key=lambda x: -x[1]):
        s, st = site.get(sid), stats.get(sid)
        if not bh or not s or not s['reg'] or not s['pc'] or not st or st[0] < a.visits: continue
        cand.append((sid, bh, st))
    print('value_tune: stood behind a pointer: %d units in all; behind one loaded into a register by a 32-bit load: %d (%.0f %%), %d such loads' % (
        allb, sum(c[1] for c in cand), 100 * sum(c[1] for c in cand) / max(1, allb), len(cand)))
    for name, f in (('the same as the last time 99 % or more', lambda h: h >= 0.99), ('95 to 99 %', lambda h: 0.95 <= h < 0.99), ('50 to 95 %', lambda h: 0.5 <= h < 0.95), ('under 50 %', lambda h: h < 0.5)):
        s = [c for c in cand if f(c[2][1] / c[2][0])]
        print('   %-40s %4d loads, %5.1f %% of that' % (name, len(s), 100 * sum(c[1] for c in s) / max(1, sum(c[1] for c in cand))))
    good = [c for c in cand if c[2][1] >= a.least * c[2][0]]
    if a.most: good = good[:a.most]
    ks = sorted(set([k for k in (5, 10, 25, 50, 100, 150, 200, 300, 500, 800) if k < len(good)] + [len(good)]))
    res = replay(a, [base + [(c[0], 'guess') for c in good[:k]] for k in ks], a.train)
    best = (b0[0], 0)
    for k, r in zip(ks, res):
        print('   the first %4d: %7.3f %% of the cycles without guesses' % (k, 100 * r[0] / b0[0]))
        if r[0] < best[0]: best = (r[0], k)
    chosen = good[:best[1]]
    for rnd in range(2):          # each one left out: does the model miss it?
        if len(chosen) < 2: break
        res = replay(a, [base + [(c[0], 'guess') for c in chosen]] + [base + [(c[0], 'guess') for j, c in enumerate(chosen) if j != i] for i in range(len(chosen))], a.train)
        keep = [c for c, r in zip(chosen, res[1:]) if r[0] > res[0][0]]
        print('   left out in turn: %d of %d are missed (%.3f %% with all of them)' % (len(keep), len(chosen), 100 * res[0][0] / b0[0]))
        if len(keep) == len(chosen): break
        chosen = keep
    final = replay(a, [base, base + [(c[0], 'guess') for c in chosen]], a.train)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# pgr3-nx: the pointer guesses of tools/value_guess.py (tools/value_tune.py from a recording; docs/pgr3-notes.md).\n')
        f.write('# <address> last   # function, visits in the recording, how often the same as the last time, the model\'s wait behind the pointer\n')
        seen = set()
        for sid, bh, st in chosen:
            s = site[sid]
            if s['pc'] in seen: continue
            seen.add(s['pc'])
            f.write('%08X last    # sub_%08X %d visits, %.2f %% the same, %d behind it\n' % (s['pc'], s['func'], st[0], 100 * st[1] / st[0], bh))
    print('value_tune: %d rules -> %s; the model: %.3f %% of the cycles without them' % (len(chosen), a.out, 100 * final[1][0] / final[0][0]))
    for t, v in sorted(final[0][1].items(), key=lambda x: -x[1][0])[:8]:
        w = final[1][1].get(t, v)
        print('   thread %3d: %6d M cycles -> %7.3f %% (waiting %4.1f -> %4.1f %%)' % (t, v[0] // 1000000, 100 * w[0] / max(1, v[0]), 100 * v[1] / max(1, v[0]), 100 * w[1] / max(1, w[0])))
    if a.test and chosen:
        r = replay(a, [base, base + [(c[0], 'guess') for c in chosen]], a.test)
        print('value_tune: on the test recording: %.3f %% of its cycles without guesses' % (100 * r[1][0] / r[0][0]))
        for t, v in sorted(r[0][1].items(), key=lambda x: -x[1][0])[:8]:
            w = r[1][1].get(t, v)
            print('   thread %3d: %6d M cycles -> %7.3f %% (waiting %4.1f -> %4.1f %%)' % (t, v[0] // 1000000, 100 * w[0] / max(1, v[0]), 100 * v[1] / max(1, v[0]), 100 * w[1] / max(1, w[0])))
    return 0

if __name__ == '__main__':
    sys.exit(main())
