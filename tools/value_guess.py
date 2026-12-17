#!/usr/bin/env python3
"""pgr3-nx (2026-12-15, the user: "try all 6 in one build test on my switch ... predict ahead of time by training on pc like the
prefetch predictor"): a guest pointer guessed at its load and checked afterwards.

A game's own code walks from pointer to pointer: each load needs the one before for its address, so a chain of them takes its
loads' times one after another (4 cycles each on the A57 when every one hits the cache, and the byte swap and the base on top),
and nothing behind the chain can start. Nearly every one of those pointers is the same as the last time the instruction ran.
So, at the loads a recording names (app/src/cpu/hot/value_guess.txt, a line a rule, by the address of the guest load):

    <address> last                 the value this load had the last time, from a word of its own
    <address> slow                 no guess: a diagnostic's place (the load two cycles later in the off half of A/B 454,
                                   as every `last` rule's is then: what is lost when these loads are late)

the generated code takes the remembered value at once and goes on with it, and compares it with the loaded one when that
arrives: equal, as nearly always, and the branch was predicted and everything behind it is done already; another value, and
the processor throws away what it did with the guess and does it again with the right one (about 15 cycles), and the word is
set right. What the program computes is the same either way: a register only ever gets the value the load fetched. Whether a
guess is worth its three instructions is a matter of the recording (tools/value_sites.py, tools/value_replay.cpp,
tools/value_tune.py): the loads the next loads wait for, that come out the same 99 times in 100.

The statement goes into the raw generated code right after the load, so the machine copies (tools/localize_native.py) have it
too. The Switch only (AArch64, GCC): elsewhere, and in a census build, it is nothing. CMake RENUT_VALUE_GUESS=OFF compiles it
out; RENUT_VALUE_GUESS_CHECK stops where a guess that passed its check differs from the load (a test of the statement itself).
Wrong guesses are counted a rule (rex_vg_[n].wrong, on the path taken only then); the app logs them.

A game without the file gets nothing. Runs in tools/post_codegen.py right after tools/prefetch_ahead.py; idempotent (--restore).

  python tools/value_guess.py --gen app/generated [--rules FILE] [--restore] [--check]
"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULES = os.path.join(ROOT, 'app', 'src', 'cpu', 'hot', 'value_guess.txt')
FUNC = re.compile(r'^DEFINE_REX_FUNC\w*\(sub_([0-9A-F]{8})\) \{')
NOTE = re.compile(r'^\t// [a-z][\w.]*(?: |$)')
LOAD = re.compile(r'^\t((?:ctx\.|l_|ll_)?r\d+)\.u64 = REX_LOAD(?:_D)?_U32\(.+\);\s*$')
OURS = re.compile(r'^\tREX_VG_(?:LAST|SLOW)\(.*\);\s*$')
MARKER = '// pgr3-nx: a guest pointer guessed at its load and checked afterwards (tools/value_guess.py)\n'
END = '// (end of tools/value_guess.py)\n'
BLOCK = MARKER + '''#define REX_VG_SLOTS %d
#if defined(RENUT_VALUE_GUESS) && defined(__SWITCH__) && defined(__aarch64__) && defined(__GNUC__) && !defined(__clang__) && !defined(RENUT_MISS_CENSUS)
#define REX_VG_ON 1
// A rule's words: the value its load had the last time, and how often that was not the value loaded. Any thread's; a word is read
// and written whole.
struct RexVgSlot {
  uint32_t last, wrong;
};
[[gnu::visibility("hidden")]] inline constinit RexVgSlot rex_vg_[REX_VG_SLOTS + 1]{};
// The renderer's in-run A/B (banjo_renut_tuning.cpp, targets 453 and 454): 0 the guesses on, 1 off, 2 off and the loads late.
namespace banjo::renut_gpu {
[[gnu::visibility("hidden")]] extern int g_pgr3_vg_mode;
}
#if defined(RENUT_VALUE_GUESS_CHECK)
extern "C" [[noreturn]] void RexValueGuessWrong(uint32_t slot, uint32_t used, uint32_t loaded);
#define REX_VG_CHECK_(slot, used, loaded) do { if ((used) != (loaded)) [[unlikely]] RexValueGuessWrong((slot), (used), (loaded)); } while (0)
#else
#define REX_VG_CHECK_(slot, used, loaded) ((void)0)
#endif
// A diagnostic (mode 2): the loaded value two cycles later (two byte swaps, the same value), for what waits for it.
#define REX_VG_LATE_(value)                                                    \\
  do {                                                                         \\
    if (::banjo::renut_gpu::g_pgr3_vg_mode == 2) [[unlikely]] {                \\
      __asm__("rev %%w0, %%w0\\n\\trev %%w0, %%w0" : "+r"(value));                  \\
    }                                                                          \\
  } while (0)
#define REX_VG_SLOW(reg, slot)                                    \\
  do {                                                            \\
    uint64_t rex_vg_s_ = (reg).u32;                               \\
    REX_VG_LATE_(rex_vg_s_);                                      \\
    (reg).u64 = rex_vg_s_;                                        \\
  } while (0)
// The guess is read from its word (an address known at once), compared with the loaded value and used in its place. The empty
// assembly statement hides from the compiler that the two are equal behind the branch: it would go on with the loaded value
// (the wait this is there to avoid). The other path stores, so the branch cannot become a select (the same wait). With the
// guesses off (A/B 453's off half) the loaded value is used and nothing else is done: the difference of the two halves is what a
// guess brings less what it costs.
#define REX_VG_LAST(reg, slot)                                    \\
  do {                                                            \\
    uint64_t rex_vg_l_ = (reg).u32;                               \\
    if (::banjo::renut_gpu::g_pgr3_vg_mode == 0) [[likely]] {     \\
      const uint32_t rex_vg_r_ = uint32_t(rex_vg_l_);             \\
      const uint32_t rex_vg_g_ = rex_vg_[slot].last;              \\
      uint64_t rex_vg_u_ = rex_vg_g_;                             \\
      __asm__("" : "+r"(rex_vg_u_));                              \\
      if (rex_vg_r_ != rex_vg_g_) [[unlikely]] {                  \\
        rex_vg_[slot].last = rex_vg_r_;                           \\
        ++rex_vg_[slot].wrong;                                    \\
        rex_vg_u_ = rex_vg_r_;                                    \\
        __asm__("" : "+r"(rex_vg_u_));                            \\
      }                                                           \\
      REX_VG_CHECK_((slot), uint32_t(rex_vg_u_), rex_vg_r_);      \\
      (reg).u64 = rex_vg_u_;                                      \\
    } else {                                                      \\
      REX_VG_LATE_(rex_vg_l_);                                    \\
      (reg).u64 = rex_vg_l_;                                      \\
    }                                                             \\
  } while (0)
#else
#define REX_VG_LAST(reg, slot) ((void)0)
#define REX_VG_SLOW(reg, slot) ((void)0)
#endif
'''


def block(rules):
    """The pch's text: the words and the macro, and each rule's address by its slot (for the app's log)."""
    order = sorted(rules)
    sites = '#define REX_VG_SITES ' + ' '.join('REX_VG_SITE_AT(%d, 0x%08Xu)' % (n, at) for n, at in enumerate(order)) + '\n'
    return BLOCK % max(1, len(order)) + sites + END


def write_pch(gen, text, check=False):
    """The block of the pch replaced by text ('' takes it out)."""
    pch = glob.glob(os.path.join(gen, '*_pch.h'))[0]
    old = new = open(pch, encoding='utf-8', newline='').read()
    if MARKER in new:
        i = new.index(MARKER)
        tail = new[new.index(END, i) + len(END):]
        new = new[:i] + text + tail     # in its place: what later steps added stays behind it
    elif text:
        new = new.rstrip('\n') + '\n' + text
    if new != old and not check:
        open(pch, 'w', encoding='utf-8', newline='').write(new)


def load_rules(path):
    rules = {}
    for n, raw in enumerate(open(path, encoding='utf-8'), 1):
        line = raw.split('#', 1)[0].split()
        if not line:
            continue
        if len(line) != 2 or line[1] not in ('last', 'slow') or not re.fullmatch(r'[0-9A-Fa-f]{8}', line[0]):
            sys.exit('value_guess: %s:%d: "<address> last" or "<address> slow" expected' % (path, n))
        rules[int(line[0], 16)] = line[1]
    return rules


def one(text, rules, slots, done, off):
    out, func, k = [], None, 0
    for l in text.split('\n'):
        if OURS.match(l):
            continue
        m = FUNC.match(l)
        if m:
            func, k = int(m.group(1), 16), 0
        elif func is not None and NOTE.match(l):
            k += 1
        out.append(l)
        if func is None or off:
            continue
        at = func + 4 * (k - 1)
        if at in rules and at not in done:
            m = LOAD.match(l)
            if not m:
                continue
            out.append('\tREX_VG_%s(%s, %d);' % (rules[at].upper(), m.group(1), slots[at]))
            done.add(at)
    return '\n'.join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gen', required=True)
    ap.add_argument('--rules', default=RULES)
    ap.add_argument('--restore', action='store_true')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    off = a.restore or os.environ.get('RENUT_VALUE_GUESS', '1') == '0' or not os.path.isfile(a.rules)
    rules, done = {} if off else load_rules(a.rules), set()
    slots = {at: n for n, at in enumerate(sorted(rules))}
    for path in sorted(glob.glob(os.path.join(a.gen, '*_recomp.*.cpp'))):
        old = open(path, encoding='utf-8', newline='').read()
        if off and 'REX_VG_' not in old:
            continue
        new = one(old, rules, slots, done, off)
        if new != old and not a.check:
            open(path, 'w', encoding='utf-8', newline='').write(new)
    write_pch(a.gen, '' if a.restore or not rules else block(rules), a.check)
    gone = sorted(set(rules) - done)
    if gone:
        print('value_guess: no 32-bit load into a register at ' + ', '.join('%08X' % x for x in gone))
    print('value_guess: %s' % ('restored' if a.restore else 'no rules' if off else '%d rules in' % len(done)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
