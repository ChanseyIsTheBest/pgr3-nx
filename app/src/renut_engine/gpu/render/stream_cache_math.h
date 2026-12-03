/**
 * @file    gpu/render/stream_cache_math.h
 * @brief   Ports 514-515 and 520 (sasrt-nx's 2026-12-03 hand-off): the kick copies' range lookup and notes, and the
 *          stream cache's room and overlap rules, apart from draw.cpp so tools/tests/stream_cache_math_test.cpp can
 *          check them.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace renut::gpu {

// Port 514 (sasrt_renut_kick_stream_copies): one range of a kick's copies, by guest physical address; 'offset' is where
// its bytes start in the copies' data.
struct KickRange {
  uint32_t physical = 0, size = 0;
  size_t offset = 0;
};

// The offset in the copies' data of [physical, physical + bytes) when one range holds all of it, SIZE_MAX otherwise.
// 'ranges' sorted by physical address, not overlapping (SasrtTakeKickCopies builds them so).
inline size_t KickRangeOffset(const KickRange *ranges, size_t n, uint32_t physical, size_t bytes) {
  if (!ranges || !n)
    return SIZE_MAX;
  // The last range starting at or below 'physical' (upper_bound, then one back).
  size_t lo = 0, hi = n;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo) / 2;
    if (ranges[mid].physical <= physical)
      lo = mid + 1;
    else
      hi = mid;
  }
  if (lo == 0)
    return SIZE_MAX;
  const KickRange &r = ranges[lo - 1];
  const uint32_t into = physical - r.physical;
  if (into > r.size || bytes > size_t(r.size - into))
    return SIZE_MAX;
  return r.offset + into;
}

// Port 515 (sasrt_stream_cache_evict): what an eviction pass brings the cache down to: an eighth under the cap, or,
// when the cache is already at or under that (a big copy refused), an eighth of the cap below where it is (0 at least).
inline uint64_t EvictTargetBytes(uint64_t cache_bytes, uint64_t cap) {
  const uint64_t eighth = cap / 8;
  const uint64_t under_cap = cap - eighth;
  if (cache_bytes > under_cap)
    return under_cap;
  return cache_bytes > eighth ? cache_bytes - eighth : 0;
}

// Port 515 (sasrt_whole_no_overlap): whether [a_lo, a_hi) covers at least half of [lo, hi) (any overlap when the range
// is a byte long; none when they do not meet or either range is empty).
inline bool CoversHalf(uintptr_t lo, uintptr_t hi, uintptr_t a_lo, uintptr_t a_hi) {
  if (hi <= lo || a_hi <= a_lo)
    return false;
  const uintptr_t a = a_lo > lo ? a_lo : lo, b = a_hi < hi ? a_hi : hi;
  if (b <= a)
    return false;
  return uint64_t(b - a) >= uint64_t(hi - lo) / 2;
}

// Port 520 (sasrt-nx's 2026-12-03 patch 6): a stream refused for overlapping at 'refused_frame' (UINT64_MAX: never) is
// refused again, before its pages are scanned, until 'window' frames have passed. A frame count below the refusal's (a
// reset) ends it.
inline bool RefusedRecently(uint64_t refused_frame, uint64_t frame, uint64_t window) {
  return refused_frame != UINT64_MAX && frame >= refused_frame && frame - refused_frame < window;
}

// Port 520, correcting port 515's sasrt_whole_no_overlap: whether a whole copy of 'bytes' is checked against the live
// whole copies (and refused when it mostly overlaps one): at 'min_bytes' or more; at any size when it would take the
// cache past 'cap'; and at any size once the cache holds 'pct' percent of the cap, but only while the cache is evicting
// for room: an eviction pass ('evict_last_frame', 0: none yet) within 'pressure_frames' frames. pressure_frames < 0: the
// share rule at all times (port 515's, which refused Ocean View's copies with its cache at 80-96 % of the cap and no
// eviction); 0: never.
inline bool OverlapCheckWanted(uint64_t bytes, uint64_t min_bytes, uint64_t cache_bytes, uint64_t cap, uint64_t pct,
                               uint64_t frame, uint64_t evict_last_frame, int64_t pressure_frames) {
  if (bytes >= min_bytes || cache_bytes + bytes > cap)
    return true;
  const bool evicting = pressure_frames < 0 || (evict_last_frame != 0 && frame >= evict_last_frame &&
                                                frame - evict_last_frame < uint64_t(pressure_frames));
  return evicting && cache_bytes * 100 >= cap * pct;
}

// Port 520 (sasrt_renut_kick_stream_copies): appends each entry of 'found' that is neither among the list's last
// 'lookback' entries (as the list was at the call) nor earlier in 'found' itself. Consecutive draws bind the same
// buffers; the take merges whatever is noted, so a stream left out here is one already there.
template <typename List, typename T>
inline void AppendUnseen(List &list, const T *found, size_t n, size_t lookback) {
  if (!found)
    return;
  const size_t tail = list.size() > lookback ? list.size() - lookback : 0;
  for (size_t i = 0; i < n; ++i) {
    bool seen = false;
    for (size_t j = tail; j < list.size() && !seen; ++j)
      seen = list[j] == found[i];
    if (!seen)
      list.push_back(found[i]);
  }
}

}  // namespace renut::gpu
