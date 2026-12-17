#!/usr/bin/env python3
"""pgr3-nx (2026-12-15): the branch census's marks in the generated code (app/src/cpu/branch_census.cpp, CMake RENUT_BRANCH_CENSUS).

Every conditional branch of the game's code (`if (cr6.eq) goto loc_...;`, a conditional return) gets its condition wrapped,
`if (REX_BR(0x<address>u, cr6.eq)) ...`, and every jump through a table its index, `switch (REX_SW(0x<address>u, r11.u32)) {`.
In a census build (a PC build with -DRENUT_BRANCH_CENSUS=ON) the two tell a model of a branch predictor what the branch did;
anywhere else they are the condition and the index as they stood. Not a step of tools/post_codegen.py: run it on the finished
generated code right before the census build, and with --restore after it (the other tools read the plain statements).

  python tools/branch_census.py --gen app/generated [--restore]
The address is the guest instruction's (the function's start, the instructions' comments and the code's own labels counted,
tools/miss_report.py's way).
"""
import argparse
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import miss_report as mr  # noqa: E402

COND = r'!?(?:ctx\.)?cr\d+\.(?:eq|lt|gt|so)|ctr\.u32 != 0(?: && !?(?:ctx\.)?cr\d+\.(?:eq|lt|gt|so))?'
BRANCH = re.compile(r'^(\t+)if \((' + COND + r')\) (goto loc_[0-9A-F]{8};|return;|\{ .*\})\s*$')
SWITCH = re.compile(r'^(\t+)switch \((?!REX_SW\()(.+)\) \{\s*$')
UN_BRANCH = re.compile(r'REX_BR\(0x[0-9A-F]{8}u, ([^()]+)\)')
UN_SWITCH = re.compile(r'^(\t+)switch \(REX_SW\(0x[0-9A-F]{8}u, (.+)\)\) \{(\s*)$')
MARKER = '// pgr3-nx: the branch census (tools/branch_census.py, app/src/cpu/branch_census.cpp)\n'
END = '// (end of tools/branch_census.py)\n'
BLOCK = MARKER + '''#if defined(RENUT_BRANCH_CENSUS)
bool RexBranchCensus(uint32_t at, bool taken);
uint32_t RexSwitchCensus(uint32_t at, uint32_t value);
#define REX_BR(at, c) RexBranchCensus((at), (c))
#define REX_SW(at, v) RexSwitchCensus((at), uint32_t(v))
#else
#define REX_BR(at, c) (c)
#define REX_SW(at, v) (v)
#endif
''' + END


def restore(text):
    out = []
    for l in text.split('\n'):
        m = UN_SWITCH.match(l)
        if m:
            l = '%sswitch (%s) {%s' % (m.group(1), m.group(2), m.group(3))
        out.append(UN_BRANCH.sub(r'\1', l) if 'REX_BR(' in l else l)
    return '\n'.join(out)


def mark(text):
    out, func, k, n = [], None, 0, 0
    for l in restore(text).split('\n'):
        m, c = mr.DEF.match(l), mr.LOC.match(l)
        if m:
            func, k = m.group(1) or m.group(2), 0
            if not re.search(r'[0-9A-F]{8}$', func):
                func = None
        elif c and func:
            k = (int(c.group(1), 16) - int(func[-8:], 16)) // 4
        elif mr.NOTE.match(l):
            k += 1
        elif func and k:
            at = int(func[-8:], 16) + 4 * (k - 1)
            b = BRANCH.match(l)
            if b:
                l = '%sif (REX_BR(0x%08Xu, %s)) %s' % (b.group(1), at, b.group(2), b.group(3))
                n += 1
            else:
                s = SWITCH.match(l)
                if s:
                    l = '%sswitch (REX_SW(0x%08Xu, %s)) {' % (s.group(1), at, s.group(2))
                    n += 1
        out.append(l)
    return '\n'.join(out), n


def write_pch(gen, text):
    pch = glob.glob(os.path.join(gen, '*_pch.h'))[0]
    old = new = open(pch, encoding='utf-8', newline='').read()
    if MARKER in new:
        i = new.index(MARKER)
        new = new[:i] + text + new[new.index(END, i) + len(END):]
    elif text:
        new = new.rstrip('\n') + '\n' + text
    if new != old:
        open(pch, 'w', encoding='utf-8', newline='').write(new)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gen', required=True)
    ap.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    marks = 0
    for path in sorted(glob.glob(os.path.join(a.gen, '*_recomp.*.cpp'))):
        old = open(path, encoding='utf-8', newline='').read()
        if a.restore:
            new = restore(old) if 'REX_BR(' in old or 'REX_SW(' in old else old
        else:
            new, n = mark(old)
            marks += n
        if new != old:
            open(path, 'w', encoding='utf-8', newline='').write(new)
    write_pch(a.gen, '' if a.restore else BLOCK)
    print('branch_census: %s' % ('restored' if a.restore else '%d branches and table jumps marked' % marks))
    return 0


if __name__ == '__main__':
    sys.exit(main())
