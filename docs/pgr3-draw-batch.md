# The per-draw batch (2026-12-02)

The user: "try and implement all the ideas in one big batch and try and A/B as many as possible in a single race",
"get rid of the turned off logging ideas", "if you drop an idea come up with a replacement idea for the batch".

## What the render thread's time is (before the batch)

The London race (play_20261202b, 8 reports with CPU total at least 150 %), the render thread's sampled stacks grouped
by the function their first frame calls (`tools/pgr3_profile_callers.py --sites`, the callees named with
`tools/pgr3_call_targets.py`). Shares of the thread's stacked samples, callees included:

| Where | Share |
|---|---|
| `FastDrawLocked`'s own body (no address in it above 2 % of its samples: diffuse) | 27.7 % |
| `WholeGeometryTry` (+ `PrepareGeometry` 0.7) | 8.8 % |
| `render_thread::Run` waiting for work (`RexSwitchWaitIfEqual`) | 7.5 % |
| `PushFloatConstants` (vertex 6.4, pixel 0.7) | 7.1 % |
| `FillTextures` | 5.6 % |
| `CapturePool::Give` (from `RunCaptureItem`) | 3.7 % |
| `ConvertVertices` (from `FlushVertexFillsLocked`) and its `ExpandElement<2>` | 3.0 + 3.1 % |
| `DeviceForDraw` (the delta's chunks into the device image) | 3.0 % |
| `PushSharedConstants` | 2.0 % |
| `BindTargets` 1.4, `BindWholeStreams` 1.2, `BindStreams` 1.1, `UploadVertexFetchData` 0.9, `TextureMemoSlot` 0.7, `RenderStateIdLocked` 0.6, `ComputeViewport` 0.5, `DescribeBoundFetches` 0.4, `SetUserClipPlane` 0.3, `SetViewport` 0.3 | |

And the frame-level waits: the render thread drains the command stage at each kick (532 ms in 10 s: 2.6 ms a
frame), while the stage sits below the game's Audio Worker on core 3 (priority 0x2E against 0x2B).

The NRO has no line tables, so the fast path's own 27.7 % has no line profile; it is many small costs.

## Batch 1: in the build (A/B 410 + item; `gpu/pgr3_draw_batch.h`)

| A/B | Idea | Key (default) | What |
|---|---|---|---|
| 410 | #64 | `pgr3_stage_priority` (0x2A) | The deko3d command stage above the Audio Worker on core 3; the off half at banjo_deko3d_command_stage_priority (0x2E). Scheduling only |
| 411 | #11 | `pgr3_kick_in_stream` (true) | At a kick the list is ended and submitted by the stage in stream order (as the present's own stage submit), no render-thread drain. The same lists and order |
| 412 | #49 | `pgr3_fetch3d_mask_once` (true) | The tfetch3D mask made only right before the fast path's FillTextures calls (its only reader), not at every draw |
| census | #26, #44 | `pgr3_draw_census` (false) | Fast draws with no field changed (#44's express path's share), those continuing the draw before's range with the same list primitive, index buffer and base (#26's merges), and with no constant written |

The console run measures these with 28 of the renderer's existing per-draw switches (their off halves say what each
saves PGR3), two that are off by default (host packets 65, texture slot skip 53: slower on banjo-nx's console; on for
the run) and a do-nothing control (1): `tools/make_batch_ab_toml.py`, Tokyo's start grid.

## Results: con63_batch1 (2026-12-02, Tokyo's start grid, 1,300 s, 34 targets, 4 s halves)

The car standing on the grid: 3,388 draws a frame, the render thread 45.9 ms a frame (21.6 fps), GPU 25.1 ms. Four
whole rotations (272 s each) on the grid; `tools/pgr3_ab_sum.py out/console_runs/con63_batch1/renut_085.log`. The
control (target 1, a key that does nothing on the Switch) moved +0.19 % (2 windows of 4 lower): the noise is about
0.2-0.3 %. Each row is the item on against off; negative render time is the item saving.

| A/B | Item | Render thread | fps | On lower | Verdict |
|---|---|---|---|---|---|
| 172 | the fast path's spec answers kept | -5.5 % | +5.9 % | 4/4 | keep (large) |
| 28 | render-state numbers by content | -5.2 % | +5.5 % | 4/4 | keep (large) |
| 32 | texture memo refreshed by the frame's check | -4.0 % | +4.1 % | 4/4 | keep |
| 186 | the stage polls, never woken | -3.8 % | +3.6 % | 5/5 | keep |
| 71 | stream cache entries at the second sighting | -1.4 % | +1.4 % | 4/4 | keep |
| **411** | **#11: kick lists ended in the stage's stream** | **-0.9 %** | **+1.4 %** | **4/4** | **keep (new)** |
| 31 | no texture refill for draws sampling nothing | -0.7 % | +0.7 % | 4/4 | keep |
| 72, 62, 38, 412, 37, 42, 187, 177, 36, 63 | | -0.5 to 0.0 % | | | neutral to small |
| 65 (on for the run), 239, 39, 41, 84, 53 (on for the run), 81, 30, 410 | | 0.0 to +0.2 % | | | neutral (65 and 53 stay off) |
| 401 | cube face resolves drawn | +0.3 % | -0.4 % | 0/4 | keep: GPU -1.8 % |
| 237, 240, 235 | | +0.2 to +0.4 % | | 0-2/4 | slight cost, near the noise |
| **232** | **blur_renut_whole_repeat** | **+0.9 %** | **-0.9 %** | **0/4** | **costs PGR3: off** |
| **82** | **banjo_renut_small_captures** | **+1.7 %** | **-1.7 %** | **0/4** | **costs PGR3: off** |
| **178** | **the fast path's texture slot and pipeline entry prefetches** | **+2.4 %** | **-2.1 %** | **0/5** | **costs PGR3: off** |

