// pgr3-nx (2026-12-02): the per-draw batch's keys, latch, A/B names and census line (gpu/pgr3_draw_batch.h).

#include "renut_engine/gpu/pgr3_draw_batch.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <algorithm>
#include <mutex>

REXCVAR_DEFINE_INT32(pgr3_stage_priority, 0, "PGR3/Renderer",
                     "deko3d command stage (#64, A/B 410): its priority on core 3, above the game's Audio Worker there "
                     "(0x2B; the stage's own key, banjo_deko3d_command_stage_priority, puts it at 0x2E below it). The "
                     "render thread waits for the stage at each kick and present: the London race 2.6 ms a frame. 0: "
                     "banjo_deko3d_command_stage_priority as before (the default: con64 and con65 measured 0x2A neutral on "
                     "Tokyo's grid, render thread +0.2 / +0.1 %). Scheduling only")
    .range(0, 0x3F)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_kick_in_stream, true, "PGR3/Renderer",
                    "deko3d command stage (#11, A/B 411): at a kick, the command list the render thread ends is ended "
                    "and submitted by the stage in stream order, as the present's (banjo_deko3d_stage_submit), instead "
                    "of the render thread waiting for the stage to play everything first (one wait a frame: the London "
                    "race 532 ms in 10 s). The same commands, lists and order. false: the drain as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_fetch3d_mask_once, true, "PGR3/Renderer",
                    "Renut's fast draw path (#49, A/B 412): the shaders' tfetch3D slots mask (banjo_renut_fetch3d_on_2d) "
                    "made when the shaders or the depth-only answer change, not at every draw. The same mask")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_fills_off_thread, true, "PGR3/Renderer",
                    "Renut's renderer (#119, A/B 413): the vertex conversions a kick flushes (the range draws' streams, "
                    "about 6 % of the render thread in the London race) run on the ring cleaner's thread (core 2) "
                    "before it cleans the upload ranges they write; the kick's fence is written for the game only "
                    "once they are done (it may rewrite what they read after it), and Drain waits for them. The same "
                    "bytes. false: converted on the render thread at the kick, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_capture_give_deferred, true, "PGR3/Renderer",
                    "Renut's capture pool (#80, A/B 414): the render thread hands each batch of 32 drawn captures back "
                    "with one swap under the pool's lock; the thread that next takes captures (the game thread, which "
                    "waits for the render thread) sizes them and sorts them into the pool's lists. CapturePool::Give "
                    "was 3.7 % of the render thread in the London race (each capture's buffer sizes read on lines the "
                    "draw had not touched). The same captures. false: sized and sorted by the render thread, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_memexport_bind_once, true, "PGR3/Renderer",
                    "Renut's renderer on deko3d (#120, A/B 415): the memexport buffer's bind (storage slot 14) recorded "
                    "into the command stage's stream only when the buffer or the command list changed, not at every "
                    "draw (plume found it bound and did nothing: it clears the slot only at a list's start). The same "
                    "GPU state. false: at every draw, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_smaa_framebuffer_retire, true, "PGR3/Renderer",
                    "Renut's SMAA (#116, A/B 416): its blend pass's target framebuffer kept with the one before it, and "
                    "a dropped one retired with the frame instead of destroyed at once: the destructor drained the "
                    "deko3d command stage (the render thread waited for its whole backlog) once a frame (con64). The "
                    "same pixels. false: one, destroyed when replaced, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_push_no_compare, true, "PGR3/Renderer",
                    "Renut's float constants (#84, A/B 417): a constant group written since its last push is pushed "
                    "again without comparing it with the pushed bytes (only 19.9 % of the compares found them the same "
                    "in the London race; each read both 64-byte copies). The same constants. false: compared, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_fast_slot_prefetch, false, "PGR3/Renderer",
                    "Renut's fast draw path: the texture slots' headers and memo entries and the pipeline cache's "
                    "entry prefetched ahead of their use (banjo-nx 2026-11-21, its A/B 178). PGR3's console run "
                    "con63_batch1 (Tokyo's grid): the render thread 2.4 % slower with them (0 of 5 windows lower), so "
                    "off here. true: as banjo-nx ships them (A/B 178 then measures them)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_bound_fetch_keep, true, "PGR3/Renderer",
                    "Renut's fast draw path (#109, A/B 418): the bound fetch entries (DescribeBoundFetches) and the "
                    "fetch mask kept from its last description while the shaders, the fetch constants, the stream "
                    "sources and strides and the declaration are unchanged (the fields the fetch data's keep trusts) "
                    "and no other description came between. The same entries. false: described at every draw")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_next_geometry_prefetch, false, "PGR3/Renderer",
                    "Renut's renderer (#121, A/B 419): after each draw, the next queued draw's mesh object slot is "
                    "prefetched (from the current shaders, declaration and stream words with its call's range), so its "
                    "geometry lookup does not wait on a table miss. A prefetch only. Off: con68_batch7 measured the "
                    "render thread 1.8 % slower with it (0 of 33 windows lower). true: the prefetch")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_texture_memo_prefetch, true, "PGR3/Renderer",
                    "Renut's FillTextures (#123, A/B 420): its first pass over the slots only prefetches the texture "
                    "memo's entries of the slots its last answer does not settle, where it looked them up (each "
                    "lookup's compares waited on the miss: the con67 profile's largest line of the function). The "
                    "second pass reads them as before. A prefetch only. false: looked up in the first pass, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_fetch_copies_off_thread, true, "PGR3/Renderer",
                    "Renut's renderer (#124, A/B 421): the fetch data copies a kick flushes (UploadVertexFetchData's, "
                    "guest buffers copied into upload memory: their memcpy was 2.6 % of the render thread on Tokyo's "
                    "grid) run on the ring cleaner's thread with the vertex conversions (pgr3_fills_off_thread's job: "
                    "the same fence rule). The same bytes. false: copied on the render thread at the kick, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_hold_state_mutex, true, "PGR3/Renderer",
                    "Renut's render thread (#127, A/B 422): State().mutex taken once for a run of up to 32 consecutive "
                    "items that run under it (the game's draws are such items), not around each (lock and unlock were "
                    "1.5 % of the thread on Tokyo's grid). Released at an item that takes it itself, at the run's end "
                    "(before the thread looks for more or sleeps) and after 32 items, so another thread waits at most "
                    "that long. The same items in the same order. false: taken around each item, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_mesh_probe_three_lines, false, "PGR3/Renderer",
                    "Renut's geometry (#128, A/B 423): MeshProbeMake prefetches the mesh object's first three lines (the "
                    "key, its words and what a hit takes), not its fourth (the guest ranges, read only when a new "
                    "kick interval proves the copies again). A prefetch less. false: all four lines, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_ring_peek, true, "PGR3/Renderer",
                    "Renut's render thread (#129, A/B 424): the ring's slot two items ahead prefetched at each item, and "
                    "the next slot's sequence read without acquire ordering for the next item's prefetch (an acquire "
                    "load of a line not in the cache held back every later load: 1.5 % of the thread). Whether an item "
                    "runs is decided by the acquire load as before. false: the acquire peek, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_ring_prefetch_off, false, "PGR3/Renderer",
                    "Renut's render thread (#130, A/B 425): the next ring item's capture and delta lines are not "
                    "prefetched (banjo_renut_prefetch_next: seven to nine prefetches an item, whose instructions held "
                    "the thread when the miss buffers were full: 1.3 % of the thread on their lines). false: prefetched "
                    "as banjo_renut_prefetch_next says")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_texture_epoch_groups, false, "PGR3/Renderer",
                    "Renut's FillTextures (#135, A/B 426): a texture slot's last answer is known to hold its epoch while "
                    "the counters of its two epoch buckets' runs (64 counters, one per 64 buckets) are unchanged, not "
                    "only while no bucket at all changed (every texture upload changes one: ~90 a frame on Tokyo's "
                    "grid, so nearly every slot read both 16 KB bucket tables). The same answers. false: the global "
                    "generation, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_summary_prefetch, false, "PGR3/Renderer",
                    "Renut's fast draw path (#138, A/B 427): the kept vertex and pixel shaders' draw summary lines "
                    "prefetched at the path's start, so the constant pushes (about half the draw later) find them; "
                    "their first reads were 0.8 % of the render thread on Tokyo's grid. A prefetch only. false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_viewport_skip, true, "PGR3/Renderer",
                    "Renut's fast draw path (#141, A/B 428): SetViewport not called while the draw's viewport inputs are "
                    "unchanged, the colour target count is the same and the list's viewport state is still what the "
                    "path's last call left (a serial on Bound's first line, raised at every change): the call would set "
                    "nothing, and its compares read lines the draw touches nowhere else (1.0 % of the render thread). "
                    "false: called at every fast draw, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_mesh_two_choice, true, "PGR3/Renderer",
                    "Renut's geometry (#142, A/B 429): a mesh object kept in one of two slots of the table (the second "
                    "looked at only when the first holds another mesh's), not one: two meshes of a frame in one slot "
                    "put each other out every frame, and Tokyo's grid made ~230 objects a frame again on the old path. "
                    "The same answers. false: one slot, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_ring_prefetch_l2, true, "PGR3/Renderer",
                    "Renut's render thread (#144, A/B 430): the next ring item's capture and delta lines prefetched to "
                    "the L2 (PRFM PLDL2KEEP), not the L1: the A57's L1 fill buffers were full when they issued, and the "
                    "draw before the item turns the L1 over (#130, no prefetch at all, was 1.1 % slower). The same "
                    "lines. false: to the L1, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_push_mirror_skip, true, "PGR3/Renderer",
                    "Renut's constant pushes (#147, A/B 431): with pgr3_push_no_compare on (and no verify), a pushed "
                    "group is not copied into the pushed buffer's 16 KB mirror (only the compares read it, and they are "
                    "off): the group is marked stale there, and a compare that comes later pushes it instead (the copy's "
                    "line was 1.5 % of the render thread). The same pushes. false: the mirror written at every push")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_mesh_slot_early, false, "PGR3/Renderer",
                    "Renut's fast draw path (#148, A/B 432): with the shaders and declaration unchanged, the draw's mesh "
                    "object slot (from the device's stream words) prefetched at the path's start, not right before its "
                    "first read (that read was 1 % of the render thread on Tokyo's grid). A prefetch only. false: "
                    "MeshProbeMake's prefetch alone, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_index_header_early, true, "PGR3/Renderer",
                    "Renut's fast draw path (#150, A/B 433): an indexed draw's index buffer header (the guest object the "
                    "device names) prefetched at the path's start; WholeGeometryTry reads it at every indexed draw right "
                    "after its own prefetch (0.75 % of the render thread). A prefetch only. false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_range_keys_early, false, "PGR3/Renderer",
                    "Renut's fast draw path (#152, A/B 434): a range draw's stream keys and sources made right after its "
                    "geometry (DrawStreamKeys, as the full path does), the stream memo's slots prefetched then and their "
                    "entries before the constants are pushed, the sources handed to BindStreams (which looked each up "
                    "again: RangeEntry's misses were 0.7 % of the render thread). The same keys. false: as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_target_words_exact, true, "PGR3/Renderer",
                    "Renut's fast draw path (#154, A/B 435): the targets gathered and bound again only when their five "
                    "device words changed, not whenever the delta's 64-byte chunk holding them did (it holds the index "
                    "buffer and the first stream sources too: half the fast draws on Tokyo's grid). The surface epoch, "
                    "moved headers and depth control still count as before. The same targets. false: by the chunk")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_push_quiet_skip, true, "PGR3/Renderer",
                    "Renut's fast draw path (#156, A/B 436): a stage's PushFloatConstants call skipped when its last call "
                    "took the all-held exit for the same shader entry and register mask, the replay is still tracked "
                    "and no constant group was written since: that call would push nothing and change nothing (the "
                    "function's entry and its first reads were most of its cost). The same pushes. false: called")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_whole_held_once, true, "PGR3/Renderer",
                    "Renut's whole-buffer geometry (#160, A/B 437): a range WholeRangeHeld already answered in this kick "
                    "interval is not walked again (its answer cannot be yes before kWholeStableFlushes more kicks): a "
                    "buffer written every frame walked its whole range's store cards at each of its draws. The same "
                    "answers. false: walked at every call, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_key_spec_kept, true, "PGR3/Renderer",
                    "Renut's fast draw path (#163, A/B 438): the kept pipeline key's spec words, plain fetches, clip bit "
                    "and fetch spec (two of its lines, read at every draw) compared with the spec answers only when the "
                    "answers were made again since the key was last found to hold them. The same keys. false: compared "
                    "at every draw, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_stencil_noted, false, "PGR3/Renderer",
                    "Renut's fast draw path (#164, A/B 439): a depth target the path marked as stencil-used since the "
                    "surface epoch last moved is not read and marked again at every stencil draw (only a retire clears "
                    "the mark, and it moves the epoch). The same marks. false: at every stencil draw, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_epoch_bucket_prefetch, false, "PGR3/Renderer",
                    "Renut's texture slots (#165, A/B 440): FillTextures' first pass prefetches the two epoch buckets a "
                    "slot answered by its last will be checked against when the binding generation moved since. "
                    "Prefetches only. false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_mesh_history_prefetch, false, "PGR3/Renderer",
                    "Renut's mesh objects (#166, A/B 441): the objects the last frame's mesh probes named are kept in "
                    "their order, and each probe prefetches (to the L2) the object the last frame's probe two places "
                    "later named: a frame's draws come in nearly the last frame's order. Prefetches only. false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_delta_lines_prefetch, false, "PGR3/Renderer",
                    "Renut's queued draws (#167, A/B 442): DeviceForDraw asks for a delta's lines past the six the ring "
                    "prefetched, all at once after its header, before its copies read them in order. Prefetches only. "
                    "false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_ring_release_batched, true, "PGR3/Renderer",
                    "Renut's render ring (#168, A/B 443): the slots the render thread has run are freed eight at a time "
                    "(one release fence, then their sequences stored relaxed) and the rest at the run's end, not by a "
                    "store-release after each item. false: one store-release an item, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_header_history_prefetch, false, "PGR3/Renderer",
                    "Renut's fast draw path (#172, A/B 444): each fast draw's first two texture headers are kept in the "
                    "frame's order, and the headers the last frame's draw two places later kept are prefetched (to the "
                    "L2): #166's way for the header compare. Prefetches only. false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_stream_zva, false, "PGR3/Renderer",
                    "Renut's command stage stream (#173, A/B 445): the render thread takes the stream's next lines as "
                    "zeros (DC ZVA, when the CPU allows it at EL0 with 64-byte blocks) before writing them, instead of "
                    "reading in their old bytes (a chunk is the one the stage on core 3 freed last). Only lines past "
                    "every byte written. false: the stores read each line in, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// pgr3-nx (2026-12-03, the shader round's items 47 and 48; NOT pixel-identical, off by default).
