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
                     "the render thread {}, on it {} (#119)",
                     seconds, c[kFastDraws], c[kNoFields], 100.0 * double(c[kNoFields]) / fast, c[kMergeable],
                     100.0 * double(c[kMergeable]) / fast, c[kMergeableNoConst],
                     100.0 * double(c[kMergeableNoConst]) / fast, c[kKicksInStream], c[kKicksDrained],
                     c[kStagePrioritySet], c[kFillsMoved], c[kFillsKept]);
}

}  // namespace pgr3::draw_batch
