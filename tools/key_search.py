#!/usr/bin/env python3
"""pgr3-nx (2026-12-15): a key search's lines asked for one record early, and its coin-flip branch as a select.

The game's animation samplers find a key with a binary search over a track's 16-bit key times: seven probes through an array
that is not in the cache, each one's address waiting for the load before it, and a branch on every probe that goes either way
(the branch census: 28 to 47 % guessed wrong). The search is the largest wait for memory in the game's own code (the cache
model: a tenth of all of it).

What can be known early is not this track's answer but the NEXT record's: the caller samples a row of records at one time t,
and a record's answer lies about as far through its keys as its neighbour's did (on a recorded race the lines of the path to
that guess are 95.7 % of the lines the next search reads, and with its neighbour the guessed key's line is 89.7 % of the keys').
So when a search has its answer, the next record's header is read (the same page, or nothing is read), the answer guessed as
the same share of the way through its keys, and the lines of the search's path to it and of its key prefetched: about five
prefetches, a record's work ahead of their use. Prefetches only: the search runs as it stood and nothing it computes changes.

The console (PGR3, the parked grid, in-run A/B 455, 22 windows of 4 s each way): the threads beside main, render and stage
-1.49 ms a frame (middle half -1.74 to -1.26), the animation thread's 10.1 ms to about 8.6; the same prefetches into the second
cache only are 0.59 ms worse (A/B 457); the header of the record after the next, asked for too, changed nothing and is not in.

A rule with `select` also writes the search's own branch, `if (t > key) hi = mid; else lo = mid;`, as two selects (the same two
assignments by a mask; the original statements stay in the text behind it and run when the part is switched off). On the console
it changed nothing (A/B 456: +0.03 ms, noise; about two wrong guesses a search saved, a load-to-load chain gained), so PGR3's
rule does not ask for it.

Rules (app/src/cpu/hot/key_search.txt), one a line:
    <loop's address> <bytes to the next record's track> <the keys' offset from their pointer> <a key's bytes> [select]
The address is the search loop's first instruction (its label). The pass reads the loop's registers from its statements and
refuses a loop that is not this search, statement for statement.

  python tools/key_search.py --gen app/generated [--restore]
Run by tools/post_codegen.py right after tools/value_guess.py; its marks out before that one's. CMake RENUT_KEY_SEARCH=OFF
compiles the marks to nothing. In-run A/B (banjo_renut_tuning.cpp): 455 the prefetches, 456 the select, 457 the prefetches
into the first cache (on) or the second only (off).
"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULES = os.path.join(ROOT, 'app', 'src', 'cpu', 'hot', 'key_search.txt')
FUNC = re.compile(r'^DEFINE_REX_FUNC\w*\(sub_([0-9A-F]{8})\) \{')
NOTE = re.compile(r'^\t// [a-z][\w.]*(?: |$)')
OURS = re.compile(r'^\tREX_KS_(?:DECL|AT|NEXT|PICK)\(.*\);\s*$')
R = r'(?:ctx\.|l_|ll_)?r\d+'
# The search, statement for statement (the instructions' comments, the loop barrier and other passes' marks left out).
LOOP = re.compile('\n'.join([
    r'\t(?P<mid>%s)\.u64 = (?P<hi>%s)\.u64 \+ (?P<lo>%s)\.u64;' % (R, R, R),
    r'\txer\.ca = \((?P=mid)\.s32 < 0\) & \(\((?P=mid)\.u32 & 0x1\) != 0\);',
    r'\t(?P<t>%s)\.s64 = (?P=mid)\.s32 >> 1;' % R,
    r'\ttemp\.s64 = (?P=t)\.s64 \+ xer\.ca;',
    r'\txer\.ca = temp\.u32 < (?P=t)\.u32;',
    r'\t(?P=mid)\.s64 = temp\.s64;',
    r'\t(?P<x>%s)\.u64 = \(\(uint32_t\)\((?P=mid)\.u32 << 1\)\);' % R,
    r'\t(?P=t)\.u64 = REX_LOAD_U16\((?P=x)\.u32 \+ (?P<base>%s)\.u32\);' % R,
    r'\tcr6\.compare<uint32_t>\((?P=t)\.u32, (?P<key>%s)\.u32, xer\);' % R,
    r'\tif \(!cr6\.gt\) goto (?P<l1>loc_[0-9A-F]{8});',
    r'\t(?P=hi)\.u64 = (?P=mid)\.u64;',
    r'\tgoto (?P<l2>loc_[0-9A-F]{8});',
    r'(?P=l1):',
    r'\t(?P=lo)\.u64 = (?P=mid)\.u64;',
    r'(?P=l2):',
    r'\t(?P=x)\.u64 = (?P=hi)\.u64 - (?P=lo)\.u64;',
    r'\tcr6\.compare<int32_t>\((?P=x)\.s32, 1, xer\);',
    r'\tif \(cr6\.gt\) goto (?P<head>loc_[0-9A-F]{8});',
]) + r'\Z')
SKIP = re.compile(r'^\t(?:REX_LOOP_BARRIER\w*\(\);|REX_(?:PF|VG)_\w+\(.*\);)\s*$')
MARKER = '// pgr3-nx: a key search\'s lines asked for one record early, its branch as a select (tools/key_search.py)\n'
END = '// (end of tools/key_search.py)\n'
BLOCK = MARKER + '''#if defined(RENUT_KEY_SEARCH) && defined(RENUT_PREFETCH_AHEAD)
// The renderer's in-run A/B (banjo_renut_tuning.cpp, targets 455 to 457): bit 0 the prefetches off, bit 1 the search's branch
// as it stood (a rule with `select`), bit 2 the prefetches into the second cache only.
namespace banjo::renut_gpu {
extern int g_pgr3_ks_mode;
}
#define REX_KS_DECL(k) u32 rex_ks_at_##k = 0, rex_ks_n_##k = 0
#define REX_KS_AT(k, track, count) (rex_ks_at_##k = (u32)(track), rex_ks_n_##k = (u32)(count))
#define REX_KS_NEXT(k, lo, step, koff, ksz) rex_ks_next_(base, rex_ks_at_##k, rex_ks_n_##k, (lo), (step), (koff), (ksz))
// A word of the next record: on the page this record's words were just read from.
[[gnu::always_inline]] static inline u32 rex_ks_word_(const uint8_t* base, u32 ea) {
#if defined(__SWITCH__) && defined(__aarch64__) && !defined(RENUT_MISS_CENSUS)
  return rex_pf_peek_(base, ea);
#else
  (void)base;
  return __builtin_bswap32(*(const volatile u32*)REX_RAW_ADDR(ea));
#endif
}
// `at` is this search's track (its count, its times' pointer, its keys' pointer), n its count and lo its answer. The next
// record's track is `step` bytes on. Its answer is guessed as the same share of the way through its keys; the search will probe
// the middles on its way there, then the 32 times around it, then load the key: those lines.
[[gnu::always_inline]] static inline void rex_ks_next_(const uint8_t* base, u32 at, u32 n, int32_t lo, u32 step, u32 koff, u32 ksz) {
  const int mode = ::banjo::renut_gpu::g_pgr3_ks_mode;
  if (mode & 1) [[unlikely]]
    return;
  const int to = mode & 4 ? REX_PF_FAR : 0;
  const u32 nx = at + step;
  if (((at ^ (nx + 11)) >> 12) != 0 || n - 1u >= 4096u || u32(lo + 1) > n)
    return;
  const u32 n2 = rex_ks_word_(base, nx);
  if (n2 - 1u >= 4096u)
    return;
  const u32 times = rex_ks_word_(base, nx + 4) + 2, keys = rex_ks_word_(base, nx + 8) + koff;
  u32 g = u32(lo + 1) * n2 / n;  // 0 .. n2
  g -= g != 0;                   // the answer guessed: 0 .. n2 - 1
  int32_t l = -1, h = int32_t(n2);
  u32 seen = ~0u;
  while (h - l > 32) {
    const int32_t mid = (l + h) >> 1;
    const u32 ea = times + 2u * u32(mid);
    if ((ea >> 6) != seen) {
      seen = ea >> 6;
      rex_pf_lines_(base, ea, to);
    }
    const bool right = u32(mid) <= g;
    l = right ? mid : l;
    h = right ? h : mid;
  }
  const u32 first = times + 2u * u32(l < 0 ? 0 : l), last = times + 2u * u32(h - 1);
  if ((first >> 6) != seen)
    rex_pf_lines_(base, first, to);
  if ((last >> 6) != (first >> 6))
    rex_pf_lines_(base, last, to);
  const u32 key = keys + ksz * g;
  rex_pf_lines_(base, key, to);
  rex_pf_lines_(base, (key & 63u) >= 32u ? key + 32u : key - 32u, to);
}
// The search's step: t > key moves the top down to the middle, otherwise the bottom up to it. As two selects by a mask the
// compiler may not turn back into a branch; with the part off, nothing here and the statements behind it run as they stood.
#if defined(__GNUC__) && (defined(__aarch64__) || defined(__x86_64__))
#define REX_KS_MASK_(m) __asm__("" : "+r"(m))
#else
#define REX_KS_MASK_(m) ((void)0)
#endif
#define REX_KS_PICK(above, hi, lo, mid, done)                         \\
  if (!(::banjo::renut_gpu::g_pgr3_ks_mode & 2)) [[likely]] {         \\
    uint64_t rex_ks_m_ = uint64_t(0) - uint64_t(bool(above));         \\
    REX_KS_MASK_(rex_ks_m_);                                          \\
    (hi).u64 = ((hi).u64 & ~rex_ks_m_) | ((mid).u64 & rex_ks_m_);     \\
    (lo).u64 = ((lo).u64 & rex_ks_m_) | ((mid).u64 & ~rex_ks_m_);     \\
    goto done;                                                        \\
  }
#else
#define REX_KS_DECL(k) ((void)0)
#define REX_KS_AT(k, track, count) ((void)0)
#define REX_KS_NEXT(k, lo, step, koff, ksz) ((void)0)
#define REX_KS_PICK(above, hi, lo, mid, done) ((void)0)
#endif
''' + END


def load_rules(path):
    rules = {}
    for n, line in enumerate(open(path, encoding='utf-8'), 1):
        w = line.split('#')[0].split()
        if not w:
            continue
        select = w[-1] == 'select'
        w = w[:-1] if select else w
        if len(w) != 4 or not re.fullmatch(r'[0-9A-Fa-f]{8}', w[0]) or not all(x.isdigit() for x in w[1:]):
            sys.exit('%s:%d: <address> <next> <keys offset> <key bytes> [select]' % (path, n))
        rules[w[0].upper()] = tuple(int(x) for x in w[1:]) + (select,)
    return rules


def restore(text):
    return '\n'.join(l for l in text.split('\n') if not OURS.match(l))


def one_rule(lines, at, rule, k):
    """The marks of one rule in `lines` (a file's); None where its loop is not in this file. sys.exit where it is not the search."""
    label = 'loc_%s:' % at
    if label not in lines:
        return None
    head = lines.index(label)
    start = max(i for i in range(head) if FUNC.match(lines[i]))
    # the loop's statements, up to its branch back
    body, where, i = [], [], head + 1
    while i < len(lines) and not FUNC.match(lines[i]):
        l = lines[i]
        if l.strip() and not NOTE.match(l) and not SKIP.match(l):
            body.append(l.rstrip())
            where.append(i)
            if l.rstrip() == '\tif (cr6.gt) goto loc_%s;' % at:
                break
        i += 1
    m = LOOP.match('\n'.join(body))
    if not m:
        sys.exit('key_search: the loop at %s is not the key search (statement %d of %d read)' % (at, len(body), 18))
    hi, lo, mid, base = m.group('hi'), m.group('lo'), m.group('mid'), m.group('base')
    end = where[-1]
    if not re.match(r'^loc_[0-9A-F]{8}:$', lines[end + 1]):
        sys.exit('key_search: no label behind the loop at %s' % at)
    # the track: the times' pointer is its second word, and the search's base that pointer + 2
    src = track = None
    for j in range(head - 1, start, -1):
        b = re.match(r'^\t%s\.s64 = (%s)\.s64 \+ 2;\s*$' % (re.escape(base), R), lines[j])
        if b and src is None:
            src = (b.group(1), j)
        elif src and re.match(r'^\t%s\.u64 = REX_LOAD_D_U32\((%s)\.u32, 4\);\s*$' % (re.escape(src[0]), R), lines[j]):
            track = (re.match(r'^\t%s\.u64 = REX_LOAD_D_U32\((%s)\.u32, 4\);' % (re.escape(src[0]), R), lines[j]).group(1), j)
            break
        elif re.match(r'^loc_[0-9A-F]{8}:$', lines[j]) and src is None:
            pass
    if not track:
        sys.exit('key_search: the times\' pointer of the loop at %s was not found' % at)
    for j in range(track[1], head):  # the count stays in the top's register from there to the loop
        if re.match(r'^\t%s\.[us](?:64|32) = ' % re.escape(hi), lines[j]):
            sys.exit('key_search: %s is written between the track\'s words and the loop at %s' % (hi, at))
    first = next(j for j in range(start + 1, head) if NOTE.match(lines[j]))
    pick = where[9]
    if not NOTE.match(lines[end + 2]):
        sys.exit('key_search: no instruction behind the loop at %s' % at)
    marks = [
        (end + 3, '\tREX_KS_NEXT(%d, %s.s32, %d, %d, %d);' % (k, lo, rule[0], rule[1], rule[2])),  # behind the comment, as other marks
        (track[1], '\tREX_KS_AT(%d, %s.u32, %s.u32);' % (k, track[0], hi)),
        (first + 1, '\tREX_KS_DECL(%d);' % k),
    ]
    if rule[3]:
        marks.append((pick, '\tREX_KS_PICK(cr6.gt, %s, %s, %s, %s);' % (hi, lo, mid, m.group('l2'))))
    for j, text in sorted(marks, reverse=True):
        lines.insert(j, text)
    return lines


def one(text, rules, slots, done):
    lines = restore(text).split('\n')
    for at in sorted(rules):
        new = one_rule(lines, at, rules[at], slots[at])
        if new is not None:
            lines = new
            done.add(at)
    return '\n'.join(lines)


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
    off = a.restore or os.environ.get('RENUT_KEY_SEARCH', '1') == '0' or not os.path.isfile(a.rules)
    rules, done = {} if off else load_rules(a.rules), set()
    slots = {at: n for n, at in enumerate(sorted(rules))}
    for path in sorted(glob.glob(os.path.join(a.gen, '*_recomp.*.cpp'))):
        old = open(path, encoding='utf-8', newline='').read()
        if 'REX_KS_' not in old and not any('loc_%s:' % at in old for at in rules):
            continue
        new = one(old, rules, slots, done)
        if new != old:
            open(path, 'w', encoding='utf-8', newline='').write(new)
    write_pch(a.gen, '' if a.restore or not rules else BLOCK)
    gone = sorted(set(rules) - done)
    if gone:
        sys.exit('key_search: no loop at ' + ', '.join(gone))
    print('key_search: %s' % ('restored' if a.restore else 'no rules' if off else '%d searches marked' % len(done)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
