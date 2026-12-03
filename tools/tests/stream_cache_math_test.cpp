// Ports 514-515 (sasrt-nx's 2026-12-03 hand-off): render/stream_cache_math.h.
//  - KickRangeOffset (sasrt_renut_kick_stream_copies): a span inside one range gives its offset in the data; a span
//    before the first range, past a range's end, across two ranges or in a gap gives none; a range's last byte and a
//    span ending exactly at its end are inside; an empty list gives none.
//  - EvictTargetBytes (sasrt_stream_cache_evict): an eighth under the cap from above it; an eighth below the cache when
//    it is already under that; never below zero.
//  - CoversHalf (sasrt_whole_no_overlap): half or more covered counts; less does not; ranges that only touch do not;
//    empty ranges do not.
//  - Port 520 (sasrt-nx's patch 6): RefusedRecently (the 300-frame memo, checked before the page scan);
//    OverlapCheckWanted (the share rule only while evicting: Ocean View's copies at 80-96 % of the cap and no eviction
//    are not checked, Sanctuary Falls' while it evicts are; past the cap always; -1 and 0); AppendUnseen (the kick
//    notes without the last eight's repeats).
//
// Build: clang++ -std=c++20 -O2 -static -I app/src tools/tests/stream_cache_math_test.cpp -o scm && ./scm (exit 0: all pass)
#include "renut_engine/gpu/render/stream_cache_math.h"

#include <cstdio>
#include <utility>
#include <vector>

using renut::gpu::AppendUnseen;
using renut::gpu::CoversHalf;
using renut::gpu::EvictTargetBytes;
using renut::gpu::KickRange;
using renut::gpu::KickRangeOffset;
using renut::gpu::OverlapCheckWanted;
using renut::gpu::RefusedRecently;

