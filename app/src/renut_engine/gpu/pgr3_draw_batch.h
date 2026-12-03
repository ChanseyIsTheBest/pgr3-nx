/**
 * @file    gpu/pgr3_draw_batch.h
 * @brief   pgr3-nx (2026-12-02, the user: "try and implement all the ideas in one big batch and try and A/B as many as
 *          possible in a single race"): the per-draw batch's switches (one key each, each an in-run A/B target from
 *          kAbBase on: banjo_renut_ab_target / banjo_renut_ab_targets turns one off for a half) and its census
 *          (pgr3_draw_census, off: the conditional ideas' counts, one 10 s line). docs/pgr3-draw-batch.md lists every
 *          idea of the three tables: in this batch, already in the base (and its replacement), or apart.
 */
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "renut_engine/gpu/banjo_renut_tuning.h"

namespace pgr3::draw_batch {

enum Item : uint32_t {
  kStagePriority,  // #64 (A/B 410): the deko3d command stage above the game's Audio Worker on core 3 (pgr3_stage_priority)
  kKickInStream,   // #11 (A/B 411): a kick's list ended and submitted by the stage in stream order (pgr3_kick_in_stream)
  kFetch3dOnce,    // #49 (A/B 412): the tfetch3D slots' mask made at a shader change only (pgr3_fetch3d_mask_once)
  kFillsOffThread, // #119 (A/B 413): the kick's vertex conversions on the ring cleaner's thread (pgr3_fills_off_thread)
  kGiveDeferred,   // #80 (A/B 414): the render thread's capture give-backs sized and sorted by the taking thread
                   //   (pgr3_capture_give_deferred)
  kMemExportOnce,  // #120 (A/B 415): the memexport buffer's bind recorded once per list (pgr3_memexport_bind_once)
  kSmaaRetire,     // #116 (A/B 416): SMAA's target framebuffers kept two and retired with the frame (pgr3_smaa_framebuffer_retire)
  kPushNoCompare,  // #84 (A/B 417): written constant groups pushed without the compare (pgr3_push_no_compare)
  kBoundFetchKeep, // #109 (A/B 418): the bound fetch entries kept while nothing they come from changed (pgr3_bound_fetch_keep)
  kNextGeometryPrefetch,  // #121 (A/B 419): the next queued draw's mesh object slot prefetched (pgr3_next_geometry_prefetch)
  kTextureMemoPrefetch,   // #123 (A/B 420): FillTextures' first pass prefetches the memo, no compare (pgr3_texture_memo_prefetch)
  kFetchCopiesOffThread,  // #124 (A/B 421): the kick's fetch data copies on the ring cleaner's thread (pgr3_fetch_copies_off_thread)
  kHoldStateMutex,        // #127 (A/B 422): State().mutex held across a run of locked ring items (pgr3_hold_state_mutex)
  kMeshProbeLines,        // #128 (A/B 423): MeshProbeMake prefetches the entry's lines 0-2 only (pgr3_mesh_probe_three_lines)
  kRingPeek,              // #129 (A/B 424): the ring slot two ahead prefetched, the next one peeked relaxed (pgr3_ring_peek)
  kRingPrefetchOff,       // #130 (A/B 425): no prefetch of the next item's capture and delta (pgr3_ring_prefetch_off)
  kTextureEpochGroups,    // #135 (A/B 426): the slot answers' epoch held by 64 bucket-run counters (pgr3_texture_epoch_groups)
  kSummaryPrefetch,       // #138 (A/B 427): the kept shaders' summary lines prefetched at the fast path's start (pgr3_summary_prefetch)
  kViewportSkip,          // #141 (A/B 428): no SetViewport while its inputs and the list's viewport serial hold (pgr3_viewport_skip)
  kMeshTwoChoice,         // #142 (A/B 429): a mesh object in one of two slots (pgr3_mesh_two_choice)
  kRingPrefetchL2,        // #144 (A/B 430): the next ring item's lines prefetched to the L2 (pgr3_ring_prefetch_l2)
  kPushMirrorSkip,        // #147 (A/B 431): pushed groups' mirror not written without compares (pgr3_push_mirror_skip)
  kMeshSlotEarly,         // #148 (A/B 432): the draw's mesh object slot prefetched at the fast path's start (pgr3_mesh_slot_early)
  kIndexHeaderEarly,      // #150 (A/B 433): an indexed draw's index buffer header prefetched there too (pgr3_index_header_early)
  kRangeKeysEarly,        // #152 (A/B 434): a range draw's stream keys made early, memo prefetched (pgr3_range_keys_early)
  kTargetWordsExact,      // #154 (A/B 435): targets gathered again only when their words changed (pgr3_target_words_exact)
  kPushQuietSkip,         // #156 (A/B 436): a stage's constant push skipped when it would change nothing (pgr3_push_quiet_skip)
  kWholeHeldOnce,         // #160 (A/B 437): a whole range found written not walked again in the interval (pgr3_whole_held_once)
  kKeySpecKept,           // #163 (A/B 438): the kept key's spec parts compared only after the answers were made again (pgr3_key_spec_kept)
  kStencilNoted,          // #164 (A/B 439): a noted depth target's stencil mark not read and written again (pgr3_stencil_noted)
  kEpochBucketPrefetch,   // #165 (A/B 440): FillTextures' first pass prefetches the slot's two epoch buckets (pgr3_epoch_bucket_prefetch)
  kMeshHistory,           // #166 (A/B 441): the mesh object two probes on, from the last frame's order, prefetched (pgr3_mesh_history_prefetch)
  kDeltaLines,            // #167 (A/B 442): DeviceForDraw asks for the delta's lines past the ring's six at once (pgr3_delta_lines_prefetch)
  kRingReleaseBatched,    // #168 (A/B 443): the ring's slots freed eight at a time after one fence (pgr3_ring_release_batched)
  kHeaderHistory,         // #172 (A/B 444): the texture headers two draws on, from the last frame's order, prefetched (pgr3_header_history_prefetch)
  kStreamZva,             // #173 (A/B 445): the command stream's next lines taken as zeros (DC ZVA) before they are written (pgr3_stream_zva)
  // pgr3-nx (2026-12-03, the shader round's item 47; NOT pixel-identical, off by default). (A/B 447, the motion blur's
  // High in the off half, is pgr3_motion_blur's, render/draw.cpp: a live setting, not a latched switch.)
  kCubeHalf,              // A/B 446: the reflection cube's faces drawn by halves, 3 an update by turns (pgr3_cube_half_rate)
  kItemCount
};
// The port's own A/B numbers (256-511; 401 is pgr3_resolve_layer_draw's): 410 + the item.
constexpr int kAbBase = 410;

struct Switches {
  bool on[kItemCount] = {};
  int stage_priority = 0;  // kStagePriority's priority (0: the key off)
  bool census = false;
  // pgr3_fast_slot_prefetch: the fast path's texture-slot, header and pipeline-entry prefetches (banjo-nx's A/B 178),
  // off for PGR3: con63_batch1 measured them +2.4 % render thread (0 of 5 windows lower).
  bool fast_slot_prefetch = false;
};
extern Switches g_switches;
extern std::atomic<bool> g_ready;
[[gnu::cold, gnu::noinline]] void LatchSwitches();

[[gnu::always_inline]] inline const Switches &S() {
  if (!g_ready.load(std::memory_order_relaxed)) [[unlikely]]
    LatchSwitches();
  return g_switches;
}
// The key and the A/B half, on the render thread (the half's plain word).
[[gnu::always_inline]] inline bool On(Item i) {
  return S().on[i] && banjo::renut_gpu::g_ab_off_plain != kAbBase + int(i);
}
// The same from any other thread (the half's atomic word).
[[gnu::always_inline]] inline bool OnAnyThread(Item i) {
  return S().on[i] && banjo::renut_gpu::g_ab_off.load(std::memory_order_relaxed) != kAbBase + int(i);
}
// The A/B target's name for the [renut A/B] lines (nullptr: not one of these).
const char *AbName(int target);

// The census (pgr3_draw_census). One thread writes each count (the render thread), the report reads and clears them.
enum Count : uint32_t {
  kFastDraws,         // fast-path draws
  kNoFields,          // #44: of them, no device field changed since the draw before (the constants and the call)
  kMergeable,         // #26: of those, the same primitive, index buffer and base as the draw before and indices that
                      //   continue its range (one GPU draw could take both), instancing off
  kMergeableNoConst,  // #26: of those, no float constant group written since the draw before either
  kKicksInStream,     // #11: kick lists ended in the stage's stream (no render-thread drain)
  kKicksDrained,      // #11: kick lists ended after a drain (the item off, or the list not the stage's)
  kStagePrioritySet,  // #64: the stage's priority changes made (one at each half switch)
  kFillsMoved,        // #119: vertex fills converted on the ring cleaner's thread
  kFillsKept,         // #119: vertex fills converted on the render thread (the item off, held exports, verify)
  kTargetsGathered,   // fast draws that gathered their targets again (targets_changed)
  kTargetsByFields,   //   of them: the targets' words changed (kFieldTargets)
  kTargetsByEpoch,    //   of them: only the surface epoch moved
  kBinds,             // fast draws that bound their targets again (BindTargets)
  kBindsByLayout,     //   of them: only the layout epoch moved (a texture or surface transition anywhere)
  kBindsByFramebuffer,//   of them: only the framebuffer epoch moved
  kCountCount
};
extern uint64_t g_count[kCountCount];
[[gnu::always_inline]] inline void Add(Count c, uint64_t v = 1) {
  if (S().census) [[unlikely]]
    g_count[c] += v;
}
// The 10 s line ("" with the census off); resets the counts.
std::string Report(double seconds);

}  // namespace pgr3::draw_batch
