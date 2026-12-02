// pgr3-nx (2026-12-02, the user: "Hunt please"): a heap quarantine, to find what writes into memory after it is freed
// (the XMA worker's crash: FFmpeg's small blocks found overwritten after the race's load; docs/pgr3-notes.md).
//
// A DIAGNOSTIC, linked only with -DPGR3_HEAP_QUARANTINE=ON (app/CMakeLists.txt: --wrap=free,--wrap=realloc) and active
// only with pgr3_heap_quarantine = true in the toml. Then:
//   - every free() of a block of up to 4 KB holds the block back instead of returning it: the whole block is filled with
//     a poison word and kept, with who freed it (the caller's return address and up to three more from the frame chain)
//     and when, in a ring of up to pgr3_heap_quarantine_mb MB (and 256K blocks); the oldest go back to newlib when it
//     is full, checked first. A thread checks the held blocks over and over (a slice every 20 ms): a word that is no
//     longer the poison is a write after free, logged ("[heapq] write after free") with the block, who freed it, how
//     long before, and the words written;
//   - free() and realloc() are checked: a pointer inside the small-block arena (blur_small_alloc.cpp: a block from
//     operator new, which newlib's free would link into its lists as garbage), one not 16-aligned, or one already held
//     (a double free) is logged with the caller's stack and not handed to newlib.
// Return addresses are logged as image offsets (addr2line -e the build's ELF). Nothing is logged from inside free():
// reports go to a fixed table, printed by a thread of their own. Off: free and realloc go straight to newlib.

#include <malloc.h>
#include <switch.h>

#include <rex/cvar.h>
#include <rex/logging.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>

REXCVAR_DEFINE_BOOL(pgr3_heap_quarantine, false, "PGR3/Debug",
                    "Diagnostic (a build with -DPGR3_HEAP_QUARANTINE=ON): freed blocks up to 4 KB held poisoned and "
                    "checked for writes after free; free()/realloc() of arena, misaligned or held blocks logged")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(pgr3_heap_quarantine_mb, 48, "PGR3/Debug", "pgr3_heap_quarantine: MB of freed blocks held at most")
    .range(4, 512)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

extern "C" {
void __real_free(void* p);
void* __real_realloc(void* p, size_t n);
extern char _start;  // the image base (blur_small_alloc.cpp's census uses it: libnx's __start__ is an absolute 0)
}
namespace blur::small_alloc {
void ArenaRange(uintptr_t* begin, uintptr_t* end);
}

