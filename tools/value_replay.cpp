// pgr3-nx (2026-12-15, pointer guessing): a recording (the miss census's trace: address, the value a 32-bit load got, site, thread)
// through a small model of load latency, to find the loads whose value the next loads wait for and that come out the same as the
// last time. Not the cache model (tools/miss_replay.cpp): every load hits here; what is counted is the time a chain of loads takes
// when each needs the one before for its address, against a guess that is there at once and checked afterwards.
//
//   value_replay --sites sites.tsv [--rules rules.txt] [--out stats.tsv] [--pace 0.9] [--window 40] trace.bin ...
//
// sites.tsv: tools/value_sites.py. rules.txt: "<guest address> <kind>" a line, kind last (the site's last value) or row (the last
// value by the object the chain began at: a table of 64 objects a site). stats.tsv: per site its visits, how often each guess is
// right, and the cycles the thread stood behind it (as the load at the window's head, and as a link of that load's chain).
//
// The model, per thread: accesses come at `pace` cycles each while the window (so many accesses) has room. A load's value is there
// 4 cycles after its address (5 for a 32-bit one: the byte swap); its address is there one cycle after the value of the load that
// fetched its pointer, if one of the last 48 loads did (address - value under 4,096), else at once. Accesses leave the window in
// order. A guessed load's value is there 5 cycles after it comes, whatever its address waits for; the check ends when the real
// load does, and a wrong guess costs 14 cycles from there and holds everything behind it. Each guess costs `cost` cycles of pace.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

struct Access { uint32_t ea, value, what; };
struct Site {
  uint32_t addr = 0, func = 0;
  bool load32 = false, used = false;
  int off = 0;
  bool has_base = false;
  int rule = 0;  // 0 none, 1 last, 2 row
  uint64_t n = 0, hit_last = 0, hit_row = 0, row_seen = 0, producer = 0, n_dep = 0, addr_seen = 0, hit_addr = 0, hit_next = 0;
  double stall = 0, behind = 0, behind1 = 0;
  uint32_t memo = 0;
  uint32_t row_key[64] = {}, row_val[64] = {};
};
static const int kBack = 48, kRing = 512;
struct Thread {
  double d = 0, c = 0;  // the last access's coming, the last one's leaving
  uint64_t i = 0;
  double total_stall = 0;
  // per access (a ring): when it left the window, which access held it, its site, the access that fetched its pointer
  double left[kRing] = {};
  uint64_t held_by[kRing] = {};
  uint32_t site[kRing] = {};
  int64_t from[kRing];
  uint32_t root[kRing] = {};  // the object its chain began at
  // the last loads: value, when it was there, the access
  uint32_t lv[kBack] = {};
  double lr[kBack] = {};
  int64_t li[kBack];
  int ln = 0;
  // the loads waiting for their address: when each could start, and which access it was (a ring: the A57 holds about 16)
  double started[64] = {};
  int64_t started_i[64];
  uint64_t loads = 0;
  double queue_stall = 0;
  uint64_t n = 0, guesses = 0, wrong = 0;
  Thread() { std::fill(from, from + kRing, -1); std::fill(li, li + kBack, -1); std::fill(started_i, started_i + 64, -1); }
};

