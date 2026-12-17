#!/usr/bin/env python3
"""tools/value_guess.py (pgr3-nx, 2026-12-15): where the statements go, what is refused, that a second run changes nothing and
--restore gives the text back; and the pch's macros compiled for the Switch's processor where devkitA64 is installed: the load
behind a guessed pointer takes its address from the guess's word, not from the loaded value.
  python tools/tests/value_guess_test.py"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import value_guess as vg  # noqa: E402

GXX = 'C:/devkitPro/devkitA64/bin/aarch64-none-elf-g++.exe'
OBJDUMP = 'C:/devkitPro/devkitA64/bin/aarch64-none-elf-objdump.exe'
TEXT = '''DEFINE_REX_FUNC(sub_82000000) {
\tPPCRegister r31{};
\t// mr r31,r3
\tr31.u64 = ctx.r3.u64;
\t// lwz r11,16(r31)
\tr11.u64 = REX_LOAD_D_U32(r31.u32, 16);
\t// lwzx r9,r10,r11
\tctx.r9.u64 = REX_LOAD_U32(r10.u32 + r11.u32);
\t// lfs f0,0(r9)
\tf0.f64 = double(REX_LOAD_D_F32(ctx.r9.u32, 0));
\t// lhz r8,2(r9)
\tr8.u64 = REX_LOAD_D_U16(ctx.r9.u32, 2);
}
DEFINE_REX_FUNC(sub_82000100) {
\t// lwz r3,0(r3)
\tctx.r3.u64 = REX_LOAD_D_U32(ctx.r3.u32, 0);
}'''


def check(what, ok):
    print(('ok   ' if ok else 'FAIL ') + what)
    return 0 if ok else 1


def main():
    bad = 0
    rules = {0x82000004: 'last', 0x82000008: 'slow', 0x8200000C: 'last', 0x82000010: 'last', 0x82000100: 'last'}
    slots = {at: n for n, at in enumerate(sorted(rules))}
    done = set()
    out = vg.one(TEXT, rules, slots, done, False)
    lines = out.split('\n')
    bad += check('a guess right after its load, with the load\'s register and the rule\'s place',
                 lines[lines.index('\tr11.u64 = REX_LOAD_D_U32(r31.u32, 16);') + 1] == '\tREX_VG_LAST(r11, 0);')
    bad += check('a slow rule likewise, a register of the context too',
                 lines[lines.index('\tctx.r9.u64 = REX_LOAD_U32(r10.u32 + r11.u32);') + 1] == '\tREX_VG_SLOW(ctx.r9, 1);')
    bad += check('none at a float load or a 16-bit one', sorted(set(rules) - done) == [0x8200000C, 0x82000010])
    bad += check('the next function\'s first instruction', '\tREX_VG_LAST(ctx.r3, 4);' in lines)
    bad += check('a second run changes nothing', vg.one(out, rules, slots, set(), False) == out)
    bad += check('--restore gives the text back', vg.one(out, {}, {}, set(), True) == TEXT)
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, 'rules.txt')
        open(path, 'w').write('# a comment\n82000004 last   # more\n\n82000008 slow\n')
        bad += check('the rules file', vg.load_rules(path) == {0x82000004: 'last', 0x82000008: 'slow'})
        if os.path.isfile(GXX):
            src = os.path.join(tmp, 't.cpp')
            open(src, 'w').write('''#include <cstdint>
#define RENUT_VALUE_GUESS 1
#define __SWITCH__ 1
using u32 = uint32_t;
union PPCRegister { uint64_t u64; uint32_t u32; };
''' + vg.block({0x82000004: 'last', 0x82000008: 'slow'}) + '''
namespace banjo::renut_gpu { int g_pgr3_vg_mode = 0; }
extern "C" uint64_t chain(uint8_t* base, uint64_t p) {
  PPCRegister r11, r3;
  r11.u64 = __builtin_bswap32(*(volatile u32*)(base + u32(p) + 8));
  REX_VG_LAST(r11, 0);
  r3.u64 = __builtin_bswap32(*(volatile u32*)(base + r11.u32 + 4));
  REX_VG_SLOW(r3, 1);
  return r3.u64;
}
''')
            obj = os.path.join(tmp, 't.o')
            r = subprocess.run([GXX, '-std=gnu++23', '-O2', '-fPIE', '-march=armv8-a+crc+crypto', '-mtune=cortex-a57', '-Wall', '-Werror', '-c', src, '-o', obj],
                               capture_output=True, text=True)
            bad += check('the macros compile for the Switch without a warning', r.returncode == 0)
            if r.returncode:
                print(r.stderr[-600:])
            else:
                d = subprocess.run([OBJDUMP, '-d', '--no-show-raw-insn', obj], capture_output=True, text=True).stdout
                body = [re.sub(r'\s+', ' ', l.split(':', 1)[1]).strip() for l in d.split('\n') if re.match(r'\s+[0-9a-f]+:', l)]
                # the first branch on (loaded != guess) is the guess's; the load behind it on the path not taken takes its address from the
                # register the guess's word was loaded into (through a move), never from the swapped loaded value
                first = next(k for k, l in enumerate(body) if l.startswith('b.ne'))
                head = body[:first]
                swapped = [l.split()[1].rstrip(',') for l in head if l.startswith('rev ')]
                after = body[first + 1:first + 4]
                base_regs = re.findall(r'add x\d+, x\d+, (w\d+), uxtw', ' ; '.join(after))
                bad += check('behind the guess the next load\'s address comes from the guess, not from the loaded value',
                             bool(base_regs) and base_regs[0] not in swapped and 'csel' not in ' '.join(body))
        else:
            print('skip the compile test (no devkitA64 here)')
    print('value_guess_test: %s' % ('all passed' if not bad else '%d FAILED' % bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
