#!/usr/bin/env python3
"""pgr3-nx (2026-12-02): what the call before each return address calls (pgr3_profile_callers.py --sites names the
return addresses as function+offset). Reads the ELF only.

    python tools/pgr3_call_targets.py --elf out/elf/X.elf "FastDrawLocked+0x684" "RunCaptureItem+0xe8" ...
"""
import argparse
import re
import subprocess

NM = r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe'
OBJDUMP = r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-objdump.exe'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--elf', required=True)
    ap.add_argument('sites', nargs='+')
    a = ap.parse_args()
    out = subprocess.run([NM, '-n', '-C', '--defined-only', a.elf], capture_output=True, text=True).stdout
    by_name = {}
    for line in out.splitlines():
        parts = line.split(' ', 2)
        if len(parts) == 3 and parts[1] in 'tTwW':
            n = parts[2].replace('(anonymous namespace)::', '')
            n = re.sub(r'\(.*', '', n).replace('renut::gpu::', '').replace('banjo::renut_gpu::', '')
            by_name.setdefault(n, int(parts[0], 16))
    for site in a.sites:
        if site.startswith('0x'):  # an image offset (pgr3_profile_callers.py --sites prints it in brackets)
            ret = int(site, 16)
        else:
            fn, off = site.rsplit('+', 1)
            if fn not in by_name:
                print('%s: no such function' % site)
                continue
            ret = by_name[fn] + int(off, 16)
        dis = subprocess.run([OBJDUMP, '-d', '-C', '--no-show-raw-insn', '--start-address=0x%x' % (ret - 4),
                              '--stop-address=0x%x' % ret, a.elf], capture_output=True, text=True).stdout
        insn = [l.strip() for l in dis.splitlines() if re.match(r'\s+[0-9a-f]+:', l)]
        target = insn[-1].split('\t', 1)[-1] if insn else '?'
        target = target.replace('(anonymous namespace)::', '').replace('renut::gpu::', '')
        print('%-34s %s' % (site, re.sub(r'\(.*?\)>', ')>', target)[:150]))


if __name__ == '__main__':
    main()
