// pgr3-nx (2026-12-02): the host side of the zlib inflate native (app/src/cpu/hot/pgr3_hand_inflate.h, sub_821B12D0):
// a whole zlib stream decoded by the host's zlib (devkitPro's portlibs zlib 1.3.1 on the Switch), and the verify mode
// (pgr3_inflate_verify) that compares that decode with what the game's own inflate left. PC: no zlib in this SDK, so
// Decode says no and the copy runs.

#include <rex/cvar.h>
#include <rex/logging.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

#if defined(__SWITCH__)
#include <zlib.h>
#endif

REXCVAR_DEFINE_INT32(pgr3_inflate_verify, 0, "PGR3/Debug",
                     "zlib inflate native (sub_821B12D0): this many eligible calls run the game's inflate and the "
                     "host's decode of the same input is compared with what it left (0: off)")
    .range(0, 1000000)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace banjo::hand::inflate_host {

struct Done {
  uint32_t consumed, produced, adler;
};

#if defined(__SWITCH__)
namespace {
// One host stream per thread, set up once and reset for each block (no allocation per call).
struct Stream {
  z_stream z{};
  int bits = 0;  // the windowBits it was set up with (0: not yet)
  ~Stream() {
    if (bits) inflateEnd(&z);
  }
};
thread_local Stream t_stream;

bool Run(const uint8_t* in, uint32_t in_n, uint8_t* out, uint32_t out_n, uint32_t wbits, Done& d) {
  Stream& st = t_stream;
  const int wb = int(wbits);  // a zlib header, a window of 2^wbits (the guest's state->wbits, 8-15)
  if (!st.bits) {
    if (inflateInit2(&st.z, wb) != Z_OK) return false;
    st.bits = wb;
  } else if (inflateReset2(&st.z, wb) != Z_OK) {
    return false;
  } else {
    st.bits = wb;
  }
  st.z.next_in = const_cast<Bytef*>(in);
  st.z.avail_in = in_n;
  st.z.next_out = out;
  st.z.avail_out = out_n;
  const int r = inflate(&st.z, Z_FINISH);
  if (r != Z_STREAM_END) return false;
  d.consumed = in_n - st.z.avail_in;
  d.produced = out_n - st.z.avail_out;
  d.adler = uint32_t(st.z.adler);
  return true;
}
}  // namespace

bool Decode(const uint8_t* in, uint32_t in_n, uint8_t* out, uint32_t out_n, uint32_t wbits, Done& d) {
  return Run(in, in_n, out, out_n, wbits, d);
}
#else
bool Decode(const uint8_t*, uint32_t, uint8_t*, uint32_t, uint32_t, Done&) { return false; }
#endif

namespace {
std::atomic<int32_t> g_verify_left{-1};  // -1: not read yet
std::atomic<uint32_t> g_verified{0}, g_differ{0}, g_unused{0};
}  // namespace

bool VerifyTake() {
#if defined(__SWITCH__)
  int32_t left = g_verify_left.load(std::memory_order_relaxed);
  if (left < 0) {
    left = REXCVAR_GET(pgr3_inflate_verify);
    int32_t expected = -1;
    g_verify_left.compare_exchange_strong(expected, left, std::memory_order_relaxed);
    left = g_verify_left.load(std::memory_order_relaxed);
  }
  while (left > 0) {
    if (g_verify_left.compare_exchange_weak(left, left - 1, std::memory_order_relaxed)) return true;
  }
#endif
  return false;
}

// (the words as the native read them with LdW: values, not the guest's bytes)
void VerifyCheck(const uint8_t* in, uint32_t in_n, const uint8_t* guest_out, uint32_t avail_out, uint32_t wbits,
                 int32_t guest_ret, const uint32_t* sb, const uint32_t* stb, const uint32_t* sa,
                 const uint32_t* sta) {
#if defined(__SWITCH__)
  // The host's decode of the same input, into a buffer of its own.
  std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[avail_out ? avail_out : 1]);
  if (!buf) return;
  Done d{};
  const bool ok = Run(in, in_n, buf.get(), avail_out, wbits, d);
  const uint32_t n = g_verified.fetch_add(1, std::memory_order_relaxed) + 1;
  std::string why;
  if (!ok) {
    // The native would have declined: the original's answer stands; noted, not a difference.
    g_unused.fetch_add(1, std::memory_order_relaxed);
  } else {
    if (guest_ret != 1) why += fmt::format(" return {} (native 1)", guest_ret);
    if (std::memcmp(guest_out, buf.get(), d.produced) != 0) why += " output bytes";
    // (the words as LdW read them: big-endian values)
    struct Want {
      const char* name;
      uint32_t got, want;
    } const want[] = {
        {"next_in", sa[0], sb[0] + d.consumed},       {"avail_in", sa[1], sb[1] - d.consumed},
        {"total_in", sa[2], sb[2] + d.consumed},      {"next_out", sa[3], sb[3] + d.produced},
        {"avail_out", sa[4], sb[4] - d.produced},     {"total_out", sa[5], sb[5] + d.produced},
        {"msg", sa[6], sb[6]},                        {"data_type", sa[11], 64u},
        {"adler", sa[12], d.adler},                   {"mode", sta[0], 26u},
        {"last", sta[1], 1u},                         {"flags", sta[4], 0u},
        {"check", sta[5], d.adler},                   {"total", sta[6], stb[6] + d.produced},
        {"wsize", sta[8], stb[8]},                    {"whave", sta[9], stb[9]},
        {"write", sta[10], stb[10]},                  {"window", sta[11], stb[11]},
        {"hold", sta[12], 0u},                        {"bits", sta[13], 0u},
    };
    for (const Want& w : want)
      if (w.got != w.want) why += fmt::format(" {} {:08X} (native {:08X})", w.name, w.got, w.want);
    if (!why.empty()) {
      const uint32_t k = g_differ.fetch_add(1, std::memory_order_relaxed);
      if (k < 16)
        REXLOG_ERROR("[inflate] verify: a call differs ({} bytes in, {} out):{}", in_n, d.produced, why);
    }
  }
  if (n % 200 == 0 || n == 20)
    REXLOG_INFO("[inflate] verify: {} calls compared, {} differ, {} the native would have declined", n,
                g_differ.load(std::memory_order_relaxed), g_unused.load(std::memory_order_relaxed));
#else
  (void)in, (void)in_n, (void)guest_out, (void)avail_out, (void)wbits, (void)guest_ret, (void)sb, (void)stb, (void)sa,
      (void)sta;
#endif
}

}  // namespace banjo::hand::inflate_host
