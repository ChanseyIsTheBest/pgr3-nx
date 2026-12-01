# PGR3 hand-written natives: the Audio Worker's mixer (2026-12-02)

The user asked for at least ten hand-written native audio functions to cut the console's CPU time ("doing non-exact
audio changes is permitted"). This batch is XAudio's mixer on the **Audio Worker** thread (XAudio's render-driver
callback), the busiest game thread in the console races (39-62 % of one core) and the one that starves the renderer's
command stage on core 3. The voice effects are another batch (`pgr3_hand_audio_fx.h`).

Code: `app/src/cpu/hot/pgr3_hand_audio.h` (the first part of the Audio Worker's natives). hand.txt lines:
`app/src/cpu/hot/hand_audio_mix.draft.txt`. Method: `docs/hand-and-machine-optimising-guide.md`, section 3.

| Function | What | Console share (con4_stereo) | Native | Expected |
|---|---|---|---|---|
| `82410420` | XAudio's stereo-to-5.0 reverb, 256 samples | 10.9 % of a core, 826 of 3277 thread samples, flat | generated statement-for-statement translation, frame in host locals, invariant words read once, cards once a range | ~2x on its time: about -5 % of a core |
| `82412BF8` | XAudio's router (ramped channel mix under XAudio's lock) | 9.3 % of a core, 747 samples, 657 in one loop | the mix four vectors a step, no stack store, cards once a channel, silent routes skipped | ~3x on the loop: about -5 to -6 % of a core |
| `82414798` | a frame buffer's format change and clear | 1.0 % of a core, 122 samples, 114 in an inlined memset | one memset with its cards, no division at 48 kHz | about -0.9 % of a core |
| `82412378` | the reverb's wrapper | 0 samples of its own | **declined** | - |
| `82414610` | a buffer's three words to the stack (10 instructions) | inlined in its callers' copies | **declined** | - |

The expected figures are estimates from instruction counts (the build is not run here); the console race decides.
Together about 11-12 % of a core off a thread at 39 % in that race.

## The evidence

```
python -I tools/pgr3_profile_functions.py out/console_runs/con4_stereo/rex/rex_profile.log --elf app/out/switch/renut --below-fps 20
  Audio Worker (F #1105: 38.9% of a core
    10.9% of a core  f_sub_82410420<Fast>
     9.3% of a core  f_sub_82412BF8<Fast>
     ...
     1.0% of a core  sub_82414798
python -I tools/switch_hot_pcs.py out/console_runs/con4_stereo/rex/rex_profile.log app/out/switch/renut "<symbol>" "Audio Worker" 1
```

The same ELF also explains `out/console_runs/con2/rex_profile.log`: `f_sub_82412BF8` 99 of 582 Audio Worker samples
(17.0 %, 84 of them in the same loop windows), `f_sub_82410420` 45 of 582 (7.7 %, flat).

## sub_82412BF8: XAudio's router

**What it is** (240 instructions; called through a vtable, its callers read r3 only). r3 = the router, r4 / r5 = the
source / destination frame buffers (interfaces 8 bytes into their objects). It copies each buffer's words +20/+24/+28
to its frame (`sub_82414610`: channel count byte +21, sample pointer +28; 256 floats a channel, 1 KB apart). With
router byte +32 == 1 it first changes the destination's channel count to router byte +29 (`sub_82414798` flags 1; an
error is returned at once). Then XAudio's lock at `0x82949C80` (+4 depth, +8 owner r13, +12 the IRQL):
`KeRaiseIrqlToDpcLevel`, `KeAcquireSpinLockAtRaisedIrql` unless this thread holds it, depth + 1. With entries (byte +20,
12 bytes each at word +24: source channel, destination channel, start gain +4, end gain +8): a destination channel
past the count is skipped; a missing source channel zeroes the destination (`823C6368`, memset) when byte +32 is set;
else step = (end - start) / 256, the first vector's gains start + step * {0,1,2,3} (`vmaddfp`), then over the 64
vectors `dst = src * g + dst` (byte +32 clear) or `dst = src * g` (set), `g += 4 * step`; the entry's start becomes its
end. Without entries and with two different buffers it adds (clear) or copies (set, `823C17A0`) channel by channel.
Then the lock is released (`KeReleaseSpinLockFromRaisedIrql`, `KfLowerIrql` at depth 0); r3 = 0.

**Hot cost.** 657 of its 747 samples are in the ramp loop (copy `+0x13C0..+0x1480`): one 16-byte vector a step, three
`tbl` byte swaps, the gain vector stored to the stack every step (`str q20,[x20]`: 127 samples), the store card tested
at every vector store (`cmp/ccmp/ldrb/cbz/strb`), the gain's add chain one `fadd` a vector, and the `dcbt` loop's
`prfm`s (59 samples). The copy also switches the flush mode twice an entry (`disableFlushMode` for the scalar `fsubs`,
`enableFlushModeUnconditional` for `vmaddfp`; an FPCR write is ~40 ns on this CPU per the profile header).

**The native** (`n_82412BF8`). Everything the original reads before taking its lock is read and checked first (the
two buffers, the format change), so the native can decline before writing anything; then the lock through the same
four kernel calls (hand.txt `calls=`), and under it the entries read as the original reads them (count, array pointer
and byte +32 at every step: another thread changes the routing under this lock). Each channel is mixed four vectors a
step (`pgr3_audio_mix::RampAdd / RampScale / AddChannel`: one `ldp q`, one `rev32` per vector, `fmla`), its cards marked
once per 1 KB, the flush mode set once. Measured in a GCC 16 -O2 compile of the header: about 30 instructions for 64
bytes against the copy's ~25 a vector.

