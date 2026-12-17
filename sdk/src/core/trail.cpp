// renut-ultimate (2026-12-14, port 779): the trail's helper thread. rex/trail.h says what it is for; here is who gets a trail and how the
// helper spends its time.
//
// Who: every game thread is known from its start to its end, and the helper follows the ones that use the most time
// (memory_trail_threads of them, looked at again every second). No game has to name its threads. A thread without a trail tests a
// null pointer at each visit and goes on.
//
// The helper's time: it sleeps memory_trail_look_us between two looks, and longer while nothing is written; it never spins. It has the lowest
// priority an application may give, on the cores the game's threads run on: but those have the same one as a rule, so it takes turns with
// them and its time is not for nothing. What the console said (2026-12-15, Beautiful Katamari at normal clocks, port 790): three threads and a
// look every 50 microseconds 18.2 % of a core, two and 100 us 16.1 %, the main thread -9.3 % both times. 40 % of that was one load that
// missed the L1 (rex/trail.h, kEarly and recent_): 13.2 % since port 791. So: the two busiest threads, every 100 us, and 1,500 visits ahead, as a later look wants more of them.
#include <rex/trail.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#if defined(__SWITCH__)
#include <switch.h>

#include <malloc.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <utility>

#include "threading_switch.h"

extern "C" void RexSwitchPerfSetThreadName(uint32_t handle, const char* name) __attribute__((weak));  // sdk/src/ui/switch_perf.cpp
#endif