REXCVAR_DEFINE_BOOL(pgr3_cube_half_rate, false, "PGR3/Renderer",
                    "PGR3 (A/B 446): the reflection cube's faces drawn by halves, each update 3 of the 6 by turns, the "
                    "others keeping the last update's image (render/draw.cpp; not pixel-identical: a face's reflection "
                    "is one update older half the time; about half the cube's 3.8 ms of GPU and its 500 draws)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_mblur_half_taps, false, "PGR3/Renderer",
                    "PGR3 (A/B 447): the motion blur (ps_8E42C2E76F489581) takes 5 of its 10 taps, both directions and "
                    "every step once (constant 1420, tools/deko3d_glsl_opt.py mbhalf; not pixel-identical: a coarser "
                    "blur; 1651 -> 1006 instructions, 12 -> 7 fetches)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(pgr3_draw_census, false, "PGR3/Debug",
                    "The per-draw batch's census (gpu/pgr3_draw_batch.h): how many fast draws change no device field "
                    "(#44), could be merged with the draw before (#26), and the kicks and stage priority changes; one "
                    "line every 10 s. A count a draw on the render thread")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace pgr3::draw_batch {

Switches g_switches;
std::atomic<bool> g_ready{false};
uint64_t g_count[kCountCount] = {};

void LatchSwitches() {
  static std::once_flag once;
  std::call_once(once, [] {
    Switches s;
    s.stage_priority = REXCVAR_GET(pgr3_stage_priority);
    s.on[kStagePriority] = s.stage_priority != 0;
    s.on[kKickInStream] = REXCVAR_GET(pgr3_kick_in_stream);
    s.on[kFetch3dOnce] = REXCVAR_GET(pgr3_fetch3d_mask_once);
    s.on[kFillsOffThread] = REXCVAR_GET(pgr3_fills_off_thread);
    s.on[kGiveDeferred] = REXCVAR_GET(pgr3_capture_give_deferred);
    s.on[kMemExportOnce] = REXCVAR_GET(pgr3_memexport_bind_once);
    s.on[kSmaaRetire] = REXCVAR_GET(pgr3_smaa_framebuffer_retire);
    s.on[kPushNoCompare] = REXCVAR_GET(pgr3_push_no_compare);
    s.on[kBoundFetchKeep] = REXCVAR_GET(pgr3_bound_fetch_keep);
    s.on[kNextGeometryPrefetch] = REXCVAR_GET(pgr3_next_geometry_prefetch);
    s.on[kTextureMemoPrefetch] = REXCVAR_GET(pgr3_texture_memo_prefetch);
    s.on[kFetchCopiesOffThread] = REXCVAR_GET(pgr3_fetch_copies_off_thread);
    s.on[kHoldStateMutex] = REXCVAR_GET(pgr3_hold_state_mutex);
    s.on[kMeshProbeLines] = REXCVAR_GET(pgr3_mesh_probe_three_lines);
    s.on[kRingPeek] = REXCVAR_GET(pgr3_ring_peek);
    s.on[kRingPrefetchOff] = REXCVAR_GET(pgr3_ring_prefetch_off);
    s.on[kTextureEpochGroups] = REXCVAR_GET(pgr3_texture_epoch_groups);
    s.on[kSummaryPrefetch] = REXCVAR_GET(pgr3_summary_prefetch);
    s.on[kViewportSkip] = REXCVAR_GET(pgr3_viewport_skip);
    s.on[kMeshTwoChoice] = REXCVAR_GET(pgr3_mesh_two_choice);
    s.on[kRingPrefetchL2] = REXCVAR_GET(pgr3_ring_prefetch_l2);
    s.on[kPushMirrorSkip] = REXCVAR_GET(pgr3_push_mirror_skip);
    s.on[kMeshSlotEarly] = REXCVAR_GET(pgr3_mesh_slot_early);
    s.on[kIndexHeaderEarly] = REXCVAR_GET(pgr3_index_header_early);
    s.on[kRangeKeysEarly] = REXCVAR_GET(pgr3_range_keys_early);
    s.on[kTargetWordsExact] = REXCVAR_GET(pgr3_target_words_exact);
    s.on[kPushQuietSkip] = REXCVAR_GET(pgr3_push_quiet_skip);
    s.on[kWholeHeldOnce] = REXCVAR_GET(pgr3_whole_held_once);
    s.on[kKeySpecKept] = REXCVAR_GET(pgr3_key_spec_kept);
    s.on[kStencilNoted] = REXCVAR_GET(pgr3_stencil_noted);
    s.on[kEpochBucketPrefetch] = REXCVAR_GET(pgr3_epoch_bucket_prefetch);
    s.on[kMeshHistory] = REXCVAR_GET(pgr3_mesh_history_prefetch);
    s.on[kDeltaLines] = REXCVAR_GET(pgr3_delta_lines_prefetch);
    s.on[kRingReleaseBatched] = REXCVAR_GET(pgr3_ring_release_batched);
    s.on[kHeaderHistory] = REXCVAR_GET(pgr3_header_history_prefetch);
    s.on[kStreamZva] = REXCVAR_GET(pgr3_stream_zva);
    s.on[kCubeHalf] = REXCVAR_GET(pgr3_cube_half_rate);
    s.on[kMblurHalf] = REXCVAR_GET(pgr3_mblur_half_taps);
    s.census = REXCVAR_GET(pgr3_draw_census);
    s.fast_slot_prefetch = REXCVAR_GET(pgr3_fast_slot_prefetch);
    g_switches = s;
    g_ready.store(true, std::memory_order_release);
  });
}

const char *AbName(int target) {
  switch (target - kAbBase) {
  case kStagePriority: return "the deko3d command stage above the Audio Worker on core 3 (pgr3_stage_priority, #64)";
  case kKickInStream: return "kick lists ended and submitted by the stage, no drain (pgr3_kick_in_stream, #11)";
  case kFetch3dOnce: return "the tfetch3D slots mask made at shader changes only (pgr3_fetch3d_mask_once, #49)";
  case kFillsOffThread: return "the kick's vertex conversions on the ring cleaner's thread (pgr3_fills_off_thread, #119)";
  case kGiveDeferred: return "capture give-backs sized and sorted by the taking thread (pgr3_capture_give_deferred, #80)";
  case kMemExportOnce: return "the memexport buffer's bind recorded once per list (pgr3_memexport_bind_once, #120)";
  case kSmaaRetire: return "SMAA's target framebuffers kept and retired with the frame (pgr3_smaa_framebuffer_retire, #116)";
  case kPushNoCompare: return "written constant groups pushed without the compare (pgr3_push_no_compare, #84)";
  case kBoundFetchKeep: return "the bound fetch entries kept while their inputs hold (pgr3_bound_fetch_keep, #109)";
  case kNextGeometryPrefetch: return "the next queued draw's mesh object slot prefetched (pgr3_next_geometry_prefetch, #121)";
  case kTextureMemoPrefetch: return "FillTextures' first pass prefetches the texture memo without reading it (pgr3_texture_memo_prefetch, #123)";
  case kFetchCopiesOffThread: return "the kick's fetch data copies on the ring cleaner's thread (pgr3_fetch_copies_off_thread, #124)";
  case kHoldStateMutex: return "State().mutex held across a run of up to 32 locked items (pgr3_hold_state_mutex, #127)";
  case kMeshProbeLines: return "MeshProbeMake prefetches the mesh object's lines 0-2 only (pgr3_mesh_probe_three_lines, #128)";
  case kRingPeek: return "the ring slot two ahead prefetched, the next one peeked relaxed (pgr3_ring_peek, #129)";
  case kRingPrefetchOff: return "no prefetch of the next ring item's capture and delta (pgr3_ring_prefetch_off, #130)";
  case kTextureEpochGroups: return "the slot answers' epoch held by 64 bucket-run counters (pgr3_texture_epoch_groups, #135)";
  case kSummaryPrefetch: return "the kept shaders' summary lines prefetched at the fast path's start (pgr3_summary_prefetch, #138)";
  case kViewportSkip: return "no SetViewport while its inputs and the list's viewport serial hold (pgr3_viewport_skip, #141)";
  case kMeshTwoChoice: return "a mesh object in one of two slots (pgr3_mesh_two_choice, #142)";
  case kRingPrefetchL2: return "the next ring item's lines prefetched to the L2 (pgr3_ring_prefetch_l2, #144)";
  case kPushMirrorSkip: return "pushed groups not copied into the mirror without compares (pgr3_push_mirror_skip, #147)";
  case kMeshSlotEarly: return "the draw's mesh object slot prefetched at the fast path's start (pgr3_mesh_slot_early, #148)";
  case kIndexHeaderEarly: return "an indexed draw's index buffer header prefetched at the fast path's start (pgr3_index_header_early, #150)";
  case kRangeKeysEarly: return "a range draw's stream keys made early and their memo prefetched (pgr3_range_keys_early, #152)";
  case kTargetWordsExact: return "targets gathered again only when their words changed (pgr3_target_words_exact, #154)";
  case kPushQuietSkip: return "a stage's constant push skipped when it would change nothing (pgr3_push_quiet_skip, #156)";
  case kWholeHeldOnce: return "a whole range found written not walked again in the kick interval (pgr3_whole_held_once, #160)";
  case kKeySpecKept: return "the kept key's spec parts compared only after the spec answers were made again (pgr3_key_spec_kept, #163)";
  case kStencilNoted: return "a depth target's stencil mark not read and written again while noted (pgr3_stencil_noted, #164)";
  case kEpochBucketPrefetch: return "FillTextures' first pass prefetches a slot's two epoch buckets (pgr3_epoch_bucket_prefetch, #165)";
  case kMeshHistory: return "the mesh object two probes on, from the last frame's order, prefetched to the L2 (pgr3_mesh_history_prefetch, #166)";
  case kDeltaLines: return "DeviceForDraw asks for the delta's lines past the ring's six at once (pgr3_delta_lines_prefetch, #167)";
  case kRingReleaseBatched: return "the ring's slots freed eight at a time after one fence (pgr3_ring_release_batched, #168)";
  case kHeaderHistory: return "the texture headers two draws on, from the last frame's order, prefetched to the L2 (pgr3_header_history_prefetch, #172)";
  case kStreamZva: return "the command stream's next lines taken as zeros (DC ZVA) before they are written (pgr3_stream_zva, #173)";
  case kCubeHalf: return "the reflection cube's faces drawn by halves, 3 an update (pgr3_cube_half_rate, not exact)";
  case kMblurHalf: return "the motion blur with 5 of its 10 taps (pgr3_mblur_half_taps, not exact)";
  default: return nullptr;
  }
}

std::string Report(double seconds) {
  if (!S().census)
    return {};
  uint64_t c[kCountCount];
  for (uint32_t i = 0; i < kCountCount; ++i) {
    c[i] = g_count[i];
    g_count[i] = 0;
  }
  const double fast = double(std::max<uint64_t>(1, c[kFastDraws]));
  return fmt::format("[pgr3 batch] {:.1f} s: {} fast draws; no field changed {} ({:.1f} %, #44); of them mergeable "
                     "with the draw before {} ({:.1f} %, #26), and with no constant written {} ({:.1f} %); kicks in the "
                     "stage's stream {}, after a drain {} (#11); stage priority changes {} (#64); vertex fills off "
                     "the render thread {}, on it {} (#119); targets gathered again {} ({:.1f} %): their words' fields "
                     "{}, the surface epoch alone {}, the rest {}; targets bound again {} ({:.1f} %): the layout epoch "
                     "alone {}, the framebuffer epoch alone {}",
                     seconds, c[kFastDraws], c[kNoFields], 100.0 * double(c[kNoFields]) / fast, c[kMergeable],
                     100.0 * double(c[kMergeable]) / fast, c[kMergeableNoConst],
                     100.0 * double(c[kMergeableNoConst]) / fast, c[kKicksInStream], c[kKicksDrained],
                     c[kStagePrioritySet], c[kFillsMoved], c[kFillsKept], c[kTargetsGathered],
                     100.0 * double(c[kTargetsGathered]) / fast, c[kTargetsByFields], c[kTargetsByEpoch],
                     c[kTargetsGathered] - c[kTargetsByFields] - c[kTargetsByEpoch], c[kBinds],
                     100.0 * double(c[kBinds]) / fast, c[kBindsByLayout], c[kBindsByFramebuffer]);
}

}  // namespace pgr3::draw_batch
