# PGR3 natives: XAudio's voice effects on the Audio Worker (2026-12-02)

The user asked for at least 10 hand-written native audio functions to cut the console's CPU time. This batch covers
XAudio's per-voice effects and the PCM source fetch that the Audio Worker thread runs (the render-driver callback; 39 to
62 % of a core in the races, on core 3 next to the renderer's command stage). Code: `app/src/cpu/hot/pgr3_hand_audio_fx.h`.
Draft hand.txt lines: `app/src/cpu/hot/hand_audio_fx.draft.txt`. The mixer natives (82410420, 82412BF8, 82412378, 82414798)
are a separate batch (`pgr3_hand_audio.h`).

Seven natives: 8239D0E0, 823974B0, 8242A3A8, 8242A488, 8239BCF8, 8239A5D0, 8239AA98. Two declined: 8242DF98, 82419730.

## Evidence

| Function | What it is | con2 race (London) | con2 all reports (582 samples) | con4 all reports (3277 samples) |
|---|---|---|---|---|
| 8239D0E0 | biquad low-pass | 7.6 % of a core | 27 (4.6 %) | 258 (7.9 %) |
| 823974B0 | 4-band crossover compressor | 4.0 % | 13 (2.2 %) | 278 (8.5 %) |
| 8242A3A8 | 16-bit mono PCM source | 4.3 % | 17 (2.9 %) | 147 (4.5 %) |
| 8239A5D0 | first-order filter | 3.6 % | 16 (2.7 %) | 95 (2.9 %) |
| 8242A488 | 16-bit stereo PCM source | 2.2 % | 14 (2.4 %) | 18 (0.5 %) |
| 8239AA98 | level meter | 1.4 % | 7 (1.2 %) | 91 (2.8 %) |
| 8239BCF8 | rear-channel matrix + level follower | 1.1 % | 57 (9.8 %) | 115 (3.5 %) |
| 8242DF98 | dispatcher of three virtual calls | (0.5 % con4) | 3 (0.5 %) | 16 (0.5 %) |
| 82419730 | voice driver | (0.3 % con4) | 1 (0.2 %) | 14 (0.4 %) |

Race column: `python -I tools/pgr3_profile_functions.py out/console_runs/con2/rex_profile.log --elf app/out/switch/renut
--below-fps 20` (Audio Worker 61.5 % of a core, 170 samples running; Tokyo's con4 race: 38.9 %, 121). The sample columns:
`python -I tools/switch_hot_pcs.py <log> app/out/switch/renut "<symbol>" "Audio Worker" 1` (every report from the first:
menus and loading included, which is why 8239BCF8 is larger there). The sample counts are small in the race-only view
(the profiler's 10-s reports); the con4 counts over the whole run are the better guide to where the time goes inside a
function.

All seven are reached through virtual calls (XAudio's effect Process methods, the source's fetch function pointer): no
direct callers, so each native sits in front of its own hook only.

## The natives

Common to all: the image's debug bytes (0x829490B0 = every effect off, one byte per effect) and the effect's enable byte
are tested first, as the originals do (a switched-off call returns 0 at once). GetProcessingData (sub_82414638) is read
directly: the frame buffer's words +12 (byte 1 = the channel count), +16 and +20 (the samples, 256 big-endian floats a
channel, 1024 bytes apart). The originals' frames (register saves, GetProcessingData's copy, the stack quadwords their
lvlx tricks use) are stack below r1 and are not written; r1 and the non-volatile registers are left as they came; r3 = 0
as the originals return. One store-card mark per written range. None calls a guest function (no `calls=`). Each declines
(returns false before writing anything; the copy runs) where an assumption fails, and while the guard runs
(`pgr3::Runs<S>()`).

### 8239D0E0, biquad low-pass

- What: per channel (at most 6), `y = b0 x + b1 x[n-1] + b0 x[n-2] - a1 y[n-1] - a2 y[n-2]`, the sample becomes `g y`
  (g +28, a1 +36, a2 +40, b0 +44, b1 +48; the last four inputs at +52 + 16c, y[n-1] and y[n-2] as four-lane quadwords at
  +148 + 16c and +244 + 16c). Byte +13 set means the coefficients are recomputed first (pow, sin, cos, a real call).
  Decoded with a symbolic run of the coefficient set-up (`vrlimi128` / `lvlx` through the stack): the dot product's
  vector is {0, b0, b1, b0}.
- Hot cost (con4, 258 samples): the 16 `vmsum4fp128` a block (fmul + 2 faddp each in the copy, windows +0x980 to +0xac0),
  the recursion's fmla chain (+0xb80 to +0xbd4), and the buffer pointer reloaded from the stack and byte-swapped at each
  of the four vector stores, each with its store-card check (+0xb40, +0xbdc, +0xc24).
