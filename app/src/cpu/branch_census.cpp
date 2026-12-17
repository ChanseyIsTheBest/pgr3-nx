// pgr3-nx (2026-12-15, the user: "spend your effort here": the loads whose value a branch waits for): the branch census (CMake
// RENUT_BRANCH_CENSUS, a PC census build, with tools/branch_census.py over the generated code first). Every conditional branch of
// the game's own code, and every jump through a table, goes through models of a branch predictor, counted per guest instruction:
// which branches a processor guesses wrong, and how often. The Switch's counters are closed to programs (PMUSERENR_EL0 is 0), so
// this is where such numbers can come from.
//
// The models, one set a thread (a core's predictor sees one thread at a time):
//   - two bits a branch, by its address alone (16,384 counters): what a branch does most of the time;
//   - the same counters picked by the address and the last 12 outcomes of all branches (4,096), and by the last 16 (65,536):
//     a branch that follows what the branches before it did. The Cortex-A57's predictor is of this kind; its size and history are
//     not public, so the two are a small and a generous guess, and a branch both get wrong is wrong for it too.
//   - a table jump: the target it had the last time, and the target it had the last time after the same two table jumps.
// A wrong guess costs the A57 about 15 cycles, and more when the branch waits for a load.
//
// logs/branch_census.txt is written again every 15 s (a census run is stopped by force). While logs/branch_census.go exists the
// counts start again from zero and the file is removed: a run's menus and loading are left out that way.
#if defined(RENUT_BRANCH_CENSUS)
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

constexpr uint32_t kFirst = 0x82000000u, kSites = 0x00800000u >> 2;  // the image's code, an entry an instruction
struct Site {
  uint64_t n = 0, taken = 0, wrong_own = 0, wrong_12 = 0, wrong_16 = 0;  // a table jump: taken unused, wrong_own the last target, wrong_12 the path
  uint32_t thread = 0, table = 0;
};
Site* Sites() {
  static Site* const s = new Site[kSites]();  // (untouched pages cost nothing)
  return s;
}
struct Model {
  uint8_t own[16384], g12[4096], g16[65536];
  uint32_t history = 0;
  uint32_t last_target[4096], path_target[4096], path = 0;
  uint64_t n = 0, wrong_own = 0, wrong_12 = 0, wrong_16 = 0, jumps = 0, jump_wrong_last = 0, jump_wrong_path = 0;
  uint32_t number = 0;
  Model() {
    std::memset(own, 1, sizeof own), std::memset(g12, 1, sizeof g12), std::memset(g16, 1, sizeof g16);
    std::memset(last_target, 0, sizeof last_target), std::memset(path_target, 0, sizeof path_target);
  }
};
std::mutex g_mutex;
std::vector<Model*> g_models;
std::atomic<uint32_t> g_epoch{1};
std::chrono::steady_clock::time_point g_since = std::chrono::steady_clock::now();
struct Mine {
  Model* m = nullptr;
  uint32_t epoch = 0;
};
thread_local Mine t_mine;

void Write() {
  std::FILE* f = std::fopen("logs/branch_census.tmp", "w");
  if (!f) return;
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_since).count();
  std::fprintf(f, "# pgr3-nx branch census: %.1f s. thread lines: number branches wrong_by_address wrong_12 wrong_16 table_jumps wrong_last wrong_path\n", seconds);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const Model* m : g_models)
      if (m->n + m->jumps)
        std::fprintf(f, "thread %u %llu %llu %llu %llu %llu %llu %llu\n", m->number, (unsigned long long)m->n, (unsigned long long)m->wrong_own,
                     (unsigned long long)m->wrong_12, (unsigned long long)m->wrong_16, (unsigned long long)m->jumps,
                     (unsigned long long)m->jump_wrong_last, (unsigned long long)m->jump_wrong_path);
  }
  std::fprintf(f, "# sites: address kind(b branch, t table jump) times taken wrong_by_address wrong_12 wrong_16 thread\n");
  const Site* s = Sites();
  for (uint32_t k = 0; k < kSites; ++k)
    if (s[k].n >= 64)
      std::fprintf(f, "%08X %c %llu %llu %llu %llu %llu %u\n", kFirst + 4 * k, s[k].table ? 't' : 'b', (unsigned long long)s[k].n, (unsigned long long)s[k].taken,
                   (unsigned long long)s[k].wrong_own, (unsigned long long)s[k].wrong_12, (unsigned long long)s[k].wrong_16, s[k].thread);
  std::fclose(f);
  std::remove("logs/branch_census.txt");
  std::rename("logs/branch_census.tmp", "logs/branch_census.txt");
}

