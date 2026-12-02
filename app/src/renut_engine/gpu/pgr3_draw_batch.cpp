// pgr3-nx (2026-12-02): the per-draw batch's keys, latch, A/B names and census line (gpu/pgr3_draw_batch.h).

#include "renut_engine/gpu/pgr3_draw_batch.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <algorithm>
#include <mutex>

REXCVAR_DEFINE_INT32(pgr3_stage_priority, 0x2A, "PGR3/Renderer",
                     "deko3d command stage (#64, A/B 410): its priority on core 3, above the game's Audio Worker there "
                     "(0x2B; the stage's own key, banjo_deko3d_command_stage_priority, puts it at 0x2E below it). The "
                     "render thread waits for the stage at each kick and present: the London race 2.6 ms a frame. 0: "
                     "banjo_deko3d_command_stage_priority as before. Scheduling only")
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
    s.census = REXCVAR_GET(pgr3_draw_census);
    g_switches = s;
    g_ready.store(true, std::memory_order_release);
  });
}

const char *AbName(int target) {
  switch (target - kAbBase) {
  case kStagePriority: return "the deko3d command stage above the Audio Worker on core 3 (pgr3_stage_priority, #64)";
  case kKickInStream: return "kick lists ended and submitted by the stage, no drain (pgr3_kick_in_stream, #11)";
  case kFetch3dOnce: return "the tfetch3D slots mask made at shader changes only (pgr3_fetch3d_mask_once, #49)";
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
                     "stage's stream {}, after a drain {} (#11); stage priority changes {} (#64)",
                     seconds, c[kFastDraws], c[kNoFields], 100.0 * double(c[kNoFields]) / fast, c[kMergeable],
                     100.0 * double(c[kMergeable]) / fast, c[kMergeableNoConst],
                     100.0 * double(c[kMergeableNoConst]) / fast, c[kKicksInStream], c[kKicksDrained],
                     c[kStagePrioritySet]);
}

}  // namespace pgr3::draw_batch
