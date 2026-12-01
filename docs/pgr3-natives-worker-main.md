# PGR3 hand natives: the game's worker threads and the Main XThread (2026-12-02)

The user: natives "on the main xthread as well and the game worker as well". Batch: thirteen functions from the
console race profile, by thread. Three EXACT natives written (pgr3_hand_main.h, pgr3_hand_worker.h; hand.txt lines in
app/src/cpu/hot/hand_worker_main.draft.txt); the other ten examined and declined, each with its reason below. A second
step (the same day) wrote the fourth, sub_8227D090 (the skin palette), from the plan this batch left for it.

Method: docs/hand-and-machine-optimising-guide.md section 3 (the gate; condition 5, a cost a rewrite removes, decides).
Profile: out/console_runs/con4_stereo/rex/rex_profile.log with the ELF app/out/switch/renut (the same build), shares
from `tools/pgr3_profile_functions.py ... --below-fps 20` (one report), sample counts and hot instructions from
`tools/switch_hot_pcs.py ... 1` (all reports). con2's log is a different build (its PCs do not map onto this ELF): not
used.

## Summary

| Function | Thread | Console share | Verdict |
|---|---|---|---|
| sub_821B12D0 | XT@82252AB0 (two threads) | 6-8 % of a core each, 86 % of their samples | not a wait loop: the LZX decoder; declined (size) |
| sub_8226E568 | XT@822819E8 | 6.0 % | declined: memory-bound key search and key loads in its members |
| **sub_8227D090** | XT@822819E8 | 2.1 % | **native** (second step) |
| **sub_8227BE80** | XT@822819E8 | 1.7 % (45 of 758) | **native** |
| sub_82282810 | XT@822819E8 | 1.3 % | declined: flat over an 18-member tree |
| **sub_8227D688** | XT@822819E8 | 1.3 % (37 of 758) | **native** |
| sub_823BBE18 | XT@8228E150 | 1.1 % | declined: virtual-call product node |
| sub_823BB6E0 | XT@8228E150 | 1.1 % | declined: virtual-call curve node, pointer chasing |
| sub_82246730 | Main XThread | 2.1 % | declined: recursive scene interpreter, cache misses |
| **sub_82233B40** | Main XThread | 1.7 % (213 of 3840) | **native** |
| sub_82248128 | Main XThread | 1.3 % | declined: flat, node-type loads |
| sub_82349870 | Main XThread | 0.8 % | declined: hash lookups (cache misses) |
| sub_821CD0B0 | Main XThread | 0.8 % | declined: 36 instructions, nothing to remove |