void Watch() {
  for (;;) {
    for (int k = 0; k < 30; ++k) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      if (std::FILE* go = std::fopen("logs/branch_census.go", "r")) {  // from zero
        std::fclose(go);
        std::remove("logs/branch_census.go");
        std::memset(static_cast<void*>(Sites()), 0, sizeof(Site) * size_t(kSites));
        g_epoch.fetch_add(1, std::memory_order_relaxed);  // each thread's totals too, at its next branch
        g_since = std::chrono::steady_clock::now();
      }
    }
    Write();
  }
}

Model& Mine_() {
  Mine& t = t_mine;
  if (!t.m) {
    t.m = new Model();
    std::lock_guard<std::mutex> lock(g_mutex);
    t.m->number = uint32_t(g_models.size()) + 1;
    g_models.push_back(t.m);
    static bool started = false;
    if (!started) {
      started = true;
      std::thread(Watch).detach();
    }
  }
  const uint32_t e = g_epoch.load(std::memory_order_relaxed);
  if (t.epoch != e) {
    t.epoch = e;
    Model& m = *t.m;
    m.n = m.wrong_own = m.wrong_12 = m.wrong_16 = m.jumps = m.jump_wrong_last = m.jump_wrong_path = 0;
  }
  return *t.m;
}

inline bool Guess(uint8_t& c, bool taken) {  // two bits: was it right, and learn
  const bool right = (c >= 2) == taken;
  c = uint8_t(taken ? (c < 3 ? c + 1 : 3) : (c ? c - 1 : 0));
  return right;
}

}  // namespace

bool RexBranchCensus(uint32_t at, bool taken) {
  Model& m = Mine_();
  const uint32_t pc = at >> 2;
  const bool own = Guess(m.own[pc & 16383], taken);
  const bool r12 = Guess(m.g12[(pc ^ m.history) & 4095], taken);
  const bool r16 = Guess(m.g16[(pc ^ (m.history << 0)) & 65535], taken);
  m.history = (m.history << 1) | uint32_t(taken);
  ++m.n, m.wrong_own += !own, m.wrong_12 += !r12, m.wrong_16 += !r16;
  if (const uint32_t k = (at - kFirst) >> 2; k < kSites) {
    Site& s = Sites()[k];
    ++s.n, s.taken += taken, s.wrong_own += !own, s.wrong_12 += !r12, s.wrong_16 += !r16;
    s.thread = m.number;
  }
  return taken;
}

uint32_t RexSwitchCensus(uint32_t at, uint32_t value) {
  Model& m = Mine_();
  const uint32_t pc = at >> 2;
  uint32_t& last = m.last_target[pc & 4095];
  uint32_t& path = m.path_target[(pc ^ m.path) & 4095];
  const bool by_last = last == value + 1, by_path = path == value + 1;
  last = path = value + 1;
  m.path = (m.path * 0x9E3779B1u + value) >> 3;
  ++m.jumps, m.jump_wrong_last += !by_last, m.jump_wrong_path += !by_path;
  if (const uint32_t k = (at - kFirst) >> 2; k < kSites) {
    Site& s = Sites()[k];
    ++s.n, s.wrong_own += !by_last, s.wrong_12 += !by_path, s.wrong_16 += !by_path;
    s.thread = m.number, s.table = 1;
  }
  return value;
}
#endif  // RENUT_BRANCH_CENSUS