**Inexact (samples only).** The four gain vectors advance by 16 steps each (one rounding where the original makes four
sequential ones); the multiply-add is fused (the 360's `vmaddfp` is too); an entry whose start and end gains are both
zero leaves the destination alone (byte +32 clear; the original adds `src * 0`, which differs only for a `-0`
destination or a non-finite source) or zeroes it (set). **Exact:** each entry's +4, the destination's channel count,
the lock's words and kernel calls in the original's order, r3 (0 or the format error, sign-extended as `lis/ori`).
Not written: the frame (the gain splats and buffer copies, dead at the return) and the scratch registers.

**Declines:** a null buffer, more than 8 channels, sample pointers not 16-byte aligned (the original's `lvx/stvx` round
down), a range that is not one stretch of host memory, source and destination samples that overlap without being the
same memory, destination samples over the router's fields, a format change whose rate would trap.

## sub_82410420: XAudio's reverb

**What it is** (1972 instructions; one caller, `sub_82412378`, which reads no register after it). r3 = the effect's
state (0x4CA00 bytes), r4 = two source channel pointers, r5 = five destination channel pointers (`sub_82412378` passes
the 5.1 buffer's channels 0, 1, 2, 4, 5: front left/right, centre, surrounds, no LFE), r6 = 256. Word +100 picks the
input (1 the first channel, 2 the second, 3 their sum times 0.5 into both, else both as they are). Per sample, 1530
PowerPC instructions, all single precision: crossfaded taps of two 16384-sample input rings (the tap delays +8 / +12
move to a target +16 under a crossfade word +4 stepping 0.0002), one-pole low-pass filters, 38 rings of 128 .. 16384
samples (allpass-style sections, each a position word masked at every step with its data from 8 bytes past it), and a
dry / wet mix per output (word +92 the wet level). `sub_82412378` (the wrapper) checks the formats (`sub_82414638`,
`sub_824148C0`: 6 channels at 48 kHz, clearing the destination), sets the mono flag (`sub_824151E0`) and times the call
with the timebase (`823C13D8`).

**Hot cost.** 826 of 3277 Audio Worker samples, flat: no 64-byte window of the copy above 1.9 % (16 samples). The copy
is 6,165 AArch64 instructions for 1972 PowerPC ones. Per sample the original makes 164 stack loads and 43 stack stores
(it keeps ~150 pointers into its object, all `r3 + constant`, and spilled floats in its 928-byte frame; each is a
byte-swapped guest access in the copy), 435 guest loads and 180 guest stores (each store with its card test), and the
copy wraps every `lfs` / `stfs` in a double conversion and a NaN-quieting sequence (`and/cmp/orr #0x400000/csel`).

**The native** (`n_82410420`) is generated from the original's listing (the method below), one statement per PowerPC
instruction with the instruction as its comment, and:

- registers in `uint32_t` / `float` locals, the stack frame in `uint32_t` locals (it never reaches guest memory; its
  two stores into the caller's parameter area, r5 and r6 at r1 + 36 / + 44, are made);
- every object access at a constant offset from one host pointer `o` (the analysis proves every pointer the frame
  holds is `r3 + constant`), ring accesses as `o + constant + index`;
- the 165 object words the function reads and never writes (coefficients, levels, tap targets, the input mode) and
  the five output pointers read once at entry;
- single-precision arithmetic as the original's (`fmadds` as one `std::fma`, the others as float operations): the same
  values as the copy computes, but for a NaN's payload and a parameter another thread changes during the call (the
  native reads it at entry, the original at each sample);
- the store cards marked once at the end: the object's stored range `[r3 + 0x6C, r3 + 0x4CA00)` and each output's
  `4 * n` bytes (`banjo::hot::Card` marks only pages the renderer reads; over-marking inside the object is harmless).

GCC 16 -O2 makes the sample loop about 2,350 AArch64 instructions with no card test in it (the hoisted words and the
frame locals partly spill to the host stack: plain loads and stores, no byte swap). With the Switch build's flags
(`-O3 -ffp-contract=off -fno-math-errno`) GCC unrolls it twice: about 4,480 instructions for two samples, the function
about 22 KB (the copy: 24 KB); `std::fma` is an `fmadd`, no library call.

**Checked at entry (declines):** a sample count of 0 or over 4096; the object not one stretch of memory; any of the 38
ring position words above its mask (each is only ever stored masked, so in range at entry means in range throughout:
this is what bounds every ring access); an output overlapping the object or the pointer table; the caller-frame words
overlapping the table or the object.

**Exactness.** Not bit-exact in the hand.txt sense (the frame is not written, so the guard could not compare it; it
declines in the guard like the other audio natives), but the samples and every object word come out as the original's
in the differential test below.

## sub_82414798: a frame buffer's format change

**What it is** (73 instructions). r3 = the buffer object, r4 = a format (or 0 for its own at +12), r5 = flags. With
`spf(rate) = 256 / (48000 / rate)` (16 bits; each zero divisor a `twllei` trap): need = spf(format +4) * format channels,
capacity = spf(+16) * byte +13, current = spf(+24) * byte +21. need > capacity returns `0x8007000E`; flags bit 0 clear
and current > need returns `0x8000FFFF`. Flags bit 1 zeroes the samples from current (bit 0: from 0) up to need with
`sub_82478FF0` (the C runtime memset, inlined in the copy); then byte +21 = the format's channel count, r3 = 0. Callers:
`sub_824148C0` (a tail call; `sub_82412378` asks for 6 channels at 48 kHz with flags 3), `sub_8241DA20` (flags 3),
`sub_8241AC98` and `sub_82412BF8` (flags 1); all read r3 only.

**Hot cost.** 122 of 3277 samples (3.7 % of the thread), 114 of them in the inlined memset: 16 bytes a step as four word
stores with a store-card test (`+0x280`: 91, `+0x300`: 23).

**The native** (`n_82414798`): the same decisions (no division when a rate is 48000), the clear as one `memset` with its
cards marked once, byte +21 read and written after it as the original. Exact by construction: the same bytes in the same
order, r3 and r4 as the original leaves them (listed inexact like the others; it could be `exact=r3,r4` without the
`Runs<S>()` test). Declines: a zero rate or one over 48000 (the original traps), a clear over 1 MB or not one stretch.
The router native uses the same decision code (`pgr3_audio_mix::PlanFormat`) for its flags-1 call.

## Declined

- **sub_82412378** (the reverb's wrapper, 95 instructions): 0 console samples of its own; its cost is its callees
  (the reverb, now native, and `sub_824148C0` -> `sub_82414798`, now native). Its copy reaches `sub_82410420` by a real
  call (the reverb's tree is too big to inline), which is one register hand-over per 256 samples. Nothing to remove.
- **sub_82414610** (10 instructions: a buffer's words +20, +24, +28 to a caller's stack): inlined in its callers'
  copies already (and done inline by the router native); no cost of its own in any sample.

## Integration notes

- hand.txt (from the draft): `82412BF8 inexact calls=__imp__KeRaiseIrqlToDpcLevel,__imp__KeAcquireSpinLockAtRaisedIrql,
  __imp__KeReleaseSpinLockFromRaisedIrql,__imp__KfLowerIrql` (one token, no spaces), `82410420 inexact`,
  `82414798 inexact`. The lock functions are kernel imports: the copies call them as `__imp__...`, there is no
  `sub_824F09C8`, so `calls=` names them that way; `localize_native.py` takes a non-hex `calls=` name as it is and its
  `Calls_82412BF8` struct calls `::__imp__X(ctx, base)` (the header already has their `REX_EXTERN`s).
- All three functions have machine copies (`localized_bulk.txt`); the natives go in front of them wherever they are used
  (`sub_82414798` is a member of several copies: the native writes r3 and r4, what the callers read).
- The ids `kN82410420`, `kN82412BF8`, `kN82414798` exist (`pgr3_hand_ids.h`); `kN82412378` and `kN82414610` stay unused.
- The natives are compiled only with `PGR3_HAND_DRAFTS` (the `#if` around the pgr3 includes at the end of
  `banjo_hand_natives.h`) and only for functions with a hand.txt line.
- Checked without building: devkitA64 GCC 16.1 `-std=c++23 -O2 -Wall -Wextra` against stubs of the base's
  declarations, both the NEON and the scalar (PC) paths, no warnings; and `-fsyntax-only` of `renut_pch.h` +
  `banjo_hand_natives.h` with the Switch build's defines and flags (from `app/out/switch/build.ninja`) plus
  `PGR3_HAND_DRAFTS`, instantiating the three natives (`Fast` and `Logged`) with the `Calls_82412BF8` struct
  `localize_native.py` would write: no error, no warning from this header.
- To verify on the emulator: the guard compares the copies only (the natives decline in it). Listen for the reverb's
  tail and the 5.1 / stereo routing (menus' music, engine sounds panning); `pgr3_hand_off` turns each off alone.

## The reverb's generator and its differential test

The reverb native is too long to write by hand safely, and nearly all of its cost is mechanical (stack traffic, card
tests, conversions), so it was generated from the original's own instructions:

1. The listing: the `// ppc` comment lines of `DEFINE_REX_FUNC(sub_82410420)` in `app/generated/renut_recomp.3.cpp`
   (comment marks removed, `loc_` labels kept).
2. `gen_reverb.py` (below) parses it and runs an **abstract interpretation** over the control flow (flow-sensitive
   registers and frame words, joins at labels, the loop's back edge iterated with widening). Each value is an integer
   range, `r3 + range` (the object), `r5 + range` (the output pointer table), an output pointer, or unknown. A guest
   word of the object stored only with masked values (a ring position: `addi 1; clrlwi n; stw`) is assumed to hold a
   value within its mask; the assumption is kept only if no store can put another value there and no ranged store can
   reach the word (assume-and-verify until stable), and the native checks the 38 words at entry. With them every ring
   access is bounded (`o + base + [8, (mask + 2) * 4 + 3]`), every store is classified (175 object stores, all bounded,
   and 5 output stores), and every object load at an exact offset no store can reach (165 of them) is hoisted.
3. The emission is one C++ statement per instruction: `uint32_t` arithmetic (`rlwinm` as `std::rotl(x, sh) & mask`,
   `subf rD,rA,rB` as `rB - rA`), compares into three cr6 bools (`ble` = `!gt`, so an unordered `fcmpu` branches as on
   PowerPC), branches as `goto` (every local is declared before the first one), single-precision float operations,
   `fmadds frD,frA,frC,frB` as `std::fma(frA, frC, frB)`.
4. `diff_test.py` (below) checks it: an independent PowerPC interpreter of the listing (its own semantics for each
   opcode, the frame in guest memory, `stwu` included) against the generated statements executed with C++ semantics
   (uint32 wrap-around, float32 rounding, the hoisted words loaded at entry, `o` = r3 + 0x5C), both from the same random
   state (the object's words random floats, 2 % of them small integers, the ring positions random within their masks,
   the image's six constants from `out/renut_image.bin`), input modes 0-3, 6 to 43 samples. Result for 16 states: the
   same guest words written with the same values, and no store of the original outside the ranges the native marks.
   Three hand-made mutations of the generated code (an operand order, a register, an offset) each made it fail.

Regenerating (only if the listing changes, which it does not unless the game's code does):

```
awk '/DEFINE_REX_FUNC\(sub_82410420\)/,/^}/' app/generated/renut_recomp.3.cpp | grep -E '^\s*// |^loc_' \
  | sed 's/^\s*\/\/ //' > ppc_82410420.txt
python -I gen_reverb.py ppc_82410420.txt reverb_native.txt
python -I diff_test.py ppc_82410420.txt reverb_native.txt out/renut_image.bin 16
```

`reverb_native.txt` is the `Native` function that follows the helpers in `namespace n_82410420`.

## Appendix: the scripts

Kept here (they are not tools of the tree: the listing they read never changes). Run with `python -I`.

<details><summary>gen_reverb.py</summary>

```python
"""pgr3-nx (2026-12-02) generator: PowerPC listing of sub_82410420 (XAudio's reverb, the `// ppc` comments of renut_recomp.3.cpp) ->
C++ banjo::hand::n_82410420::Native (pgr3_hand_audio.h). Usage: python -I gen_reverb.py LISTING OUT.
The listing: the `// ppc` comment lines of DEFINE_REX_FUNC(sub_82410420) in app/generated/renut_recomp.3.cpp, the
comment marks taken off, one instruction or loc_ label a line.

Translation: GPRs as uint32_t locals, FPRs as float locals (the function only uses single-precision operations:
lfs/stfs/lfsx/stfsx/fadds/fsubs/fmuls/fmadds/fmr/fcmpu), cr6 as three bools, the stack frame (r1-relative words) as
uint32_t locals. Guest memory big-endian.

An abstract interpretation classifies every guest address:
  ('k', lo, hi)    an integer in [lo, hi]
  ('obj', lo, hi)  r3 + [lo, hi] (the reverb object)
  ('tbl', lo, hi)  r5 + [lo, hi] (the output pointer table)
  ('out', i)       output pointer i (loaded from the table) plus anything
  ('top',)         unknown
Words of the object stored only with masked values (ring positions) are 'k' ranges, required at entry (runtime check).
From it: object loads at exact offsets that no store can reach are hoisted to the entry; object stores' extent is
marked once at the end; output stores' ranges are marked once at the end.
"""
import re
import sys

SRC, OUT = sys.argv[1], sys.argv[2]
FRAME = 928
TOP = ('top',)
UNDEF = ('undef',)
INF = 1 << 40

prog = []
for raw in open(SRC):
    l = raw.strip()
    if not l:
        continue
    m = re.match(r'loc_([0-9A-F]{8}):$', l)
    if m:
        prog.append(('label', m.group(1)))
        continue
    parts = l.split(None, 1)
    args = [a.strip() for a in parts[1].split(',')] if len(parts) > 1 else []
    prog.append(('op', parts[0], args))

labels = {p[1]: i for i, p in enumerate(prog) if p[0] == 'label'}


def reg(a):
    m = re.fullmatch(r'r(\d+)', a)
    assert m, a
    return int(m.group(1))


def freg(a):
    m = re.fullmatch(r'f(\d+)', a)
    assert m, a
    return int(m.group(1))


def memop(a):
    m = re.fullmatch(r'(-?\d+)\(r(\d+)\)', a)
    assert m, a
    return int(m.group(1)), int(m.group(2))


def target(a):
    t = a.split(',')[-1] if ',' in a else a
    t = t.replace('0x', '').upper()
    return t


def mask32(mb, me):
    m = 0
    if mb <= me:
        for i in range(mb, me + 1):
            m |= 1 << (31 - i)
    else:
        for i in range(0, me + 1):
            m |= 1 << (31 - i)
        for i in range(mb, 32):
            m |= 1 << (31 - i)
    return m


def rotl(x, n):
    n &= 31
    return ((x << n) | (x >> (32 - n))) & 0xFFFFFFFF if n else x


def kexact(v):
    return v[0] == 'k' and v[1] == v[2]


def K(lo, hi=None):
    hi = lo if hi is None else hi
    if lo < 0 or hi > 0xFFFFFFFF:
        return ('k', 0, 0xFFFFFFFF)
    return ('k', lo, hi)


def join(a, b):
    if a is None:
        return b
    if b is None:
        return a
    if a == b:
        return a
    if a[0] == 'undef' or b[0] == 'undef':
        return UNDEF
    if a[0] != b[0]:
        return TOP
    if a[0] in ('k', 'obj', 'tbl'):
        return (a[0], min(a[1], b[1]), max(a[2], b[2]))
    if a[0] == 'out':
        return ('out', a[1] if a[1] == b[1] else None)
    return TOP


def add(a, b):
    if a[0] == 'undef' or b[0] == 'undef':
        return UNDEF
    if a[0] == 'k' and b[0] == 'k':
        return K(a[1] + b[1], a[2] + b[2])
    for x, y in ((a, b), (b, a)):
        if x[0] in ('obj', 'tbl') and y[0] == 'k':
            if y[2] == 0xFFFFFFFF and y[1] == 0:
                return (x[0], -INF, INF)
            return (x[0], x[1] + y[1], x[2] + y[2])
        if x[0] == 'out' and y[0] in ('k', 'top'):
            return x
    return TOP


def addimm(a, imm):
    if a[0] == 'undef':
        return UNDEF
    if a[0] == 'k':
        return K(a[1] + imm, a[2] + imm)
    if a[0] in ('obj', 'tbl'):
        return (a[0], a[1] + imm, a[2] + imm)
    if a[0] == 'out':
        return a
    return TOP


# --------------------------------------------------------------------------------------------------------------------
# The abstract interpretation. State: a dict, keys 0..31 (GPRs) and ('s', off) (frame words), flow-sensitive; object
# words (memval) flow-insensitive (the join of every store to an exact object offset).

memval = {}        # exact object offset -> AV of the words stored there (TOP for stfs)
stores = []        # (index, AV address, size)
loads = []         # (index, AV address)
requires = {}      # object offset -> the most the word may hold at entry (runtime check)
info = {}          # instruction index -> facts for the emission
WCOUNT = {}


def sjoin(a, b):
    if a is None:
        return dict(b)
    if b is None:
        return dict(a)
    out = {}
    for k in set(a) | set(b):
        if k in a and k in b:
            out[k] = join(a[k], b[k])
        else:
            out[k] = UNDEF
    return out


def widen(key, old, nv):
    if old is None or nv == old:
        return nv
    WCOUNT[key] = WCOUNT.get(key, 0) + 1
    if WCOUNT[key] > 3 and nv[0] in ('k', 'obj', 'tbl'):
        return ('k', 0, 0xFFFFFFFF) if nv[0] == 'k' else (nv[0], -INF, INF)
    return nv


def swiden(label, old, new):
    if old is None:
        return new
    out = {}
    for k in set(old) | set(new):
        a, b = old.get(k), new.get(k)
        j = join(a, b) if a is not None and b is not None else UNDEF
        out[k] = widen((label, k), a, j) if a is not None else j
    return out


def entry_state():
    st = {n: UNDEF for n in range(32)}
    st[3] = ('obj', 0, 0)
    st[4] = TOP
    st[5] = ('tbl', 0, 0)
    st[6] = TOP
    return st


label_state = {}
back_state = {}


def one_pass():
    global stores, loads
    stores, loads = [], []
    requires.clear()
    pending = {t: dict(s) for t, s in back_state.items()}
    state = entry_state()
    changed = False
    for i, p in enumerate(prog):
        if p[0] == 'label':
            inc = pending.get(p[1])
            if state is None:
                state = dict(inc) if inc else None
            elif inc:
                state = sjoin(state, inc)
            if state is None:
                continue
            prev = label_state.get(p[1])
            new = swiden(p[1], prev, state)
            if new != prev:
                changed = True
            label_state[p[1]] = new
            state = dict(new)
            continue
        if state is None:
            continue
        state, br = step(i, p, state)
        for t, st in br:
            pending[t] = dict(st) if t not in pending else sjoin(pending[t], st)
            if labels[t] < i:  # a back edge: joined at its label in the next pass
                prev = back_state.get(t)
                nv = dict(st) if prev is None else sjoin(prev, st)
                if nv != prev:
                    back_state[t] = nv
                    changed = True
    return changed


POS = {}  # object words assumed to hold a masked ring position: offset -> the largest value


def converge():
    label_state.clear()
    back_state.clear()
    WCOUNT.clear()
    for it in range(80):
        memval.clear()
        if not one_pass():
            return it
    raise SystemExit('no fixed point')


def run_all():
    """Assume-and-verify: the words stored only with bounded values (ring positions) are assumed in range (the native
    checks them at entry); an assumption is dropped when a store could write that word out of its range or a ranged
    store could reach it, until the set is stable."""
    global POS
    converge()
    POS = {k: v[2] for k, v in memval.items() if v[0] == 'k' and v[2] < 0xFFFFFFFF}
    for rnd in range(40):
        converge()
        keep = {}
        unknown_store = any(a[0] not in ('obj', 'out') for (_, a, _) in stores)
        for k, m in POS.items():
            v = memval.get(k)
            if v is None or v[0] != 'k' or v[2] > m or unknown_store:
                continue
            hit = False
            for (_, a, size) in stores:
                if a[0] == 'obj' and a[1] != a[2] and a[1] - 3 <= k <= a[2] + size - 1:
                    hit = True
                    break
            if not hit:
                keep[k] = m
        if keep == POS:
            return rnd
        POS = keep
    raise SystemExit('no stable assumption set')


def step(i, p, state):
    """One instruction: (state after or None, [(target label, state)])."""
    op, args = p[1], p[2]
    rec = {}
    info[i] = rec
    state = dict(state)
    br = []

    def R(n):
        v = state[n]
        if v[0] == 'undef':
            raise SystemExit('read of undefined r%d at %d: %s' % (n, i, p))
        return v

    def W(n, v):
        state[n] = v

    def addr_d(d, ra):
        if ra == 1:
            return ('frame', d)
        return addimm(R(ra), d)

    def addr_x(ra, rb):
        rec['x'] = (R(ra), R(rb))
        return add(R(ra), R(rb))

    def load_word(a, isint):
        rec['addr'] = a
        if a[0] == 'frame':
            v = state.get(('s', a[1]))
            if v is None or v[0] == 'undef':
                raise SystemExit('frame slot %d read before a store on some path (%d: %s)' % (a[1], i, p))
            return v if isint else TOP
        loads.append((i, a))
        if not isint:
            return TOP
        if a[0] == 'obj' and a[1] == a[2] and a[1] in POS:
            requires[a[1]] = POS[a[1]]
            return K(0, POS[a[1]])
        if a[0] == 'tbl' and a[1] == a[2]:
            return ('out', a[1] // 4)
        return TOP

    def store_word(a, v, size=4):
        rec['addr'] = a
        if a[0] == 'frame':
            state[('s', a[1])] = v
            return
        stores.append((i, a, size))
        if a[0] == 'obj' and a[1] == a[2]:
            memval[a[1]] = join(memval.get(a[1]), v)

    if op == 'mflr' or (op == 'bl' and args[0] in ('0x82478620', '0x82478f50', '0x82478f9c')):
        rec['skip'] = True
        return state, br
    if op == 'addi' and args[0] == 'r12' and args[1] == 'r1':
        rec['skip'] = True
        return state, br
    if op == 'stwu':
        assert args == ['r1', '-%d(r1)' % FRAME], p
        rec['skip'] = True
        return state, br
    if op == 'addi' and args[0] == 'r1':
        assert args == ['r1', 'r1', str(FRAME)], p
        rec['skip'] = True
        return state, br
    if op == 'b' and args[0] == '0x82478670':
        rec['ret'] = True
        return None, br
    for a in args:
        if a == 'r12':
            raise SystemExit('r12 used outside the save helpers: %s' % (p,))
    if op == 'li':
        W(reg(args[0]), K(int(args[1]) & 0xFFFFFFFF))
    elif op == 'lis':
        W(reg(args[0]), K((int(args[1]) << 16) & 0xFFFFFFFF))
    elif op in ('addi', 'addis'):
        d, a, imm = reg(args[0]), args[1], int(args[2])
        assert a not in ('r0', 'r1'), p
        W(d, addimm(R(reg(a)), imm << 16 if op == 'addis' else imm))
    elif op == 'ori':
        d, sreg, imm = reg(args[0]), reg(args[1]), int(args[2])
        v = R(sreg)
        W(d, K(v[1] | imm) if kexact(v) else (('k', 0, 0xFFFFFFFF) if v[0] == 'k' else TOP))
    elif op == 'add':
        assert 'r1' not in args, p
        W(reg(args[0]), add(R(reg(args[1])), R(reg(args[2]))))
    elif op == 'subf':
        assert 'r1' not in args, p
        a, b = R(reg(args[1])), R(reg(args[2]))  # rD = rB - rA
        if kexact(a) and kexact(b):
            W(reg(args[0]), K((b[1] - a[1]) & 0xFFFFFFFF))
        elif a[0] == 'obj' and b[0] == 'obj' and a[1] == a[2] and b[1] == b[2]:
            W(reg(args[0]), K((b[1] - a[1]) & 0xFFFFFFFF))
        elif a[0] in ('k', 'top') and b[0] in ('k', 'top'):
            W(reg(args[0]), ('k', 0, 0xFFFFFFFF))
        else:
            W(reg(args[0]), TOP)
    elif op == 'mr':
        assert 'r1' not in args, p
        W(reg(args[0]), R(reg(args[1])))
    elif op in ('rlwinm', 'clrlwi', 'rotlwi'):
        assert 'r1' not in args, p
        d, sreg = reg(args[0]), reg(args[1])
        if op == 'rlwinm':
            sh, mb, me = int(args[2]), int(args[3]), int(args[4])
        elif op == 'clrlwi':
            sh, mb, me = 0, int(args[2]), 31
        else:
            sh, mb, me = int(args[2]), 0, 31
        m = mask32(mb, me)
        v = R(sreg)
        if kexact(v):
            W(d, K(rotl(v[1], sh) & m))
        elif v[0] == 'k' and sh == 0 and me == 31 and mb <= me and v[2] <= m:
            W(d, v)
        elif v[0] == 'k' and mb == 0 and me == 31 - sh and (v[2] << sh) <= 0xFFFFFFFF:
            W(d, K(v[1] << sh, v[2] << sh))
        elif mb <= me:
            W(d, K(0, m))
        else:
            W(d, ('k', 0, 0xFFFFFFFF))
    elif op == 'lwz':
        d, ra = memop(args[1])
        W(reg(args[0]), load_word(addr_d(d, ra), True))
    elif op == 'lfs':
        d, ra = memop(args[1])
        load_word(addr_d(d, ra), False)
    elif op == 'lfsx':
        assert 'r1' not in args, p
        load_word(addr_x(reg(args[1]), reg(args[2])), False)
    elif op == 'stw':
        d, ra = memop(args[1])
        store_word(addr_d(d, ra), R(reg(args[0])))
    elif op == 'stfs':
        d, ra = memop(args[1])
        store_word(addr_d(d, ra), TOP)
    elif op == 'stfsx':
        assert 'r1' not in args, p
        store_word(addr_x(reg(args[1]), reg(args[2])), TOP)
    elif op in ('cmpwi', 'cmplwi', 'cmplw'):
        assert args[0] == 'cr6', p
        R(reg(args[1]))
        if op == 'cmplw':
            R(reg(args[2]))
    elif op in ('fadds', 'fsubs', 'fmuls', 'fmadds', 'fmr', 'fcmpu'):
        if op == 'fcmpu':
            assert args[0] == 'cr6', p
    elif op in ('beq', 'bne', 'ble', 'blt', 'bge', 'bgt'):
        assert args[0] == 'cr6', p
        t = target(args[1])
        assert t in labels, (t, p)
        br.append((t, dict(state)))
    elif op == 'b':
        t = target(args[0])
        assert t in labels, (t, p)
        br.append((t, dict(state)))
        return None, br
    else:
        raise SystemExit('unhandled %s' % (p,))
    return state, br


iters = run_all()

# --------------------------------------------------------------------------------------------------------------------
# Facts for the native.
unclassified = [(i, a) for (i, a, s) in stores if a[0] not in ('obj', 'out')]
assert not unclassified, ('stores the analysis cannot place', [(i, prog[i], a) for i, a in unclassified])
obj_stores = [(i, a, s) for (i, a, s) in stores if a[0] == 'obj']
for i, a, s in obj_stores:
    assert -INF < a[1] and a[2] < INF, ('unbounded object store', i, prog[i], a)
out_stores = [(i, a) for (i, a, s) in stores if a[0] == 'out']
assert all(a[1] is not None for _, a in out_stores), out_stores
store_lo = min(a[1] for _, a, _ in obj_stores)
store_hi = max(a[2] + s for _, a, s in obj_stores)


def reachable(off, size=4):
    for _, a, s in obj_stores:
        if a[1] - (size - 1) <= off <= a[2] + s - 1:
            return True
    return False


hoist = {}  # ('obj'|'tbl', off) -> name
obj_loads = []
for i, a in loads:
    if a[0] == 'obj':
        assert -INF < a[1] and a[2] < INF, ('unbounded object load', i, prog[i], a)
        obj_loads.append(a)
        if a[1] == a[2] and not reachable(a[1]):
            hoist[('obj', a[1])] = 'h%x' % a[1]
    elif a[0] == 'tbl':
        assert a[1] == a[2]
        hoist[('tbl', a[1])] = 't%x' % a[1]
obj_lo = min([store_lo] + [a[1] for a in obj_loads] + list(requires.keys()))
obj_hi = max([store_hi] + [a[2] + 4 for a in obj_loads] + [k + 4 for k in requires.keys()])
tbl_offs = sorted(set(k for (kind, k) in hoist if kind == 'tbl'))
out_idx = sorted(set(a[1] for _, a in out_stores))
slot_offs = sorted(set(memop(p[2][1])[0] for p in prog if p[0] == 'op' and p[1] in ('lwz', 'lfs', 'stw', 'stfs') and p[2][1].endswith('(r1)')))
high_slots = [o for o in slot_offs if o >= FRAME]

# --------------------------------------------------------------------------------------------------------------------
# --------------------------------------------------------------------------------------------------------------------
# Emission: the whole Native function.
assert high_slots == [964, 972], high_slots
used_r = set()
used_f = set()
for p in prog:
    if p[0] != 'op':
        continue
    for a in p[2]:
        for m in re.finditer(r'\br(\d+)\b', a):
            used_r.add(int(m.group(1)))
        for m in re.finditer(r'\bf(\d+)\b', a):
            used_f.add(int(m.group(1)))
used_r -= {1, 12}
targets = set()
for p in prog:
    if p[0] == 'op' and p[1] in ('b', 'beq', 'bne', 'ble', 'blt', 'bge', 'bgt') and p[2][-1] != '0x82478670':
        targets.add(target(p[2][-1]))

body = []
E = body.append


def ptr_d(i, d, ra):
    """Host pointer of d(rA)."""
    a = info[i]['addr']
    if a[0] == 'obj' and a[1] == a[2]:
        return 'o + %d' % (a[1] - obj_lo)
    return 'RvR(base, r%d + %du)' % (ra, d & 0xFFFFFFFF) if d else 'RvR(base, r%d)' % ra


def ptr_x(i, ra, rb):
    """Host pointer of rA + rB."""
    a = info[i]['addr']
    va, vb = info[i]['x']
    if a[0] == 'obj':
        for (x, y, rx, ry) in ((va, vb, ra, rb), (vb, va, rb, ra)):
            if x[0] == 'obj' and x[1] == x[2] and y[0] == 'k':
                return 'o + (%du + r%d)' % (x[1] - obj_lo, ry)
    return 'RvR(base, r%d + r%d)' % (ra, rb)


def hoisted(i):
    a = info[i]['addr']
    if a[0] in ('obj', 'tbl') and a[1] == a[2]:
        return hoist.get((a[0], a[1]))
    return None


for i, p in enumerate(prog):
    if p[0] == 'label':
        if p[1] in targets:
            E('L_%s:' % p[1])
        continue
    op, args = p[1], p[2]
    rec = info.get(i)
    assert rec is not None, ('unreachable instruction', i, p)
    c = '%s %s' % (op, ','.join(args))
    if rec.get('skip'):
        E('  // %s' % c)
        continue
    if rec.get('ret'):
        E('  goto L_end;  // %s' % c)
        continue
    if op == 'li':
        s = 'r%d = 0x%Xu;' % (reg(args[0]), int(args[1]) & 0xFFFFFFFF)
    elif op == 'lis':
        s = 'r%d = 0x%Xu;' % (reg(args[0]), (int(args[1]) << 16) & 0xFFFFFFFF)
    elif op == 'addi':
        s = 'r%d = r%d + 0x%Xu;' % (reg(args[0]), reg(args[1]), int(args[2]) & 0xFFFFFFFF)
    elif op == 'addis':
        s = 'r%d = r%d + 0x%Xu;' % (reg(args[0]), reg(args[1]), (int(args[2]) << 16) & 0xFFFFFFFF)
    elif op == 'ori':
        s = 'r%d = r%d | 0x%Xu;' % (reg(args[0]), reg(args[1]), int(args[2]))
    elif op == 'add':
        s = 'r%d = r%d + r%d;' % (reg(args[0]), reg(args[1]), reg(args[2]))
    elif op == 'subf':
        s = 'r%d = r%d - r%d;' % (reg(args[0]), reg(args[2]), reg(args[1]))
    elif op == 'mr':
        s = 'r%d = r%d;' % (reg(args[0]), reg(args[1]))
    elif op in ('rlwinm', 'clrlwi', 'rotlwi'):
        d, sreg = reg(args[0]), reg(args[1])
        if op == 'rlwinm':
            sh, mb, me = int(args[2]), int(args[3]), int(args[4])
        elif op == 'clrlwi':
            sh, mb, me = 0, int(args[2]), 31
        else:
            sh, mb, me = int(args[2]), 0, 31
        m = mask32(mb, me)
        x = 'std::rotl(r%d, %d)' % (sreg, sh) if sh else 'r%d' % sreg
        s = ('r%d = %s & 0x%Xu;' % (d, x, m)) if m != 0xFFFFFFFF else ('r%d = %s;' % (d, x))
    elif op in ('lwz', 'lfs'):
        d, ra = memop(args[1])
        isf = op == 'lfs'
        dst = ('f%d' % freg(args[0])) if isf else ('r%d' % reg(args[0]))
        if ra == 1:
            s = '%s = %s;' % (dst, ('RvF(s%d)' if isf else 's%d') % d)
        else:
            h = hoisted(i)
            if h:
                s = '%s = %s;' % (dst, ('RvF(%s)' if isf else '%s') % h)
            else:
                s = '%s = %s(%s);' % (dst, 'RvLf' if isf else 'RvLw', ptr_d(i, d, ra))
    elif op == 'lfsx':
        h = hoisted(i)
        if h:
            s = 'f%d = RvF(%s);' % (freg(args[0]), h)
        else:
            s = 'f%d = RvLf(%s);' % (freg(args[0]), ptr_x(i, reg(args[1]), reg(args[2])))
    elif op in ('stw', 'stfs'):
        d, ra = memop(args[1])
        isf = op == 'stfs'
        src = ('f%d' % freg(args[0])) if isf else ('r%d' % reg(args[0]))
        if ra == 1:
            s = 's%d = %s;' % (d, ('RvU(%s)' if isf else '%s') % src)
        else:
            s = '%s(%s, %s);' % ('RvSf' if isf else 'RvSw', ptr_d(i, d, ra), src)
    elif op == 'stfsx':
        s = 'RvSf(%s, f%d);' % (ptr_x(i, reg(args[1]), reg(args[2])), freg(args[0]))
    elif op == 'cmpwi':
        a, imm = reg(args[1]), int(args[2])
        s = 'c6lt = int32_t(r%d) < %d; c6gt = int32_t(r%d) > %d; c6eq = r%d == 0x%Xu;' % (
            a, imm, a, imm, a, imm & 0xFFFFFFFF)
    elif op == 'cmplwi':
        a, imm = reg(args[1]), int(args[2])
        s = ('c6lt = r%d < %du; ' % (a, imm) if imm else 'c6lt = false; ') + 'c6gt = r%d > %du; c6eq = r%d == %du;' % (a, imm, a, imm)
    elif op == 'cmplw':
        a, b = reg(args[1]), reg(args[2])
        s = 'c6lt = r%d < r%d; c6gt = r%d > r%d; c6eq = r%d == r%d;' % (a, b, a, b, a, b)
    elif op == 'fcmpu':
        a, b = freg(args[1]), freg(args[2])
        s = 'c6lt = f%d < f%d; c6gt = f%d > f%d; c6eq = f%d == f%d;' % (a, b, a, b, a, b)
    elif op == 'fadds':
        s = 'f%d = f%d + f%d;' % (freg(args[0]), freg(args[1]), freg(args[2]))
    elif op == 'fsubs':
        s = 'f%d = f%d - f%d;' % (freg(args[0]), freg(args[1]), freg(args[2]))
    elif op == 'fmuls':
        s = 'f%d = f%d * f%d;' % (freg(args[0]), freg(args[1]), freg(args[2]))
    elif op == 'fmadds':
        s = 'f%d = RvFma(f%d, f%d, f%d);' % (freg(args[0]), freg(args[1]), freg(args[2]), freg(args[3]))
    elif op == 'fmr':
        s = 'f%d = f%d;' % (freg(args[0]), freg(args[1]))
    elif op in ('beq', 'bne', 'ble', 'blt', 'bge', 'bgt'):
        cond = {'beq': 'c6eq', 'bne': '!c6eq', 'ble': '!c6gt', 'blt': 'c6lt', 'bge': '!c6lt', 'bgt': 'c6gt'}[op]
        s = 'if (%s) goto L_%s;' % (cond, target(args[1]))
    elif op == 'b':
        s = 'goto L_%s;' % target(args[0])
    else:
        raise SystemExit('emit: %s' % (p,))
    E('  %s  // %s' % (s, c))

# The function around the body.
F = []
W = F.append


def decl(prefix, items):
    """`prefix item, item, ...;` wrapped at 120 columns."""
    line = '  ' + prefix + ' '
    first = True
    for k, it in enumerate(items):
        piece = it + (';' if k == len(items) - 1 else ',')
        if not first and len(line) + 1 + len(piece) > 120:
            W(line)
            line = '      ' + piece
        else:
            line += ('' if first else ' ') + piece
        first = False
    W(line)

lo, hi = obj_lo, obj_hi
W('template <class S>')
W('inline bool Native(PPCContext& __restrict ctx, uint8_t* base, [[maybe_unused]] S& s) {')
W('  if (!On(kN82410420) || !pgr3::Runs<S>()) [[unlikely]] return false;')
W('  const uint32_t sp = ctx.r1.u32, n = ctx.r6.u32;')
W('  uint32_t r3 = ctx.r3.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32;')
W('  // Declines (nothing written yet): no samples or more than 4096 of them, an object or table that is not one')
W('  // stretch of memory, a ring position out of its ring, an output that overlaps the object or the table.')
W('  if (int32_t(n) <= 0 || n > 4096u) [[unlikely]] return false;')
W('  if (uint64_t(r3) + 0x%Xu > 0x100000000ull || !detail::Straight(r3 + 0x%Xu, 0x%Xu)) [[unlikely]] return false;'
  % (hi, lo, hi - lo))
W('  uint8_t* const o = ::banjo::hot::Raw(base, r3 + 0x%Xu);  // the object from offset 0x%X' % (lo, lo))
W('  // The ring positions (each stored only masked: in range at entry, in range throughout).')
reqs = sorted(requires.items())
for j in range(0, len(reqs), 3):
    part = reqs[j:j + 3]
    W('  if (%s) [[unlikely]] return false;' % ' || '.join('RvLw(o + %d) > 0x%Xu' % (k - lo, m) for k, m in part))
W('  if (!detail::Straight(r5, %d) || RvOverlap(r5, %d, r3 + 0x%Xu, 0x%Xu)) [[unlikely]] return false;'
  % (max(tbl_offs) + 4, max(tbl_offs) + 4, lo, hi - lo))
for t in tbl_offs:
    W('  const uint32_t t%x = pgr3::LdW(base, r5 + %du);  // output %d' % (t, t, t // 4))
outs = ['t%x' % (4 * k) for k in out_idx]
W('  const uint32_t outs[%d] = {%s};' % (len(outs), ', '.join(outs)))
W('  for (const uint32_t out : outs) {')
W('    if (!detail::Straight(out, 4u * n) || RvOverlap(out, 4u * n, r3 + 0x%Xu, 0x%Xu) ||' % (lo, hi - lo))
W('        RvOverlap(out, 4u * n, r5, %d))' % (max(tbl_offs) + 4))
W('      [[unlikely]] return false;')
W('  }')
W('  // The two caller-frame words written below (after these reads here, before them in the original) apart from both.')
W('  if (RvOverlap(sp + 36u, 12, r5, %d) || RvOverlap(sp + 36u, 12, r3 + 0x%Xu, 0x%Xu)) [[unlikely]] return false;'
  % (max(tbl_offs) + 4, lo, hi - lo))
W('  // The object words this function reads and never writes (parameters, coefficients, tap delays), read once.')
objh = sorted(k for (kind, k) in hoist if kind == 'obj')
decl('const uint32_t', ['h%x = RvLw(o + %d)' % (k, k - lo) for k in objh])
W('  ctx.fpscr.disableFlushMode();  // the scalar FPU: IEEE denormals, as the copy runs it')
W('  // The caller-frame words the original writes (stw r5,964(r1) / stw r6,972(r1): its parameter save area).')
W('  RvSw(::banjo::hot::Raw(base, sp + 36u), r5);')
W('  RvSw(::banjo::hot::Raw(base, sp + 44u), r6);')
regs = sorted(r for r in used_r if r not in (3, 4, 5, 6))
decl('[[maybe_unused]] uint32_t', ['r%d = 0' % r for r in regs])
fr = sorted(used_f)
decl('[[maybe_unused]] float', ['f%d = 0.0f' % r for r in fr])
decl('[[maybe_unused]] uint32_t', ['s%d = 0' % o_ for o_ in slot_offs])
W('  [[maybe_unused]] bool c6lt = false, c6gt = false, c6eq = false;')
F.extend(body)
W('L_end:')
W('  // Store cards, once per range: the object words this function stores, then the outputs.')
W('  ::banjo::hot::Card(base, r3 + 0x%Xu, 0x%Xu);' % (store_lo, store_hi - store_lo))
W('  for (const uint32_t out : outs) ::banjo::hot::Card(base, out, 4u * n);')
W('  return true;')
W('}')

with open(OUT, 'w') as f:
    f.write('\n'.join(F) + '\n')
summary = ('object [0x%X, 0x%X), stores [0x%X, 0x%X); %d ring positions checked; %d words hoisted (+%d table); '
           '%d object stores, %d output stores, %d guest loads (%d hoisted); fixed point round %d'
           % (lo, hi, store_lo, store_hi, len(requires), len(objh), len(tbl_offs), len(obj_stores), len(out_stores),
              len(loads), sum(1 for i, a in loads if a[0] in ('obj', 'tbl') and a[1] == a[2] and hoist.get((a[0], a[1]))),
              iters))
open(OUT + '.summary', 'w').write(summary + '\n')
print(summary)
```

</details>

<details><summary>diff_test.py</summary>

```python
"""Differential test: the PowerPC listing of sub_82410420 interpreted directly vs. the generated C++ statements of the
native (reverb_native.txt) executed with C++ semantics (uint32 wrap-around, float32 arithmetic, big-endian memory).
Both start from the same random reverb state; every guest word either writes (outside the original's own stack frame)
must match."""
import math
import random
import re
import struct
import sys

LISTING, NATIVE, IMAGE = sys.argv[1], sys.argv[2], sys.argv[3]
M32 = 0xFFFFFFFF


def f32(x):
    try:
        return struct.unpack('>f', struct.pack('>f', x))[0]
    except OverflowError:
        return math.copysign(math.inf, x)


def bits2f(b):
    return struct.unpack('>f', struct.pack('>I', b & M32))[0]


def f2bits(f):
    return struct.unpack('>I', struct.pack('>f', f))[0]


def fma32(a, c, b):
    return f32(a * c + b)


def rotl(x, n):
    n &= 31
    x &= M32
    return ((x << n) | (x >> (32 - n))) & M32 if n else x


def s32(x):
    x &= M32
    return x - (1 << 32) if x & 0x80000000 else x


def mask32(mb, me):
    m = 0
    if mb <= me:
        for i in range(mb, me + 1):
            m |= 1 << (31 - i)
    else:
        for i in range(0, me + 1):
            m |= 1 << (31 - i)
        for i in range(mb, 32):
            m |= 1 << (31 - i)
    return m


class Mem:
    def __init__(self, words):
        self.w = dict(words)
        self.written = set()

    def ld(self, a):
        a &= M32
        assert a % 4 == 0, hex(a)
        if a not in self.w:
            raise KeyError('read of unset guest word %08X' % a)
        return self.w[a]

    def st(self, a, v):
        a &= M32
        assert a % 4 == 0, hex(a)
        self.w[a] = v & M32
        self.written.add(a)


# ------------------------------------------------------------------------------------------------------------------
# The PowerPC interpreter.
prog = []
for raw in open(LISTING):
    l = raw.strip()
    if not l:
        continue
    m = re.match(r'loc_([0-9A-F]{8}):$', l)
    if m:
        prog.append(('label', m.group(1)))
        continue
    parts = l.split(None, 1)
    prog.append(('op', parts[0], [a.strip() for a in parts[1].split(',')] if len(parts) > 1 else []))
plabels = {p[1]: i for i, p in enumerate(prog) if p[0] == 'label'}


def run_ppc(mem, r3, r4, r5, r6, sp):
    r = [0] * 32
    f = [0.0] * 32
    r[1], r[3], r[4], r[5], r[6] = sp, r3, r4, r5, r6
    cr = [False, False, False]  # lt gt eq of cr6
    pc = 0
    steps = 0

    def R(a):
        return r[int(a[1:])]

    def ea_d(a):
        m = re.fullmatch(r'(-?\d+)\(r(\d+)\)', a)
        d, ra = int(m.group(1)), int(m.group(2))
        return ((r[ra] if ra else 0) + d) & M32

    while True:
        steps += 1
        assert steps < 10 ** 7
        p = prog[pc]
        pc += 1
        if p[0] == 'label':
            continue
        op, a = p[1], p[2]
        if op == 'mflr' or (op == 'bl' and a[0] in ('0x82478620', '0x82478f50', '0x82478f9c')):
            continue
        if op == 'b' and a[0] == '0x82478670':
            return
        if op == 'stwu':
            nsp = (r[1] - 928) & M32
            mem.st(nsp, r[1])
            r[1] = nsp
            continue
        if op == 'li':
            r[int(a[0][1:])] = int(a[1]) & M32
        elif op == 'lis':
            r[int(a[0][1:])] = (int(a[1]) << 16) & M32
        elif op == 'addi':
            ra = int(a[1][1:])
            r[int(a[0][1:])] = ((r[ra] if ra else 0) + int(a[2])) & M32
        elif op == 'addis':
            ra = int(a[1][1:])
            r[int(a[0][1:])] = ((r[ra] if ra else 0) + (int(a[2]) << 16)) & M32
        elif op == 'ori':
            r[int(a[0][1:])] = R(a[1]) | int(a[2])
        elif op == 'add':
            r[int(a[0][1:])] = (R(a[1]) + R(a[2])) & M32
        elif op == 'subf':
            r[int(a[0][1:])] = (R(a[2]) - R(a[1])) & M32
        elif op == 'mr':
            r[int(a[0][1:])] = R(a[1])
        elif op == 'rlwinm':
            r[int(a[0][1:])] = rotl(R(a[1]), int(a[2])) & mask32(int(a[3]), int(a[4]))
        elif op == 'clrlwi':
            r[int(a[0][1:])] = R(a[1]) & (M32 >> int(a[2]))
        elif op == 'rotlwi':
            r[int(a[0][1:])] = rotl(R(a[1]), int(a[2]))
        elif op == 'lwz':
            r[int(a[0][1:])] = mem.ld(ea_d(a[1]))
        elif op == 'stw':
            mem.st(ea_d(a[1]), R(a[0]))
        elif op == 'lfs':
            f[int(a[0][1:])] = bits2f(mem.ld(ea_d(a[1])))
        elif op == 'stfs':
            mem.st(ea_d(a[1]), f2bits(f32(f[int(a[0][1:])])))
        elif op == 'lfsx':
            ra = int(a[1][1:])
            f[int(a[0][1:])] = bits2f(mem.ld(((r[ra] if ra else 0) + R(a[2])) & M32))
        elif op == 'stfsx':
            ra = int(a[1][1:])
            mem.st(((r[ra] if ra else 0) + R(a[2])) & M32, f2bits(f32(f[int(a[0][1:])])))
        elif op == 'cmpwi':
            x, y = s32(R(a[1])), int(a[2])
            cr = [x < y, x > y, x == y]
        elif op == 'cmplwi':
            x, y = R(a[1]), int(a[2])
            cr = [x < y, x > y, x == y]
        elif op == 'cmplw':
            x, y = R(a[1]), R(a[2])
            cr = [x < y, x > y, x == y]
        elif op == 'fcmpu':
            x, y = f[int(a[1][1:])], f[int(a[2][1:])]
            cr = [x < y, x > y, x == y]
        elif op == 'fadds':
            f[int(a[0][1:])] = f32(f[int(a[1][1:])] + f[int(a[2][1:])])
        elif op == 'fsubs':
            f[int(a[0][1:])] = f32(f[int(a[1][1:])] - f[int(a[2][1:])])
        elif op == 'fmuls':
            f[int(a[0][1:])] = f32(f[int(a[1][1:])] * f[int(a[2][1:])])
        elif op == 'fmadds':
            f[int(a[0][1:])] = fma32(f[int(a[1][1:])], f[int(a[2][1:])], f[int(a[3][1:])])
        elif op == 'fmr':
            f[int(a[0][1:])] = f[int(a[1][1:])]
        elif op in ('beq', 'bne', 'ble', 'blt', 'bge', 'bgt'):
            c = {'beq': cr[2], 'bne': not cr[2], 'ble': not cr[1], 'blt': cr[0], 'bge': not cr[0], 'bgt': cr[1]}[op]
            if c:
                pc = plabels[a[1].replace('0x', '').upper()]
        elif op == 'b':
            pc = plabels[a[0].replace('0x', '').upper()]
        else:
            raise SystemExit('ppc: %s' % (p,))


# ------------------------------------------------------------------------------------------------------------------
# The generated C++ statements, executed.
text = open(NATIVE).read()
lines = text.split('\n')
start = next(i for i, l in enumerate(lines) if l.startswith('  [[maybe_unused]] bool c6lt'))
endl = next(i for i, l in enumerate(lines) if l.startswith('L_end:'))
body = lines[start + 1:endl]
lo = int(re.search(r'::banjo::hot::Raw\(base, r3 \+ 0x([0-9A-F]+)u\);', text).group(1), 16)
store_card = re.search(r'Card\(base, r3 \+ 0x([0-9A-F]+)u, 0x([0-9A-F]+)u\)', text)
store_lo, store_n = int(store_card.group(1), 16), int(store_card.group(2), 16)
reqs = [(int(o_), int(m, 16)) for o_, m in re.findall(r'RvLw\(o \+ (\d+)\) > 0x([0-9A-F]+)u', text)]


def translate(stmt):
    s = stmt.strip()
    if not s:
        return None
    s = re.sub(r'\b(0x[0-9A-Fa-f]+|\d+)u\b', r'\1', s)
    s = s.replace('std::rotl', 'rotl').replace('int32_t(', 'sx32(')
    s = re.sub(r'RvR\(base, ([^)]*)\)', r'((\1) & M32)', s)
    s = s.replace('o + (', 'O + (').replace('o + ', 'O + ')
    s = re.sub(r'RvLw\(', 'mem.ld(', s)
    s = re.sub(r'RvLf\(', 'ldf(', s)
    s = re.sub(r'RvSw\(', 'mem.st(', s)
    s = re.sub(r'RvSf\(', 'stf(', s)
    s = s.replace('RvF(', 'bits2f(').replace('RvU(', 'f2bits(').replace('RvFma(', 'fma32(')
    s = s.replace('!c6', 'not c6').replace('= false;', '= False;')
    m = re.fullmatch(r'if \((.*)\) goto (L_\w+);', s)
    if m:
        return ('if', m.group(1), m.group(2))
    m = re.fullmatch(r'goto (L_\w+);', s)
    if m:
        return ('goto', m.group(1))
    out = []
    for part in [x.strip() for x in s.split(';') if x.strip()]:
        m = re.fullmatch(r'(r\d+) = (.*)', part)
        if m:
            out.append('%s = (%s) & M32' % (m.group(1), m.group(2)))
            continue
        m = re.fullmatch(r'(f\d+) = (.*)', part)
        if m:
            out.append('%s = f32(%s)' % (m.group(1), m.group(2)))
            continue
        m = re.fullmatch(r'(s\d+) = (.*)', part)
        if m:
            out.append('%s = (%s) & M32' % (m.group(1), m.group(2)))
            continue
        out.append(part)
    return ('code', compile('\n'.join(out), stmt, 'exec'))


code = []
clabels = {}
for l in body:
    stmt = l.split('//')[0]
    m = re.fullmatch(r'(L_\w+):\s*', stmt)
    if m:
        clabels[m.group(1)] = len(code)
        continue
    t = translate(stmt)
    if t:
        code.append(t)
clabels['L_end'] = len(code)


def run_native(mem, r3, r4, r5, r6, sp):
    env = {'mem': mem, 'M32': M32, 'f32': f32, 'bits2f': bits2f, 'f2bits': f2bits, 'fma32': fma32, 'rotl': rotl,
           'sx32': s32, 'O': (r3 + lo) & M32}
    env['ldf'] = lambda a: bits2f(mem.ld(a))
    env['stf'] = lambda a, v: mem.st(a, f2bits(v))
    for n_ in range(32):
        env['r%d' % n_] = 0
        env['f%d' % n_] = 0.0
    env.update(r3=r3, r4=r4, r5=r5, r6=r6)
    for o_, m in reqs:
        assert mem.ld(r3 + lo + o_) <= m
    for name in set(re.findall(r'\b(h[0-9a-f]+)\b', '\n'.join(body))):
        env[name] = mem.ld(r3 + int(name[1:], 16))
    for name in set(re.findall(r'\b(t[0-9a-f]+)\b', '\n'.join(body))):
        env[name] = mem.ld(r5 + int(name[1:], 16))
    for name in set(re.findall(r'\b(s\d+)\b', '\n'.join(body))):
        env[name] = 0
    env.update(c6lt=False, c6gt=False, c6eq=False)
    mem.st(sp + 36, r5)
    mem.st(sp + 44, r6)
    pc = 0
    steps = 0
    while pc < len(code):
        steps += 1
        assert steps < 10 ** 7
        t = code[pc]
        pc += 1
        if t[0] == 'code':
            exec(t[1], env)
        elif t[0] == 'goto':
            pc = clabels[t[1]]
        else:
            if eval(t[1], env):
                pc = clabels[t[2]]


# ------------------------------------------------------------------------------------------------------------------
img = open(IMAGE, 'rb').read()


def setup(seed, mode, n):
    rnd = random.Random(seed)
    words = {}
    r3, r4, r5, sp = 0x40000000, 0x30000000, 0x30001000, 0x3F000000
    for off in range(0, 0x4CA00 + 0x100, 4):
        words[r3 + off] = f2bits(f32(rnd.uniform(-1.0, 1.0)))
    words[r3 + 100] = mode
    for o_, m in reqs:
        words[r3 + lo + o_] = rnd.randint(0, m)
    # tap delays and crossfade targets: words loaded as integers somewhere get small random integers half the time
    for a in list(words):
        if rnd.random() < 0.02:
            words[a] = rnd.randint(0, 0x3FFF)
    for o_, m in reqs:
        words[r3 + lo + o_] = rnd.randint(0, m)
    words[r3 + 100] = mode
    ins = [0x31000000, 0x31010000]
    outs = [0x32000000 + 0x10000 * k for k in range(5)]
    words[r4] = ins[0]
    words[r4 + 4] = ins[1]
    for k in range(5):
        words[r5 + 4 * k] = outs[k]
        for j in range(n):
            words[outs[k] + 4 * j] = 0
    for b in ins:
        for j in range(n):
            words[b + 4 * j] = f2bits(f32(rnd.uniform(-1.0, 1.0)))
    for a in (0x82000F64, 0x82000EA8, 0x82001090, 0x820C7140, 0x8200084C, 0x82000850):
        o_ = a - 0x82000000
        words[a] = struct.unpack('>I', img[o_:o_ + 4])[0]
    for a in range(sp - 0x1000, sp + 0x100, 4):
        words[a] = 0
    return words, r3, r4, r5, sp


bad = 0
for seed in range(int(sys.argv[4]) if len(sys.argv) > 4 else 6):
    mode = seed % 4
    n = 6 + (seed * 7) % 40
    words, r3, r4, r5, sp = setup(seed, mode, n)
    a, b = Mem(words), Mem(words)
    run_ppc(a, r3, r4, r5, n, sp)
    run_native(b, r3, r4, r5, n, sp)
    frame = set(range(sp - 0x1000, sp, 4))
    wa = a.written - frame
    wb = b.written
    diff = [x for x in sorted(wa | wb) if a.w.get(x) != b.w.get(x)]
    extra = sorted(wb - wa)
    outside = [x for x in wa if x not in frame and not (r3 + store_lo <= x < r3 + store_lo + store_n)
               and not any(0x32000000 + 0x10000 * k <= x < 0x32000000 + 0x10000 * k + 4 * n for k in range(5))
               and x not in (sp + 36, sp + 44)]
    print('seed %d mode %d n %d: original wrote %d words (outside the frame), native %d; differences %d; native-only %d;'
          ' original stores outside the marked ranges %d' % (seed, mode, n, len(wa), len(wb), len(diff), len(extra),
                                                             len(outside)))
    for x in diff[:10]:
        print('   %08X: original %08X native %08X' % (x, a.w.get(x, 0), b.w.get(x, 0)))
    bad += len(diff) + len(extra) + len(outside)
print('FAIL' if bad else 'PASS')
```

</details>