What the census said (pgr3_draw_census, the grid): 35.9 % of the fast draws change no device field since the draw
before (#44's express path would serve a third of the draws); none continues the draw before's index range with the
same primitive, buffer and base (#26: no merges to make here). With 411 the render thread no longer drains at the
kick (427 drains a 10 s before, con34; 216 now), but one drain a frame is left: "drains before an object went" (an
object destroyed every frame while the stage holds work), which now waits for the whole backlog, so the time waiting
stayed at ~85 ms a 10 s on this grid. That drain is the next item (#116 below).

410 (the stage above the Audio Worker) is neutral standing on the grid (the Audio Worker is light there); it is worth
measuring again in a race. The native inflate: the loader threads now run the host's zlib, at about the same share in
Tokyo's load window as con34's (4.4-4.5 % of a core each, the card the limit there); the Main XThread's streaming calls
still run the game's copy (8 % of a core in the load window): a native for a stream in progress is #117.

| # | Idea (new, from this run) |
|---|---|
| 116 | The object destroyed every frame while the stage holds work (one drain a frame, "drains before an object went"): found and retired with its frame slot (DrainSlot), so the render thread never waits for the stage's backlog |
| 117 | The inflate native for a stream in progress (the Main XThread's streaming loads, sub_821A0548's Z_FULL_FLUSH calls): a host z_stream kept per guest state, the guest's state marked as the host's while it runs, its fields written at each return as 1.2.1 writes them |
| 118 | #44's express path: 35.9 % of the fast draws change no field: a path that skips every field test for them |

## Batch 2: con64_batch2 (2026-12-02, Tokyo's start grid, 6 targets, 17 rotations each)

The user: "lets reduce render thread ideally i want down to 33ms but aim for 40ms". In this build 178 (the new key
`pgr3_fast_slot_prefetch`, off), 82 (`banjo_renut_small_captures`) and 232 (`blur_renut_whole_repeat`) are off for
PGR3 (app/pgr3_switch_defaults.toml and the generated tomls). The control moved -0.06 %: differences of 0.3 % are real.

| A/B | Item | Render thread | fps | On lower |
|---|---|---|---|---|
| 413 | #119: the kick's vertex conversions on the ring cleaner's thread (core 2); the kick's fence written only once they are done, Drain waits for them | **-4.8 %** | **+5.1 %** | 17/17 |
| 411 | #11: kick lists ended and submitted by the stage | -1.2 % | **+5.0 %** | 17/17 |
| 414 | #80: capture give-backs sized and sorted by the taking thread | -1.1 % | +1.1 % | 17/17 |
| 410 | #64: the stage above the Audio Worker | +0.2 % | +0.5 % | 3/16 |
| 412 | #49: the tfetch3D mask | 0.0 % | 0.0 % | 12/17 |

All on: the render thread **42.2-42.7 ms a frame** on the grid (batch 1: 45.9), **23.3-23.5 fps** (batch 1: 21.6).
#116 found: the one destroy drain a frame is SMAA's blend target framebuffer, made again when its target surface or
generation changes and destroyed at once (Smaa::Prepare; the frame chain through Deko3DFramebuffer's destructor).
SMAA is on in the shipped tomls (the user's play config has it off).

## Batches 3 and 4: con65_batch3, con66_batch4 (2026-12-02, Tokyo's start grid, 20-25 rotations a target)

| A/B | Item | Render thread | fps | On lower |
|---|---|---|---|---|
| 417 | #84: a constant group written since its push pushed again without the compare (pgr3_push_no_compare) | **-1.4 %** | **+1.5 %** | 25/25 |
| 415 | #120: the memexport buffer's bind recorded once per list (pgr3_memexport_bind_once) | -0.7 / -0.6 % | +0.8 / +0.6 % | 20/20, 22/25 |
| 416 | #116: SMAA's blend target framebuffers, two kept and a dropped one retired with the frame (pgr3_smaa_framebuffer_retire) | 0.0 % | +0.9 % | the destroy drains 95 a 10 s in its off half, 0 in its on half |
| 412 | #49: the tfetch3D mask | -0.3 / -0.1 % | +0.3 / +0.1 % | 17/20, 17/26 |
| 410 | #64: the stage at 0x2A | +0.1 % | -0.1 % | 10/20: neutral twice, **off by default now** (pgr3_stage_priority 0) |

All on (con66, the census off): the render thread **39.6-39.8 ms a frame**, **25.1-25.3 fps**, GPU 25.2 ms (the start:
45.9 ms, 21.6 fps). The user's 40 ms aim is met on Tokyo's grid.

The line profile (batch 3's build with BANJO_SWITCH_RENUT_DEBUG_INFO, -g for the renderer and plume; `tools/
pgr3_profile_lines.py --by-line`): the fast path's own lines are ~100 at 0.5-2 % of its samples each (load latency on
scattered state); WholeGeometryTry's largest is MeshObjectHit's first read of the mesh object (23 % of it: a table
miss); PushFloatConstants' were the compare's two 64-byte loads (what 417 removes); FillTextures' are the slots' last
answers and epochs. (The render thread's own loop, 4.6 %, was put down here as the ring's spin while it waits; batch
7's line profile showed that wrong: banjo_renut_ring_spin_us is 0, and those samples are its per-item loads and
prefetches: see batches 6-10.)

Batch 5 (con67): #109 (A/B 418) the bound fetch entries kept while nothing they come from changed
(pgr3_bound_fetch_keep): -0.5 % (30/33 windows lower).

## Batches 6-10 (2026-12-02, the user: "work indepdently until you get 33ms"; then "the absolute most optimised render
thread without PGO + LTO")

| # | A/B | Item | Key (default) |
|---|---|---|---|
| 121 | 419 | The next queued draw's mesh object slot prefetched after each draw | `pgr3_next_geometry_prefetch` (**false**) |
| 122 | - | FastDrawLocked's function-local switch statics latched in its Config (their A/B parts kept at the use) | always |
| 123 | 420 | FillTextures' first pass only prefetches the memo entries; the second reads them | `pgr3_texture_memo_prefetch` (true) |
| 124 | 421 | The kick's fetch data copies on the ring cleaner's thread with the vertex conversions (#119's job) | `pgr3_fetch_copies_off_thread` (true) |
| 125 | - | DeviceForDraw reads DeltaCopiesOn once a draw (two atomic loads a chunk before) | always |
| 126 | - | The shared and pushed constant counters plain on the render thread, added into the report's atomics once a frame | always |
| 127 | 422 | State().mutex held across up to 32 consecutive locked plain items (lock and unlock: ~1.5 % of the thread) | `pgr3_hold_state_mutex` (true) |
| 128 | 423 | MeshProbeMake prefetches the mesh object's lines 0-2, not line 3 (read only by a new interval's proof); 419's replacement | `pgr3_mesh_probe_three_lines` (true) |
| 129 | 424 | The ring slot two items ahead prefetched; the next slot peeked relaxed for its item's prefetch (the acquire load of a slot line not in the cache, ~1.5 %) | `pgr3_ring_peek` (true) |
| 130 | 425 | No prefetch of the next ring item's capture and delta (their prfm instructions held the thread: ~1.3 %) | `pgr3_ring_prefetch_off` (true) |
| 131 | - | PushFloatConstants' four switch statics (three lines; GpuValidOn's a weak symbol placed apart) latched into one | always |
| 134 | - | AllSurfaceHeadersOn a plain latched byte: surfaces.cpp keeps thread-safe statics, an LDAR at every GetHostSurfaceLocked | always |
| 135 | 426 | A texture slot's last answer known to hold its epoch while its two bucket runs' counters (64 counters, 512 bytes) are unchanged, not only while the global generation is (every upload raises it, ~90 a frame: nearly every slot read both 16 KB bucket tables, 0.5 %) | `pgr3_texture_epoch_groups` (true) |
| 136 | - | (dropped: the shaders' summaries copied into FastState: the copy is touched once a draw too, no better placed than the record's; replaced by #138) | - |
| 138 | 427 | One prefetch of each kept shader's summary line at FastDrawLocked's start (the push reads it ~half the draw later: its first reads 0.8 % of the thread); two accurate prefetches, not a burst | `pgr3_summary_prefetch` (true) |
| 137 | - | CheckBoundFetchEndians called only for a draw with bound fetches (its switch load and the call at every draw) | always |
| 139 | - | The kick's vertex elements copied into #119's job, not swapped: the swap left the render thread's vector without capacity at every kick, so BindStreams grew it again by reallocations under malloc's lock, which the ring cleaner's thread takes as it frees the jobs (`__libc_lock_acquire` 0.5 %) | always |
| 140 | - | DeviceForDraw's DeltaCopiesOn kept on the render chain's line, read again every 256 draws (its latch and the layout guard's flag were two other lines, the function's first load: 0.4 %; either answer copies the same bytes) | always |
| 141 | 428 | No SetViewport in a fast draw whose viewport inputs and colour target count are unchanged while the list's viewport state is what its last call left (a serial on Bound's first line, raised by every change, clear and reset): the call would set nothing, and its compares read Bound's viewport lines, 8 KB from the first (1.0 %) | `pgr3_viewport_skip` (true) |
| 142 | 429 | A mesh object in one of two slots of its table (the second looked at only when the first holds another mesh's; kept where its hash is, else an empty or stale slot, else the second): con69 made ~230 objects a frame again on the old path (58,000 a 10 s for 602,000 answers), two meshes of a frame in one slot of the direct-mapped table putting each other out every frame | `pgr3_mesh_two_choice` (true) |
| 144 | 430 | The next ring item's capture and delta lines prefetched to the L2 (PLDL2KEEP), not the L1 (the L1 fill buffers were full when they issued; the draw before the item turns the L1 over); replaces #130 (no prefetch: +1.1 %) | `pgr3_ring_prefetch_l2` (true) |
| 147 | 431 | With 417's no-compare on (and no verify), a pushed group is not copied into the pushed buffer's 16 KB mirror, which only the compares read: marked stale there, and a later compare pushes it instead (con70: the copy's line 1.5 % of the render thread, the mirror's 32 KB for both stages as large as the L1) | `pgr3_push_mirror_skip` (true) |
| 148 | 432 | With the shaders and declaration kept, the draw's mesh object slot prefetched at the fast path's start (#121's computation for this draw, which it names exactly), not only right before its first read (con70: MeshObjectHit's first read 1 % of the thread); replaces #128 | `pgr3_mesh_slot_early` (true) |
| 149 | - | SlotLast aligned to 64 and its answer test's fields on its first two lines (checked_gen was on the third: three of each slot's lines read at every bound slot of every draw, FillTextures' largest line); replaces #135 (group counters: neutral, the groups move ~3 times a frame) | always |
| 150 | 433 | An indexed draw's guest index buffer header prefetched at the fast path's start (WholeGeometryTry read it at every indexed draw right after its own prefetch: 0.75 %) | `pgr3_index_header_early` (true) |
| 152 | 434 | A fast range draw's stream keys and sources made right after its geometry (DrawStreamKeys, as the full path already did), the stream memo's slots prefetched then and the entries before the constants, the sources handed to BindStreams (which looked each up again and missed on the memo: RangeEntry 0.7 %) | `pgr3_range_keys_early` (true) |
| 151 | - | The fast path's targets' signature for the render-state lookup kept (keyed by the targets and the surface epoch, which moves when what it reads moves while `renut_color_info_epoch` is on); it read up to five surfaces' lines at each of ~1,900 lookups a frame (0.5 %) | always |
| 154 | 435 | The fast path's targets gathered and bound again only when their five device words changed (0x3090-0x30A3), not whenever kFieldTargets is set: that field comes from the delta's 64-byte chunk at 0x3080, which also holds the index buffer and the first stream sources, so con71's census found 50.2 % of the fast draws gathering and binding targets again, every one by that field | `pgr3_target_words_exact` (true) |
| 156 | 436 | A stage's PushFloatConstants call skipped when its last call took the all-held exit for the same shader entry and register mask, the replay is still tracked and nothing was written since (that call would push and change nothing; the record is cleared by every other path through the function). Replaces #138 (the summary prefetch, neutral), at the same cost: the call's entry and first reads | `pgr3_push_quiet_skip` (true) |
| 157 | - | DrawStateLockedInner's per-draw tests before the fast path on one line: the keys-ready flag, the twins diagnostic's switch and the frame split's chunk count latched into DrawStateKeys' first line with cull_both (each a static or global of its own before: ~0.5 % together in con71) | always |
| 158 | - | CapturePool::Give's render-thread give-backs read the binding-reset and batches switches from a byte beside render_given_ (which they write anyway): a latch and a tuning switch, two lines more a draw before (0.3 %) | always |
| 160 | 437 | WholeRangeHeld returns false at once when its range's 'seen' is this kick interval's (its answer is false either way until kWholeStableFlushes more kicks): a buffer written every frame (the grid's ~640 "stream written lately" draws a frame) walked its whole range's store cards at each of its draws, half of PagesClean's 3.5 % (con71: PagesClean's samples by return address, 49 % from WholeStreamCopy's WholeRangeHeld). Replaces #152 (range keys early: +0.56 %), at the range draws' cost | `pgr3_whole_held_once` (true) |
| 159 | - | HandOverBeforeDrawLocked returns after its depth flag when no texture is handed a target's image (g_handed's size kept on the tiles' hot line): it read each target's surface ('handed') at every draw, 0.75 % in con71; a surface's 'handed' only rises with a push to g_handed | always |
| 153 | - | The fast path's per-draw statistics (fast, whole, range and base draws, mesh hits, the trace and order counts, the texture answers' and fetch pool's) in one 128-byte struct, the names references into it: eight lines over the file's data before, a read and a write each at every draw (++g_trace_draws alone 0.2 %) | always |
| 143 | - | The fast path's per-draw globals on lines it reads anyway: the A/B halves' draw count on FastState's first line (taken into g_ab_draws once a frame; `++g_ab_draws` was a line of its own, 0.4 %), the traced-frame and frame-diagnostic flags as one FastState byte (refreshed at their writes; two atomics' lines, 0.4 %), the tiles' count beside the replay's predication (a vector in .bss and a word in .data before, 0.3 %); the always-false g_dump_fetch test dropped from the path | always |
| build | - | Two code-generation options for whole-run comparisons (no in-run A/B is possible): `PGR3_DRAW_OPT_LEVEL` (an -O level for render/draw.cpp alone: at -O2 its code is 14 % smaller, 669 against 781 KB; FillTextures -24 %, PushFloatConstants -41 %, DrawStateLockedInner -26 %, FastDrawLocked about the same) and `PGR3_RENUT_OMIT_FRAME_POINTER` (-fomit-frame-pointer for the render thread's files) | off |
| census | - | `pgr3_draw_census` also counts the fast draws that gather their targets again, by cause (the targets' words, the surface epoch alone, the rest): GetHostSurfaceLocked, BindTargets and GatherTargets are ~3 % together | off |
| 161 | - | The fast path's ping-pong test reads its key (off by default) before the colour target's 'handed', which sits on the surface's sixth line, read by nothing else in the draw (con73: 0.3 %) | always |
| 162 | - | The fast path's bind test reads the depth target's 'handed' only while some texture is handed a target's image (g_handed's size on the tiles' line, #159's invariant) | always |
| 163 | 438 | The kept pipeline key's spec words, plain fetches, clip bit and fetch spec (its third and fourth lines, read at every draw: con73 0.5 %) compared only when the spec answers were made again (a number SpecKeep raises) since the key was last found to hold them; cleared wherever the kept key is set | `pgr3_key_spec_kept` (true) |
| 164 | 439 | A depth target the fast path marked stencil-used since the surface epoch last moved is not read and marked again at every stencil draw (only RetireTarget clears the mark, and it moves the epoch; con73: 0.25 %) | `pgr3_stencil_noted` (true) |
| 165 | 440 | FillTextures' first pass prefetches the two epoch buckets (two 16 KB tables) a slot answered by its last is checked against when the binding generation moved since (~90 bumps a frame; con73: TextureBindingEpoch's line, 0.85 %, this function's largest) | `pgr3_epoch_bucket_prefetch` (true) |
| 166 | 441 | The mesh objects the last frame's probes named, kept in their order; each probe prefetches (to the L2) the one the last frame's probe two places later named, following a draw added or left out by up to three places. A pointer read in order, not a probe computed ahead (#121, #148 cost more than the miss); con73: the object's first read 1.2 % | `pgr3_mesh_history_prefetch` (true) |
| 167 | 442 | DeviceForDraw asks for a delta's lines past the six the ring prefetched, all at once after its header (bounded by the header's units: the vector only grows), before its copies read them in order (con73: the copies 1.5 %) | `pgr3_delta_lines_prefetch` (true) |
| 168 | 443 | The ring loop frees the slots it ran eight at a time (one release fence, then relaxed stores of their sequences, in order) and the rest at the run's end, not by a store-release after each item (con73: 0.6 % on that store); a pusher waits for a slot only with all 16,384 full | `pgr3_ring_release_batched` (true) |
| 169 | - | PushFloatConstants reads the verify form's and the counts' switches from its one-line latch (PushSwitches), not through the latched-switch reads at three verify tests and a count a call (con73: ~0.35 %) | always |
| 170 | - | DrawStateLockedInner tests the mode control's cull bits before calling SasrtCullBothLocked (out of line, at every draw with sasrt_gpu_skip_cull_both on; its own test, after a primitive test without effects; con73: 0.5 %) | always |
| 171 | - | The fast path calls DmcFullscreenTakeLocked only with its key on (dmc_renut_handover_fullscreen_take, off by default), latched in the path's Config: the out-of-line call and its static's guard and value at every draw (con73: 0.3 %) | always |
| 175 | - | (variant 27c only) FastMiss cold and out of line, so the fast path's 23 miss exits are predicted never taken; with `PGR3_RENUT_PARTITION` (-freorder-blocks-and-partition) their blocks go to FastDrawLocked's .cold part. The inliner then took ~12 KB of per-draw helpers into FastDrawLocked (33.8 -> 45.8 KB): measured as a whole build | variant |
| 176 | - | FastState's kept texture slots as one 64-byte record a slot (header address, header words, object): three arrays before, so a kept slot's test at every draw read three lines | always |
| 177 | - | Bound's per-draw flags (the depth bias and blend constant answers, viewport_set and its count, index_set, the shared and pushed-shared answers, the pushed buffers' bind) on its first line with the generation, framebuffer and pipeline, g_bound aligned: each sat after the four ConstantUploads (6 KB each) or a SharedConstants copy (con76: the depth bias test 0.5 %) | always |
| 178 | - | ConstantUpload aligned, PushQuiet's and the all-held exit's fields on its first line, the push paths' next ones (literals, their owners' groups, mirror_stale) on the second; mirror_stale followed the 4 KB mirror (a line of its own a stage) and 'alloc', read only by the ring upload path, came first | always |
| 179 | - | The render thread's per-draw epoch counters (the surface and framebuffer epochs, the texture frame and epochs, the layout epoch, the write sequence, the export generation, the kick interval's serial, the binding generation) in one aligned struct, render/hot_epochs.h, on two lines: ten globals of four files on about six lines before. The old names are constexpr references to its fields (direct accesses) | always |
| 180 | (414) | #80's sorting on the ring cleaner thread (the user: "Move the sorting to the ring cleaner thread instead"): the render thread still hands each batch of 32 drawn captures back with one swap under the pool's lock; the ring cleaner thread (core 2), after each of its jobs (several a frame), takes the waiting batches under the lock, reads their captures' sizes with it let go, files them in one short locked pass and frees the extras. The game thread sorts them itself only when the lists it takes from are empty (or before the cleaner's first job). A/B 414 still turns the hand-back off (the render thread sorts) | `pgr3_capture_give_deferred` (true) |
| 174 | - | The fast path calls FastForceFields (culdcept-nx's banjo_renut_diag_fast_force, a diagnostic) only with its key set, latched in the path's Config: the out-of-line call, its static's guard and its vector's line at every draw, the path's first loads (con76: 0.5 %) | always |
| 172 | 444 | #166's way for the texture headers the fast draws compare (FastDrawLocked's largest line, 0.7 %): each fast draw's first two slots' headers kept in the frame's order (by the first header), the two the last frame's draw two places later kept prefetched to the L2 | `pgr3_header_history_prefetch` (true) |
| 173 | 445 | The command stage's stream: the recorder takes its next lines (up to two past each command, only whole lines past every byte written, inside the chunk) as zeros with DC ZVA before writing them, when DCZID_EL0 allows it with 64-byte blocks. A chunk is the one the stage freed last, so each first store into a line read the line's old bytes in from core 3's cache or the L2 (~1 MB of stream a frame) | `pgr3_stream_zva` (true) |
| build | - | `PGR3_RENUT_HIDDEN_DECLS`: the render thread's six files include gpu/pgr3_hidden_decls.h first (`#pragma GCC visibility push(hidden)`). As PIE code every global another file defines was reached through the GOT (an adrp and a load of its address from the 47 KB .got, then the load itself): batch 26 has 74 such address loads in FastDrawLocked, 55 of PushFloatConstants' 103 adrps, 101 in FillTextures, 18 in WholeGeometryTry; with the option, 0 in each (PC-relative adrp and add). The NRO is one static executable, so no symbol it references is another module's. (-fno-pie for the files, tried first, cannot link: "read-only segment has dynamic relocations".) The build warns that atexit's built-in declaration keeps its visibility (harmless) | off (measured as a whole run) |

con69_batch9 (A/B 421, 420, 419, 1; 25-26 windows each): **421 -1.74 % (25/25)**, **420 -0.42 % (22/25)**, 419
+1.84 % again (0/26: off by default since batch 10), the control -0.08 %. With 419 off: **38.8 ms, 25.7 fps** (batch 7
without it: 40.5 ms). The profile: memmove 2.4 -> 0.9 % (421), DeviceForDraw 3.3 %, `__libc_lock_acquire` 0.5 % (#139).

con70_batch11 (A/B 422-426, 1; 16-17 windows each): **424 -2.78 % (17/17)**, **422 -2.46 % (17/17)**; 425 +1.14 %
(0/16: the next item's prefetches do help: **off by default**), 423 +0.23 % (5/17: off), 426 +0.09 % (3/17: off), the
control -0.18 %. With 425 off: **38.5 ms, 26.0 fps**.

con71_batch18 (A/B 427-434, 1; 11-12 windows each; a heavier scene variant: GPU 26.6 ms against con70's 25.3, so its
absolute times are not con70's): **430 -1.50 % (11/11)**, **429 -1.36 % (11/11)**, 428 -0.49 % (11/11), 431 -0.26 %
(9/12), 433 -0.12 % (8/11), 427 -0.09 % (6/11: neutral, **off**), the control -0.04 %; 434 +0.56 % (1/11: **off**),
**432 +2.31 % (0/12: off**; as #121, computing the probe's slot ahead costs more than its miss). The census: 50.2 % of
the fast draws gathered their targets again, all by kFieldTargets (#154), and as many bound them again.

**con72_batch21 (A/B 435, 436, 431, 433, 1; 20-21 windows each): 435 (#154) -17.16 % render thread (20/20 lower):
38.94 -> 32.26 ms a frame, 25.8 -> 30.0 fps (the game's 30 fps cap)**: the census's targets gathered again fell from
50.2 % to 0.3 % of the fast draws and the binds from 50.2 to 0.6 % (each had also computed the viewport, looked up the
render state and bound the framebuffer again). 436 (#156) -0.56 % (16/20), 433 -0.27 % (17/20), 431 +0.15 % (10/21:
neutral here, -0.26 % in con71), the control -0.29 %. **The render thread under 33 ms**, measured on the paused grid:
con71 and con72 both ended their routes paused (Gotham TV's pause menu over the grid, GPU 26.7 ms against 25.3 on the
running grid). The route's three STARTs skip the intro and leave the grid running only while loading is slow; faster
builds had the intro over by 150 s and paused, unpaused and paused again. From con73 an A at 195 s takes "CONTINUE
EVENT" (the selected line) when paused and is one tap on the standing car when not (tools/make_batch_ab_toml.py).

From con72 the A/B tomls set `banjo_renut_draw_counts = false` (tools/make_batch_ab_toml.py, `--counts` to keep it): the
10 s report's per-draw statistics are counted only with logs on, and the shipped toml has `log_level = "off"`, so a
release never counts them; the runs kept the logs (for the A/B lines) and paid for the counting (CountPushedConstants'
add alone 0.4 % in con71). Absolute times from con72 on are therefore not comparable with the runs before.

**con73_batch25 (A/B 437, 436, 435, 1; 25-26 windows each; the running grid): 31.85 ms, 9.42 us a draw, 30 fps (the
cap)**: 435 -18.53 % (26/26: 39.10 ms without it), 436 -1.10 % (25/25), 437 -0.99 % (25/25), the control +0.10 %. The
pictures: the grey band over the bottom HUD after "CONTINUE EVENT" (200 s) and the faded player car on the grid (230 s
on) are the game's own: con74_bandcheck_play, the play build from before batch 1, shows both the same.

con75_batch25o2 (`PGR3_DRAW_OPT_LEVEL=2`, otherwise batch 25; 600 s, 12-13 windows a target): **33.1 ms, 9.80 us a draw:
+4.0 % against -O3** (con73), though draw.cpp's code is 14 % smaller: -O3 stays. The A/B items measured the same there
(435 -14.6 %, 436 -1.2 %, 437 -0.6 %).

con76_batch26hd (batch 26 with `PGR3_RENUT_HIDDEN_DECLS`; A/B 438-443, 1; 14-15 windows each; 1,000 s): **438 (#163)
-0.54 % (14/14)**, **443 (#168) -0.39 % (13/14)**; 441 (#166) +0.04 % (5/15), 439 (#164) +0.06 % (6/14): neutral,
**off**; 440 (#165) +0.08 % (3/15) and **442 (#167) +0.26 % (2/15)**: **off**; the control -0.03 %. The pictures at
200 s and 990 s are con73's. Its absolute time, **33.2 ms, 9.80 us a draw**, is con75's (-O2) and 4 % over con73's:
the profile moved by function, not evenly (FastDrawLocked +2.3 points of a core, WholeGeometryTry +1.8 with #166's step,
BindWholeStreams +0.9, the ring loop +0.8; MeshObjectAt -0.8, #166's saving), and #163's number sat at the end of
SpecKeep, past its five arrays, a line of its own read at every draw (0.3 %; moved to the first line for batch 27).

**con77_batch25again (batch 25's NRO again, 600 s): 31.6 ms, 9.34 us a draw** (435 -18.9 %, 436 -1.1 %, 437 -1.1 %):
the console did not drift (the other session changed nothing on it; the workload's counts are the same in every run).
Each run is steady over its whole length (100 s bins within 0.1 ms), so -O2 (con75) and batch 26 with hidden
declarations (con76) are ~5 % slower builds, though batch 26's own items each measured faster inside its run. Every hot
function sits elsewhere in each build (the render thread's ~110 KB of hot functions against the A57's 48 KB, 3-way
instruction cache: 16 KB ways), so without a profile a build's layout alone moves the render thread by about as much as
a large item. Absolute times are compared between builds from here only with that in mind; in-run halves stay exact.

con68_batch7 (A/B 419, 418, 1; 33-34 windows each): **419 +1.8 % render thread (0/33 lower): off**; 418 -0.2 %
(24/34); the control -0.1 %. The profile behind 127-130 (batch 7's, line tables): the ring loop's 4.4 % is not idle:
1.5 % on the acquire load of the next slot's sequence (a 1 MB ring: its line long out of the cache), 1.3 % on
PrefetchItem's prefetch instructions themselves (the miss buffers full); lock and unlock of State().mutex around every
draw item ~1.5 %. Software prefetches that are not accurate cost this console (178 +2.4 %, 419 +1.8 %).

## Every idea of the three tables

**In the base already** (found in the code; dropped, a replacement below): #3 (the shared block is pushed by its
marked lines: no upload to de-duplicate), #8 and #9 (store cards prove 380,000 copies a 10 s; written pages rehashed
alone, pgr3_renut_page_hashes), #12 (SetVertexBuffer skips a bound view), #13 (blur_renut_viewport_memo), #14
(CopyAndSwapGroup's NEON swap; the stage's swap, A/B 184), #17 (captures given back 32 at a time), #18 (deltas
narrowed to the read bytes), #21 (round 4's prefetches), #31 (the capture pool), #33 (the next capture prefetched at its
queueing), #35 (g_draw_sc_track), #36 (the latched Config), #37 (whole index copies cached), #41 (push constants), #46
(texture store cards: 101,127 checks proven a 10 s), #47 (the deltas' dirty groups), #48 (deferred narrow), #50 (the
shaders looked up at changes only), #51 (setPipeline only for another pipeline), #55 (deko3d's pipeline holds the
vertex state), #56 and #57 (SetViewport and SetIndexBuffer skip bound values), #60 (whole captures read in place),
#61 (SameBytes, NeonCompareOn), #65 (the setters' touch compare, A/B 26), #66 (delta masks, A/B 81), #71 (SpecKeep:
619,945 of 660,945 kept), #72 (the draw's texture mask kept), #73 (the bound framebuffer kept, plume's framebuffer
objects), #74 (the shaders' constant summaries).

**Dropped for another reason** (a replacement below): #70 (the user: no logging ideas), #2 (pushing only the read
registers splits the runs into more pushes), #20 (applying a delta is the draw's own data), #23 (0 textures released
under the reserve in the London race now), #32 (few atomics left on the path), #40 (2,914 image-table updates a 10 s),
#53 (the two stages' constants are two buffers), #67 (6,335 literal pushes a 10 s), #69 (banjo-nx measured cached
upload memory twice as fast to write: 5,251 against 2,506 MB/s).

**Not per-draw, each a task of its own**: #22 (hand-native the game's D3D calls, the game thread), #24 (the reflection
cube's faces, GPU), #45 (hot/cold placement: build-level, an ABBA of two builds), #54 (bindless textures), #59 (GPU
barriers), #63 (more audio natives, core 3), #68 (raw vertex data swapped in the shaders: a shader package).

**Batch 2 (next build)**: #1, #4, #5, #6, #7, #10, #15, #16, #19, #26 and #44 (after this run's census), #27, #28, #29,
#30, #34, #38, #39, #42, #43, #52, #58, #62, #75, and the replacements.

## Replacements (#76 on), each aimed at a measured cost

| # | Replaces | Idea | The cost it aims at |
|---|---|---|---|
| 76 | #12 | BindWholeStreams returns at once when the layout, the copies, the base and the zero-stride mask are the draw before's (one compare, not a loop of per-stream compares) | BindWholeStreams 1.2 % |
| 77 | #56 | The same for BindStreams' range draws (the range copies' references and offsets) | BindStreams 1.1 % |
| 78 | #57 | PushSharedConstants returns before its line walk when no line was marked since the last push | PushSharedConstants 2.0 % |
| 79 | #13 | ComputeViewport's answer kept by the viewport packet's words alone (the targets' scale and size as a second key), not dropped at every target change | ComputeViewport 0.5 % |
| 80 | #17 | CapturePool::Give from the render thread: a captured-bytes count the game thread wrote at the capture (its lines hot there), no capacity reads at the give-back; the batch handed back without per-capture work under the lock | Give 3.7 % |
| 81 | #20 | DeviceForDraw in two passes: every destination line of the delta's chunks prefetched for writing, then the copies | DeviceForDraw 3.0 % |
| 82 | #8 | Dynamic vertex streams ("written lately", 82,584 range draws a 10 s): a range that lies inside an earlier fill of the same kick (the same buffer, layout and byte order) is bound into that fill at its offset instead of converted again; both read the guest bytes at the kick's flush, as today. (The same range twice in a kick is reused already: FindQueuedStream, banjo_renut_kick_reuse.) A census of such sub-ranges first | ConvertVertices + ExpandElement 6.1 % |
| 83 | #9 | ExpandElement's identity-swizzle loops two vertices at a time with NEON stores (no 6-float temporary a vertex) | ExpandElement 3.1 % |
| 84 | #14 | PushFloatConstants: a group pushed at every draw of a shader for 8 draws running is pushed without the compare (the compare's 2 x 64 bytes and branch) until it is found equal once | PushFloatConstants 7.1 % (with #1) |
| 85 | #18 | The pixel shader's PushFloatConstants call skipped when the pixel shader, its literals and the dirty groups say nothing is to push (today it is called and decides inside) | the pixel push's 0.7 % |
| 86 | #21 | FillTextures: the slots' memo entries looked up through the slot's last answer's pointer first (one compare of the fetch words), the memo hash only on a mismatch | FillTextures 5.6 %, TextureMemoSlot 0.7 % |
| 87 | #31 | RenderStateIdLocked: a four-entry table of the last render-state contents (80 bytes compared with NEON) in front of the content hash | RenderStateIdLocked 0.6 % |
| 88 | #33 | The next queued draw's device delta chunks prefetched while this draw's FastDrawLocked runs (the queue's next item is known) | DeviceForDraw's misses |
| 89 | #35 | SetUserClipPlane not called when the control packet's chunk and the clip planes' chunk are unchanged since the draw before (the chain's fields) | SetUserClipPlane 0.3 % |
| 90 | #36 | The gpu_profile::Timed() and DiagGpuShadersOn() tests in the bind test read once a frame (they force BindTargets at every draw when the GPU profile is on) | BindTargets 1.4 % with the profile on |
| 91 | #37 | Quad-list draws on the whole-buffer path: their triangle indices made once per index buffer copy and kept (8,590 quad-list draws a 10 s take ranges) | the range path's conversions |
| 92 | #41 | The memexport buffer's bind and address skipped when it is the bound one (two calls a draw today) | per draw |
| 93 | #46 | WholeGeometryTry: the index buffer header's three words kept with the draw before's answer when the device's index buffer word is unchanged (no guest header read) | WholeGeometryTry 8.8 % |
| 94 | #47 | MeshProbeMake: the probe's stream words read once into the key, not again for the hit's compare | WholeGeometryTry |
| 95 | #48 | UploadVertexFetchData: the fetch data kept across draws when the fetch constants' words are the same (today only with the same chunk and kick) | UploadVertexFetchData 0.9 % |
| 96 | #50 | The render thread's queue items for draws carry the capture's device pointer and kind, so RunCaptureItem reads no capture line before DeviceForDraw | RunCaptureItem's misses |
| 97 | #51 | The stage: consecutive PushUniform commands for the same buffer merged into one when their ranges touch (the vertex push's runs) | the stage's 33 % of core 3 |
| 98 | #53 | The stage: a draw's bind-and-draw commands as one packet command (pipeline, buffers, textures, push constants, draw), one header and one dispatch | the stage, 5.9 commands a draw |
| 99 | #55 | The stage polls every 200 us; with 411 it runs behind the render thread through the frame: poll 100 us in a frame's last kick list | the present's wait for the stage |
| 100 | #60 | The capture's chunk mask walked with NEON (four 32-bit words at a time) in DeviceForDraw | DeviceForDraw |
| 101 | #61 | FastDrawLocked's FastState fields the steady draw reads moved into its first two cache lines | the fast path's diffuse 27.7 % |
| 102 | #65 | The rarely taken fast-path branches (verify, export reads, host packets, point sprites, the diagnostics) moved out of line into cold functions, so the common path is shorter | the fast path's 27.7 % (instruction cache) |
| 103 | #66 | The game thread's CaptureDelta: the delta's chunks copied with one NEON loop over the chunk mask (no per-chunk call) | the game thread's CaptureDelta |
| 104 | #67 | Shaders whose literal registers are all the device's own values never push literals | literal pushes |
| 105 | #69 | The upload ring's cleaning for ranges the stage reads soon done by the stage thread after its submit (off the render thread: 27 ranges a 10 s there) | the ring's 1,024 MB cleaned a 10 s |
| 106 | #70 | The render thread's idle wait (7.5 % of its samples) turned into the warm helper's time: while it waits, the next capture's lines and its shaders' entries prefetched | the queue wait |
| 107 | #71 | The fast pipeline cache's index hashed from the content number and the entries once per state change, kept for the draws after | the key test |
| 108 | #72 | The draw's texture fetch words compared as one 192-byte block (NEON) against the draw before's to decide textures_inputs, before the per-field tests | FillTextures' decisions |
| 109 | #73 | DescribeBoundFetches skipped when the fetch, vertex-fetch, streams and declaration fields are unchanged and the shaders and call kind are the draw before's | DescribeBoundFetches 0.4 % |
| 110 | #74 | The fast path's ++counters (g_trace_draws, the whole and range counts, the kind counts) kept in one struct on one line | the fast path's stores |
| 111 | #2 | A frame's last kick list submitted by the stage as soon as its end is played (with 411 the present no longer waits for the stage's whole backlog) | the present's wait |
| 112 | #23 | Textures that a frame's draws sample for the first time prefetched at the frame's start from the last frame's list | FillTextures' first-use misses |
| 113 | #32 | The render thread's draw counters for the A/B halves (g_ab_draws) kept in a register-friendly local and added once a frame | per draw |
| 114 | #40 | The stage's chunk publish at 384 commands (kPublishCommands) tuned to the frame: fewer, larger hand-overs when the stage is behind | the stage's wakes |
| 115 | #3 | The shared block's lines marked by a 64-bit mask compare of the old and new block per draw (one NEON pass) instead of SetShared's per-field compares | the fast path's SetShared calls |

The replacements go into batch 2 after this run, by their measured shares; each is checked against the code first
(several ideas of the first three tables turned out to be there already).

## On the base of 2026-12-14 (dce791124, ports up to 773)

The sync first left this batch out (docs/ultimate-sync.md). Parked on an eight-car Tokyo grid at night, plain builds, handheld at 720 lines, SMAA,
CPU 1020 / GPU 460.8 / memory 1600, the render thread a 1,000 draws (the game picks other rivals every run, so the draws differ):

| Build | Render thread a 1,000 draws | fps | Draws |
|---|---|---|---|
| 1.0.0's code (this batch in it) | 10.35 ms | 20.5 | 3,424 |
| the new base without the batch | 12.36 ms (no prefetch rules), 12.02 ms (with) | 16.5, 21.3 | 3,727, 3,211 |
| **the new base with what follows** | **10.47 ms** | **21.6** | 3,149 |

The main thread a 1,000 draws: 9.5 -> 8.8 ms (the captures it no longer makes again).

**In the base already, under PGR4's names:** #11 (`banjo_deko3d_stage_kick_submit`), #49 (`renut_fetch3d_mask_kept`), #84 (`renut_push_constants_skip_compare`,
`renut_constants_by_group`), #109 (`renut_spec_bound_only`, `renut_fetch_same_kept`), #120 (`renut_draw_small_keeps`), #123 (`renut_fill_first_pass_skip`), #127
(`renut_render_hold_state_lock`), #129 (A/B 249), #142 (`renut_mesh_objects_2way`), #150 (`renut_ib_header_prefetch`), #154 (`renut_fast_target_words`), #156
(`renut_const_push_empty_exit`), #160 (`renut_whole_recheck_once`), #163 (`renut_key_spec_kept`), #168 (runs of six draws a ring slot,
`renut_ring_draw_runs`), and the texture slots' prefetches off (`renut_fast_prefetches_late`).

**Put back on top of it:**

| # | A/B | What | Key |
|---|---|---|---|
| 119 | 413 | a kick's vertex conversions on the ring cleaner's thread | `pgr3_fills_off_thread` |
| 124 | 421 | and its fetch data copies | `pgr3_fetch_copies_off_thread` |
| 141 | 428 | no SetViewport when it would set nothing | `pgr3_viewport_skip` |
| 144 | 430 | the next queued draw's lines asked for into the L2, not the L1 | `pgr3_ring_prefetch_l2` |
| 80 | - | in another form: the capture pool keeps up to 8,192 (2,048 before). With `banjo_renut_small_captures` off, eight cars' 3,000 to 4,600 draws a frame had the render thread delete 15,000 to 18,000 captures a 10 s and the main thread make them again, 12.9 KB zeroed each; now 500 at most | `renut_capture_pool_count`, `ssasr_capture_pool_mb = 96` |
| 116 | - | a framebuffer replaced goes with the frame, not at once: the upscale to 720 lines made one a frame (its target takes another image every frame) and the destructor waited for the command stage: 232 waits a 10 s, now 12. SMAA's and FXAA's the same way | always |
| new | - | `renut_edram_stencil` and `sasrt_gpu_skip_cull_both` off: work at every draw, 0 uses in fifteen runs | the port's defaults |