int main(int argc, char** argv) {
  std::string sites_path, rules_path, out_path;
  double pace = 0.9, cost = 1.3;
  int window = 40, queue = 16;
  std::vector<std::string> traces;
  for (int a = 1; a < argc; ++a) {
    std::string s = argv[a];
    if (s == "--sites") sites_path = argv[++a];
    else if (s == "--rules") rules_path = argv[++a];
    else if (s == "--out") out_path = argv[++a];
    else if (s == "--pace") pace = std::atof(argv[++a]);
    else if (s == "--cost") cost = std::atof(argv[++a]);
    else if (s == "--window") window = std::atoi(argv[++a]);
    else if (s == "--queue") queue = std::min(63, std::atoi(argv[++a]));
    else traces.push_back(s);
  }
  std::vector<Site> sites(1 << 20);
  std::unordered_multimap<uint32_t, uint32_t> by_addr;
  if (std::FILE* f = std::fopen(sites_path.c_str(), "r")) {
    char line[1024];
    while (std::fgets(line, sizeof line, f)) {
      unsigned id = 0, ln = 0, func = 0, addr = 0;
      char file[256], reg[64] = "", base[64] = "";
      int off = 0, used = 0;
      // number, file, line, function, address, register, base, offset, used (empty fields: tabs side by side)
      std::vector<std::string> p;
      for (char* t = line, *e; ; t = e + 1) {
        e = std::strpbrk(t, "\t\n");
        p.emplace_back(t, e ? size_t(e - t) : std::strlen(t));
        if (!e || *e == '\n') break;
      }
      if (p.size() < 9) continue;
      id = unsigned(std::strtoul(p[0].c_str(), nullptr, 10));
      func = unsigned(std::strtoul(p[3].c_str(), nullptr, 16));
      addr = unsigned(std::strtoul(p[4].c_str(), nullptr, 16));
      off = std::atoi(p[7].c_str());
      used = std::atoi(p[8].c_str());
      (void)ln, (void)file, (void)reg, (void)base;
      if (id >= sites.size()) continue;
      Site& s = sites[id];
      s.addr = addr, s.func = func, s.load32 = !p[5].empty(), s.used = used != 0, s.off = off, s.has_base = !p[6].empty();
      if (addr) by_addr.emplace(addr, id);
    }
    std::fclose(f);
  } else {
    std::fprintf(stderr, "value_replay: no sites file %s\n", sites_path.c_str());
    return 1;
  }
  int rules = 0;
  if (!rules_path.empty()) {
    if (std::FILE* f = std::fopen(rules_path.c_str(), "r")) {
      char line[256];
      while (std::fgets(line, sizeof line, f)) {
        unsigned addr = 0;
        char kind[32] = "";
        if (line[0] == '#' || std::sscanf(line, "%x %31s", &addr, kind) != 2) continue;
        const int k = !std::strcmp(kind, "guess") || !std::strcmp(kind, "last") ? 1 : !std::strcmp(kind, "row") ? 2 : 0;
        auto [b, e] = by_addr.equal_range(addr);
        for (auto it = b; it != e; ++it)
          if (sites[it->second].load32) sites[it->second].rule = k, ++rules;
      }
      std::fclose(f);
    }
  }
  // what a word held the last time it was loaded (by its address), and what followed a value at a site the last time
  std::vector<uint32_t> word_ea(1 << 22), word_value(1 << 22), next_key(1 << 22), next_value(1 << 22), site_prev(1 << 20);
  std::map<uint32_t, Thread> threads;
  for (const std::string& path : traces) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) { std::fprintf(stderr, "value_replay: no trace %s\n", path.c_str()); return 1; }
    std::vector<Access> in(1 << 20);
    for (auto& [id, t] : threads) {  // a new trace: the times go on, the chains do not
      t.ln = 0;
      std::fill(t.from, t.from + kRing, -1);
      std::fill(t.li, t.li + kBack, -1);
      std::fill(t.started_i, t.started_i + 64, -1);
    }
    for (size_t got; (got = std::fread(in.data(), sizeof(Access), in.size(), f)) != 0;) {
      for (size_t x = 0; x < got; ++x) {
        const Access& a = in[x];
        const uint32_t sid = a.what & 0xFFFFF, kind = a.what >> 20 & 0xF, th = a.what >> 24;
        if (kind & 2) continue;  // the game's own prefetch
        Thread& t = threads[th];
        Site& s = sites[sid];
        const uint64_t i = t.i++;
        const unsigned r = unsigned(i % kRing);
        ++t.n;
        // comes: at the pace, and not before the access `window` back has left
        double d = t.d + pace;
        if (i >= uint64_t(window)) {
          const unsigned w = unsigned((i - window) % kRing);
          if (t.left[w] > d) {
            const double stood = t.left[w] - d;
            t.total_stall += stood;
            const uint64_t h = t.held_by[w];  // the load everything waited for
            const unsigned hr = unsigned(h % kRing);
            sites[t.site[hr]].stall += stood;
            int64_t up = t.from[hr];
            for (int depth = 0; up >= 0 && i - uint64_t(up) < kRing - 8 && depth < 6; ++depth) {
              const unsigned ur = unsigned(uint64_t(up) % kRing);
              sites[t.site[ur]].behind += stood;
              if (depth == 0) sites[t.site[ur]].behind1 += stood;
              up = t.from[ur];
            }
            d = t.left[w];
          }
        }
        double there = d;  // when its value is there (a store: at once)
        double checked = d;
        int64_t from = -1;
        uint32_t root = 0;
        if (!(kind & 1)) {
          // a place in the load queue: the load `queue` loads back has to have started (its address was there)
          if (queue && t.loads >= uint64_t(queue)) {
            const unsigned q = unsigned((t.loads - uint64_t(queue)) % 64);
            if (t.started[q] > d) {
              const double stood = t.started[q] - d;
              t.queue_stall += stood;
              int64_t up = t.started_i[q] >= 0 && i - uint64_t(t.started_i[q]) < kRing - 8 ? t.from[unsigned(uint64_t(t.started_i[q]) % kRing)] : -1;
              for (int depth = 0; up >= 0 && i - uint64_t(up) < kRing - 8 && depth < 6; ++depth) {
                const unsigned ur = unsigned(uint64_t(up) % kRing);
                sites[t.site[ur]].behind += stood;
                if (depth == 0) sites[t.site[ur]].behind1 += stood;
                up = t.from[ur];
              }
              d = t.started[q];
            }
          }
          // the load that fetched its pointer
          double addr_at = d;
          for (int k = 1; k <= kBack && k <= t.ln; ++k) {
            const int q = (t.ln - k) % kBack;
            const uint32_t v = t.lv[q];
            if (v >= 0x10000u && uint32_t(a.ea - v) < 4096u) {
              from = t.li[q];
              addr_at = std::max(d, t.lr[q] + 1.0);
              break;
            }
          }
          if (from >= 0 && i - uint64_t(from) < kRing - 8) {
            const unsigned fr = unsigned(uint64_t(from) % kRing);
            ++sites[t.site[fr]].producer;
            root = t.root[fr];
            ++s.n_dep;
          } else {
            from = -1;
            root = s.has_base ? a.ea - uint32_t(s.off) : a.ea;
          }
          const double real = addr_at + (s.load32 ? 5.0 : 4.0);
          there = checked = real;
          t.started[t.loads % 64] = addr_at, t.started_i[t.loads % 64] = int64_t(i);
          ++t.loads;
          if (s.load32) {
            ++s.n;
            const bool last_ok = a.value == s.memo;
            s.hit_last += last_ok;
            const unsigned slot = (root >> 4 ^ root >> 12) & 63u;
            const bool row_known = s.row_key[slot] == root;
            const bool row_ok = row_known && s.row_val[slot] == a.value;
            s.row_seen += row_known;
            s.hit_row += row_ok;
            if (s.rule) {
              ++t.guesses;
              d += cost;  // the guess's own instructions
              const bool ok = s.rule == 1 ? last_ok : row_ok;
              checked = std::max(real, d) + 1.0;
              if (ok) {
                there = d + (s.rule == 1 ? 5.0 : 6.0);
              } else {
                ++t.wrong;
                there = checked + 14.0;
                d = std::max(d, there - pace);  // everything behind it comes again
              }
            }
            {
              const uint32_t w = (a.ea >> 2) & ((1u << 22) - 1);
              const bool known = word_ea[w] == a.ea;
              s.addr_seen += known, s.hit_addr += known && word_value[w] == a.value;
              word_ea[w] = a.ea, word_value[w] = a.value;
              const uint32_t key = site_prev[sid] * 0x9E3779B1u ^ sid * 0x85EBCA6Bu, nw = key >> 10;
              s.hit_next += next_key[nw] == key && next_value[nw] == a.value;
              next_key[nw] = key, next_value[nw] = a.value;
              site_prev[sid] = a.value;
            }
            s.memo = a.value;
            s.row_key[slot] = root, s.row_val[slot] = a.value;
            const int q = t.ln % kBack;
            t.lv[q] = a.value, t.lr[q] = there, t.li[q] = int64_t(i);
            ++t.ln;
          }
        }
        // leaves in order
        const double before = t.c;
        if (checked >= before) t.c = checked, t.held_by[r] = i;
        else t.held_by[r] = i ? t.held_by[unsigned((i - 1) % kRing)] : i;
        t.left[r] = t.c;
        t.site[r] = sid, t.from[r] = from, t.root[r] = root;
        t.d = d;
      }
    }
    std::fclose(f);
  }
  std::printf("value_replay: %zu traces, %d rule sites; pace %.2f, window %d, load queue %d, cost %.2f\n", traces.size(), rules, pace, window, queue, cost);
  for (auto& [id, t] : threads)
    if (t.n >= 200000)
      std::printf("  thread %3u: %10llu accesses, %14.0f cycles (%.2f an access), stood %5.1f %% (%4.1f %% for the load queue), %llu guesses, %llu wrong (%.2f %%)\n", id,
                  (unsigned long long)t.n, std::max(t.c, t.d), std::max(t.c, t.d) / double(t.n), 100.0 * (t.total_stall + t.queue_stall) / std::max(1.0, std::max(t.c, t.d)), 100.0 * t.queue_stall / std::max(1.0, std::max(t.c, t.d)),
                  (unsigned long long)t.guesses, (unsigned long long)t.wrong, t.guesses ? 100.0 * double(t.wrong) / double(t.guesses) : 0.0);
  if (!out_path.empty()) {
    if (std::FILE* f = std::fopen(out_path.c_str(), "w")) {
      std::fprintf(f, "site\taddr\tfunc\tused\tn\thit_last\trow_seen\thit_row\tproducer\tn_dep\tstall\tbehind\tbehind1\taddr_seen\thit_addr\thit_next\n");
      for (size_t id = 0; id < sites.size(); ++id) {
        const Site& s = sites[id];
        if (!s.load32 || !s.n) continue;
        std::fprintf(f, "%zu\t%08X\t%08X\t%d\t%llu\t%llu\t%llu\t%llu\t%llu\t%llu\t%.0f\t%.0f\t%.0f\t%llu\t%llu\t%llu\n", id, s.addr, s.func, int(s.used), (unsigned long long)s.n,
                     (unsigned long long)s.hit_last, (unsigned long long)s.row_seen, (unsigned long long)s.hit_row, (unsigned long long)s.producer,
                     (unsigned long long)s.n_dep, s.stall, s.behind, s.behind1, (unsigned long long)s.addr_seen, (unsigned long long)s.hit_addr,
                     (unsigned long long)s.hit_next);
      }
      std::fclose(f);
    }
  }
  return 0;
}