- Native: a block of four samples at a time: the three taps as three fused vector multiply-adds; the recursion in
  state-space form `Y = L F + A y[n-1] + B y[n-2]` (L the lower-triangular matrix of the all-pole part's impulse
  response h, A = h[1..4], B = a2 h[0..3]), so the chain is two multiply-adds per four samples instead of eight; no
  horizontal sums, no stack traffic. The generated loop is 20 instructions a block (checked by compiling the header to
  assembly in a scratch translation unit).
- Exactness: samples and filter state inexact (fused, block form; the y state assumed equal in its four lanes, which the
  original always stores); the state written in the original's layout. The home-slot store `stw r31,212(r1)` (old r1 +
  20, the caller's frame) is made.
- Declines: byte +13 set, no buffer, more than 6 channels, samples not 16-byte aligned (lvx would round down), ranges
  not one stretch of memory or overlapping the effect.

### 823974B0, 4-band crossover compressor

- What: six biquads per channel on the input times +1312: band C (low) b0 +364 b1 +376 a1 +340 a2 +352; band A stage 1
  +424/+436/+400/+412 then stage 2 +368/+380/+344/+356; band B stage 1 +428/+440/+404/+416 then stage 2
  +372/+384/+348/+360; band D +432/+444/+408/+420. Nine windows of four values per channel at +16 (K + ch), K = 28 (input),
  34 / 52 (A's output, twice), 40 / 64 (B's), 46 (C), 58 (A2), 70 (B2), 76 (D). Output `gC C + gA A2 + gB B2 + gD D`
  (6 channels: channel 3 gets C only, the others the rest). Band gains: start +76.. x +312.. (or 0 when the band's debug
  byte at 0x829489A0 / A8 / B0 / B8 is 0) plus a step after each channel. The squared outputs of each band summed over all
  channels into the ring slot +104 + 16 idx (idx +1316, modulo 12); then a compressor: the rms over the 12 slots, a
  target `+28 + +12 (1 - +28) / rms` above the threshold +12 (else 1), the gain +296 moving toward it with the attack
  +44 or release +60 coefficient (scaled by the buffer's +16 word / 256), clamped to [0, 1]; old gains to +312.
- Hot cost (con4, 278 samples, the thread's largest effect): the nine dot products a sample (fmul + 2 faddp) and the
  coefficient vectors reloaded from the host stack in the sample loop (+0x1140 to +0x12c0).
- Native: the four stage-1 biquads in the four lanes of one vector (they share the input), the two stage-2 ones in two
  lanes, the recursion terms last in each chain; 11 multiply-adds a sample instead of 36 multiplies and 27 pairwise adds;
  each output by pairwise sums; coefficients in registers (the generated loop has no spills).
- Exactness: samples, windows, band sums and gains are audio state, inexact (fused, reordered; the gain step's
  reciprocal and square root computed rather than estimated); idx exact; the windows hold the last four values as the
  original's.
- Declines: no buffer, no channels or more than 6, idx >= 12, samples not 16-byte aligned, ranges not one stretch of
  memory or overlapping the effect.

### 8242A3A8 / 8242A488, 16-bit PCM source (mono / stereo)

- What: the dispatcher picks the aligned kernel 8241E190 (mono) / 8241E450 (stereo) when the output count is a multiple
  of 8, the output 16-byte aligned, the input sufficient (`float(frames - position - 1) > fmadds(step, float(n),
  fraction)`, or unordered) and the fraction not negative; else the general kernel 82422E28 / 82423168. The kernel: a
  32.32 fixed-point position, frames i and i + 1 for each sample, linear interpolation `a g + (b - a)(fraction g)` with a
  gain ramp toward +40 (two 4-lane vectors stepped by 8 delta a block), then the frame position +8, the output position
  +28 and the fraction +48 written back. Stereo: left and right deinterleaved, the right channel 1024 bytes after the left.
- Hot cost (con4 8242A3A8, 147 samples; 63 at +0xc40 alone): the 16 `lvlx` emulations a block (aligned load, table load,
  tbl, ext #14) that gather one halfword each, then each vector store's card check.
- Native: the dispatcher's test as the original's (the same fmadds); the positions in 64-bit integers (exactly the
  original's arithmetic: the block-relative pointer advance sums to `in + stride (P >> 32)`); each halfword by one NEON
  lane load, and at a step of exactly 1.0 (positions consecutive) one vector load (vld2 for stereo); the gains and
  fraction vectors as the original's. The general kernel is left to the copy (the native declines).
- Exactness: every state word exact (+36, +8, +28, +48; r3 = the bits of the fraction's double as 82480E90 leaves them,
  f1 = the fraction); samples differ only by vmaddfp's fusion.
- Declines: the general kernel's cases, n <= 0 or n > 4096, no channels (the original traps), odd input address, a step
  outside [0, 64) or a fraction outside [0, 2^20) (NaN and subnormals included: the dispatcher's test then cannot depend
  on the flush mode), ranges not one stretch of memory, the output over the state.

### 8239BCF8, rear-channel matrix and level follower

- What: four channels whatever the buffer's count. Channels 0 and 1 times +12; with the byte 0x8252680C: ch2 = ch0 -
  ch1, ch3 = ch1 - ch0, the squares summed (fmadds, sample by sample) into ring slots +32 + 4 idx and +288 + 4 idx (idx
  +28 modulo 64), two rms values to +544 / +548, and when the second is not 0 a gain ramp over ch2 and ch3 toward a target
  stored at +552; else with 0x8252680D: ch2 = ch0 x +16, ch3 = ch1 x +16.
- Hot cost (con2 from report 1: 57 of 582 samples, 9.8 % of the thread; con4 115): the slot accumulations, a chain
  through guest memory (reload, byte swap, fmadd, swap, store, card check every sample: +0x7c0, +0xa40, ...), +12 reloaded
  every sample, the ramp's integers through the stack (std, lfd, fcfid).
- Native: element-wise work as vectors (single-precision multiplies and subtractions: identical results), the two slot
  chains in registers side by side, the ramp's index vector in registers.
- Exactness: every byte exactly as the original (same operations in the same order, fmadds through REX_FMADDS, flush
  mode off as the generated statements set it).
- Declines: no buffer, idx >= 64 with the matrix on, ranges not one stretch of memory or overlapping the effect.

### 8239A5D0, first-order filter

- What: per channel (at most 6) `y[n] = (x[n] + x[n-1]) (b g) + a y[n-1]`, the first sample from the stored `g x[-1]`
  (+36 + 4c), output `o y`; y at +60 + 4c (g +16, o +24, b +28, a +32).
- Hot cost (con4, 95 samples): the fmul / fmadd chain and the five byte-swapped stores with card checks a loop
  (+0x280 to +0x340).
- Native: blocks of four in state-space form (one multiply-add a block on the chain).
- Exactness: samples and y inexact; +36 + 4c = g x[255] exact.
- Declines: no buffer, more than 6 channels, ranges not one stretch of memory or overlapping the effect.

### 8239AA98, level meter

- What: slot +20 + 4 idx (idx +16 modulo 12) gets, for each channel c, the square of ONE sample (the float at samples + 4
  x channels + 1024 c: the game indexes by the channel count where a loop counter was meant) added 256 times; +68 = sqrt
  of the 12 slots' sum over 3072 x channels.
- Hot cost (con4, 91 samples; 26 of the 28 in the hottest window on the accumulator's reload through guest memory, +0x2a8):
  the slot, idx, the sample pointer and the channel count reloaded from memory and the stack at each of 256 x channels
  fmadds.
- Native: the same fmadds chain in a register (a sample of +-0 adds nothing and is skipped: same bits).
- Exactness: every byte exactly as the original.
- Declines: no buffer, no channels, idx >= 12, the samples it reads not one stretch of memory or over the effect's +16
  to +72.

## Declined

- **8242DF98** (48 instructions, 0.5 % of the thread in both runs): a dispatcher. It calls a function pointer at +44 (with
  +48), decrements a 16-bit counter at +64 when bit 2 of +61 is set, then one of two virtual methods (vtable +80 or +60).
  Its samples sit at the calls; a native would only remove the copy's context hand-over around three indirect calls.
  Gate condition 5 fails.
- **82419730** (812 instructions, 0.2 to 0.4 % of the thread): a voice driver with about ten calls (memcpy 82478FF0,
  8241F0C8, 82417F88, 82418BD8, four virtual calls). Below the gate's 2 % and its time is control flow around calls.

## Expected effect and how to check it

Rough estimates from the instruction counts and the chains removed (to be measured): 8239D0E0 down to a quarter or less
of its time, 823974B0 to a fifth to a quarter, the PCM sources to about a third (the gathers were most of their samples),
8239A5D0 to about a third, 8239AA98 and 8239BCF8 to a tenth to a fifth. On the London race that is roughly 12 to 16 % of
a core off the Audio Worker (61.5 %), most of which frees core 3 for the renderer's command stage.

Checks before shipping: the integration (hand.txt lines, the functions in localized.txt where they are not already copies,
`tools/post_codegen.py`), a PC run to the race with each key on (`pgr3_hand_natives`, `pgr3_hand_off` to switch one off
alone) listening for the effects (the low-pass, the crossover's band balance, engine pitch through the PCM source), then a
console race with stack samples, comparing each function's share before and after.

## Assumptions and risks

- 8239D0E0 stores its y state in all four lanes and computes from lane 3; if a voice's state were ever not equal across
  lanes (only an uninitialised effect could), the first block differs slightly.
- 823974B0's stage-2 inputs keep their own history (the +34 / +40 windows) for the first two samples of a call, as the
  original; after four samples both copies of A's and B's outputs are equal as in the original.
- The PCM natives keep the kernels' exact positions; the general kernels (unaligned output, a count not a multiple of 8,
  the end of a buffer) still run as copies.
- The original 8239AA98 reads one sample per channel (a game bug); the native keeps it.
