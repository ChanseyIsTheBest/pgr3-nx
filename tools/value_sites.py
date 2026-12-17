#!/usr/bin/env python3
"""pgr3-nx (2026-12-15, pointer guessing): a recording's sites (logs/miss_trace_sites.txt: number, file, line of the generated code the
recorder was built from) as guest instructions: the function, the instruction's address, and for a 32-bit load into a register the
register, its base register and offset, and whether the loaded value is used as an address further on in the function.

  python value_sites.py --sites logs/miss_trace_sites.txt --gen GEN --out sites.tsv
"""
import argparse, os, re, sys, collections
FUNC = re.compile(r'^DEFINE_REX_FUNC\w*\(sub_([0-9A-F]{8})\) \{')
NOTE = re.compile(r'^\t// [a-z][\w.]*(?: |$)')
LOAD = re.compile(r'^\t((?:ctx\.|l_|ll_)?r\d+)\.u64 = REX_LOAD(?P<d>_D)?_U32\((?P<args>.+)\);\s*$')
BASE = re.compile(r'^((?:ctx\.|l_|ll_)?r\d+l?)\.u32(?:, (-?\d+)| \+ (-?\d+))?$')
USE = r'REX_(?:LOAD|STORE)\w*\(\s*%s\.u32\b'
DEF = r'(?<![\w.])%s\.(?:u64|s64|u32|s32|u16|s16|u8|s8) ='

def scan(path):
    """line number (1-based) -> (function, address, load register or '', base register, offset, used as an address within 60 lines)"""
    lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
    out, func, k = {}, None, 0
    for n, l in enumerate(lines, 1):
        m = FUNC.match(l)
        if m:
            func, k = int(m.group(1), 16), 0
            continue
        if func is None:
            continue
        if NOTE.match(l):
            k += 1
            continue
        if 'REX_LOAD' not in l and 'REX_STORE' not in l:
            continue
        at = func + 4 * (k - 1)
        m = LOAD.match(l)
        reg = base = ''
        off = 0
        used = 0
        if m:
            reg = m.group(1)
            b = BASE.match(m.group('args').strip())
            if b:
                base, off = b.group(1), int(b.group(2) or b.group(3) or 0)
            use, redef = re.compile(USE % re.escape(reg)), re.compile(DEF % re.escape(reg))
            for j in range(n, min(n + 60, len(lines))):   # lines after this one (index n is line n + 1)
                t = lines[j]
                if use.search(t):
                    used = 1
                    break
                if redef.search(t) or FUNC.match(t):
                    break
        out[n] = (func, at, reg, base, off, used)
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--sites', required=True)
    ap.add_argument('--gen', required=True)
    ap.add_argument('--raw', default='', help="the generated code before tools/post_codegen.py: an instruction's address is set right by its text (tools/miss_report.py's way)")
    ap.add_argument('--tools', default='D:/projectgothamracing3/merge/tools')
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    sys.path.insert(0, a.tools)
    import miss_report as mr
    real = mr.instructions(a.raw) if a.raw else {}
    by_file = collections.defaultdict(list)
    for l in open(a.sites, encoding='utf-8'):
        p = l.split()
        if len(p) == 3:
            by_file[os.path.basename(p[1])].append((int(p[0]), int(p[2])))
    rows, moved, unsure = [], 0, 0
    for name, ss in sorted(by_file.items()):
        path = os.path.join(a.gen, name)
        if not os.path.isfile(path):
            print('value_sites: no', path, '(%d sites)' % len(ss)); continue
        lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
        func, at, k = None, [], 0
        for l in lines:
            m, c = mr.DEF.match(l), mr.LOC.match(l)
            if m:
                func, k = m.group(1) or m.group(2), 0
            elif c and func and re.search(r'[0-9A-F]{8}$', func):
                k = (int(c.group(1), 16) - int(func[-8:], 16)) // 4
            elif mr.NOTE.match(l):
                k += 1
            at.append((func, k))
        for site, line in ss:
            f_, i_ = at[line - 1] if line - 1 < len(at) else (None, 0)
            if not (f_ and re.search(r'[0-9A-F]{8}$', f_) and i_):
                rows.append((site, name, line, 0, 0, '', '', 0, 0)); continue
            fa = int(f_[-8:], 16); pc = fa + 4 * (i_ - 1)
            k, note = line - 1, None
            while k >= 0 and k > line - 14:
                m = mr.NOTE.match(lines[k])
                if m:
                    note = (m.group(1) + ' ' + m.group(2)).strip(); break
                k -= 1
            if note and real.get(f_):
                same = [(abs(pc - x), x) for x, t in real[f_] if t == note]
                if same and min(same)[0] <= 256:
                    moved += min(same)[1] != pc; pc = min(same)[1]
                else:
                    unsure += 1; pc = 0
            l = lines[line - 1]
            m = LOAD.match(l)
            reg = base = ''
            off = used = 0
            if m:
                reg = m.group(1)
                b = BASE.match(m.group('args').strip())
                if b:
                    base, off = b.group(1), int(b.group(2) or b.group(3) or 0)
                use, redef = re.compile(USE % re.escape(reg)), re.compile(DEF % re.escape(reg))
                for j in range(line, min(line + 60, len(lines))):
                    t = lines[j]
                    if use.search(t):
                        used = 1; break
                    if redef.search(t) or FUNC.match(t):
                        break
            rows.append((site, name, line, fa, pc, reg, base, off, used))
    rows.sort()
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        for r in rows:
            f.write('%d\t%s\t%d\t%08X\t%08X\t%s\t%s\t%d\t%d\n' % r)
    n32 = sum(1 for r in rows if r[5]); print('value_sites: %d sites, %d of them 32-bit loads into a register; %d addresses set right by the raw code, %d without one' % (len(rows), n32, moved, unsure))

if __name__ == '__main__':
    sys.exit(main())
