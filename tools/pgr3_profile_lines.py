#!/usr/bin/env python3
"""pgr3-nx (2026-12-02): one function's sampled PCs (rex_profile.log "pc image+0x..." lines of a thread, the race's
reports) as source lines, through addr2line on the NRO's ELF (inlined frames named: the innermost line and the line of
the function the samples are in). Reads only.

    python tools/pgr3_profile_lines.py rex_profile.log --elf out/elf/X.elf --function FastDrawLocked
        [--thread "renut render"] [--min-cpu 150] [--top 40]
"""
import argparse
import bisect
import collections
import re
import subprocess

NM = r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe'
A2L = r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-addr2line.exe'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('log')
    ap.add_argument('--elf', required=True)
    ap.add_argument('--function', required=True, help='a substring of the demangled name')
    ap.add_argument('--thread', default='renut render')
    ap.add_argument('--min-cpu', type=float, default=150.0)
    ap.add_argument('--top', type=int, default=40)
    ap.add_argument('--by-line', action='store_true',
                    help='add the samples up by the function\'s own source line (the outermost frame in it: where its '
                         'inlined calls are made), not by address')
    a = ap.parse_args()
    out = subprocess.run([NM, '-n', '-C', '--defined-only', a.elf], capture_output=True, text=True).stdout
    addrs, names = [], []
    for line in out.splitlines():
        parts = line.split(' ', 2)
        if len(parts) == 3 and parts[1] in 'tTwW':
            addrs.append(int(parts[0], 16))
            names.append(parts[2])
    lines = open(a.log, encoding='utf-8', errors='replace').read().split('\n')
    starts = [i for i, l in enumerate(lines) if l.startswith('==== ')]
    pcs = collections.Counter()
    total = 0
    for k, s in enumerate(starts):
        c = re.search(r'CPU total ([0-9.]+)%', lines[s])
        if not c or float(c.group(1)) < a.min_cpu:
            continue
        end = starts[k + 1] if k + 1 < len(starts) else len(lines)
        inside = False
        for l in lines[s:end]:
            if l.startswith('-- thread'):
                inside = ('"%s"' % a.thread) in l
                continue
            m = re.match(r'\s+([0-9.]+)%\s+pc image\+0x([0-9a-f]+) x(\d+)', l) if inside else None
            if not m:
                continue
            off, n = int(m.group(2), 16), int(m.group(3))
            total += n
            j = bisect.bisect_right(addrs, off) - 1
            if j >= 0 and a.function in names[j] and '{lambda' not in names[j]:
                pcs[off] += n
    inside_n = sum(pcs.values())
    print('%d samples of the thread, %d (%.1f %%) in %s' % (total, inside_n, 100.0 * inside_n / max(1, total),
                                                            a.function))
    if a.by_line:
        # every sampled address at once (addr2line reads them from stdin), each address's frames up to a blank line
        addrs_in = sorted(pcs)
        out = subprocess.run([A2L, '-e', a.elf, '-f', '-C', '-i', '-a'], input='\n'.join('0x%x' % o for o in addrs_in),
                             capture_output=True, text=True).stdout.split('\n')
        by_line = collections.Counter()
        what = {}
        cur = None
        frames = []

        def flush():
            if cur is not None and frames:
                fn, loc = frames[-1]  # the outermost frame: the function's own line
                inner = frames[0]
                key = re.sub(r'.*[/\\]', '', loc)
                by_line[key] += pcs[cur]
                what.setdefault(key, collections.Counter())[re.sub(r'\(.*', '', inner[0]).split('::')[-1] + ' ' +
                                                            re.sub(r'.*[/\\]', '', inner[1])] += pcs[cur]
        i = 0
        while i < len(out):
            l = out[i]
            if l.startswith('0x'):
                flush()
                cur = int(l, 16)
                frames = []
                i += 1
                continue
            if i + 1 < len(out) and l:
                frames.append((l.replace('(anonymous namespace)::', ''), out[i + 1]))
                i += 2
                continue
            i += 1
        flush()
        for key, n in by_line.most_common(a.top):
            inner = ', '.join('%s %d' % (k, v) for k, v in what[key].most_common(2))
            print('%5.1f%% %5d  %-22s %s' % (100.0 * n / max(1, inside_n), n, key, inner[:150]))
        return
    top = pcs.most_common(a.top)
    if not top:
        return
    q = subprocess.run([A2L, '-e', a.elf, '-f', '-C', '-i'] + ['0x%x' % o for o, _ in top], capture_output=True,
                       text=True).stdout.split('\n')
    # addr2line -i prints, per address, (function, file:line) pairs from the innermost out; the groups are split by
    # asking again one address at a time when the counts do not line up.
    for off, n in top:
        r = subprocess.run([A2L, '-e', a.elf, '-f', '-C', '-i', '0x%x' % off], capture_output=True,
                           text=True).stdout.strip().split('\n')
        frames = []
        for i in range(0, len(r) - 1, 2):
            fn = re.sub(r'\(.*', '', r[i].replace('(anonymous namespace)::', '')).replace('renut::gpu::', '')
            loc = re.sub(r'.*[/\\]', '', r[i + 1])
            frames.append('%s %s' % (fn.split('::')[-1], loc))
        print('%5.1f%% %4d  0x%x  %s' % (100.0 * n / max(1, inside_n), n, off, ' <- '.join(frames[:3])[:190]))
    del q


if __name__ == '__main__':
    main()
