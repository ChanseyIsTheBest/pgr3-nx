#!/usr/bin/env python3
"""tools/key_search.py (pgr3-nx, 2026-12-15): where the marks go, that a loop which is not the search is refused, that a second
run changes nothing and --restore gives the text back. With MSYS2's clang (C:/devkitPro/msys2/clang64): the pch's block run
against the search itself: the select leaves the registers the branch left, on every search of arrays of 1 to 300 keys, and the
prefetches are the lines the search to the guessed answer reads. With devkitA64: the block compiled for the Switch's processor
with -Wall -Werror, and the search's step without a branch on the compare.
  python tools/tests/key_search_test.py"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import key_search as ks  # noqa: E402

CLANG = 'C:/devkitPro/msys2/clang64/bin/clang++.exe'
GXX = 'C:/devkitPro/devkitA64/bin/aarch64-none-elf-g++.exe'
OBJDUMP = 'C:/devkitPro/devkitA64/bin/aarch64-none-elf-objdump.exe'
TEXT = '''DEFINE_REX_FUNC(sub_8225FA20) {
\tPPCRegister r11{};
\tuint32_t ea{};
\t// lwz r10,0(r4)
\tl_r10.u64 = REX_LOAD_D_U32(l_r4.u32, 0);
\t// cmpwi cr6,r10,0
\tcr6.compare<int32_t>(l_r10.s32, 0, xer);
\t// bne cr6,0x8225fa44
\tif (!cr6.eq) goto loc_8225FA44;
\t// blr 
\treturn;
loc_8225FA44:
\t// lwz r9,4(r4)
\tREX_PF_ARRAY(l_r4.u32 + 4, 0x8225FA44u, 52, REX_PF_FAR + 202);
\tl_r9.u64 = REX_LOAD_D_U32(l_r4.u32, 4);
\tREX_VG_SLOW(l_r9, 103);
\t// addi r6,r10,1
\tl_r6.s64 = l_r10.s64 + 1;
\t// lwz r7,8(r4)
\tl_r7.u64 = REX_LOAD_D_U32(l_r4.u32, 8);
\t// li r11,-1
\tr11.s64 = -1;
\t// addi r8,r9,2
\tl_r8.s64 = l_r9.s64 + 2;
\t// addi r4,r7,4
\tl_r4.s64 = l_r7.s64 + 4;
\t// cmpwi cr6,r6,1
\tcr6.compare<int32_t>(l_r6.s32, 1, xer);
\t// ble cr6,0x8225fa98
\tif (!cr6.gt) goto loc_8225FA98;
loc_8225FA64:
\tREX_LOOP_BARRIER();
\t// add r9,r10,r11
\tl_r9.u64 = l_r10.u64 + r11.u64;
\t// srawi r7,r9,1
\txer.ca = (l_r9.s32 < 0) & ((l_r9.u32 & 0x1) != 0);
\tl_r7.s64 = l_r9.s32 >> 1;
\t// addze r9,r7
\ttemp.s64 = l_r7.s64 + xer.ca;
\txer.ca = temp.u32 < l_r7.u32;
\tl_r9.s64 = temp.s64;
\t// rlwinm r6,r9,1,0,30
\tl_r6.u64 = ((uint32_t)(l_r9.u32 << 1));
\t// lhzx r7,r6,r8
\tl_r7.u64 = REX_LOAD_U16(l_r6.u32 + l_r8.u32);
\t// cmplw cr6,r7,r5
\tcr6.compare<uint32_t>(l_r7.u32, l_r5.u32, xer);
\t// ble cr6,0x8225fa88
\tif (!cr6.gt) goto loc_8225FA88;
\t// mr r10,r9
\tl_r10.u64 = l_r9.u64;
\t// b 0x8225fa8c
\tgoto loc_8225FA8C;
loc_8225FA88:
\t// mr r11,r9
\tr11.u64 = l_r9.u64;
loc_8225FA8C:
\t// subf r6,r11,r10
\tl_r6.u64 = l_r10.u64 - r11.u64;
\t// cmpwi cr6,r6,1
\tcr6.compare<int32_t>(l_r6.s32, 1, xer);
\t// bgt cr6,0x8225fa64
\tif (cr6.gt) goto loc_8225FA64;
loc_8225FA98:
\t// lis r9,-32244
\tl_r9.s64 = -2113142784;
\t// rlwinm r6,r11,1,0,30
\tl_r6.u64 = ((uint32_t)(r11.u32 << 1));
}'''
# The block against the search itself: the generated statements as they are marked, in a function of their own.
HARNESS = r'''
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>
typedef uint32_t u32;
#define RENUT_KEY_SEARCH 1
#define RENUT_PREFETCH_AHEAD 1
#define REX_PF_FAR 0x1000000
static uint8_t g_mem[1 << 20];
static std::vector<u32> g_asked;
#define REX_RAW_ADDR(ea) (g_mem + ((ea) & 0xFFFFF))
template <class... O> static inline void rex_pf_lines_(const uint8_t*, u32 p, O... off) { (g_asked.push_back((p + (u32)(off & 0xFFFFFF)) >> 6), ...); }
static inline u32 rex_pf_peek_(const uint8_t*, u32 ea) { u32 v; memcpy(&v, REX_RAW_ADDR(ea), 4); return __builtin_bswap32(v); }
@BLOCK@
namespace banjo::renut_gpu { int g_pgr3_ks_mode = 0; }
struct Reg { union { uint64_t u64; int64_t s64; uint32_t u32; int32_t s32; }; };
struct Xer { uint8_t ca = 0, so = 0; };
struct Cr { uint8_t lt = 0, gt = 0, eq = 0, so = 0; template <class T> void compare(T a, T b, const Xer& x) { lt = a < b; gt = a > b; eq = a == b; so = x.so; } };
static std::vector<u32> g_probes;
static inline u32 load16(u32 ea) { g_probes.push_back(ea >> 6); return uint32_t(g_mem[ea & 0xFFFFF]) << 8 | g_mem[(ea + 1) & 0xFFFFF]; }
#define REX_LOAD_U16(ea) load16(ea)
#define REX_LOAD_D_U32(b, o) rex_pf_peek_(nullptr, (b) + (o))
#define REX_LOOP_BARRIER() ((void)0)
#define REX_PF_ARRAY(...) ((void)0)
#define REX_VG_SLOW(...) ((void)0)
#define DEFINE_REX_FUNC(name) static void name(const uint8_t* base, Reg& l_r4, Reg& l_r5, Reg& l_r6, Reg& l_r7, Reg& l_r8, Reg& l_r9, Reg& l_r10, Reg& r11_out, Cr& cr6, Xer& xer)
#define PPCRegister Reg
@FUNC@
static void put32(u32 ea, u32 v) { v = __builtin_bswap32(v); memcpy(g_mem + ea, &v, 4); }
int main() {
  int bad = 0; long searches = 0, lines = 0, covered = 0;
  const u32 track = 0x1000, times = 0x8000, keys = 0x20000;
  for (u32 n = 1; n <= 300; n += (n < 40 ? 1 : 7)) {
    put32(track, n), put32(track + 4, times), put32(track + 8, keys);
    put32(track + 52, n), put32(track + 56, times), put32(track + 60, keys);   // the next record: the same track
    for (u32 k = 0; k < n; ++k) g_mem[times + 2 + 2 * k] = uint8_t((3 * k + 5) >> 8), g_mem[times + 3 + 2 * k] = uint8_t(3 * k + 5);
    for (u32 t = 0; t <= 3 * n + 9; ++t) {
      Reg out[2][8]; Cr cr[2]; Xer xer[2]; std::vector<u32> probes[2];
      for (int mode = 0; mode < 2; ++mode) {   // 0: the select; 2: the branch as it stood
        banjo::renut_gpu::g_pgr3_ks_mode = mode ? 2 : 0;
        Reg r4{}, r5{}, r6{}, r7{}, r8{}, r9{}, r10{}, r11{};
        r4.u64 = track, r5.u64 = t;
        g_probes.clear(), g_asked.clear();
        sub_8225FA20(g_mem, r4, r5, r6, r7, r8, r9, r10, r11, cr[mode], xer[mode]);
        Reg all[8] = {r4, r5, r6, r7, r8, r9, r10, r11};
        memcpy(out[mode], all, sizeof all), probes[mode] = g_probes;
        if (!mode) {   // the lines asked for the next record (the same array): the lines this search read, when the guess is the answer
          std::set<u32> asked(g_asked.begin(), g_asked.end());
          ++searches;
          for (u32 l : std::set<u32>(g_probes.begin(), g_probes.end())) ++lines, covered += asked.count(l);
          const u32 key = keys + 4 + 4 * u32(int32_t(out[0][7].s32) < 0 ? 0 : out[0][7].s32);
          if (!asked.count(key >> 6)) ++bad, printf("n %u t %u: the key's line was not asked for\n", n, t);
        }
      }
      if (memcmp(out[0], out[1], sizeof out[0]) || memcmp(&cr[0], &cr[1], sizeof(Cr)) || xer[0].ca != xer[1].ca || probes[0] != probes[1])
        ++bad, printf("n %u t %u: the select and the branch differ\n", n, t);
    }
  }
  printf("%ld searches, %ld of %ld lines asked for\n", searches, covered, lines);
  return bad || covered != lines ? 1 : 0;
}
'''


def check(what, ok):
    print(('ok   ' if ok else 'FAIL ') + what)
    return 0 if ok else 1


def main():
    bad = 0
    rules, slots = {'8225FA64': (52, 4, 4, True)}, {'8225FA64': 0}
    new = ks.one(TEXT, rules, slots, set())
    plain = ks.one(TEXT, {'8225FA64': (52, 4, 4, False)}, slots, set())
    bad += check('a rule without `select` leaves the search\'s step alone', 'REX_KS_PICK' not in plain and plain.replace('REX_KS_PICK', '') == '\n'.join(l for l in new.split('\n') if 'REX_KS_PICK' not in l))
    lines = new.split('\n')
    at = {name: [i for i, l in enumerate(lines) if l.startswith('\tREX_KS_' + name)] for name in ('DECL', 'AT', 'NEXT', 'PICK')}
    bad += check('one mark of each kind', all(len(v) == 1 for v in at.values()))
    bad += check('the words kept in front of the first instruction\'s statement', lines[at['DECL'][0]] == '\tREX_KS_DECL(0);' and lines[at['DECL'][0] - 1] == '\t// lwz r10,0(r4)')
    bad += check('the track and its count taken where the times\' pointer is loaded', lines[at['AT'][0]] == '\tREX_KS_AT(0, l_r4.u32, l_r10.u32);' and 'REX_LOAD_D_U32(l_r4.u32, 4)' in lines[at['AT'][0] + 1])
    bad += check('the select in front of the branch, with the label behind the two moves', lines[at['PICK'][0]] == '\tREX_KS_PICK(cr6.gt, l_r10, r11, l_r9, loc_8225FA8C);' and lines[at['PICK'][0] + 1] == '\tif (!cr6.gt) goto loc_8225FA88;')
    bad += check('the next record asked for behind the loop', lines[at['NEXT'][0]] == '\tREX_KS_NEXT(0, r11.s32, 52, 4, 4);' and lines[at['NEXT'][0] - 2] == 'loc_8225FA98:')
    bad += check('a second run changes nothing', ks.one(new, rules, slots, set()) == new)
    bad += check('--restore gives the text back', ks.restore(new) == TEXT)
    try:
        ks.one(TEXT.replace('l_r7.u64 = REX_LOAD_U16(l_r6.u32 + l_r8.u32);', 'l_r7.u64 = REX_LOAD_U8(l_r6.u32 + l_r8.u32);'), rules, slots, set())
        bad += check('a loop that is not the search is refused', False)
    except SystemExit:
        bad += check('a loop that is not the search is refused', True)
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, 'ks.cpp')
        open(src, 'w', encoding='utf-8').write(HARNESS.replace('@BLOCK@', ks.BLOCK).replace('@FUNC@', new.replace('temp.', 'temp_.').replace('\tPPCRegister r11{};\n', '').replace('\tuint32_t ea{};', '\tReg temp_{}; Reg& r11 = r11_out; (void)base;')))
        if os.path.isfile(CLANG):
            exe = os.path.join(tmp, 'ks.exe')
            env = dict(os.environ, PATH=os.path.dirname(CLANG) + os.pathsep + os.environ.get('PATH', ''))
            r = subprocess.run([CLANG, '-std=c++20', '-O2', '-Wall', '-Wno-unused-label', src, '-o', exe], capture_output=True, text=True, env=env)
            bad += check('the block compiles (clang, this PC)' + ('' if r.returncode == 0 else ':\n' + r.stderr[:1500]), r.returncode == 0)
            if r.returncode == 0:
                r = subprocess.run([exe], capture_output=True, text=True, env=env)
                bad += check('the select leaves what the branch left, and the path\'s lines are the search\'s: ' + r.stdout.strip().split('\n')[-1], r.returncode == 0)
        else:
            print('skip the run: no clang at ' + CLANG)
        if os.path.isfile(GXX):
            obj = os.path.join(tmp, 'ks.o')
            r = subprocess.run([GXX, '-std=gnu++20', '-O2', '-Wall', '-Werror', '-Wno-unused-label', '-D__SWITCH__', '-c', src, '-o', obj], capture_output=True, text=True)
            bad += check('the block compiles for the Switch\'s processor with -Wall -Werror' + ('' if r.returncode == 0 else ':\n' + r.stderr[:1500]), r.returncode == 0)
            if r.returncode == 0:
                d = subprocess.run([OBJDUMP, '-d', '--no-show-raw-insn', obj], capture_output=True, text=True).stdout
                bad += check('selects in the compiled search (csel, or the mask\'s and / bic)', bool(re.search(r'\b(?:csel|bic|and)\b', d)))
        else:
            print('skip the Switch compile: no devkitA64')
    print('key_search_test: %s' % ('FAILED' if bad else 'all passed'))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
