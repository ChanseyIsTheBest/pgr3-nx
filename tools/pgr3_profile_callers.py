#!/usr/bin/env python3
"""pgr3-nx (2026-12-02): the Switch profiler's sampled stacks (rex_profile.log, "stack image+A <- image+B ..." lines
under each thread) grouped by the function of their first frame: the function whose call was running when the thread
was sampled (the first frame is the return address of the sampled function's caller). With --callee, only the stacks
whose leaf (from the same report's "pc" lines) cannot be told apart, so instead: the share of each caller site, which
says who calls the hot leaf functions (memmove, the surface lookup, the vertex conversion). Reads only.

    python tools/pgr3_profile_callers.py rex_profile.log --elf out/elf/X.elf --thread "renut render" [--min-cpu 150]
        [--top 30] [--sites]
"""
import argparse
import bisect
import collections
import re
import subprocess

NM = r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe'


def symbols(elf):
    out = subprocess.run([NM, '-n', '-C', '--defined-only', elf], capture_output=True, text=True).stdout
    addrs, names = [], []
    for line in out.splitlines():
        parts = line.split(' ', 2)
        if len(parts) == 3 and parts[1] in 'tTwW':
            addrs.append(int(parts[0], 16))
            names.append(parts[2])
    return addrs, names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--elf', required=True)
    ap.add_argument('--thread', default='renut render')
    ap.add_argument('--min-cpu', type=float, default=150.0, help='reports whose "CPU total" is at least this (the race)')
    ap.add_argument('--top', type=int, default=30)
    ap.add_argument('--sites', action='store_true', help='by call site (function + offset), not by function')
    ap.add_argument('--depth', type=int, default=1, help='frames of the stack named (1: the first)')
    a = ap.parse_args()
    addrs, names = symbols(a.elf)

    def name(off):
        k = bisect.bisect_right(addrs, off) - 1
        if k < 0:
            return '?'
        n = names[k].replace('(anonymous namespace)::', '')
        n = re.sub(r'\(.*', '', n).replace('renut::gpu::', '').replace('banjo::renut_gpu::', '')
        return n + ('+0x%x [0x%x]' % (off - addrs[k], off) if a.sites else '')

    lines = open(a.log, encoding='utf-8', errors='replace').read().split('\n')
    starts = [i for i, l in enumerate(lines) if l.startswith('==== ')]
    by = collections.Counter()
    reports = 0
    for k, s in enumerate(starts):
        c = re.search(r'CPU total ([0-9.]+)%', lines[s])
        if not c or float(c.group(1)) < a.min_cpu:
            continue
        reports += 1
        end = starts[k + 1] if k + 1 < len(starts) else len(lines)
        inside = False
        for l in lines[s:end]:
            if l.startswith('-- thread'):
                inside = ('"%s"' % a.thread) in l
                continue
            if not inside:
                continue
            m = re.match(r'\s+([0-9.]+)%\s+stack (.*)$', l)
            if m:
                frames = [int(x, 16) for x in re.findall(r'image\+0x([0-9a-f]+)', m.group(2))]
                key = ' <- '.join(name(f) for f in frames[:a.depth])
                by[key] += float(m.group(1))
    total = sum(by.values())
    print('%d reports; "%s" stacks by %s (shares of the listed stacks)' %
          (reports, a.thread, 'call site' if a.sites else 'first frame\'s function'))
    for key, v in by.most_common(a.top):
        print('  %5.1f%%  %s' % (100.0 * v / total if total else 0, key[:200]))


if __name__ == '__main__':
    main()