REXCVAR_DEFINE_BOOL(memory_trail, true, "Memory",
                    "Switch: a helper thread on a free core fetches the busiest game threads' memory ahead of them, by the order "
                    "their objects had a frame ago (rex/trail.h; only where the game's rules have `trail` loads). false: none")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(memory_trail_threads, 2, "Memory",
                     "Switch: how many game threads memory_trail follows at a time, the busiest ones (1-6; 512 KB each)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(memory_trail_ahead, 1500, "Memory",
                     "Switch: how many visits ahead memory_trail asks (16-4096)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(memory_trail_lines, 2000, "Memory",
                     "Switch: how many lines memory_trail may have asked for that the game has not come to yet (64-8192): an object brings "
                     "up to fifteen, and the L2 the game has is some 12,000")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(memory_trail_look_us, 100, "Memory",
                     "Switch: memory_trail's sleep between two looks, in microseconds (2-1000; four times as long while its threads "
                     "write nothing)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(memory_trail_cores, 0, "Memory",
                     "Switch: the cores memory_trail's helper may run on, a mask (0: all the game's)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace rex::trail {

#if defined(__SWITCH__)
namespace {

constexpr int kMostThreads = 64, kMostTrails = 6;

struct GameThread {
  PPCContext* ctx = nullptr;
  Handle handle = 0;
  u64 ticks = 0;     // its CPU time at the last look
  double share = 0;  // of a core, over some seconds
  int trail = -1;
  char name[32]{};
};
struct One {
  Follower follower;
  uint32_t* ring = nullptr;
  std::atomic<PPCContext*> ctx{nullptr};  // whose trail it is
  std::atomic<bool> looked{false};        // the helper is at it: the context must not go
  std::atomic<bool> follow{false};
  Follower::Counts said;
};

std::mutex g_mutex;  // g_threads, and which trail is whose
GameThread g_threads[kMostThreads];
One* g_trails[kMostTrails]{};
const uint8_t* g_base = nullptr;
Thread g_helper;
bool g_started = false;
constinit std::atomic<bool> g_game_writes{false};
constinit const Fan* g_fans = nullptr;  // set before any game thread starts
constinit uint32_t g_fan_rows = 0;

double Weight(const GameThread& t) {
  return t.share * (t.trail >= 0 && g_trails[t.trail]->follow.load(std::memory_order_relaxed) ? 1.33 : 1.0);
}

void Ask(uint32_t line) {
  const uint32_t ea = line << 6;
  const uint8_t* host = g_base + ea + (ea >= 0xE0000000u ? 0x1000u : 0u);  // the view at 0xE0000000 lies 4 KB further on
  __asm__ __volatile__("prfm pldl2keep, [%0]" : : "r"(host));
}

// Once a second: the helper follows the busiest threads (over some seconds: a game's start is not its play), and one that is
// followed for the first time gets its ring. A thread that is not followed any more keeps it, and goes on writing: nobody but the thread
// itself can stop that safely, and it may be among the busiest again.
void Choose(u64 passed) {
  std::lock_guard lock(g_mutex);
  const int most = std::clamp(int(REXCVAR_GET(memory_trail_threads)), 1, kMostTrails);
  GameThread* best[kMostTrails]{};  // the busiest, the first the most
  for (GameThread& t : g_threads) {
    if (!t.ctx) continue;
    u64 ticks = 0;
    if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, t.handle, u64(-1)))) ticks = t.ticks;
    const double now = t.ticks && passed ? double(ticks - t.ticks) / double(passed) : 0;
    t.share = 0.75 * t.share + 0.25 * now;
    t.ticks = ticks;
    if (t.share < 0.03) continue;
    GameThread* in = &t;
    for (int k = 0; k < most && in; ++k)  // (a thread that is followed has to be beaten by a third)
      if (!best[k] || Weight(*in) > Weight(*best[k])) std::swap(in, best[k]);
  }
  for (GameThread& t : g_threads)
    if (t.ctx && t.trail >= 0) g_trails[t.trail]->follow.store(false, std::memory_order_relaxed);
  for (GameThread* t : best) {
    if (!t) continue;
    if (t->trail < 0) {
      int k = 0;
      while (k < kMostTrails && g_trails[k] && g_trails[k]->ctx.load(std::memory_order_relaxed)) ++k;
      if (k == kMostTrails) continue;
      if (!g_trails[k]) {
        One* one = new (std::nothrow) One;
        uint32_t* ring = one ? static_cast<uint32_t*>(memalign(kSize * 4, kSize * 4)) : nullptr;  // (the writer wraps by its low bits)
        if (!ring) {
          delete one;
          continue;
        }
        one->ring = ring;
        g_trails[k] = one;
      }
      One& one = *g_trails[k];
      std::memset(one.ring, 0, kSize * 4);
      // Made again where it lies: it has 96 KB, and assigned from a new one it was first built on this thread's stack (port 787's first build ended there).
      std::destroy_at(&one.follower);
      ::new (static_cast<void*>(&one.follower)) Follower();
      one.follower.ahead = uint32_t(std::clamp(int(REXCVAR_GET(memory_trail_ahead)), 16, 4096));
      one.follower.lines = uint32_t(std::clamp(int(REXCVAR_GET(memory_trail_lines)), 64, 8192));
      one.follower.fans = g_fans;
      one.follower.rows = g_fan_rows;
      one.follower.Start(one.ring);
      one.said = {};
      t->trail = k;
      std::atomic_ref<uint32_t*>(t->ctx->trail).store(one.ring, std::memory_order_release);
      one.ctx.store(t->ctx, std::memory_order_release);
      REXLOG_INFO("[trail] {} ({:.0f} % of a core) gets a trail: its memory is fetched ahead of it by the order of its last round", t->name,
                  100.0 * t->share);
    }
    g_trails[t->trail]->follow.store(true, std::memory_order_relaxed);
  }
}

void Say() {
  std::lock_guard lock(g_mutex);
  for (const GameThread& t : g_threads) {
    if (!t.ctx || t.trail < 0) continue;
    One& one = *g_trails[t.trail];
    const Follower::Counts c = one.follower.counts, o = one.said;
    one.said = c;
    const double n = double(c.entries - o.entries);
    if (n <= 0) continue;
    REXLOG_INFO("[trail] {}: {:.0f} K visits a second, {:.1f} % as the last time, {:.1f} % found again, {:.1f} % new; {:.0f} K lines asked for a second",
                t.name, n / 30e3, 100.0 * double(c.same - o.same) / n, 100.0 * double(c.found - o.found) / n,
                100.0 * double(c.lost - o.lost) / n, double(c.asked - o.asked) / 30e3);
  }
}