namespace {

constexpr uint64_t kPoison = 0xF5EEF5EEF5EEF5EEull;
constexpr size_t kMaxBlock = 4096;
constexpr uint32_t kRing = 1u << 18;
constexpr uint32_t kReports = 96;

struct Held {
  uint64_t* p;
  uint32_t words;
  uint32_t reported;
  uint64_t tick;
  uint64_t pc[4];
};

enum Kind : uint32_t { kWriteAfterFree = 1, kFreeArena, kFreeMisaligned, kDoubleFree, kReallocArena, kEvicted };

struct Report {
  uint32_t kind;
  uint32_t words;
  uint32_t changed;
  uint64_t ptr;
  uint64_t free_tick, seen_tick;
  uint64_t pc[4];      // who freed it (kWriteAfterFree, kEvicted) or the bad call's stack
  uint16_t at[8];      // the first changed words' indexes
  uint64_t val[8];     // and their values
};

std::atomic<bool> g_on{false};
Mutex g_mutex;  // libnx's (no allocation); guards the ring
Held* g_ring = nullptr;
uint32_t g_first = 0, g_count = 0;  // the oldest held entry, the number held
uint64_t g_bytes = 0, g_max_bytes = 0;
uint32_t g_scan = 0;                // the scanner's next position (counted from g_first)
uintptr_t g_arena_begin = 0, g_arena_end = 0;
Report g_reports[kReports];
std::atomic<uint32_t> g_report_n{0};
std::atomic<uint64_t> g_held_total{0}, g_evicted_total{0}, g_passed_total{0};

inline uint64_t Tick() { return armGetSystemTick(); }
inline uint64_t TicksToMs(uint64_t t) { return t / 19200; }  // the system tick is 19.2 MHz

[[gnu::always_inline]] inline void Stack(uint64_t* pc, uint64_t ra, const uint64_t* fp) {
  pc[0] = ra;
  for (int i = 1; i < 4; ++i) {
    const uint64_t* next = fp ? reinterpret_cast<const uint64_t*>(fp[0]) : nullptr;
    if (!next || (reinterpret_cast<uintptr_t>(next) & 15) || next <= fp ||
        reinterpret_cast<uintptr_t>(next) - reinterpret_cast<uintptr_t>(fp) > (1u << 20)) {
      for (; i < 4; ++i) pc[i] = 0;
      return;
    }
    fp = next;
    pc[i] = fp[1];
  }
}

Report* NewReport(uint32_t kind) {
  const uint32_t n = g_report_n.load(std::memory_order_relaxed);
  if (n >= kReports) return nullptr;
  const uint32_t slot = g_report_n.fetch_add(1, std::memory_order_acq_rel);
  if (slot >= kReports) return nullptr;
  Report* r = &g_reports[slot];
  r->kind = 0;  // (published below, last)
  r->changed = 0;
  return r;
}
inline void Publish(Report* r, uint32_t kind) { __atomic_store_n(&r->kind, kind, __ATOMIC_RELEASE); }

// A held block's words against the poison; a report for the first time any differs.
void CheckHeld(Held& h, uint32_t kind) {
  if (h.reported) return;
  uint32_t changed = 0;
  Report* r = nullptr;
  for (uint32_t i = 0; i < h.words; ++i) {
    if (h.p[i] == kPoison) [[likely]] continue;
    if (!r) {
      r = NewReport(kind);
      if (!r) break;
      r->words = h.words;
      r->ptr = reinterpret_cast<uint64_t>(h.p);
      r->free_tick = h.tick;
      r->seen_tick = Tick();
      std::memcpy(r->pc, h.pc, sizeof(r->pc));
    }
    if (changed < 8) {
      r->at[changed] = uint16_t(i);
      r->val[changed] = h.p[i];
    }
    ++changed;
  }
  if (r) {
    r->changed = changed;
    Publish(r, kind);
  }
  if (changed) h.reported = 1;
}

void ReportCall(uint32_t kind, const void* p, uint64_t ra, const uint64_t* fp) {
  Report* r = NewReport(kind);
  if (!r) return;
  r->words = 0;
  r->ptr = reinterpret_cast<uint64_t>(p);
  r->free_tick = r->seen_tick = Tick();
  Stack(r->pc, ra, fp);
  Publish(r, kind);
}

inline bool InArena(uintptr_t a) { return g_arena_begin && a >= g_arena_begin && a < g_arena_end; }

[[gnu::noinline]] void FreeImpl(void* p, uint64_t ra, const uint64_t* fp) {
  const uintptr_t a = reinterpret_cast<uintptr_t>(p);
  if (InArena(a)) {
    ReportCall(kFreeArena, p, ra, fp);  // not handed to newlib (it would corrupt its lists): leaked
    return;
  }
  if (a & 15) {
    ReportCall(kFreeMisaligned, p, ra, fp);
    return;
  }
  const size_t usable = malloc_usable_size(p);
  if (usable < 16 || usable > kMaxBlock) {
    g_passed_total.fetch_add(1, std::memory_order_relaxed);
    __real_free(p);
    return;
  }
  uint64_t* const w = static_cast<uint64_t*>(p);
  const uint32_t words = uint32_t(usable / 8);
  if (w[0] == kPoison && w[1] == kPoison && w[words - 1] == kPoison) {
    ReportCall(kDoubleFree, p, ra, fp);  // (most likely a block already held; left as it is)
    return;
  }
  Held h;
  h.p = w;
  h.words = words;
  h.reported = 0;
  h.tick = Tick();
  Stack(h.pc, ra, fp);
  for (uint32_t i = 0; i < words; ++i) w[i] = kPoison;
  void* out[8];
  uint32_t n_out = 0;
  mutexLock(&g_mutex);
  while ((g_count == kRing || g_bytes + usable > g_max_bytes) && g_count && n_out < 8) {
    Held& old = g_ring[g_first];
    CheckHeld(old, kEvicted);
    out[n_out++] = old.p;
    g_bytes -= uint64_t(old.words) * 8;
    g_first = (g_first + 1) % kRing;
    --g_count;
    if (g_scan) --g_scan;
  }
  if (g_count < kRing) {
    g_ring[(g_first + g_count) % kRing] = h;
    ++g_count;
    g_bytes += usable;
    mutexUnlock(&g_mutex);
    g_held_total.fetch_add(1, std::memory_order_relaxed);
  } else {
    mutexUnlock(&g_mutex);
    __real_free(p);  // (eight evictions did not make room: not held)
  }
  for (uint32_t i = 0; i < n_out; ++i) __real_free(out[i]);
  g_evicted_total.fetch_add(n_out, std::memory_order_relaxed);
}

std::string Where(uint64_t pc) {
  const uint64_t base = reinterpret_cast<uint64_t>(&_start);
  if (!pc) return "-";
  if (pc >= base && pc - base < (uint64_t(256) << 20)) return fmt::format("image+0x{:x}", pc - base);
  return fmt::format("0x{:x}", pc);
}

void ScannerMain() {
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    mutexLock(&g_mutex);
    // 64K words (512 KB) a slice at most: the whole ring about every 2 s at 48 MB.
    int64_t budget = 65536;
    while (budget > 0 && g_count) {
      if (g_scan >= g_count) g_scan = 0;
      Held& h = g_ring[(g_first + g_scan) % kRing];
      CheckHeld(h, kWriteAfterFree);
      budget -= h.words;
      ++g_scan;
    }
    mutexUnlock(&g_mutex);
  }
}

