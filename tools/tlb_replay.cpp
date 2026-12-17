// pgr3-nx (2026-12-15): a recording's accesses through a model of the Cortex-A57's data TLBs (first level 32 entries, second level 1,024
// entries in 4 ways), per thread: how often an access needs the second level, and how often a walk of the page tables, with the view
// at 0xE0000000 on 4 KB pages (as it is: its 4 KB offset keeps it off the 2 MB blocks) and with that view on 2 MB blocks instead.
//   tlb_replay trace.bin ...
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
struct Access { uint32_t ea, value, what; };
struct Tlb {
  uint64_t l1[32] = {}; uint32_t l1_age[32] = {}; uint32_t clock = 0;
  uint64_t l2[256][4] = {}; uint32_t l2_age[256][4] = {};
  uint64_t n = 0, l1_miss = 0, walks = 0;
  void Touch(uint64_t page) {  // page: a tag that is different for every page or block
    ++n; ++clock;
    int old = 0;
    for (int k = 0; k < 32; ++k) { if (l1[k] == page) { l1_age[k] = clock; return; } if (l1_age[k] < l1_age[old]) old = k; }
    ++l1_miss; l1[old] = page; l1_age[old] = clock;
    const unsigned set = unsigned(page * 0x9E3779B97F4A7C15ull >> 56);
    int o2 = 0;
    for (int k = 0; k < 4; ++k) { if (l2[set][k] == page) { l2_age[set][k] = clock; return; } if (l2_age[set][k] < l2_age[set][o2]) o2 = k; }
    ++walks; l2[set][o2] = page; l2_age[set][o2] = clock;
  }
};
static uint64_t Page(uint32_t ea, int form) {
  const uint32_t view = ea >> 28;
  const bool e = view >= 0xE, phys = view >= 0xA && view < 0xE;
  // form 0: E on 4 KB, the rest on 2 MB. form 1: E on 2 MB, the 0xA/0xC views on 4 KB. form 2: everything on 2 MB (not possible; a bound).
  const bool small = form == 0 ? e : form == 1 ? phys : false;
  return small ? (1ull << 40) | (ea >> 12) : (2ull << 40) | (ea >> 21);
}
int main(int argc, char** argv) {
  std::map<uint32_t, Tlb> t[3];
  uint64_t e_n = 0;
  for (int a = 1; a < argc; ++a) {
    std::FILE* f = std::fopen(argv[a], "rb");
    if (!f) return 1;
    std::vector<Access> in(1 << 20);
    for (size_t got; (got = std::fread(in.data(), sizeof(Access), in.size(), f)) != 0;)
      for (size_t x = 0; x < got; ++x) {
        const Access& ac = in[x];
        if (ac.what >> 20 & 2) continue;
        e_n += ac.ea >> 28 >= 0xE;
        for (int form = 0; form < 3; ++form) t[form][ac.what >> 24].Touch(Page(ac.ea, form));
      }
    std::fclose(f);
  }
  const char* names[3] = {"as it is (0xE0000000 on 4 KB pages)", "0xE0000000 on 2 MB blocks, 0xA/0xC on 4 KB", "everything on 2 MB blocks (a bound)"};
  for (int form = 0; form < 3; ++form) {
    uint64_t n = 0, m1 = 0, w = 0;
    std::printf("%s:\n", names[form]);
    for (auto& [id, x] : t[form]) {
      n += x.n, m1 += x.l1_miss, w += x.walks;
      if (x.n >= 2000000) std::printf("   thread %3u: %9llu accesses, second level %7.3f %%, walks %7.4f %% (%llu)\n", id, (unsigned long long)x.n, 100.0 * double(x.l1_miss) / double(x.n), 100.0 * double(x.walks) / double(x.n), (unsigned long long)x.walks);
    }
    std::printf("   all: %llu accesses, second level %.3f %%, walks %.4f %% (%llu)\n", (unsigned long long)n, 100.0 * double(m1) / double(n), 100.0 * double(w) / double(n), (unsigned long long)w);
  }
  std::printf("accesses through 0xE0000000 and up: %llu\n", (unsigned long long)e_n);
  return 0;
}