void Main(void*) {
  if (RexSwitchPerfSetThreadName) RexSwitchPerfSetThreadName(threadGetCurHandle(), "trail helper");
  const u64 second = armGetSystemTickFreq(), quiet = second / 2000;  // 500 us
  const s64 sleep = s64(std::clamp(int(REXCVAR_GET(memory_trail_look_us)), 2, 1000)) * 1000;
  u64 worked = armGetSystemTick(), chosen = worked, said = worked;
  for (;;) {
    uint32_t took = 0;
    bool more = false;
    for (One* one : g_trails) {
      if (!one || !one->follow.load(std::memory_order_relaxed)) continue;
      one->looked.store(true, std::memory_order_seq_cst);
      if (PPCContext* ctx = one->ctx.load(std::memory_order_seq_cst)) {
        const uint32_t* at = std::atomic_ref<uint32_t*>(ctx->trail).load(std::memory_order_acquire);
        if (at) {
          const uint32_t end = uint32_t(at - one->ring) & kMask;
          bool left = false;
          const uint32_t n = one->follower.Step(end, 1024, 256, Ask, &left);
          // the ring's lines it will write next, into the L2 to be written: no trip to the memory for them
          for (uint32_t k = 0; k < n; k += 16) __asm__ __volatile__("prfm pstl2keep, [%0]" : : "r"(&one->ring[(end + 256 + k) & kMask]));
          took += n;
          more |= left;
        }
      }
      one->looked.store(false, std::memory_order_release);
    }
    const u64 now = armGetSystemTick();
    if (took || more) worked = now;
    if (more) continue;
    if (now - chosen >= second) {
      Choose(now - chosen);
      chosen = now;
      if (now - said >= 30 * second) {
        Say();
        said = now;
      }
    }
    // Nothing written for half a millisecond: the thread waits for something. For a twentieth of a second: a menu, a loading screen.
    const u64 still = now - worked;
    svcSleepThread(still < quiet ? sleep : still < 100 * quiet ? 4 * sleep : std::max<s64>(4 * sleep, 1000000));
  }
}

}  // namespace

void ThreadStarts(PPCContext* ctx, const char* name, const uint8_t* base) {
  if (!g_game_writes.load(std::memory_order_relaxed) || !REXCVAR_GET(memory_trail)) return;
  std::lock_guard lock(g_mutex);
  g_base = base;
  for (GameThread& t : g_threads) {
    if (t.ctx) continue;
    t = {};
    t.ctx = ctx;
    t.handle = threadGetCurHandle();
    std::strncpy(t.name, name ? name : "?", sizeof(t.name) - 1);
    break;
  }
  if (g_started) return;
  g_started = true;
  if (R_FAILED(threadCreate(&g_helper, Main, nullptr, nullptr, 0x10000, 0x3B, -2))) {
    REXLOG_WARN("[trail] no helper thread: the game runs without it");
    return;
  }
  const unsigned cores = unsigned(REXCVAR_GET(memory_trail_cores)) & RexSwitchProcessCoreMask();
  svcSetThreadCoreMask(g_helper.handle, -1, cores ? cores : RexSwitchAppCoreMask());
  threadStart(&g_helper);
}

void GameWrites(const Fan* fans, uint32_t rows) {
  g_fans = fans, g_fan_rows = fans ? std::min(rows, 4 * Fan::kMost) : 0;
  g_game_writes.store(true, std::memory_order_relaxed);
}

void ThreadEnds(PPCContext* ctx) {
  std::lock_guard lock(g_mutex);
  for (GameThread& t : g_threads) {
    if (t.ctx != ctx) continue;
    std::atomic_ref<uint32_t*>(ctx->trail).store(nullptr, std::memory_order_release);  // (this thread's own: nothing is written after it)
    if (t.trail >= 0) {
      One& one = *g_trails[t.trail];
      one.ctx.store(nullptr, std::memory_order_seq_cst);
      one.follow.store(false, std::memory_order_relaxed);
      while (one.looked.load(std::memory_order_seq_cst)) svcSleepThread(50000);  // (it has the lowest priority: not a spin)
    }
    t = {};
  }
}

#else

void ThreadStarts(PPCContext*, const char*, const uint8_t*) {}
void ThreadEnds(PPCContext*) {}
void GameWrites(const Fan*, uint32_t) {}

#endif

}  // namespace rex::trail