void ReporterMain() {
  static const char* const kNames[] = {"?", "write after free", "free() of an arena block", "free() of a misaligned pointer",
                                       "double free", "realloc() of an arena block", "write after free (found at eviction)"};
  uint32_t printed = 0;
  auto last_summary = std::chrono::steady_clock::now();
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    while (printed < std::min<uint32_t>(g_report_n.load(std::memory_order_acquire), kReports)) {
      Report& r = g_reports[printed];
      const uint32_t kind = __atomic_load_n(&r.kind, __ATOMIC_ACQUIRE);
      if (!kind) break;  // (still being written)
      ++printed;
      std::string words;
      for (uint32_t i = 0; i < std::min<uint32_t>(r.changed, 8); ++i)
        words += fmt::format(" +{}: {:016X}", uint32_t(r.at[i]) * 8, r.val[i]);
      const uint64_t ago = TicksToMs(r.seen_tick - r.free_tick);
      REXLOG_WARN("[heapq] {}: block 0x{:x} ({} bytes), {} by {} < {} < {} < {}{}{}", kNames[kind < 7 ? kind : 0], r.ptr,
                  r.words * 8,
                  kind == kWriteAfterFree || kind == kEvicted ? fmt::format("freed {} ms before it was seen", ago)
                                                              : std::string("called"),
                  Where(r.pc[0]), Where(r.pc[1]), Where(r.pc[2]), Where(r.pc[3]),
                  r.changed ? fmt::format("; {} words written:", r.changed) : std::string(), words);
    }
    if (std::chrono::steady_clock::now() - last_summary >= std::chrono::seconds(30)) {
      last_summary = std::chrono::steady_clock::now();
      mutexLock(&g_mutex);
      const uint32_t count = g_count;
      const uint64_t bytes = g_bytes;
      mutexUnlock(&g_mutex);
      REXLOG_INFO("[heapq] {} blocks held ({:.1f} MB); since the start {} held, {} returned, {} passed (over 4 KB); {} "
                  "reports",
                  count, double(bytes) / 1048576.0, g_held_total.load(), g_evicted_total.load(), g_passed_total.load(),
                  std::min<uint32_t>(g_report_n.load(), kReports));
    }
  }
}

}  // namespace

extern "C" {

[[gnu::noinline]] void __wrap_free(void* p) {
  if (!p) return;
  if (!g_on.load(std::memory_order_relaxed)) {
    __real_free(p);
    return;
  }
  FreeImpl(p, reinterpret_cast<uint64_t>(__builtin_return_address(0)),
           static_cast<const uint64_t*>(__builtin_frame_address(0)));
}

[[gnu::noinline]] void* __wrap_realloc(void* p, size_t n) {
  if (p && g_on.load(std::memory_order_relaxed) && InArena(reinterpret_cast<uintptr_t>(p))) {
    ReportCall(kReallocArena, p, reinterpret_cast<uint64_t>(__builtin_return_address(0)),
               static_cast<const uint64_t*>(__builtin_frame_address(0)));
    // As newlib would have, without touching its lists: a new block with what the old one can hold (512 at most).
    void* q = __real_realloc(nullptr, n);
    if (q) std::memcpy(q, p, n < 512 ? n : 512);
    return q;
  }
  return __real_realloc(p, n);
}

void Pgr3HeapQuarantineStart() {
  if (!REXCVAR_GET(pgr3_heap_quarantine) || g_on.load()) return;
  mutexInit(&g_mutex);
  g_ring = static_cast<Held*>(__real_realloc(nullptr, sizeof(Held) * kRing));
  if (!g_ring) {
    REXLOG_WARN("[heapq] no memory for the ring: off");
    return;
  }
  g_max_bytes = uint64_t(REXCVAR_GET(pgr3_heap_quarantine_mb)) << 20;
  blur::small_alloc::ArenaRange(&g_arena_begin, &g_arena_end);
  // Kept, never joined or detached (devkitA64's std::thread::detach throws: blur_small_alloc.cpp's note).
  new std::thread(ScannerMain);
  new std::thread(ReporterMain);
  g_on.store(true, std::memory_order_release);
  REXLOG_INFO("[heapq] on: freed blocks up to {} bytes held, {} MB at most; arena 0x{:x}-0x{:x}; image base 0x{:x}",
              kMaxBlock, g_max_bytes >> 20, g_arena_begin, g_arena_end, reinterpret_cast<uint64_t>(&_start));
}

}  // extern "C"