Expected saving (the removable part of each function's samples; to be measured): sub_82233B40 about 1 % of a core
on the Main XThread; sub_8227BE80 about 0.7-0.8 % and sub_8227D688 about 0.5-0.7 % of a core on XT@822819E8;
sub_8227D090 its stack, pack and store part (not measured on its own: the 2.1 % is the report's share of its own code).

## The natives

### sub_82233B40 - the frustum cull (Main XThread)

What it is: builds the camera's six planes on its stack (member sub_82157558: Gribb-Hartmann from the matrix at
0x82545610, each plane normalised with vrsqrtefp), keeps them in v127..v122 and their -|p| in v120..v115, then walks
two lists of 48-byte entries (centre +0, half extents +16, a pointer +32). An entry is dropped when, for some plane,
vmsum3fp(-|p|, extents) > vmsum4fp(p, centre). Visible entries of the first list go to sub_822499D0, of the second
(only with the byte at 0x82784854 set and the word at 0x82784700 not 1) to sub_82233180; the second list also drops an
entry when vmsum4fp(centre, v114) > the extents' w, v114 = the matrix's last column times 1024 / (float(view+8) *
scale0 * scale1), stored at r1+96..r1+115 and read back with lvlx.

Samples: 213 of 3840 Main XThread samples (1.7 % of a core in the report below 20 fps; the thread's hottest game
function). About 190 are in the two loops: windows +0xbc0..+0xcc0 and +0x1180..+0x1240, `fmul / and / faddp / faddp`
(simde_mm_dp_ps: 12 dot products an entry, 13 in the second list), the `mov v.s[]` / zip2 of the vrlimi128 blends, the
vcmpeqfp128. record; +0xe20 and +0x124c (22 and 32 samples) are the loop-end instructions right after those chains.

The native: per entry, four planes a vector: d = (pd*cw + pc*cz) + (pb*cy + pa*cx) with pa..pd the planes' components
by lane, r = (+0 + nc*ez) + (nb*ey + na*ex); planes 4 and 5 fill a second vector (4, 5, 4, 4, as the original's blend
leaves it; the second list's 7th test in its lane 3). That is the dot-product form's own sum order (simde's
vaddvq_f32 on the A57, DPPS on the PC: (lane0 + lane1) + (lane2 + lane3) of the host lanes = (w + z) + (y + x)), the
same products with the same first operand, the masked lane's +0 kept as the first operand of its add: bit-identical
d and r, so the same compare masks. A symbolic trace of the listing (both loops, the mask's four lanes) gave exactly
these expressions. About a third of the A57 instructions an entry; nothing else changes.

Exactness: every guest byte: the 14 vector saves of __savevmx_114 (carded, as the member's), the back chain
(REX_CHAIN_STORE), r25 at r1+532, sub_82157558 as its copy (calls=), the doubleword at r1+112 and the floats at
r1+96/100/104/112, r1+116 for each visible entry of the second list. The flush mode is switched where the original
switches it (on for every entry, off after the first list); the scalar part uses the generated code's macros
(REX_LOAD_D_F32, REX_FMULS, REX_FDIVS, REX_RO_U32). Registers as the original: r1, r3, r12, f0, f5-f13, v114-v127
(reloaded from the save area, as __restvmx_114). Not reproduced (left out of exact=, the guard skips them): r5-r10 and
v0-v13, the last entry's scratch (r4 and r11 are dead at the exit by LiveOut); the one caller (the scene draw at
0x8224D8xx) writes them before reading them. The working v114-v127 are put in the context before the first call of
each list, so the callees' non-volatile saves store what they store under the original; the callees are trusted to
keep them (the ABI's non-volatile VMX registers; the copy reloads them after each call).

Declines: none. The guard can compare a call fully only when no entry is visible (a real call stops its logged
forms); otherwise it compares the stores up to the first call.

### sub_8227BE80 - the skeleton's hierarchy pass (XT@822819E8)

What it is (a leaf): for each bone from r4 (0: bone 0's record is copied word by word first) to r5 inclusive, the
global record = the local record composed with the parent's global record (28 bytes: quaternion, translation):
q = L.q (x) P.q and t = rot(P.q, lt) + P.t, as twelve vmsum4fp128 of sign-flipped lanes and permutations. With the
pose's byte +884 set, lt = L.t * rsqrte(|L.t|^2) * |S| (S at skeleton+80+28i, |S| = |S|^2 * rsqrte(|S|^2), 0 when
|S|^2 is 0). Stores: q with stvlx/stvrx, t with three stvewx, the pointers and counter in the red zone every bone.

Samples: 45 of 758 XT@822819E8 samples (1.7 % of a core); flat: the dot products (fmul + two faddp each, plus the
vrlimi128 / vmrghw merges), the stvewx stores with a card-run check each, the red zone's stores and reloads.

The native: each group of four vmsum4fp128 is one transposed product, lane j = ((a3*b3 + a2*b2) + (a1*b1 + a0*b0)),
a_k = lane k of the left quaternion with its sign flipped in the lanes the original flips (tables kFlipQ / kFlipR /
kFlipT), b_k the right one reversed / halves swapped / pairs swapped / as is. The expressions (both paths, the four
q lanes and the three t lanes) were taken from the listing by a symbolic trace of the real disassembly and compared
with the native's formulas symbolically: identical trees (left operand first in every product, the same sum order,
the sign flips on the same operands, the +0 lane of (lt, 0)). The rsqrte estimates are the generated code's
REX_VRSQRTEFP on a splat (the original's lanes are all equal). q and t leave as two overlapping 16-byte stores with
one card range; the red zone is written once with the last bone's values.

Exactness: all bytes (bone 0's words through rex::ppc::QuietSingleBits as the generated stfs; the eight zero bytes at
r1-8 under REX_DEAD_SAVE: the generated code's r31 is a local); r3-r10 and f8-f13 as the original leaves them, by path
(scaled or not, loop run or not). Not reproduced: v0-v13 (the last bone's vector scratch); both call sites (in
sub_8227C300) write every vector register they then read; v28-v31 are locals of the generated code.

Declines (before any store): global records not 4-aligned (stvewx rounds its address), a first bone < 0, more than
65536 bones or the last at INT32_MAX (the counter would wrap), a record range that wraps 4 GB or crosses the
physical view, any record range (local, parents grec +/- 3584, skeleton bytes, scale vectors, the global records) on
the stack slots r1-80..r1+40, the global records over the pose's +0..+20 or +884. The per-bone order of loads before
stores is the original's, so records that alias each other (a parent written earlier in the same call) behave as in
the original.

### sub_8227D688 - a pose set into an animation context (XT@822819E8)

What it is: stores the pose at +0 and a flag at +884, grows the arrays at +4, +16, +736 when their capacity word is
below the pose's count n (sub_8227C8D8, sub_8227C990), stores n, zeroes +732, then copies the n records (28 bytes
each: lvlx/lvrx + stvlx/stvrx of 16 bytes, three words through vspltw + stvewx), the destination and the counter
through r1+80 / r1+84 and the context through r1+180 every record; then sub_8227AE78, +748 = -1, +880 = the word at
0x8278CF98.

Samples: 37 of 758 (1.3 % of a core), flat over the copy (the record loop and the inlined sub_8227AE78).

The native: the record loop as one copy of 28n bytes (the records are contiguous on both sides) with one card range;
the loop's final stack words and registers (r3-r10, v0/v12/v13 splats of the last record's three words) are written
once, then sub_8227AE78 runs as its copy with them, so every register ends as the original's (exact= lists all).

Exactness of the copy: the original copies forward, record by record, each 16- and 12-byte chunk read before it is
written; for a destination not past the source's first record (dst <= src + 64) that is a memmove's result, and the
last record's three words are read before the copy (they are the loop's last load). Declines (before any store): any
capacity below n (the growth calls; the copy runs those calls), n >= 2^27, a destination not 4-aligned, ranges that
wrap or cross the physical view, a destination past src + 64 that overlaps the source, a destination over r1+80..88,
r1+180 or the context's +0..+8, a source over r1+80..88, the count word under the stores made before it is read, the
frame over the context.

### sub_8227D090 - the skin palette (XT@822819E8; written in the second step)

What it is: r3 = the pose (+0 the skeleton: bone count n at +0, inverse-bind records from +1744; +16 the global
records; 28 bytes a bone: a quaternion, then a translation), r4 = the palette. It stores the back chain and r3 / r4 at
r1+372 / r1+380, calls sub_8227C300 (r4 = n - 1: the hierarchy pass, through sub_8227BE80), stores 0 at r1+80, then per
bone: G and B loaded (two lvlx/lvrx/vor quaternions, two lvlx/lvrx/vsldoi 12-byte translations), twelve vmsum4fp128 of
sign-flipped lane blends compose them, the quaternion-to-matrix terms (vaddfp, vmulfp, vsubfp), the 3x4 rows transposed
through 19 stvx to r1+96..r1+304 (two read back with lvx128 for the second and third pack), three vpkd3d128 (float16 x
4) and six stvewx: 24 bytes at (r4 & ~3) + 24 i. Every bone also stores G at r1+240 and stores and reloads the palette
pointer (r1+380), the counter (r1+80) and r31 (r1+372).

What the native removes (pgr3_hand_worker.h, namespace n_8227D090): the 19 stack stvx and the four stack round trips
of every bone but the last (each bone writes the same slots before it reads any of them, and nothing else reads them:
only the last bone's values survive; the last bone makes all its stores in the original's order, so the slots end
with the original's bytes), the two lvx128 reloads (the registers they reload), the float16 pack as scalar code with a
float compare and branches per lane (as integer NEON on four lanes), the six card-checked stvewx (one 24-byte store a
bone, one card range for the call, marked after the stores), the flush-mode check of every bone (set once before the
first; nothing in the loop turns it off) and the two 16-byte lvlx/lvrx/vor triples (one load each: the merged loads of
tools/localize_native.py). The arithmetic is the copy's statements as they are (simde_mm_dp_ps, the blends, the same
operands in the same order), and so are the 12-byte loads. On the A57 the per-bone body is 284 instructions
(aarch64-none-elf-g++ with the Switch shard's flags), straight-line apart from the copy's two aligned-lvrx tests.

Exactness:
- The pack: the copy's statements are integer apart from `temp.f32 != temp.f32 || temp.f32 > 65504.0f` on |x|; for a
  non-negative float, bit order is value order and every NaN's bits are above 0x7F800000, so the test is
  `|x| bits > 0x477FE000` (a denormal is below it with or without the flush mode). Checked for all 2^32 inputs, in IEEE
  and FTZ|DAZ mode: the scalar form (the PC's) and the NEON form (through simde's NEON emulation, whose vshlq_u32 is
  ARM's: the count from the low signed byte, 0 past 31) equal the copy's statements on every input, and the word and
  byte layout of the two stvewx (h3 << 16 | h2, then h1 << 16 | h0, big-endian) on random vectors. A deliberately
  wrong threshold (0x477FE001) shows as exactly 2 inputs, so the test sees one-input differences.
- The stack: the slots the last bone writes are the slots every bone writes (a straight loop body); a decline keeps the
  records and the palette off the stack area (r1-1024 .. r1+32), so no load of a later bone can see a slot the native
  skipped, and no palette store can change a slot the original reloads.
- Memory order: each bone loads its records before it stores its palette bytes, as the original, so a palette over
  later bones' records (allowed) gives the original's bytes. The pose's +0 / +16 are read once, before the call: the
  declines keep the global records and the palette off them, and sub_8227C300 writes only the global records 0..n-1,
  the pose's +748 and its stack below this frame.
- Registers: r1 (64-bit adds to the r1 sub_8227C300 returns, as the original), r3 (the last palette pointer), r4, r6,
  r7 (r1-relative), r5 = n - 1, r8 = r9 = 4, r10 = n (0 without bones), v0-v13 the last bone's (v0, v12, v13 the vspltw
  of the packs, v1 / v5 / v9 the loop's constants); f8-f13 and the rest as sub_8227C300's copy leaves them; the flush
  mode on after a loop. hand.txt: exact=r1,r3-r10,v0-v13 calls=8227C300. The guard does not compare v0-v13 of this hook
  (kSkip: sub_8227BE80's native inside sub_8227C300 leaves them as it found them).
- A local check (outside the game, PC flags of banjo_hot_guest.cpp): the native, its running and its logged form,
  against the original statements (o_sub_8227D090, sub_8227C300 and sub_8227BE80 included) on synthetic poses, 12000
  cases (n = 0..100 and 2^31, the hierarchy pass run or up to date, palette misaligned, over a page boundary, over
  later bones' global or inverse-bind records, r1 with its upper half set, values around the float16 clamp and
  denormals): every byte of an 8 MB guest memory, the whole guest context and the flush mode compared, the logged form's
  log rolled back to the starting memory (every store noted), no decline. In the 3972 cases that cannot make a NaN
  (3310 with bones) everything is bit-identical. Where NaNs arise (NaN / infinity inputs, or palette halves read back as
  floats by later bones) only NaN signs differ (0x7FFF / 0xFFFF halves, NaN words and lanes), and the generated copy
  alone differs from the original statements in exactly as many cases: the compiler's operand order of a commutative
  add or multiply picks which NaN propagates, in the copy as in the native.

Declines (before any store): r1 not 16-aligned or near either end of the address space, the pose's +0..+751 or the
count word on the stack area, n >= 2^24, a record or palette range that wraps 4 GB or crosses the physical view, a
record or palette range on the stack area, the global records or the palette over the pose's +0..+19.

## Declined, and why

- **sub_821B12D0** (both XT@82252AB0 threads, 252 of 294 and similar samples): checked first as a possible wait loop:
  it is not. It is the XDK's LZX block decoder (1442 instructions; members read bits and build the decode tables): the
  samples are its Huffman decode (39 of 66 in the hottest window on one decode-table load, 24 on the 16-bit input
  refill), and the match copy (+0xac00..+0xacc0, a byte loop with a card-page test per byte). Real work, so no
  pause/yield native applies. A rewrite could copy non-overlapping matches as a block, but an exact native is a whole
  LZX decoder whose state (bit buffer, window, repeat offsets, trees) lives in guest memory: not attempted in this
  batch. If these threads matter (they stream data, they do not hold the frame), the cheaper route is the copy's
  match loop: one card mark per match instead of a per-byte page test.
- **sub_8226E568** (6.0 %): its own code is a 382-entry hash probe and three calls; the samples are in its members
  (sub_8225FA20 / sub_8225F8A8, the rotation and translation track samplers): 47 on one `ldrh` of the binary search
  over 16-bit key times and 26 on the key-data load right after it: cache misses on animation data. The arithmetic
  part (lvehx/lvsl/vperm emulation for two halfwords, vupkd3d128 decode, vrefp, the rsqrte reconstruction) is maybe
  a third; a native of the samplers could cut that third but not the misses, and must keep the search's probe
  sequence exactly. Left for a later batch.
- **sub_8227D090** (2.1 %): declined in the first step (too long to transcribe safely without a build to check it),
  written in the second from this plan: "start from the copy's loop body, keep its arithmetic as it is, the stack
  stores only on the last bone with the reloads forwarded, the pack as integer NEON, the six word stores as one
  24-byte store" (section above; the samples: the float16 pack's fcmpe s30,s18 with 12, the stack stores, the
  card-checked stvewx, the counter and pointer through r1+80 / r1+380; the plan counted 16 stack stvx, the listing has
  19).
- **sub_82282810** (1.3 %): 38 samples spread over a 0x7b7c-byte copy with 18 members (no window above 4 samples):
  nothing a rewrite of the root removes.
- **sub_823BBE18** (XT@8228E150, 26 samples): a product node of an expression tree: for each child a virtual call
  (site cache, RexSiteMiss) and an fmuls. The cost is the children's calls; a native makes the same calls.
- **sub_823BB6E0** (XT@8228E150, 42 samples): a curve node (piecewise-linear key search over pointers to keys, virtual
  calls for inputs); 13 of 42 on dependent pointer loads (`lwz r11,0(r9); lfs f12,0(r11)`): cache misses.
- **sub_82246730** (Main, 61 samples): a recursive scene-graph command interpreter (a jump table on the node type,
  recursion, eleven real calls); the samples are on the node-type and table loads (`ldrh` after a multiply): misses.
- **sub_82248128** (Main, 51 samples, 1017 instructions): the same pattern (10 samples on one node-type `ldrh`).
- **sub_82349870** (Main, 27 samples, 1211 instructions): hash-table lookups, the samples on the bucket and key loads.
- **sub_821CD0B0** (Main, 20 samples): a texture-slot setter (36 instructions: a table store, a dirty bit, a tail call
  of sub_823D3890 that an app hook may replace); the samples are its entry, two stores and the register write-back,
  spread flat: a native would do the same work.

## Checks done here, and what is left

- Both headers compile (aarch64-none-elf-g++ 16.1, the Switch shard's flags plus -DPGR3_HAND_DRAFTS -Wall -Wextra,
  -fsyntax-only, both forms instantiated with Fast and Logged and a stand-in Calls struct; the PC #else paths
  compiled the same way with the NEON branches switched off): no errors, no warnings from these files. No clang run
  was possible here (none installed).
- The NEON and the scalar forms implement the same expression trees; the trees were checked symbolically against
  the listings (sub_8227BE80's q and t for both paths; sub_82233B40's mask lanes for both loops).
- Not run: the guard. Next: the hand.txt lines, the three functions moved from localized_bulk.txt to localized.txt,
  post_codegen, then the dense guard on the PC or Ryujinx (banjo_hot_guard_calls 4000 / period 64): 0 repeating
  differences expected; then a console race with stack samples for the before/after shares.
- The ids: kN82233B40, kN8227BE80, kN8227D688 (pgr3_hand_ids.h); pgr3_hand_off can turn each off by its address.
- sub_8227D090 (second step): hand.txt line (exact=r1,r3-r10,v0-v13 calls=8227C300; also in the draft file),
  localized.txt line, `python -I tools/post_codegen.py` run (n_8227D090.h now asks the native first, sub_8227C300 in
  the context form through Calls_8227D090; the function left the bulk shards for banjo_hot_all.h; kSkip v0-v13 as
  before). The same run also rewrote n_824FA1F8.h and n_8228AED8.h: a scratch regeneration with and without the new
  hand.txt / localized.txt lines differs only in n_8227D090.h and the lists, so those two came from list edits made
  since the previous run (localized_bulk.txt at 00:38). PC syntax check of banjo_hot_guest.cpp and shards 2 and 9
  (the PC build's flags): no errors, no warnings from the native; aarch64-none-elf-g++ with the Switch shard's flags
  and -Wall -Wextra on the real n_8227D090.h (Fast and Logged instantiated): no errors, no warnings located in
  pgr3_hand_worker.h. The exhaustive pack test and the local native-against-original check (section above). Not run:
  the guard in the game (tools/run_pc_verify.ps1 needs a PC rebuild and a visible game run to a race), a console race.
  Id kN8227D090 (pgr3_hand_ids.h, already there).

## Batch 2 (2026-12-02 morning; profile con44, Tokyo driving, the current build)

Picked from `tools/pgr3_profile_functions.py --below-fps 31` and `tools/switch_hot_pcs.py` on
out/console_runs/con44_tokyo_drive_gpu/rex/rex_profile.log (ELF out/elf/renut_plain_0603_layerab is that build).

| Function | Thread | Console share | Verdict |
|---|---|---|---|
| **sub_82251088** | Main XThread | 4.0 % of the thread (148 samples), 2.2 % of a core | **native** (exact, pgr3_hand_main2.h) |
| sub_8225FA20 / sub_8225F8A8 | XT@822819E8 | inside sub_8226E568's copy: 322 of 636 samples | prefetch natives tried, taken out (slower: below) |
| **sub_824788D0** (memcpy) | all | inlined in 50 copies; n_8219FA18's alone 0.4 % of the Main XThread | **the base's n_82C111C0** attached |
| **sub_82478FF0** (memset) | all | inlined in 34 copies (3152 samples in the PC profile) | **the base's n_82C116F0** attached |
| sub_8233F580, sub_8233F800 | Main XThread | 1.7 %, 1.0 % | declined: linked-list walks, the samples on the nodes' +5 byte (misses) |
| n_824F7F48, n_821CE950, n_82246A88, n_8222E470, n_821D4958, n_82233480, sub_82249D70 | Main XThread | 0.5-0.8 % each | declined: flat over large copies or on dependent record loads (misses) |
| sub_8239E4D0 | Audio Worker | 30 of 1648 samples | not this batch: flat (a butterfly with card checks) |

**sub_82251088** (the per-entry pass over the track's object table): 74 of its 148 samples were the entries it skips
(the bitmap pointer and byte reloaded per entry, the count reloaded at the loop's end). The native is the generated
statements transcribed (the same loads, stores with their cards, calls with the same arguments, context registers),
with a run of clear bits passed a bitmap byte at a time; when such a run ends the loop it leaves r3-r10 as the copy's
last skipped entry does. hand.txt: exact=r1,r3-r10 calls= its ten callees. Console (con45, the same route): 148 -> 91
samples (2.5 % of the thread), the game unchanged to the end of the route.

**The samplers, tried and taken out** (prefetch natives: they write nothing and decline, the copy runs as before). The copy's binary search
over the 16-bit key times is a chain of dependent loads; the native remembers each track's answer (host table, by the
track's address), brackets t from it, loads the search's whole probe path for that answer at once (no load waits on
another) and checks every probe against it; then prefetches the two keys' data. When the check fails it walks the
search itself. Console (con46, the same route): sub_8226E568's copy went from 50.6 % to 65.9 % of the worker's samples. The
native's own first key load took the miss the copy's search had (54 samples), the table and the check about 20,
the copy's search and data loads still missed (25 + 20), and each call now moved 22 vector registers through the
context (a member with a native loses the by-reference form). Taken out the same morning.

**memcpy / memset**: PGR3's XDK runtime routines are the ones the base's natives were written from (listings compared
with the natives' descriptions: the save of r3 at -8(r1) and its reload, the forward copy by source alignment; the
memset's ctr = n + 1, byte head, four stw a block); their hand.txt lines had been left out with Katamari's.