namespace {

int failures = 0;

void Check(bool ok, const char *what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  // Three ranges: [0x1000, 0x3000) at 0, [0x5000, 0x6000) at 0x2000, [0x6000, 0x8000) at 0x3000 (touching the second).
  const KickRange r[3] = {{0x1000, 0x2000, 0}, {0x5000, 0x1000, 0x2000}, {0x6000, 0x2000, 0x3000}};
  Check(KickRangeOffset(r, 3, 0x1000, 16) == 0, "first byte of the first range");
  Check(KickRangeOffset(r, 3, 0x1800, 0x100) == 0x800, "inside the first range");
  Check(KickRangeOffset(r, 3, 0x2FFF, 1) == 0x1FFF, "last byte of the first range");
  Check(KickRangeOffset(r, 3, 0x2000, 0x1000) == 0x1000, "span ending at the first range's end");
  Check(KickRangeOffset(r, 3, 0x2000, 0x1001) == SIZE_MAX, "span one byte past the first range");
  Check(KickRangeOffset(r, 3, 0x0FFF, 1) == SIZE_MAX, "before the first range");
  Check(KickRangeOffset(r, 3, 0x3000, 1) == SIZE_MAX, "in the gap after the first range");
  Check(KickRangeOffset(r, 3, 0x4FFF, 2) == SIZE_MAX, "across the gap into the second range");
  Check(KickRangeOffset(r, 3, 0x5800, 0x400) == 0x2800, "inside the second range");
  Check(KickRangeOffset(r, 3, 0x5800, 0x1000) == SIZE_MAX, "across two touching ranges (separate copies)");
  Check(KickRangeOffset(r, 3, 0x6000, 0x2000) == 0x3000, "the whole third range");
  Check(KickRangeOffset(r, 3, 0x8000, 1) == SIZE_MAX, "past the last range");
  Check(KickRangeOffset(r, 3, 0xFFFFFFFFu, 1) == SIZE_MAX, "the top address");
  Check(KickRangeOffset(nullptr, 0, 0x1000, 1) == SIZE_MAX, "no ranges");
  Check(KickRangeOffset(r, 0, 0x1000, 1) == SIZE_MAX, "an empty list");

  const uint64_t MB = uint64_t(1) << 20, cap = 256 * MB;
  Check(EvictTargetBytes(300 * MB, cap) == 224 * MB, "over the cap: an eighth under it");
  Check(EvictTargetBytes(240 * MB, cap) == 224 * MB, "between the target and the cap: the target");
  Check(EvictTargetBytes(224 * MB, cap) == 192 * MB, "at the target: an eighth of the cap below the cache");
  Check(EvictTargetBytes(100 * MB, cap) == 68 * MB, "well under: an eighth of the cap below the cache");
  Check(EvictTargetBytes(20 * MB, cap) == 0, "under an eighth of the cap: zero");
  Check(EvictTargetBytes(0, cap) == 0, "an empty cache: zero");
  Check(EvictTargetBytes(5, 0) == 0, "a zero cap: zero");

  Check(CoversHalf(100, 200, 100, 200), "the same range");
  Check(CoversHalf(100, 200, 150, 400), "exactly half (the top)");
  Check(CoversHalf(100, 200, 0, 150), "exactly half (the bottom)");
  Check(!CoversHalf(100, 200, 151, 400), "just under half");
  Check(CoversHalf(100, 200, 120, 180), "a middle part over half");
  Check(!CoversHalf(100, 200, 200, 300), "touching only, above");
  Check(!CoversHalf(100, 200, 0, 100), "touching only, below");
  Check(CoversHalf(100, 101, 100, 101), "a one-byte range covered");
  Check(!CoversHalf(100, 100, 0, 1000), "an empty range");
  Check(!CoversHalf(100, 200, 150, 150), "an empty live range");

  // Port 520: the refusal memo.
  Check(!RefusedRecently(UINT64_MAX, 1000, 300), "memo: never refused");
  Check(RefusedRecently(1000, 1000, 300), "memo: refused this frame");
  Check(RefusedRecently(1000, 1299, 300), "memo: the window's last frame");
  Check(!RefusedRecently(1000, 1300, 300), "memo: the window over");
  Check(!RefusedRecently(1000, 999, 300), "memo: the frame count went back");
  Check(!RefusedRecently(1000, 1000, 0), "memo: no window");

  // Port 520: when the overlap check runs. 1 MB minimum, a 256 MB cap, 75 %, two minutes of pressure.
  const uint64_t KB = 1024, min = 1 * MB, pct = 75;
  const int64_t two_min = 3600;
  Check(OverlapCheckWanted(3400 * KB, min, 10 * MB, cap, pct, 5000, 0, two_min), "size: a 3.4 MB pool always");
  Check(OverlapCheckWanted(1 * MB, min, 10 * MB, cap, pct, 5000, 0, two_min), "size: exactly the minimum");
  // Ocean View: 0.5 MB pools, the cache 207-247 MB, no eviction: not checked (port 515 checked them from 192 MB).
  Check(!OverlapCheckWanted(512 * KB, min, 247 * MB, cap, pct, 5000, 0, two_min), "Ocean View at 247 MB: not checked");
  Check(!OverlapCheckWanted(512 * KB, min, 207 * MB, cap, pct, 5000, 0, two_min), "Ocean View at 207 MB: not checked");
  Check(OverlapCheckWanted(512 * KB, min, 207 * MB, cap, pct, 5000, 0, -1), "-1: port 515's rule at all times");
  // Past the cap: checked whatever the pressure.
  Check(OverlapCheckWanted(512 * KB, min, cap - 100 * KB, cap, pct, 5000, 0, two_min), "past the cap: checked");
  Check(!OverlapCheckWanted(512 * KB, min, cap - 512 * KB, cap, pct, 5000, 0, two_min), "exactly to the cap: not");
  // Sanctuary Falls: an eviction pass 100 frames ago, the cache at 200 MB (78 %): checked; under 75 %: not.
  Check(OverlapCheckWanted(600 * KB, min, 200 * MB, cap, pct, 5000, 4900, two_min), "evicting, 78 %: checked");
  Check(OverlapCheckWanted(600 * KB, min, 192 * MB, cap, pct, 5000, 4900, two_min), "evicting, exactly 75 %: checked");
  Check(!OverlapCheckWanted(600 * KB, min, 191 * MB, cap, pct, 5000, 4900, two_min), "evicting, under 75 %: not");
  Check(OverlapCheckWanted(600 * KB, min, 200 * MB, cap, pct, 4900 + 3599, 4900, two_min), "the pressure's last frame");
  Check(!OverlapCheckWanted(600 * KB, min, 200 * MB, cap, pct, 4900 + 3600, 4900, two_min), "the pressure lapsed");
  Check(!OverlapCheckWanted(600 * KB, min, 200 * MB, cap, pct, 5000, 4900, 0), "0: never the share rule");
  Check(!OverlapCheckWanted(600 * KB, min, 200 * MB, cap, pct, 4000, 4900, two_min), "a frame count gone back: not");
  Check(OverlapCheckWanted(600 * KB, min, 200 * MB, cap, 0, 5000, 4900, two_min), "0 %: any fill while evicting");
  Check(!OverlapCheckWanted(600 * KB, min, 250 * MB, cap, 100, 5000, 4900, two_min), "100 %: the cap only");

  // Port 520: the kick notes appended without the last eight's repeats.
  {
    std::vector<std::pair<uint32_t, uint32_t>> list;
    const std::pair<uint32_t, uint32_t> a{0x1000, 64}, b{0x2000, 64}, c{0x3000, 64}, a_other{0x1000, 128};
    const std::pair<uint32_t, uint32_t> first[3] = {a, b, a};
    AppendUnseen(list, first, 3, 8);
    Check(list.size() == 2 && list[0] == a && list[1] == b, "notes: a repeat in the same call left out");
    const std::pair<uint32_t, uint32_t> second[3] = {b, c, a_other};
    AppendUnseen(list, second, 3, 8);
    Check(list.size() == 4 && list[2] == c && list[3] == a_other, "notes: a seen one out, new ones and a size change in");
    for (uint32_t i = 0; i < 8; ++i) {
      const std::pair<uint32_t, uint32_t> filler{0x10000 + i * 0x100, 16};
      AppendUnseen(list, &filler, 1, 8);
    }
    AppendUnseen(list, &a, 1, 8);
    Check(list.size() == 13 && list.back() == a, "notes: one older than the last eight noted again");
    AppendUnseen(list, &a, 1, 8);
    Check(list.size() == 13, "notes: and not twice");
    AppendUnseen(list, static_cast<const std::pair<uint32_t, uint32_t> *>(nullptr), 4, 8);
    Check(list.size() == 13, "notes: no entries");
    std::vector<std::pair<uint32_t, uint32_t>> empty;
    AppendUnseen(empty, &a, 1, 8);
    Check(empty.size() == 1, "notes: an empty list takes the first");
  }

  if (failures)
    return 1;
  std::printf("stream_cache_math: all pass\n");
  return 0;
}
