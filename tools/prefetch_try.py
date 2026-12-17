#!/usr/bin/env python3
"""pgr3-nx (2026-12-15): prefetch rules on trial: a switch around the statements of the rules named here.

tools/prefetch_ahead.py's rules have no switch: a rule is in the build or it is not, and whether it pays on the console
takes two builds and two runs. A rule named in app/src/cpu/hot/prefetch_try.txt (it is in prefetch_ahead.txt as well:
that pass writes its statement) gets its statement wrapped, `REX_PF_TRY(<group>, REX_PF_AHEAD(...));`, and the wrapper
looks at a bit of the renderer's in-run A/B word (banjo_renut_tuning.cpp: group 1 is target 460, group 2 target 461).
One run then compares the group on and off. A rule that paid is taken out of this file (its statement plain again); one
that did not is taken out of both.

The file: a line `group <1|2>`, then that group's rules as prefetch_ahead.txt has them.

  python tools/prefetch_try.py --gen app/generated [--restore]
Run by tools/post_codegen.py after tools/key_search.py (so after prefetch_ahead.py); its wrappers out first.
"""
import argparse
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prefetch_ahead as pa  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULES = os.path.join(ROOT, 'app', 'src', 'cpu', 'hot', 'prefetch_try.txt')
OURS = re.compile(r'^\tREX_PF_TRY\(\d+, (REX_PF_\w+\(.*\))\);\s*$')
MARKER = '// pgr3-nx: prefetch rules on trial, a switch around each (tools/prefetch_try.py)\n'
END = '// (end of tools/prefetch_try.py)\n'
BLOCK = MARKER + '''namespace banjo::renut_gpu {
extern int g_pgr3_ks_mode;  // (banjo_renut_tuning.cpp: bit 5 group 1's rules off, bit 6 group 2's)
}
#define REX_PF_TRY(group, ...)                                                       \\
  do {                                                                               \\
    if (!(::banjo::renut_gpu::g_pgr3_ks_mode & (16 << (group)))) [[likely]] {        \\
      __VA_ARGS__;                                                                   \\
    }                                                                                \\
  } while (0)
''' + END


def load_rules(path):
    """{(address, kind, the numbers as the statement spells them): group}"""
    rules, group = {}, None
    for n, raw in enumerate(open(path, encoding='utf-8'), 1):
        q = raw.split('#')[0].split()
        if not q:
            continue
        if q[0] == 'group' and len(q) == 2 and q[1] in ('1', '2'):
            group = int(q[1])
            continue
        if group is None or len(q) < 3 or not re.fullmatch(r'[0-9A-Fa-f]{8}', q[0]):
            sys.exit('%s:%d: `group 1|2`, then rules as prefetch_ahead.txt has them' % (path, n))
        own = {'lines': 0, 'ahead': 0, 'list': 1, 'log': 2, 'logat': 2, 'array': 1, 'via': 2, 'path2': 3, 'path3': 4}.get(q[1])
        if own is None:
            sys.exit('%s:%d: a rule of kind %s cannot be on trial' % (path, n, q[1]))
        num = ', '.join(pa.spell(pa.number(x, k >= own)) for k, x in enumerate(q[2:])) or '0'
        rules[(int(q[0], 16), q[1], num)] = group
    return rules


def restore(text):
    return '\n'.join(('\t%s;' % OURS.match(l).group(1)) if OURS.match(l) else l for l in text.split('\n'))


def one(text, rules, done):
    out = []
    for l in restore(text).split('\n'):
        if l.startswith('\tREX_PF_'):
            for (at, kind, num), group in rules.items():
                tail = ', 0x%08Xu, %s);' % (at, num)
                if l.startswith('\tREX_PF_%s(' % kind.upper()) and l.rstrip().endswith(tail):
                    l = '\tREX_PF_TRY(%d, %s);' % (group, l.strip()[:-1])
                    done.add((at, kind, num))
                    break
        out.append(l)
    return '\n'.join(out)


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
    ap.add_argument('--rules', default=RULES)
    ap.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    rules = {} if a.restore or not os.path.isfile(a.rules) else load_rules(a.rules)
    done = set()
    for path in sorted(glob.glob(os.path.join(a.gen, '*_recomp.*.cpp'))):
        old = open(path, encoding='utf-8', newline='').read()
        if 'REX_PF_' not in old:
            continue
        new = one(old, rules, done)
        if new != old:
            open(path, 'w', encoding='utf-8', newline='').write(new)
    write_pch(gen=a.gen, text='' if a.restore or not rules else BLOCK)
    gone = sorted(set(rules) - done)
    if gone:
        sys.exit('prefetch_try: no statement of prefetch_ahead.py for ' + ', '.join('%08X %s %s' % x for x in gone))
    print('prefetch_try: %s' % ('restored' if a.restore else '%d rules on trial' % len(done)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
