// pgr3-nx (2026-12-02): hand-written natives of the Audio Worker (XAudio's render callback). The rules: pgr3_hand_common.h. Included inside
// `namespace banjo::hand` at the end of banjo_hand_natives.h; no #include lines.
//
// This part: XAudio's mixer (docs/pgr3-natives-audio-mix.md). Three natives, all INEXACT in the hand.txt sense (they
// decline while the guard runs and in every form but the running one), each written so that the engine's state is the
// original's: every non-sample guest byte (buffer channel counts, routing gains kept in the entries, the lock's words,
// ring positions, filter state words) is written as the original writes it, in the same order, big-endian, with its
// store cards marked (once per range).
//   sub_82414798  a frame buffer's format change: the channel count, the clear of the new samples (an inlined memset)
//   sub_82412BF8  XAudio's router: the per-entry ramped channel mix under XAudio's lock
//   sub_82410420  XAudio's stereo-to-5.0 reverb (the effect sub_82412378 runs): 256 samples through 38 delay rings
// Declined (no native): sub_82412378 (the reverb's wrapper, 95 instructions, 0.0 % in the console samples: its cost is
// its callees) and sub_82414610 (10 instructions, a frame buffer's three words to the stack: inlined in its callers'
// copies and in the router native).

namespace pgr3_audio_mix {

constexpr uint32_t kMaxChannels = 8;  // a frame buffer with more channels than this declines (5.1 is 6)

[[gnu::always_inline]] inline bool Overlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m) {
  return n != 0 && m != 0 && uint64_t(a) < uint64_t(b) + m && uint64_t(b) < uint64_t(a) + n;
}

// 256 / (48000 / rate), sub_82414798's two divwu and the clrlwi that keeps 16 bits. false: a zero divisor or
// quotient, where the original's twllei traps (the native declines; the copy keeps whatever the trap does).
[[gnu::always_inline]] inline bool FrameSamples(uint32_t rate, uint32_t& out) {
  if (rate == 48000u) {  // the usual rate: no division
    out = 256u;
    return true;
  }
  if (rate == 0) return false;
  const uint32_t q = 48000u / rate;
  if (q == 0) return false;
  out = (256u / q) & 0xFFFFu;
  return true;
}

// What sub_82414798 decides for the buffer object `buf`, a format of `rate` and `channels`, and `flags`.
struct FormatPlan {
  uint32_t code;         // the HRESULT it returns: 0, 0x8007000E (more samples than the buffer holds), 0x8000FFFF
  uint32_t clear_at;     // flags bit 1: the samples it zeroes (sub_82478FF0, the C runtime memset)
  uint32_t clear_bytes;
};
inline bool PlanFormat(uint8_t* base, uint32_t buf, uint32_t rate, uint32_t channels, uint32_t flags, FormatPlan& p) {
  uint32_t spf_new = 0, spf_cap = 0, spf_cur = 0;
  if (!FrameSamples(rate, spf_new) || !FrameSamples(pgr3::LdW(base, buf + 16u), spf_cap) ||
      !FrameSamples(pgr3::LdW(base, buf + 24u), spf_cur))
    return false;
  const uint32_t need = spf_new * channels;                         // mullw r9,r4,r9
  const uint32_t cap = pgr3::LdB(base, buf + 13u) * spf_cap;        // mullw r8,r6,r10
  const uint32_t cur = spf_cur * pgr3::LdB(base, buf + 21u);        // mullw r11,r3,r4
  p.clear_at = p.clear_bytes = 0;
  if (need > cap) {
    p.code = 0x8007000Eu;
    return true;
  }
  const bool all = (flags & 1u) != 0;
  if (!all && cur > need) {
    p.code = 0x8000FFFFu;
    return true;
  }
  p.code = 0;
  if (flags & 2u) {
    const uint32_t from = all ? 0u : cur;
    p.clear_at = pgr3::LdW(base, buf + 28u) + (from << 2);
    p.clear_bytes = (need - from) << 2;
  }
  return true;
}

// One routing entry's gain: lane k of the first vector (start + step * k, vmaddfp) and the step per vector (4 * step).
struct Ramp {
  float g[4];
  float step4;
};

#if defined(__aarch64__)
// dst = src * gain + dst over one channel (256 floats, 1 KB); four vectors a step, each loaded and stored once with one
// byte reversal, the gains of the four in four registers each advanced by 16 steps (the original: one vector a step,
// one gain advanced by 4 steps and stored to the stack each time). Fused multiply-adds (the 360's vmaddfp).
inline void RampAdd(uint8_t* d, const uint8_t* p, const Ramp& r) {
  const float32x4_t s4 = vdupq_n_f32(r.step4), s16 = vdupq_n_f32(r.step4 * 4.0f);
  float32x4_t g0 = vld1q_f32(r.g);
  float32x4_t g1 = vaddq_f32(g0, s4);
  float32x4_t g2 = vaddq_f32(g1, s4);
  float32x4_t g3 = vaddq_f32(g2, s4);
  for (uint32_t b = 0; b < 16; ++b, d += 64, p += 64) {
    const float32x4_t a0 = pgr3::Ld4(p), a1 = pgr3::Ld4(p + 16), a2 = pgr3::Ld4(p + 32), a3 = pgr3::Ld4(p + 48);
    const float32x4_t b0 = pgr3::Ld4(d), b1 = pgr3::Ld4(d + 16), b2 = pgr3::Ld4(d + 32), b3 = pgr3::Ld4(d + 48);
    pgr3::St4(d, vfmaq_f32(b0, a0, g0));
    pgr3::St4(d + 16, vfmaq_f32(b1, a1, g1));
    pgr3::St4(d + 32, vfmaq_f32(b2, a2, g2));
    pgr3::St4(d + 48, vfmaq_f32(b3, a3, g3));
    g0 = vaddq_f32(g0, s16);
    g1 = vaddq_f32(g1, s16);
    g2 = vaddq_f32(g2, s16);
    g3 = vaddq_f32(g3, s16);
  }
}
// dst = src * gain (the router's copy mode, vmulfp128).
inline void RampScale(uint8_t* d, const uint8_t* p, const Ramp& r) {
  const float32x4_t s4 = vdupq_n_f32(r.step4), s16 = vdupq_n_f32(r.step4 * 4.0f);
  float32x4_t g0 = vld1q_f32(r.g);
  float32x4_t g1 = vaddq_f32(g0, s4);
  float32x4_t g2 = vaddq_f32(g1, s4);
  float32x4_t g3 = vaddq_f32(g2, s4);
  for (uint32_t b = 0; b < 16; ++b, d += 64, p += 64) {
    const float32x4_t a0 = pgr3::Ld4(p), a1 = pgr3::Ld4(p + 16), a2 = pgr3::Ld4(p + 32), a3 = pgr3::Ld4(p + 48);
    pgr3::St4(d, vmulq_f32(a0, g0));
    pgr3::St4(d + 16, vmulq_f32(a1, g1));
    pgr3::St4(d + 32, vmulq_f32(a2, g2));
    pgr3::St4(d + 48, vmulq_f32(a3, g3));
    g0 = vaddq_f32(g0, s16);
    g1 = vaddq_f32(g1, s16);
    g2 = vaddq_f32(g2, s16);
    g3 = vaddq_f32(g3, s16);
  }
}
// dst = src + dst (the router without entries, vaddfp).
inline void AddChannel(uint8_t* d, const uint8_t* p) {
  for (uint32_t b = 0; b < 16; ++b, d += 64, p += 64) {
    const float32x4_t a0 = pgr3::Ld4(p), a1 = pgr3::Ld4(p + 16), a2 = pgr3::Ld4(p + 32), a3 = pgr3::Ld4(p + 48);
    const float32x4_t b0 = pgr3::Ld4(d), b1 = pgr3::Ld4(d + 16), b2 = pgr3::Ld4(d + 32), b3 = pgr3::Ld4(d + 48);
    pgr3::St4(d, vaddq_f32(a0, b0));
    pgr3::St4(d + 16, vaddq_f32(a1, b1));
    pgr3::St4(d + 32, vaddq_f32(a2, b2));
    pgr3::St4(d + 48, vaddq_f32(a3, b3));
  }
}
#else
// The PC: the same lane by lane (the gain advanced one vector at a time, as the original; multiply then add).
[[gnu::always_inline]] inline float LdF(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return std::bit_cast<float>(__builtin_bswap32(v));
}
[[gnu::always_inline]] inline void StF(uint8_t* p, float f) {
  const uint32_t v = __builtin_bswap32(std::bit_cast<uint32_t>(f));
  std::memcpy(p, &v, 4);
}
inline void RampAdd(uint8_t* d, const uint8_t* p, const Ramp& r) {
  float g[4] = {r.g[0], r.g[1], r.g[2], r.g[3]};
  for (uint32_t v = 0; v < 64; ++v, d += 16, p += 16) {
    float a[4], b[4];
    for (uint32_t k = 0; k < 4; ++k) {
      a[k] = LdF(p + 4 * k);
      b[k] = LdF(d + 4 * k);
    }
    for (uint32_t k = 0; k < 4; ++k) {
      const float product = a[k] * g[k];
      StF(d + 4 * k, product + b[k]);
      g[k] = g[k] + r.step4;
    }
  }
}
inline void RampScale(uint8_t* d, const uint8_t* p, const Ramp& r) {
  float g[4] = {r.g[0], r.g[1], r.g[2], r.g[3]};
  for (uint32_t v = 0; v < 64; ++v, d += 16, p += 16) {
    float a[4];
    for (uint32_t k = 0; k < 4; ++k) a[k] = LdF(p + 4 * k);
    for (uint32_t k = 0; k < 4; ++k) {
      StF(d + 4 * k, a[k] * g[k]);
      g[k] = g[k] + r.step4;
    }
  }
}
inline void AddChannel(uint8_t* d, const uint8_t* p) {
  for (uint32_t v = 0; v < 64; ++v, d += 16, p += 16) {
    float a[4], b[4];
    for (uint32_t k = 0; k < 4; ++k) {
      a[k] = LdF(p + 4 * k);
      b[k] = LdF(d + 4 * k);
    }
    for (uint32_t k = 0; k < 4; ++k) StF(d + 4 * k, a[k] + b[k]);
  }
}
#endif

}  // namespace pgr3_audio_mix

// ---------------------------------------------------------------------------------------------------------------------
// sub_82414798 - a frame buffer's format change (r3 = the buffer object, r4 = a format or 0 for the buffer's own at
// +12, r5 = flags). From its code: with 48000 / rate (rate at format+4, +16, +24; each a twllei trap at zero) it makes
// samples-per-frame figures: need = spf(format+4) * format channels (byte +1), capacity = spf(+16) * byte +13, current
// = spf(+24) * byte +21. need > capacity: returns 0x8007000E; flags bit 0 clear and current > need: 0x8000FFFF.
// Flags bit 1: zeroes the samples from current (bit 0: from 0) up to need, at the sample pointer +28, through
// sub_82478FF0 (the C runtime memset, inlined in the copy). Then byte +21 = format channels (read again after the
// clear), r3 = 0. Callers: sub_824148C0 (a tail call; sub_82412378 asks for 6 channels at 48 kHz, flags 3),
// sub_8241DA20 (flags 3), sub_8241AC98 and sub_82412BF8 (flags 1). They read r3 only.
// Console (con4_stereo, the race): 122 of 3277 Audio Worker samples (3.7 % of the thread, 1.0 % of a core), 114 of
// them in the inlined memset: 16 bytes a step as four word stores, each with its store-card test.
// The native: the same decisions (no division at 48 kHz), the clear as one memset with its cards marked once, byte +21
// after it as the original. EXACT by construction (the same bytes in the same order; r3 and r4 as the original leaves
// them), listed inexact as the other audio natives. Not written: the original's frame (its LR, r30, r31 saves and back
// chain below r1, dead after the return) and its scratch registers r0, r5-r12, ctr, cr0, cr6 (its callers read r3).
// Declines: a zero rate or a rate over 48000 (the original traps), a clear over 1 MB or not one stretch of memory.
// ---------------------------------------------------------------------------------------------------------------------
namespace n_82414798 {
template <class S>
inline bool Native(PPCContext& __restrict ctx, uint8_t* base, [[maybe_unused]] S& s) {
  if (!On(kN82414798) || !pgr3::Runs<S>()) [[unlikely]] return false;
  const uint32_t buf = ctx.r3.u32;
  const uint32_t fmt = ctx.r4.u32 != 0 ? ctx.r4.u32 : buf + 12u;
  const uint32_t flags = ctx.r5.u32 & 0xFFu;
  pgr3_audio_mix::FormatPlan plan;
  if (!pgr3_audio_mix::PlanFormat(base, buf, pgr3::LdW(base, fmt + 4u), pgr3::LdB(base, fmt + 1u), flags, plan))
    [[unlikely]] return false;
  if (plan.code != 0) {
    ctx.r3.s64 = int64_t(int32_t(plan.code));  // lis/ori: sign-extended
    ctx.r4.u64 = pgr3::LdB(base, buf + 21u);   // lbz r4,21(r31), before the compare
    return true;
  }
  if (plan.clear_bytes != 0) {
    if (plan.clear_bytes > (1u << 20) || !detail::Straight(plan.clear_at, plan.clear_bytes)) [[unlikely]]
      return false;
    std::memset(::banjo::hot::Raw(base, plan.clear_at), 0, plan.clear_bytes);
    ::banjo::hot::Card(base, plan.clear_at, plan.clear_bytes);
  }
  const uint32_t channels = pgr3::LdB(base, fmt + 1u);  // lbz r4,1(r30), after the clear
  pgr3::StB(base, buf + 21u, channels);
  ctx.r3.u64 = 0;
  ctx.r4.u64 = channels;
  return true;
}
}  // namespace n_82414798

// ---------------------------------------------------------------------------------------------------------------------
// sub_82412BF8 - XAudio's router (r3 = the router, r4 / r5 = the source / destination frame buffers, each an interface
// 8 bytes into its object, 0 for none). From its code (240 instructions):
//   - sub_82414610 of each buffer: the words +20, +24, +28 to the stack (channel count byte +21, sample pointer +28;
//     256 floats a channel, 1 KB apart). With router byte +32 == 1: sub_82414798(destination, its format with the
//     channel count of router byte +29, flags 1); an error is returned at once.
//   - XAudio's lock at 0x82949C80 (+4 depth, +8 owner r13, +12 the IRQL): KeRaiseIrqlToDpcLevel, then unless this
//     thread holds it KeAcquireSpinLockAtRaisedIrql, owner and IRQL stored; depth + 1.
//   - With entries (byte +20 of them, 12 bytes each at word +24: source channel byte, destination channel byte, start
//     gain +4, end gain +8): a destination channel past the count is skipped; a source channel past the count is
//     zeroed (memset, 823C6368) when byte +32 is set; else step = (end - start) * (1/256) (0x820AD4E0), the gains of
//     the first vector start + step * {0, 1, 2, 3} (vmaddfp, the lane constants at 0x82000850 .. 0x8200124C), and over
//     the 64 vectors: byte +32 clear dst = src * g + dst, set dst = src * g; g += 4 * step (0x82001190); then the
//     entry's start = its end (stfs f13,4(r10)).
//   - Without entries and with two different buffers: for each destination channel, a source channel adds (byte +32
//     clear) or copies (set, memcpy 823C17A0); past the source channels it ends (clear) or zeroes the channel (set).
//   - The lock released (depth - 1; at 0 the owner and IRQL cleared, KeReleaseSpinLockFromRaisedIrql, KfLowerIrql
//     to the saved IRQL); r3 = 0.
// Console (con4_stereo): 747 of 3277 Audio Worker samples (22.8 % of the thread, 9.3 % of a core); 657 of them in
// the ramp loop (copy +0x13C0..+0x1480): a vector a step with three tbl byte swaps, the gain vector stored to the
// stack, the store-card test of each vector store, the dcbt loop's prfm (59), and one add of the gain chain a vector.
// con2: 99 of 582 (17.0 %), 84 of them in the same windows. The copy also writes the flush mode twice an entry (the
// scalar fsubs, then an unconditional switch on for vmaddfp).
// The native: everything the original reads before its lock decided first (the format change, every range), then the
// lock through the same kernel calls, the entries in their order with each channel mixed four vectors a step
// (pgr3_audio_mix::RampAdd / RampScale / AddChannel), the cards of each destination channel marked once, the flush mode
// set once. INEXACT in the samples only: the four gain vectors advance by 16 steps (one rounding where the original
// makes four), the multiply-add fused; an entry whose start and end gains are both zero leaves the destination as it
// is (byte +32 clear: the original adds src * 0, which differs only for a -0 destination or a non-finite source) or
// zeroes it (set). Exact: the router entries' +4, the buffer's channel count, the lock's words and calls in the
// original's order, r3. Not written: the original's frame (the gain splats and stack copies, dead at the return), its
// scratch registers (r0, r3-r12, f0, f12, f13, v0, v7-v13, cr6).
// Declines (decided before anything is written, from what the original reads before its lock): no source or destination
// buffer, more than kMaxChannels channels, samples not 16-byte aligned, a range that is not one stretch of memory,
// source and destination samples that overlap without being the same, destination samples over the router's fields, a
// format change the original would trap on. The entries are read under the lock, as the original reads them.
// hand.txt calls=: the four kernel imports (the lock), by their import names.
// ---------------------------------------------------------------------------------------------------------------------
namespace n_82412BF8 {
template <class C, class S>
inline bool Native(PPCContext& __restrict ctx, uint8_t* base, S& s) {
  if (!On(kN82412BF8) || !pgr3::Runs<S>()) [[unlikely]] return false;
  constexpr uint32_t kLock = 0x82949C80u;
  const uint32_t router = ctx.r3.u32, src_if = ctx.r4.u32, dst_if = ctx.r5.u32;
  if (src_if == 0 || dst_if == 0) [[unlikely]] return false;
  const uint32_t src_buf = src_if - 8u, dst_buf = dst_if - 8u;
  // sub_82414610 of each buffer (its +21 and +28; its stack copy is not kept).
  const uint32_t src_ch = pgr3::LdB(base, src_buf + 21u), src_smp = pgr3::LdW(base, src_buf + 28u);
  uint32_t dst_ch = pgr3::LdB(base, dst_buf + 21u);
  const uint32_t dst_smp = pgr3::LdW(base, dst_buf + 28u);
  const uint32_t mode = pgr3::LdB(base, router + 32u);
  if (mode == 1) {
    const uint32_t channels = pgr3::LdB(base, router + 29u);
    pgr3_audio_mix::FormatPlan plan;
    // sub_82414798(destination, {byte +1 = channels, word +4 = the destination's word +24}, 1): flags 1 never clears.
    if (!pgr3_audio_mix::PlanFormat(base, dst_buf, pgr3::LdW(base, dst_buf + 24u), channels, 1u, plan)) [[unlikely]]
      return false;
    if (plan.code != 0) {
      ctx.r3.s64 = int64_t(int32_t(plan.code));
      return true;
    }
    dst_ch = channels;
  }
  if (src_ch > pgr3_audio_mix::kMaxChannels || dst_ch > pgr3_audio_mix::kMaxChannels || ((src_smp | dst_smp) & 15u))
    [[unlikely]] return false;
  const uint32_t src_bytes = src_ch << 10, dst_bytes = dst_ch << 10;
  if ((src_bytes && !detail::Straight(src_smp, src_bytes)) || (dst_bytes && !detail::Straight(dst_smp, dst_bytes)))
    [[unlikely]] return false;
  if (src_smp != dst_smp && pgr3_audio_mix::Overlap(src_smp, src_bytes, dst_smp, dst_bytes)) [[unlikely]] return false;
  if (pgr3_audio_mix::Overlap(dst_smp, dst_bytes, router, 36u)) [[unlikely]] return false;
  // Nothing written before this point.
  if (mode == 1) pgr3::StB(base, dst_buf + 21u, dst_ch);  // sub_82414798's stb r4,21(r31)
  const uint64_t sp = ctx.r1.u64;
  ctx.r1.u64 = sp - 272u;  // the original's frame, where its calls run
  C::__imp__KeRaiseIrqlToDpcLevel(ctx, base, s);
  const uint32_t irql = ctx.r3.u32, me = ctx.r13.u32;
  uint32_t depth = pgr3::LdW(base, kLock + 4u);
  if (depth == 0 || pgr3::LdW(base, kLock + 8u) != me) {
    ctx.r3.u64 = kLock;
    C::__imp__KeAcquireSpinLockAtRaisedIrql(ctx, base, s);
    pgr3::StW(base, kLock + 8u, me);
    pgr3::StB(base, kLock + 12u, irql);
    depth = pgr3::LdW(base, kLock + 4u);
  }
  pgr3::StW(base, kLock + 4u, depth + 1u);

  ctx.fpscr.enableFlushMode();  // the VMX unit's mode (the copy switches it per entry; the scalar step math with it)
  uint8_t* const dp = ::banjo::hot::Raw(base, dst_smp);
  const uint8_t* const sp_ = ::banjo::hot::Raw(base, src_smp);
  // Under the lock, as the original: the entry count, the entry array, byte +32 read again at each step (another
  // thread changes the routing under this lock; an entry's +4 store could reach the router's own fields).
  if (pgr3::LdB(base, router + 20u) != 0) {
    const float per_sample = pgr3::Bits(pgr3::LdW(base, 0x820AD4E0u));  // 1/256
    const float per_vector = pgr3::Bits(pgr3::LdW(base, 0x82001190u));  // 4
    const float lane[4] = {pgr3::Bits(pgr3::LdW(base, 0x82000850u)), pgr3::Bits(pgr3::LdW(base, 0x8200084Cu)),
                           pgr3::Bits(pgr3::LdW(base, 0x82000F64u)), pgr3::Bits(pgr3::LdW(base, 0x8200124Cu))};
    for (uint32_t i = 0; i < pgr3::LdB(base, router + 20u); ++i) {
      const uint32_t e = pgr3::LdW(base, router + 24u) + 12u * i;
#if defined(RENUT_PREFETCH_AHEAD)
      // pgr3-nx (2026-12-14): the memory predictor's rule for this function (82412D2C ahead 52: the entries some passes on),
      // which the generated copy has and this native replaces. Asks only: nothing read, no fault.
      pgr3::Prefetch(base, e + 60u);
#endif
      const uint32_t sc = pgr3::LdB(base, e), dc = pgr3::LdB(base, e + 1u);
      if (dc >= dst_ch) continue;
      const uint32_t dst = dst_smp + (dc << 10);
      uint8_t* const d = dp + (dc << 10);
      if (sc >= src_ch) {
        if (pgr3::LdB(base, router + 32u) != 0) {  // memset(dst, 0, 1024); the entry's gains stay
          std::memset(d, 0, 1024);
          ::banjo::hot::Card(base, dst, 1024u);
        }
        continue;
      }
      // The entry read whole before its channel is written (as the original: f13, f0 and the bytes first).
      const uint32_t end_bits = pgr3::LdW(base, e + 8u);
      const float start = pgr3::Bits(pgr3::LdW(base, e + 4u)), end = pgr3::Bits(end_bits);
      const bool scale = pgr3::LdB(base, router + 32u) != 0;
      const uint8_t* const p = sp_ + (sc << 10);
      if (start == 0.0f && end == 0.0f) {  // a silent route
        if (scale) {
          std::memset(d, 0, 1024);
          ::banjo::hot::Card(base, dst, 1024u);
        }
      } else {
        const float step = (end - start) * per_sample;  // fsubs, fmuls
        pgr3_audio_mix::Ramp r;
        r.step4 = step * per_vector;  // fmuls
        for (uint32_t k = 0; k < 4; ++k) r.g[k] = std::fma(step, lane[k], start);  // vmaddfp
        if (scale)
          pgr3_audio_mix::RampScale(d, p, r);
        else
          pgr3_audio_mix::RampAdd(d, p, r);
        ::banjo::hot::Card(base, dst, 1024u);
      }
      pgr3::StW(base, e + 4u, end_bits);  // stfs f13,4(r10): the start of the next ramp
    }
  } else if (src_if != dst_if) {
    for (uint32_t ch = 0; ch < dst_ch; ++ch) {
      const uint32_t dst = dst_smp + (ch << 10);
      uint8_t* const d = dp + (ch << 10);
      const bool copy = pgr3::LdB(base, router + 32u) != 0;
      if (ch >= src_ch) {
        if (!copy) break;
        std::memset(d, 0, 1024);  // 823C6368
      } else if (!copy) {
        pgr3_audio_mix::AddChannel(d, sp_ + (ch << 10));
      } else {
        std::memmove(d, sp_ + (ch << 10), 1024);  // 823C17A0 (the same memory or none of it: tested above)
      }
      ::banjo::hot::Card(base, dst, 1024u);
    }
  }

  depth = pgr3::LdW(base, kLock + 4u);
  if (depth != 0 && pgr3::LdW(base, kLock + 8u) == me) {
    --depth;
    pgr3::StW(base, kLock + 4u, depth);
    if (depth == 0) {
      const uint32_t saved = pgr3::LdB(base, kLock + 12u);
      pgr3::StB(base, kLock + 12u, 0);
      pgr3::StW(base, kLock + 8u, 0);
      ctx.r3.u64 = kLock;
      C::__imp__KeReleaseSpinLockFromRaisedIrql(ctx, base, s);
      ctx.r3.u64 = saved;
      C::__imp__KfLowerIrql(ctx, base, s);
    }
  }
  ctx.r1.u64 = sp;
  ctx.r3.u64 = 0;
  return true;
}
}  // namespace n_82412BF8

// ---------------------------------------------------------------------------------------------------------------------
// sub_82410420 - XAudio's reverb (r3 = the effect's state, 0x4CA00 bytes; r4 = two source channel pointers; r5 = five
// destination channel pointers: front left, front right, centre, surround left, surround right (sub_82412378 passes the
// 5.1 buffer's channels 0, 1, 2, 4, 5: no LFE); r6 = the sample count, 256). Word +100 picks the input: 1 the first
// channel, 2 the second, 3 their sum times 0.5 into both, else the two as they are. Per sample (1530 PowerPC
// instructions, all single-precision): crossfaded taps of the 16384-sample input rings (the tap delays +8 / +12 move
// to a target +16 by a crossfade word +4 stepping 0.0002), one-pole low-pass filters, 38 rings of 128 .. 16384 samples
// (allpass-style sections: a ring position word, masked at each step, the data from 8 bytes past it), and the dry /
// wet mix of each output (word +92 the wet level).
// Console (con4_stereo): 826 of 3277 Audio Worker samples (25.2 % of the thread, 10.9 % of a core), flat (no 64-byte
// window of the copy over 1.9 %): the copy's 6168 AArch64 instructions for 1972 PowerPC ones, a sample paying 207
// stack accesses (byte-swapped guest words: the original keeps ~150 pointers and spilled floats in its frame), 435
// guest loads and 180 guest stores each with a store-card test, a double conversion and a NaN-quieting sequence around
// each lfs / stfs, and the fixed object offsets re-derived from stack words every sample. The native's sample loop is
// about 2,350 AArch64 instructions (GCC 16 -O2 on this header, no store-card test in it; the copy is 6,165 for the
// whole function, most of it the loop).
// The native is the original's statements translated one by one (tools: a scratch generator, docs/pgr3-natives-audio-
// mix.md has its method), with:
//   - registers and the stack frame in host locals (uint32_t / float: the frame never reaches guest memory);
//   - every object access at its fixed offset from one host pointer `o` (an abstract interpretation of the statements
//     knows each pointer the frame holds is r3 + a constant);
//   - the 165 object words the function reads and never writes (coefficients, levels, tap delays, the targets), and
//     the five output pointers, read once at entry instead of every sample;
//   - float arithmetic in single precision as the original's (fmadds as one fused multiply-add, std::fma): the same
//     values as the copy computes (but for a NaN's payload and a parameter another thread changes during the call);
//   - the store cards marked once at the end: the object's stored range and each output's 4 * n bytes.
// A Python differential test (an independent PowerPC interpreter of the listing against the generated statements, 16
// random states, input modes 0-3, 6-43 samples, every ring wrapping) found no differing guest word and no store outside
// the marked ranges (the method: docs/pgr3-natives-audio-mix.md).
// The analysis's assumptions are checked at entry: the 38 ring position words within their masks (each is stored only
// masked, so they stay in range), the object one stretch of memory, the outputs disjoint from the object and from the
// pointer table. Declines: those, and a sample count of 0 or over 4096. Not written: the original's frame (dead at the
// return; its two stores into the caller's parameter area, r5 and r6 at r1 + 36 / + 44, are made), the registers
// (its callers read none: sub_82412378 sets r3 for its next call; the non-volatile ones the original restores).
// ---------------------------------------------------------------------------------------------------------------------
namespace n_82410420 {
[[gnu::always_inline]] inline uint8_t* RvR(uint8_t* base, uint32_t a) { return ::banjo::hot::Raw(base, a); }
[[gnu::always_inline]] inline uint32_t RvLw(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return __builtin_bswap32(v);
}
[[gnu::always_inline]] inline void RvSw(uint8_t* p, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(p, &v, 4);
}
[[gnu::always_inline]] inline float RvF(uint32_t w) { return std::bit_cast<float>(w); }
[[gnu::always_inline]] inline uint32_t RvU(float f) { return std::bit_cast<uint32_t>(f); }
[[gnu::always_inline]] inline float RvLf(const uint8_t* p) { return RvF(RvLw(p)); }
[[gnu::always_inline]] inline void RvSf(uint8_t* p, float f) { RvSw(p, RvU(f)); }
// fmadds frD,frA,frC,frB: frA * frC + frB rounded once to single precision.
[[gnu::always_inline]] inline float RvFma(float a, float c, float b) { return std::fma(a, c, b); }
[[gnu::always_inline]] inline bool RvOverlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m) {
  return uint64_t(a) < uint64_t(b) + m && uint64_t(b) < uint64_t(a) + n;
}

// GENERATED (the method in docs/pgr3-natives-audio-mix.md): each statement carries the PowerPC instruction it is.
template <class S>
inline bool Native(PPCContext& __restrict ctx, uint8_t* base, [[maybe_unused]] S& s) {
  if (!On(kN82410420) || !pgr3::Runs<S>()) [[unlikely]] return false;
  const uint32_t sp = ctx.r1.u32, n = ctx.r6.u32;
  uint32_t r3 = ctx.r3.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32;
  // Declines (nothing written yet): no samples or more than 4096 of them, an object or table that is not one
  // stretch of memory, a ring position out of its ring, an output that overlaps the object or the table.
  if (int32_t(n) <= 0 || n > 4096u) [[unlikely]] return false;
  if (uint64_t(r3) + 0x4CA00u > 0x100000000ull || !detail::Straight(r3 + 0x5Cu, 0x4C9A4u)) [[unlikely]] return false;
  uint8_t* const o = ::banjo::hot::Raw(base, r3 + 0x5Cu);  // the object from offset 0x5C
  // The ring positions (each stored only masked: in range at entry, in range throughout).
  if (RvLw(o + 36) > 0x3FFFu || RvLw(o + 65604) > 0x3FFFu || RvLw(o + 131256) > 0x1FFu) [[unlikely]] return false;
  if (RvLw(o + 133328) > 0x7Fu || RvLw(o + 133884) > 0x7FFu || RvLw(o + 142100) > 0xFFu) [[unlikely]] return false;
  if (RvLw(o + 143148) > 0x1FFu || RvLw(o + 145228) > 0x3FFu || RvLw(o + 149376) > 0x1FFu) [[unlikely]] return false;
  if (RvLw(o + 151448) > 0x7Fu || RvLw(o + 152004) > 0x7FFu || RvLw(o + 160220) > 0xFFu) [[unlikely]] return false;
  if (RvLw(o + 161268) > 0x1FFu || RvLw(o + 163348) > 0x3FFu || RvLw(o + 167468) > 0x1FFu) [[unlikely]] return false;
  if (RvLw(o + 169540) > 0x1FFu || RvLw(o + 171704) > 0xFFFu || RvLw(o + 188136) > 0x1FFu) [[unlikely]] return false;
  if (RvLw(o + 190208) > 0x1FFu || RvLw(o + 192372) > 0xFFFu || RvLw(o + 208804) > 0x7FFu) [[unlikely]] return false;
  if (RvLw(o + 217024) > 0x7FFu || RvLw(o + 225240) > 0x7FFu || RvLw(o + 233456) > 0x3FFu) [[unlikely]] return false;
  if (RvLw(o + 237584) > 0xFFFu || RvLw(o + 254020) > 0x7FFu || RvLw(o + 262240) > 0x7FFu) [[unlikely]] return false;
  if (RvLw(o + 270456) > 0x7FFu || RvLw(o + 278672) > 0x3FFu || RvLw(o + 282800) > 0xFFFu) [[unlikely]] return false;
  if (RvLw(o + 299236) > 0x1FFu || RvLw(o + 301308) > 0x1FFu || RvLw(o + 303380) > 0x1FFu) [[unlikely]] return false;
  if (RvLw(o + 305452) > 0x1FFu || RvLw(o + 307524) > 0x1FFu || RvLw(o + 309596) > 0x1FFu) [[unlikely]] return false;
  if (RvLw(o + 311676) > 0xFFu || RvLw(o + 312732) > 0xFFu) [[unlikely]] return false;
  if (!detail::Straight(r5, 20) || RvOverlap(r5, 20, r3 + 0x5Cu, 0x4C9A4u)) [[unlikely]] return false;
  const uint32_t t0 = pgr3::LdW(base, r5 + 0u);  // output 0
  const uint32_t t4 = pgr3::LdW(base, r5 + 4u);  // output 1
  const uint32_t t8 = pgr3::LdW(base, r5 + 8u);  // output 2
  const uint32_t tc = pgr3::LdW(base, r5 + 12u);  // output 3
  const uint32_t t10 = pgr3::LdW(base, r5 + 16u);  // output 4
  const uint32_t outs[5] = {t0, t4, t8, tc, t10};
  for (const uint32_t out : outs) {
    if (!detail::Straight(out, 4u * n) || RvOverlap(out, 4u * n, r3 + 0x5Cu, 0x4C9A4u) ||
        RvOverlap(out, 4u * n, r5, 20))
      [[unlikely]] return false;
  }
  // The two caller-frame words written below (after these reads here, before them in the original) apart from both.
  if (RvOverlap(sp + 36u, 12, r5, 20) || RvOverlap(sp + 36u, 12, r3 + 0x5Cu, 0x4C9A4u)) [[unlikely]] return false;
  // The object words this function reads and never writes (parameters, coefficients, tap delays), read once.
  const uint32_t h5c = RvLw(o + 0), h60 = RvLw(o + 4), h64 = RvLw(o + 8), h78 = RvLw(o + 28), h10098 = RvLw(o + 65596),
      h200c0 = RvLw(o + 131172), h200c4 = RvLw(o + 131176), h200e0 = RvLw(o + 131204), h200e4 = RvLw(o + 131208),
      h200e8 = RvLw(o + 131212), h200ec = RvLw(o + 131216), h200f0 = RvLw(o + 131220), h200f4 = RvLw(o + 131224),
      h200fc = RvLw(o + 131232), h20100 = RvLw(o + 131236), h20108 = RvLw(o + 131244), h2010c = RvLw(o + 131248),
      h2091c = RvLw(o + 133312), h20920 = RvLw(o + 133316), h20924 = RvLw(o + 133320), h20b34 = RvLw(o + 133848),
      h20b38 = RvLw(o + 133852), h20b40 = RvLw(o + 133860), h20b44 = RvLw(o + 133864), h20b4c = RvLw(o + 133872),
      h20b50 = RvLw(o + 133876), h22b60 = RvLw(o + 142084), h22b64 = RvLw(o + 142088), h22b68 = RvLw(o + 142092),
      h22f78 = RvLw(o + 143132), h22f7c = RvLw(o + 143136), h22f80 = RvLw(o + 143140), h23790 = RvLw(o + 145204),
      h23794 = RvLw(o + 145208), h2379c = RvLw(o + 145216), h237a0 = RvLw(o + 145220), h247b0 = RvLw(o + 149332),
      h247b4 = RvLw(o + 149336), h247b8 = RvLw(o + 149340), h247bc = RvLw(o + 149344), h247c4 = RvLw(o + 149352),
      h247c8 = RvLw(o + 149356), h247d0 = RvLw(o + 149364), h247d4 = RvLw(o + 149368), h24fe4 = RvLw(o + 151432),
      h24fe8 = RvLw(o + 151436), h24fec = RvLw(o + 151440), h251fc = RvLw(o + 151968), h25200 = RvLw(o + 151972),
      h25208 = RvLw(o + 151980), h2520c = RvLw(o + 151984), h25214 = RvLw(o + 151992), h25218 = RvLw(o + 151996),
      h27228 = RvLw(o + 160204), h2722c = RvLw(o + 160208), h27230 = RvLw(o + 160212), h27640 = RvLw(o + 161252),
      h27644 = RvLw(o + 161256), h27648 = RvLw(o + 161260), h27e58 = RvLw(o + 163324), h27e5c = RvLw(o + 163328),
      h27e64 = RvLw(o + 163336), h27e68 = RvLw(o + 163340), h28e78 = RvLw(o + 167452), h28e7c = RvLw(o + 167456),
      h28e80 = RvLw(o + 167460), h29690 = RvLw(o + 169524), h29694 = RvLw(o + 169528), h29698 = RvLw(o + 169532),
      h29ea8 = RvLw(o + 171596), h29eac = RvLw(o + 171600), h29ec0 = RvLw(o + 171620), h29ec4 = RvLw(o + 171624),
      h29ec8 = RvLw(o + 171628), h29ecc = RvLw(o + 171632), h29ee0 = RvLw(o + 171652), h29ee8 = RvLw(o + 171660),
      h29eec = RvLw(o + 171664), h29efc = RvLw(o + 171680), h29f00 = RvLw(o + 171684), h29f08 = RvLw(o + 171692),
      h29f0c = RvLw(o + 171696), h2df1c = RvLw(o + 188096), h2df20 = RvLw(o + 188100), h2df34 = RvLw(o + 188120),
      h2df38 = RvLw(o + 188124), h2df3c = RvLw(o + 188128), h2e74c = RvLw(o + 190192), h2e750 = RvLw(o + 190196),
      h2e754 = RvLw(o + 190200), h2ef64 = RvLw(o + 192264), h2ef68 = RvLw(o + 192268), h2ef7c = RvLw(o + 192288),
      h2ef80 = RvLw(o + 192292), h2ef84 = RvLw(o + 192296), h2ef88 = RvLw(o + 192300), h2ef9c = RvLw(o + 192320),
      h2efa4 = RvLw(o + 192328), h2efa8 = RvLw(o + 192332), h2efb8 = RvLw(o + 192348), h2efbc = RvLw(o + 192352),
      h2efc4 = RvLw(o + 192360), h2efc8 = RvLw(o + 192364), h32fd8 = RvLw(o + 208764), h32fdc = RvLw(o + 208768),
      h32ff0 = RvLw(o + 208788), h32ff4 = RvLw(o + 208792), h32ff8 = RvLw(o + 208796), h35008 = RvLw(o + 217004),
      h3500c = RvLw(o + 217008), h35010 = RvLw(o + 217012), h35014 = RvLw(o + 217016), h37024 = RvLw(o + 225224),
      h37028 = RvLw(o + 225228), h3702c = RvLw(o + 225232), h3903c = RvLw(o + 233440), h39040 = RvLw(o + 233444),
      h39044 = RvLw(o + 233448), h3a054 = RvLw(o + 237560), h3a058 = RvLw(o + 237564), h3a060 = RvLw(o + 237572),
      h3a064 = RvLw(o + 237576), h3e074 = RvLw(o + 253976), h3e07c = RvLw(o + 253984), h3e080 = RvLw(o + 253988),
      h3e090 = RvLw(o + 254004), h3e094 = RvLw(o + 254008), h3e098 = RvLw(o + 254012), h400a8 = RvLw(o + 262220),
      h400ac = RvLw(o + 262224), h400b0 = RvLw(o + 262228), h400b4 = RvLw(o + 262232), h420c4 = RvLw(o + 270440),
      h420c8 = RvLw(o + 270444), h420cc = RvLw(o + 270448), h440dc = RvLw(o + 278656), h440e0 = RvLw(o + 278660),
      h440e4 = RvLw(o + 278664), h450f4 = RvLw(o + 282776), h450f8 = RvLw(o + 282780), h45100 = RvLw(o + 282788),
      h45104 = RvLw(o + 282792), h49114 = RvLw(o + 299192), h4911c = RvLw(o + 299200), h49120 = RvLw(o + 299204),
      h49130 = RvLw(o + 299220), h49134 = RvLw(o + 299224), h49138 = RvLw(o + 299228), h49948 = RvLw(o + 301292),
      h4994c = RvLw(o + 301296), h49950 = RvLw(o + 301300), h4a160 = RvLw(o + 303364), h4a164 = RvLw(o + 303368),
      h4a168 = RvLw(o + 303372), h4a978 = RvLw(o + 305436), h4a97c = RvLw(o + 305440), h4a980 = RvLw(o + 305444),
      h4b190 = RvLw(o + 307508), h4b194 = RvLw(o + 307512), h4b198 = RvLw(o + 307516), h4b9a8 = RvLw(o + 309580),
      h4b9ac = RvLw(o + 309584), h4b9b0 = RvLw(o + 309588), h4c1d0 = RvLw(o + 311668), h4c5f0 = RvLw(o + 312724);
  ctx.fpscr.disableFlushMode();  // the scalar FPU: IEEE denormals, as the copy runs it
  // The caller-frame words the original writes (stw r5,964(r1) / stw r6,972(r1): its parameter save area).
  RvSw(::banjo::hot::Raw(base, sp + 36u), r5);
  RvSw(::banjo::hot::Raw(base, sp + 44u), r6);
  [[maybe_unused]] uint32_t r7 = 0, r8 = 0, r9 = 0, r10 = 0, r11 = 0, r14 = 0, r15 = 0, r16 = 0, r17 = 0, r18 = 0,
      r19 = 0, r20 = 0, r21 = 0, r22 = 0, r23 = 0, r24 = 0, r25 = 0, r26 = 0, r27 = 0, r28 = 0, r29 = 0, r30 = 0,
      r31 = 0;
  [[maybe_unused]] float f0 = 0.0f, f1 = 0.0f, f2 = 0.0f, f3 = 0.0f, f4 = 0.0f, f5 = 0.0f, f6 = 0.0f, f7 = 0.0f,
      f8 = 0.0f, f9 = 0.0f, f10 = 0.0f, f11 = 0.0f, f12 = 0.0f, f13 = 0.0f, f14 = 0.0f, f15 = 0.0f, f16 = 0.0f,
      f17 = 0.0f, f18 = 0.0f, f19 = 0.0f, f20 = 0.0f, f21 = 0.0f, f22 = 0.0f, f23 = 0.0f, f24 = 0.0f, f25 = 0.0f,
      f26 = 0.0f, f27 = 0.0f, f28 = 0.0f, f29 = 0.0f, f30 = 0.0f, f31 = 0.0f;
  [[maybe_unused]] uint32_t s16 = 0, s20 = 0, s24 = 0, s28 = 0, s32 = 0, s36 = 0, s40 = 0, s44 = 0, s48 = 0, s52 = 0,
      s56 = 0, s60 = 0, s64 = 0, s68 = 0, s72 = 0, s76 = 0, s80 = 0, s84 = 0, s88 = 0, s92 = 0, s96 = 0, s100 = 0,
      s104 = 0, s108 = 0, s112 = 0, s116 = 0, s120 = 0, s124 = 0, s128 = 0, s132 = 0, s136 = 0, s140 = 0, s144 = 0,
      s148 = 0, s152 = 0, s156 = 0, s160 = 0, s164 = 0, s168 = 0, s172 = 0, s176 = 0, s180 = 0, s184 = 0, s188 = 0,
      s192 = 0, s196 = 0, s200 = 0, s204 = 0, s208 = 0, s212 = 0, s216 = 0, s220 = 0, s224 = 0, s228 = 0, s232 = 0,
      s236 = 0, s240 = 0, s244 = 0, s248 = 0, s252 = 0, s256 = 0, s260 = 0, s264 = 0, s268 = 0, s272 = 0, s276 = 0,
      s280 = 0, s284 = 0, s288 = 0, s292 = 0, s296 = 0, s300 = 0, s304 = 0, s308 = 0, s312 = 0, s316 = 0, s320 = 0,
      s324 = 0, s328 = 0, s332 = 0, s336 = 0, s340 = 0, s344 = 0, s348 = 0, s352 = 0, s356 = 0, s360 = 0, s364 = 0,
      s368 = 0, s372 = 0, s376 = 0, s380 = 0, s384 = 0, s388 = 0, s392 = 0, s396 = 0, s400 = 0, s404 = 0, s408 = 0,
      s412 = 0, s416 = 0, s420 = 0, s424 = 0, s428 = 0, s432 = 0, s436 = 0, s440 = 0, s444 = 0, s448 = 0, s452 = 0,
      s456 = 0, s460 = 0, s464 = 0, s468 = 0, s472 = 0, s476 = 0, s480 = 0, s484 = 0, s488 = 0, s492 = 0, s496 = 0,
      s500 = 0, s504 = 0, s508 = 0, s512 = 0, s516 = 0, s520 = 0, s524 = 0, s528 = 0, s532 = 0, s536 = 0, s540 = 0,
      s544 = 0, s548 = 0, s552 = 0, s556 = 0, s560 = 0, s564 = 0, s568 = 0, s572 = 0, s576 = 0, s580 = 0, s584 = 0,
      s588 = 0, s592 = 0, s596 = 0, s600 = 0, s604 = 0, s608 = 0, s612 = 0, s616 = 0, s620 = 0, s624 = 0, s964 = 0,
      s972 = 0;
  [[maybe_unused]] bool c6lt = false, c6gt = false, c6eq = false;
  // mflr r12
  // bl 0x82478620
  // addi r12,r1,-152
  // bl 0x82478f50
  // stwu r1,-928(r1)
  r10 = 0x0u;  // li r10,0
  r11 = h64;  // lwz r11,100(r3)
  s964 = r5;  // stw r5,964(r1)
  s972 = r6;  // stw r6,972(r1)
  c6lt = int32_t(r11) < 1; c6gt = int32_t(r11) > 1; c6eq = r11 == 0x1u;  // cmpwi cr6,r11,1
  s76 = r10;  // stw r10,76(r1)
  if (c6eq) goto L_82410484;  // beq cr6,0x82410484
  c6lt = int32_t(r11) < 2; c6gt = int32_t(r11) > 2; c6eq = r11 == 0x2u;  // cmpwi cr6,r11,2
  if (c6eq) goto L_8241047C;  // beq cr6,0x8241047c
  c6lt = int32_t(r11) < 3; c6gt = int32_t(r11) > 3; c6eq = r11 == 0x3u;  // cmpwi cr6,r11,3
  if (!c6eq) goto L_82410468;  // bne cr6,0x82410468
  r9 = 0x1u;  // li r9,1
  s76 = r9;  // stw r9,76(r1)
L_82410468:
  r8 = RvLw(RvR(base, r4));  // lwz r8,0(r4)
  r7 = RvLw(RvR(base, r4 + 4u));  // lwz r7,4(r4)
  s16 = r8;  // stw r8,16(r1)
  s60 = r7;  // stw r7,60(r1)
  goto L_82410490;  // b 0x82410490
L_8241047C:
  r11 = RvLw(RvR(base, r4 + 4u));  // lwz r11,4(r4)
  goto L_82410488;  // b 0x82410488
L_82410484:
  r11 = RvLw(RvR(base, r4));  // lwz r11,0(r4)
L_82410488:
  s60 = r11;  // stw r11,60(r1)
  s16 = r11;  // stw r11,16(r1)
L_82410490:
  c6lt = int32_t(r6) < 0; c6gt = int32_t(r6) > 0; c6eq = r6 == 0x0u;  // cmpwi cr6,r6,0
  if (!c6gt) goto L_824122E0;  // ble cr6,0x824122e0
  r6 = 0x20000u;  // lis r6,2
  r4 = 0x20000u;  // lis r4,2
  r5 = r6 | 0xBCu;  // ori r5,r6,188
  r10 = 0x20000u;  // lis r10,2
  r8 = 0x20000u;  // lis r8,2
  r6 = 0x20000u;  // lis r6,2
  r11 = r4 | 0xDCu;  // ori r11,r4,220
  s56 = r5;  // stw r5,56(r1)
  r9 = r10 | 0xF8u;  // ori r9,r10,248
  r7 = r8 | 0x104u;  // ori r7,r8,260
  r5 = r6 | 0x928u;  // ori r5,r6,2344
  r4 = 0x20000u;  // lis r4,2
  r10 = 0x20000u;  // lis r10,2
  s52 = r11;  // stw r11,52(r1)
  r8 = 0x20000u;  // lis r8,2
  s48 = r9;  // stw r9,48(r1)
  r6 = 0x20000u;  // lis r6,2
  s64 = r7;  // stw r7,64(r1)
  s24 = r5;  // stw r5,24(r1)
  r11 = r4 | 0xB3Cu;  // ori r11,r4,2876
  r9 = r10 | 0xB48u;  // ori r9,r10,2888
  r7 = r8 | 0x2B6Cu;  // ori r7,r8,11116
  r5 = r6 | 0x2F84u;  // ori r5,r6,12164
  r4 = 0x20000u;  // lis r4,2
  r10 = 0x20000u;  // lis r10,2
  s28 = r11;  // stw r11,28(r1)
  r8 = 0x20000u;  // lis r8,2
  s40 = r9;  // stw r9,40(r1)
  r6 = 0x20000u;  // lis r6,2
  s72 = r7;  // stw r7,72(r1)
  s68 = r5;  // stw r5,68(r1)
  r11 = r4 | 0x47C0u;  // ori r11,r4,18368
  r9 = r10 | 0x47CCu;  // ori r9,r10,18380
  r7 = r8 | 0x4FF0u;  // ori r7,r8,20464
  r5 = r6 | 0x5204u;  // ori r5,r6,20996
  r4 = r3 + 0x10000u;  // addis r4,r3,1
  s32 = r11;  // stw r11,32(r1)
  s20 = r9;  // stw r9,20(r1)
  r4 = r4 + 0x9Cu;  // addi r4,r4,156
  s44 = r7;  // stw r7,44(r1)
  s36 = r5;  // stw r5,36(r1)
  s596 = r4;  // stw r4,596(r1)
  r11 = s56;  // lwz r11,56(r1)
  r10 = r3 + r11;  // add r10,r3,r11
  r9 = s52;  // lwz r9,52(r1)
  r7 = s48;  // lwz r7,48(r1)
  r5 = s64;  // lwz r5,64(r1)
  r8 = r3 + r9;  // add r8,r3,r9
  r11 = s24;  // lwz r11,24(r1)
  r6 = r3 + r7;  // add r6,r3,r7
  s180 = r10;  // stw r10,180(r1)
  r4 = r3 + r5;  // add r4,r3,r5
  r10 = r3 + r11;  // add r10,r3,r11
  s404 = r8;  // stw r8,404(r1)
  r9 = s28;  // lwz r9,28(r1)
  r7 = s40;  // lwz r7,40(r1)
  r5 = s72;  // lwz r5,72(r1)
  r8 = r3 + r9;  // add r8,r3,r9
  r11 = s68;  // lwz r11,68(r1)
  s132 = r6;  // stw r6,132(r1)
  r6 = r3 + r7;  // add r6,r3,r7
  s380 = r4;  // stw r4,380(r1)
  r4 = r3 + r5;  // add r4,r3,r5
  s356 = r10;  // stw r10,356(r1)
  r10 = r3 + r11;  // add r10,r3,r11
  s140 = r8;  // stw r8,140(r1)
  r9 = s32;  // lwz r9,32(r1)
  r7 = s20;  // lwz r7,20(r1)
  r5 = s44;  // lwz r5,44(r1)
  r8 = r3 + r9;  // add r8,r3,r9
  r11 = s36;  // lwz r11,36(r1)
  s564 = r6;  // stw r6,564(r1)
  r6 = r3 + r7;  // add r6,r3,r7
  s72 = r4;  // stw r4,72(r1)
  r4 = r3 + r5;  // add r4,r3,r5
  s188 = r10;  // stw r10,188(r1)
  r10 = r3 + r11;  // add r10,r3,r11
  s388 = r8;  // stw r8,388(r1)
  s148 = r6;  // stw r6,148(r1)
  s68 = r4;  // stw r4,68(r1)
  s156 = r10;  // stw r10,156(r1)
  r9 = r3 + 0x20000u;  // addis r9,r3,2
  r7 = r3 + 0x20000u;  // addis r7,r3,2
  r9 = r9 + 0x5210u;  // addi r9,r9,21008
  r7 = r7 + 0x764Cu;  // addi r7,r7,30284
  r8 = r3 + 0x20000u;  // addis r8,r3,2
  r6 = r3 + 0x30000u;  // addis r6,r3,3
  r8 = r8 + 0x7234u;  // addi r8,r8,29236
  s508 = r9;  // stw r9,508(r1)
  r5 = r3 + 0x30000u;  // addis r5,r3,3
  s516 = r7;  // stw r7,516(r1)
  r4 = r3 + 0x30000u;  // addis r4,r3,3
  r11 = r3 + 0x30000u;  // addis r11,r3,3
  r10 = r3 + 0x30000u;  // addis r10,r3,3
  r9 = r3 + 0x30000u;  // addis r9,r3,3
  s92 = r8;  // stw r8,92(r1)
  r7 = r3 + 0x30000u;  // addis r7,r3,3
  r6 = r6 + 0xFFFF8E84u;  // addi r6,r6,-29052
  r5 = r5 + 0xFFFF969Cu;  // addi r5,r5,-26980
  r4 = r4 + 0xFFFF9EB0u;  // addi r4,r4,-24912
  r11 = r11 + 0xFFFF9ED0u;  // addi r11,r11,-24880
  r10 = r10 + 0xFFFF9EE4u;  // addi r10,r10,-24860
  r9 = r9 + 0xFFFF9F04u;  // addi r9,r9,-24828
  s196 = r6;  // stw r6,196(r1)
  r7 = r7 + 0xFFFFDF40u;  // addi r7,r7,-8384
  s412 = r5;  // stw r5,412(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  s204 = r4;  // stw r4,204(r1)
  s572 = r11;  // stw r11,572(r1)
  r6 = r3 + 0x30000u;  // addis r6,r3,3
  r8 = r8 + 0xFFFF9F10u;  // addi r8,r8,-24816
  s164 = r10;  // stw r10,164(r1)
  s212 = r9;  // stw r9,212(r1)
  r5 = r3 + 0x30000u;  // addis r5,r3,3
  s420 = r7;  // stw r7,420(r1)
  r4 = r3 + 0x30000u;  // addis r4,r3,3
  r11 = r3 + 0x30000u;  // addis r11,r3,3
  r10 = r3 + 0x30000u;  // addis r10,r3,3
  r9 = r3 + 0x30000u;  // addis r9,r3,3
  s324 = r8;  // stw r8,324(r1)
  r7 = r3 + 0x30000u;  // addis r7,r3,3
  r6 = r6 + 0xFFFFE758u;  // addi r6,r6,-6312
  r5 = r5 + 0xFFFFEF6Cu;  // addi r5,r5,-4244
  r4 = r4 + 0xFFFFEF8Cu;  // addi r4,r4,-4212
  r11 = r11 + 0xFFFFEFA0u;  // addi r11,r11,-4192
  r10 = r10 + 0xFFFFEFC0u;  // addi r10,r10,-4160
  r9 = r9 + 0xFFFFEFCCu;  // addi r9,r9,-4148
  s220 = r6;  // stw r6,220(r1)
  r7 = r7 + 0x5018u;  // addi r7,r7,20504
  s524 = r5;  // stw r5,524(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  s228 = r4;  // stw r4,228(r1)
  s396 = r11;  // stw r11,396(r1)
  r6 = r3 + 0x30000u;  // addis r6,r3,3
  r8 = r8 + 0x2FFCu;  // addi r8,r8,12284
  s428 = r10;  // stw r10,428(r1)
  s236 = r9;  // stw r9,236(r1)
  r5 = r3 + 0x40000u;  // addis r5,r3,4
  s244 = r7;  // stw r7,244(r1)
  r4 = r3 + 0x40000u;  // addis r4,r3,4
  r11 = r3 + 0x40000u;  // addis r11,r3,4
  r10 = r3 + 0x40000u;  // addis r10,r3,4
  r9 = r3 + 0x40000u;  // addis r9,r3,4
  s612 = r8;  // stw r8,612(r1)
  r7 = r3 + 0x10000u;  // addis r7,r3,1
  r6 = r6 + 0x7030u;  // addi r6,r6,28720
  r5 = r5 + 0xFFFF9048u;  // addi r5,r5,-28600
  r4 = r4 + 0xFFFFA05Cu;  // addi r4,r4,-24484
  r11 = r11 + 0xFFFFE09Cu;  // addi r11,r11,-8036
  r10 = r10 + 0xB8u;  // addi r10,r10,184
  r9 = r9 + 0x20D0u;  // addi r9,r9,8400
  s436 = r6;  // stw r6,436(r1)
  r8 = r3 + 0x68u;  // addi r8,r3,104
  s252 = r5;  // stw r5,252(r1)
  r7 = r7 + 0x88u;  // addi r7,r7,136
  s532 = r4;  // stw r4,532(r1)
  s260 = r11;  // stw r11,260(r1)
  r6 = r3 + 0x20000u;  // addis r6,r3,2
  s444 = r10;  // stw r10,444(r1)
  s268 = r9;  // stw r9,268(r1)
  s468 = r8;  // stw r8,468(r1)
  s556 = r7;  // stw r7,556(r1)
  r5 = r3 + 0x20000u;  // addis r5,r3,2
  r4 = 0x40000u;  // lis r4,4
  r10 = 0x20000u;  // lis r10,2
  r8 = r3 + 0x40000u;  // addis r8,r3,4
  r5 = r5 + 0xC8u;  // addi r5,r5,200
  r9 = r10 | 0xB54u;  // ori r9,r10,2900
  r11 = r4 | 0x50FCu;  // ori r11,r4,20732
  r8 = r8 + 0x40E8u;  // addi r8,r8,16616
  r6 = r6 + 0xA8u;  // addi r6,r6,168
  s32 = r5;  // stw r5,32(r1)
  r7 = r11;  // rotlwi r7,r11,0
  r5 = r9;  // rotlwi r5,r9,0
  s44 = r9;  // stw r9,44(r1)
  s36 = r11;  // stw r11,36(r1)
  r10 = r3 + 0x20000u;  // addis r10,r3,2
  s580 = r8;  // stw r8,580(r1)
  r11 = r3 + 0x20000u;  // addis r11,r3,2
  r9 = r3 + 0x20000u;  // addis r9,r3,2
  s20 = r6;  // stw r6,20(r1)
  r8 = r3 + 0x20000u;  // addis r8,r3,2
  r6 = r3 + r7;  // add r6,r3,r7
  r4 = r3 + r5;  // add r4,r3,r5
  r11 = r11 + 0x3798u;  // addi r11,r11,14232
  r10 = r10 + 0x37A4u;  // addi r10,r10,14244
  r9 = r9 + 0x521Cu;  // addi r9,r9,21020
  r8 = r8 + 0x7E60u;  // addi r8,r8,32352
  s276 = r6;  // stw r6,276(r1)
  s452 = r4;  // stw r4,452(r1)
  r7 = r3 + 0x20000u;  // addis r7,r3,2
  s284 = r11;  // stw r11,284(r1)
  r6 = r3 + 0x30000u;  // addis r6,r3,3
  s540 = r10;  // stw r10,540(r1)
  r5 = r3 + 0x30000u;  // addis r5,r3,3
  s292 = r9;  // stw r9,292(r1)
  r4 = r3 + 0x40000u;  // addis r4,r3,4
  s460 = r8;  // stw r8,460(r1)
  r11 = r3 + 0x50000u;  // addis r11,r3,5
  r10 = r3 + 0x20000u;  // addis r10,r3,2
  r9 = r3 + 0x20000u;  // addis r9,r3,2
  r8 = r3 + 0x20000u;  // addis r8,r3,2
  r7 = r7 + 0x7E6Cu;  // addi r7,r7,32364
  r6 = r6 + 0xFFFFDF24u;  // addi r6,r6,-8412
  r5 = r5 + 0x2FE0u;  // addi r5,r5,12256
  r4 = r4 + 0xFFFFE078u;  // addi r4,r4,-8072
  r11 = r11 + 0xFFFF9118u;  // addi r11,r11,-28392
  r10 = r10 + 0x47B0u;  // addi r10,r10,18352
  s300 = r7;  // stw r7,300(r1)
  r9 = r9 + 0xECu;  // addi r9,r9,236
  s492 = r6;  // stw r6,492(r1)
  r8 = r8 + 0x110u;  // addi r8,r8,272
  s100 = r5;  // stw r5,100(r1)
  s364 = r4;  // stw r4,364(r1)
  r7 = r3 + 0x40000u;  // addis r7,r3,4
  s108 = r11;  // stw r11,108(r1)
  r6 = r3 + 0x20000u;  // addis r6,r3,2
  s116 = r10;  // stw r10,116(r1)
  r5 = r3 + 0x20000u;  // addis r5,r3,2
  s620 = r9;  // stw r9,620(r1)
  r4 = r3 + 0x20000u;  // addis r4,r3,2
  s372 = r8;  // stw r8,372(r1)
  r11 = r3 + 0x40000u;  // addis r11,r3,4
  r10 = r3 + 0x50000u;  // addis r10,r3,5
  r9 = r3 + 0x50000u;  // addis r9,r3,5
  r8 = r3 + 0x50000u;  // addis r8,r3,5
  r7 = r7 + 0x5108u;  // addi r7,r7,20744
  r6 = r6 + 0x47B4u;  // addi r6,r6,18356
  r5 = r5 + 0xE8u;  // addi r5,r5,232
  r4 = r4 + 0x47D8u;  // addi r4,r4,18392
  r11 = r11 + 0xFFFFA068u;  // addi r11,r11,-24472
  r10 = r10 + 0xFFFF913Cu;  // addi r10,r10,-28356
  s124 = r7;  // stw r7,124(r1)
  r9 = r9 + 0xFFFF9954u;  // addi r9,r9,-26284
  s172 = r6;  // stw r6,172(r1)
  r8 = r8 + 0xFFFFA16Cu;  // addi r8,r8,-24212
  s500 = r5;  // stw r5,500(r1)
  s604 = r4;  // stw r4,604(r1)
  r7 = r3 + 0x50000u;  // addis r7,r3,5
  s316 = r11;  // stw r11,316(r1)
  s476 = r10;  // stw r10,476(r1)
  s332 = r9;  // stw r9,332(r1)
  s588 = r8;  // stw r8,588(r1)
  r8 = r3 + 0x20000u;  // addis r8,r3,2
  r4 = r3 + 0x50000u;  // addis r4,r3,5
  r8 = r8 + 0x2F78u;  // addi r8,r8,12152
  r4 = r4 + 0xFFFFC1D4u;  // addi r4,r4,-15916
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r6 = r3 + 0x50000u;  // addis r6,r3,5
  r27 = r27 + 0xFFFFEF7Cu;  // addi r27,r27,-4228
  s96 = r8;  // stw r8,96(r1)
  r8 = r3 + 0x20000u;  // addis r8,r3,2
  s548 = r4;  // stw r4,548(r1)
  r5 = r3 + 0x50000u;  // addis r5,r3,5
  r8 = r8 + 0x7228u;  // addi r8,r8,29224
  r4 = r3 + 0x20000u;  // addis r4,r3,2
  s272 = r27;  // stw r27,272(r1)
  r7 = r7 + 0xFFFFA984u;  // addi r7,r7,-22140
  r6 = r6 + 0xFFFFB19Cu;  // addi r6,r6,-20068
  r5 = r5 + 0xFFFFB9B4u;  // addi r5,r5,-17996
  s112 = r8;  // stw r8,112(r1)
  r8 = r3 + 0x20000u;  // addis r8,r3,2
  r4 = r4 + 0x4FE4u;  // addi r4,r4,20452
  r8 = r8 + 0x7640u;  // addi r8,r8,30272
  s340 = r7;  // stw r7,340(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  s484 = r6;  // stw r6,484(r1)
  r11 = r3 + 0x50000u;  // addis r11,r3,5
  s348 = r5;  // stw r5,348(r1)
  r27 = r27 + 0x5008u;  // addi r27,r27,20488
  r10 = r3 + 0x20000u;  // addis r10,r3,2
  s104 = r4;  // stw r4,104(r1)
  s120 = r8;  // stw r8,120(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  r9 = r3 + 0x20000u;  // addis r9,r3,2
  r8 = r8 + 0xFFFF8E78u;  // addi r8,r8,-29064
  r28 = r3 + 0x30000u;  // addis r28,r3,3
  s352 = r27;  // stw r27,352(r1)
  r11 = r11 + 0xFFFFC5F4u;  // addi r11,r11,-14860
  r10 = r10 + 0x91Cu;  // addi r10,r10,2332
  r9 = r9 + 0x2B60u;  // addi r9,r9,11104
  s136 = r8;  // stw r8,136(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  r7 = r3 + 0x20000u;  // addis r7,r3,2
  r8 = r8 + 0xFFFF9690u;  // addi r8,r8,-26992
  s80 = r11;  // stw r11,80(r1)
  r6 = r3 + 0x20000u;  // addis r6,r3,2
  s84 = r10;  // stw r10,84(r1)
  r5 = r3 + 0x20000u;  // addis r5,r3,2
  s88 = r9;  // stw r9,88(r1)
  r23 = r3 + 0x20000u;  // addis r23,r3,2
  r4 = r3 + 0x20000u;  // addis r4,r3,2
  s160 = r8;  // stw r8,160(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  r22 = r3 + 0x20000u;  // addis r22,r3,2
  r8 = r8 + 0xFFFF9EE0u;  // addi r8,r8,-24864
  r21 = r3 + 0x30000u;  // addis r21,r3,3
  r28 = r28 + 0xFFFFEFB8u;  // addi r28,r28,-4168
  r7 = r7 + 0xF0u;  // addi r7,r7,240
  r6 = r6 + 0xB34u;  // addi r6,r6,2868
  s192 = r8;  // stw r8,192(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  r5 = r5 + 0x47B8u;  // addi r5,r5,18360
  r8 = r8 + 0xFFFF9EA8u;  // addi r8,r8,-24920
  s304 = r28;  // stw r28,304(r1)
  r23 = r23 + 0x3790u;  // addi r23,r23,14224
  r4 = r4 + 0x51FCu;  // addi r4,r4,20988
  r22 = r22 + 0x7E58u;  // addi r22,r22,32344
  r21 = r21 + 0xFFFF9EFCu;  // addi r21,r21,-24836
  s176 = r8;  // stw r8,176(r1)
  r8 = r3 + 0x30000u;  // addis r8,r3,3
  r20 = r3 + 0x30000u;  // addis r20,r3,3
  r8 = r8 + 0xFFFFDF1Cu;  // addi r8,r8,-8420
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r11 = r7 + 0x24u;  // addi r11,r7,36
  r10 = r6 + 0x24u;  // addi r10,r6,36
  r9 = r5 + 0x24u;  // addi r9,r5,36
  s208 = r8;  // stw r8,208(r1)
  r31 = r23 + 0x18u;  // addi r31,r23,24
  r20 = r20 + 0xFFFF9EC0u;  // addi r20,r20,-24896
  r8 = r4 + 0x24u;  // addi r8,r4,36
  r30 = r22 + 0x18u;  // addi r30,r22,24
  r29 = r21 + 0x18u;  // addi r29,r21,24
  r27 = r27 + 0xFFFFDF34u;  // addi r27,r27,-8396
  r25 = r3 + 0x40000u;  // addis r25,r3,4
  s224 = r27;  // stw r27,224(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r24 = s60;  // lwz r24,60(r1)
  r25 = r25 + 0xA8u;  // addi r25,r25,168
  r27 = r27 + 0xFFFFE74Cu;  // addi r27,r27,-6324
  r26 = r3 + 0x40000u;  // addis r26,r3,4
  r15 = 0x0u;  // li r15,0
  r26 = r26 + 0x50F4u;  // addi r26,r26,20724
  s440 = r25;  // stw r25,440(r1)
  r25 = r3 + 0x40000u;  // addis r25,r3,4
  s248 = r27;  // stw r27,248(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r25 = r25 + 0xFFFFE074u;  // addi r25,r25,-8076
  r27 = r27 + 0xFFFFEF9Cu;  // addi r27,r27,-4196
  s56 = r15;  // stw r15,56(r1)
  s480 = r26;  // stw r26,480(r1)
  r28 = r28 + 0x18u;  // addi r28,r28,24
  r26 = r26 + 0x18u;  // addi r26,r26,24
  s416 = r25;  // stw r25,416(r1)
  r25 = r3 + 0x40000u;  // addis r25,r3,4
  s288 = r27;  // stw r27,288(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r25 = r25 + 0xFFFFE090u;  // addi r25,r25,-8048
  r27 = r27 + 0x2FF0u;  // addi r27,r27,12272
  s424 = r25;  // stw r25,424(r1)
  r25 = r3 + 0x40000u;  // addis r25,r3,4
  s328 = r27;  // stw r27,328(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r25 = r25 + 0x20C4u;  // addi r25,r25,8388
  r27 = r27 + 0x7024u;  // addi r27,r27,28708
  s448 = r25;  // stw r25,448(r1)
  r25 = r3 + 0x40000u;  // addis r25,r3,4
  s360 = r27;  // stw r27,360(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r25 = r25 + 0x40DCu;  // addi r25,r25,16604
  r27 = r27 + 0xFFFFEF64u;  // addi r27,r27,-4252
  s464 = r25;  // stw r25,464(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  s264 = r27;  // stw r27,264(r1)
  r27 = r3 + 0x30000u;  // addis r27,r3,3
  r25 = r25 + 0xFFFF9114u;  // addi r25,r25,-28396
  r27 = r27 + 0x2FD8u;  // addi r27,r27,12248
  s496 = r25;  // stw r25,496(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  s312 = r27;  // stw r27,312(r1)
  r27 = r3 + 0x40000u;  // addis r27,r3,4
  r25 = r25 + 0xFFFF9130u;  // addi r25,r25,-28368
  r27 = r27 + 0xFFFF903Cu;  // addi r27,r27,-28612
  s504 = r25;  // stw r25,504(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  s376 = r27;  // stw r27,376(r1)
  r27 = r3 + 0x40000u;  // addis r27,r3,4
  r25 = r25 + 0xFFFF9948u;  // addi r25,r25,-26296
  r27 = r27 + 0xFFFFA054u;  // addi r27,r27,-24492
  s512 = r25;  // stw r25,512(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  s408 = r27;  // stw r27,408(r1)
  r27 = r27 + 0x18u;  // addi r27,r27,24
  r25 = r25 + 0xFFFFA160u;  // addi r25,r25,-24224
  s520 = r25;  // stw r25,520(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  r25 = r25 + 0xFFFFA978u;  // addi r25,r25,-22152
  s528 = r25;  // stw r25,528(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  r25 = r25 + 0xFFFFB190u;  // addi r25,r25,-20080
  s536 = r25;  // stw r25,536(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  r25 = r25 + 0xFFFFB9A8u;  // addi r25,r25,-18008
  s552 = r25;  // stw r25,552(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  r25 = r25 + 0xFFFFC1C0u;  // addi r25,r25,-15936
  s568 = r25;  // stw r25,568(r1)
  r25 = r3 + 0x50000u;  // addis r25,r3,5
  r25 = r25 + 0xFFFFC5E0u;  // addi r25,r25,-14880
  s584 = r25;  // stw r25,584(r1)
  r25 = s16;  // lwz r25,16(r1)
  r25 = r25 - r24;  // subf r25,r24,r25
  s44 = r25;  // stw r25,44(r1)
  r25 = s972;  // lwz r25,972(r1)
  s64 = r25;  // stw r25,64(r1)
  r19 = 0x82000000u;  // lis r19,-32256
  r24 = 0x82000000u;  // lis r24,-32256
  r25 = 0x82000000u;  // lis r25,-32256
  r16 = 0x820C0000u;  // lis r16,-32244
  r17 = 0x82000000u;  // lis r17,-32256
  r18 = 0x82000000u;  // lis r18,-32256
  f0 = RvLf(RvR(base, r19 + 3940u));  // lfs f0,3940(r19)
  f12 = RvLf(RvR(base, r24 + 3752u));  // lfs f12,3752(r24)
  r24 = s32;  // lwz r24,32(r1)
  f13 = RvLf(RvR(base, r25 + 4240u));  // lfs f13,4240(r25)
  r25 = s20;  // lwz r25,20(r1)
  f11 = RvLf(RvR(base, r16 + 28992u));  // lfs f11,28992(r16)
  s308 = RvU(f0);  // stfs f0,308(r1)
  f0 = RvLf(RvR(base, r18 + 2124u));  // lfs f0,2124(r18)
  f29 = RvLf(RvR(base, r17 + 2128u));  // lfs f29,2128(r17)
  s52 = RvU(f13);  // stfs f13,52(r1)
  s36 = RvU(f12);  // stfs f12,36(r1)
  s16 = RvU(f11);  // stfs f11,16(r1)
  goto L_82410B3C;  // b 0x82410b3c
L_82410B38:
  f12 = RvF(s36);  // lfs f12,36(r1)
L_82410B3C:
  r18 = s76;  // lwz r18,76(r1)
  r19 = s60;  // lwz r19,60(r1)
  c6lt = int32_t(r18) < 1; c6gt = int32_t(r18) > 1; c6eq = r18 == 0x1u;  // cmpwi cr6,r18,1
  r18 = s44;  // lwz r18,44(r1)
  r19 = r15 + r19;  // add r19,r15,r19
  f11 = RvLf(RvR(base, r18 + r19));  // lfsx f11,r18,r19
  f10 = RvLf(RvR(base, r19));  // lfs f10,0(r19)
  s28 = RvU(f11);  // stfs f11,28(r1)
  s40 = RvU(f10);  // stfs f10,40(r1)
  if (!c6eq) goto L_82410B74;  // bne cr6,0x82410b74
  f10 = f10 + f11;  // fadds f10,f10,f11
  f13 = f10 * f13;  // fmuls f13,f10,f13
  s28 = RvU(f13);  // stfs f13,28(r1)
  s40 = RvU(f13);  // stfs f13,40(r1)
L_82410B74:
  r19 = s72;  // lwz r19,72(r1)
  f4 = RvLf(o + 142096);  // lfs f4,0(r19)
  r19 = s68;  // lwz r19,68(r1)
  f3 = RvLf(o + 151444);  // lfs f3,0(r19)
  r19 = s324;  // lwz r19,324(r1)
  f13 = RvLf(o + 171700);  // lfs f13,0(r19)
  r19 = s356;  // lwz r19,356(r1)
  s576 = RvU(f13);  // stfs f13,576(r1)
  f2 = RvLf(o + 133324);  // lfs f2,0(r19)
  r19 = s92;  // lwz r19,92(r1)
  f1 = RvLf(o + 160216);  // lfs f1,0(r19)
  r19 = s492;  // lwz r19,492(r1)
  f11 = RvLf(o + 188104);  // lfs f11,0(r19)
  r19 = s100;  // lwz r19,100(r1)
  f10 = RvLf(o + 208772);  // lfs f10,0(r19)
  r19 = s364;  // lwz r19,364(r1)
  f31 = RvLf(o + 253980);  // lfs f31,0(r19)
  r19 = s108;  // lwz r19,108(r1)
  f9 = RvLf(o + 299196);  // lfs f9,0(r19)
  r19 = s620;  // lwz r19,620(r1)
  s24 = RvU(f9);  // stfs f9,24(r1)
  f7 = RvF(h200ec);  // lfs f7,0(r19)
  r19 = s116;  // lwz r19,116(r1)
  f30 = RvF(h247b0);  // lfs f30,0(r19)
  r19 = s372;  // lwz r19,372(r1)
  f17 = RvLf(o + 131252);  // lfs f17,0(r19)
  r19 = s124;  // lwz r19,124(r1)
  f6 = RvLf(o + 282796);  // lfs f6,0(r19)
  r19 = s500;  // lwz r19,500(r1)
  f5 = RvF(h200e8);  // lfs f5,0(r19)
  r19 = s132;  // lwz r19,132(r1)
  f9 = RvLf(o + 131228);  // lfs f9,0(r19)
  r19 = s380;  // lwz r19,380(r1)
  f8 = RvLf(o + 131240);  // lfs f8,0(r19)
  r19 = s140;  // lwz r19,140(r1)
  f28 = f9 + f8;  // fadds f28,f9,f8
  f27 = RvLf(o + 133856);  // lfs f27,0(r19)
  r19 = s564;  // lwz r19,564(r1)
  f9 = RvLf(o + 133868);  // lfs f9,0(r19)
  r19 = s148;  // lwz r19,148(r1)
  f27 = f27 + f9;  // fadds f27,f27,f9
  f8 = RvLf(o + 149360);  // lfs f8,0(r19)
  r19 = s388;  // lwz r19,388(r1)
  f9 = RvLf(o + 149348);  // lfs f9,0(r19)
  r19 = s156;  // lwz r19,156(r1)
  f26 = f8 + f9;  // fadds f26,f8,f9
  f25 = RvLf(o + 151976);  // lfs f25,0(r19)
  r19 = s508;  // lwz r19,508(r1)
  f8 = RvLf(o + 151988);  // lfs f8,0(r19)
  r19 = s164;  // lwz r19,164(r1)
  f25 = f25 + f8;  // fadds f25,f25,f8
  f9 = RvLf(o + 171656);  // lfs f9,0(r19)
  r19 = s396;  // lwz r19,396(r1)
  f24 = f9 * f12;  // fmuls f24,f9,f12
  f9 = RvLf(o + 32);  // lfs f9,124(r3)
  f8 = RvLf(o + 192324);  // lfs f8,0(r19)
  r19 = s172;  // lwz r19,172(r1)
  f23 = f8 * f12;  // fmuls f23,f8,f12
  f16 = RvF(h247b4);  // lfs f16,0(r19)
  r19 = s596;  // lwz r19,596(r1)
  f22 = RvLf(o + 65600);  // lfs f22,0(r19)
  r19 = s180;  // lwz r19,180(r1)
  f21 = RvLf(o + 131168);  // lfs f21,0(r19)
  r19 = s404;  // lwz r19,404(r1)
  f20 = RvLf(o + 131200);  // lfs f20,0(r19)
  r19 = s188;  // lwz r19,188(r1)
  f19 = RvLf(o + 143144);  // lfs f19,0(r19)
  r19 = s516;  // lwz r19,516(r1)
  f12 = RvLf(o + 161264);  // lfs f12,0(r19)
  r19 = s196;  // lwz r19,196(r1)
  s128 = RvU(f12);  // stfs f12,128(r1)
  f8 = RvLf(o + 167464);  // lfs f8,0(r19)
  r19 = s412;  // lwz r19,412(r1)
  s168 = RvU(f8);  // stfs f8,168(r1)
  f12 = RvLf(o + 169536);  // lfs f12,0(r19)
  r19 = s204;  // lwz r19,204(r1)
  s32 = RvU(f12);  // stfs f12,32(r1)
  f8 = RvLf(o + 171604);  // lfs f8,0(r19)
  r19 = s572;  // lwz r19,572(r1)
  s184 = RvU(f8);  // stfs f8,184(r1)
  f12 = RvLf(o + 171636);  // lfs f12,0(r19)
  r19 = s212;  // lwz r19,212(r1)
  s200 = RvU(f12);  // stfs f12,200(r1)
  f15 = f4 * f7;  // fmuls f15,f4,f7
  f14 = f6 + f13;  // fadds f14,f6,f13
  f13 = f2 * f5;  // fmuls f13,f2,f5
  s20 = RvU(f13);  // stfs f13,20(r1)
  f8 = RvLf(o + 171688);  // lfs f8,0(r19)
  r19 = s420;  // lwz r19,420(r1)
  s216 = RvU(f8);  // stfs f8,216(r1)
  f12 = RvLf(o + 188132);  // lfs f12,0(r19)
  r19 = s220;  // lwz r19,220(r1)
  s256 = RvU(f12);  // stfs f12,256(r1)
  f8 = RvLf(o + 190204);  // lfs f8,0(r19)
  r19 = s524;  // lwz r19,524(r1)
  s232 = RvU(f8);  // stfs f8,232(r1)
  f12 = RvLf(o + 192272);  // lfs f12,0(r19)
  r19 = s228;  // lwz r19,228(r1)
  s280 = RvU(f12);  // stfs f12,280(r1)
  f8 = RvLf(o + 192304);  // lfs f8,0(r19)
  r19 = s428;  // lwz r19,428(r1)
  s296 = RvU(f8);  // stfs f8,296(r1)
  f12 = RvLf(o + 192356);  // lfs f12,0(r19)
  r19 = s236;  // lwz r19,236(r1)
  s320 = RvU(f12);  // stfs f12,320(r1)
  f8 = RvLf(o + 192368);  // lfs f8,0(r19)
  r19 = s612;  // lwz r19,612(r1)
  s48 = RvU(f8);  // stfs f8,48(r1)
  f12 = RvLf(o + 208800);  // lfs f12,0(r19)
  r19 = s244;  // lwz r19,244(r1)
  s344 = RvU(f12);  // stfs f12,344(r1)
  f8 = RvLf(o + 217020);  // lfs f8,0(r19)
  r19 = s436;  // lwz r19,436(r1)
  s368 = RvU(f8);  // stfs f8,368(r1)
  f12 = RvLf(o + 225236);  // lfs f12,0(r19)
  r19 = s252;  // lwz r19,252(r1)
  s384 = RvU(f12);  // stfs f12,384(r1)
  f8 = RvLf(o + 233452);  // lfs f8,0(r19)
  r19 = s532;  // lwz r19,532(r1)
  s392 = RvU(f8);  // stfs f8,392(r1)
  f8 = RvLf(o + 237568);  // lfs f8,0(r19)
  r19 = s260;  // lwz r19,260(r1)
  f12 = RvLf(o + 254016);  // lfs f12,0(r19)
  r19 = s444;  // lwz r19,444(r1)
  s400 = RvU(f12);  // stfs f12,400(r1)
  f12 = RvLf(o + 262236);  // lfs f12,0(r19)
  r19 = s268;  // lwz r19,268(r1)
  s456 = RvU(f12);  // stfs f12,456(r1)
  f7 = RvLf(o + 270452);  // lfs f7,0(r19)
  r19 = s580;  // lwz r19,580(r1)
  s472 = RvU(f7);  // stfs f7,472(r1)
  f12 = RvLf(o + 278668);  // lfs f12,0(r19)
  r19 = s276;  // lwz r19,276(r1)
  s488 = RvU(f12);  // stfs f12,488(r1)
  f7 = RvLf(o + 282784);  // lfs f7,0(r19)
  r19 = s452;  // lwz r19,452(r1)
  f6 = RvLf(o + 133880);  // lfs f6,0(r19)
  r19 = s284;  // lwz r19,284(r1)
  f5 = RvLf(o + 145212);  // lfs f5,0(r19)
  r19 = s540;  // lwz r19,540(r1)
  s152 = RvU(f5);  // stfs f5,152(r1)
  f13 = RvLf(o + 145224);  // lfs f13,0(r19)
  r19 = s292;  // lwz r19,292(r1)
  f5 = RvLf(o + 152000);  // lfs f5,0(r19)
  r19 = s460;  // lwz r19,460(r1)
  f12 = RvLf(o + 163332);  // lfs f12,0(r19)
  r19 = s300;  // lwz r19,300(r1)
  s240 = RvU(f12);  // stfs f12,240(r1)
  f12 = f10 + f11;  // fadds f12,f10,f11
  f11 = f10 - f11;  // fsubs f11,f10,f11
  f10 = RvF(s24);  // lfs f10,24(r1)
  s336 = RvU(f12);  // stfs f12,336(r1)
  f10 = f10 + f31;  // fadds f10,f10,f31
  s144 = RvU(f10);  // stfs f10,144(r1)
  f12 = RvLf(o + 163344);  // lfs f12,0(r19)
  r19 = s604;  // lwz r19,604(r1)
  f10 = RvF(s24);  // lfs f10,24(r1)
  f18 = f10 - f31;  // fsubs f18,f10,f31
  s432 = RvU(f11);  // stfs f11,432(r1)
  f10 = RvFma(f30, f3, f15);  // fmadds f10,f30,f3,f15
  f30 = RvF(s20);  // lfs f30,20(r1)
  f11 = RvLf(o + 149372);  // lfs f11,0(r19)
  r19 = s316;  // lwz r19,316(r1)
  f10 = f10 + f17;  // fadds f10,f10,f17
  f15 = RvF(s48);  // lfs f15,48(r1)
  f16 = RvFma(f16, f1, f30);  // fmadds f16,f16,f1,f30
  f30 = RvF(h60);  // lfs f30,96(r3)
  r18 = s468;  // lwz r18,468(r1)
  f17 = RvLf(o + 237580);  // lfs f17,0(r19)
  r19 = s548;  // lwz r19,548(r1)
  f15 = f17 + f15;  // fadds f15,f17,f15
  r16 = RvLw(o + 24);  // lwz r16,12(r18)
  r17 = RvLw(o + 20);  // lwz r17,8(r18)
  f17 = RvLf(o + 311672);  // lfs f17,0(r19)
  r19 = s80;  // lwz r19,80(r1)
  f31 = RvFma(f10, f30, f14);  // fmadds f31,f10,f30,f14
  f10 = RvF(s308);  // lfs f10,308(r1)
  f17 = f17 * f10;  // fmuls f17,f17,f10
  s616 = RvU(f17);  // stfs f17,616(r1)
  f16 = f16 + f11;  // fadds f16,f16,f11
  f11 = RvLf(o + 16);  // lfs f11,4(r18)
  c6lt = f11 < f29; c6gt = f11 > f29; c6eq = f11 == f29;  // fcmpu cr6,f11,f29
  f14 = RvLf(o + 312728);  // lfs f14,0(r19)
  r19 = s476;  // lwz r19,476(r1)
  f14 = f14 * f10;  // fmuls f14,f14,f10
  s624 = RvU(f14);  // stfs f14,624(r1)
  f17 = RvLf(o + 299232);  // lfs f17,0(r19)
  r19 = s332;  // lwz r19,332(r1)
  f31 = f31 * f10;  // fmuls f31,f31,f10
  f30 = RvFma(f16, f30, f15);  // fmadds f30,f16,f30,f15
  f16 = f0 - f11;  // fsubs f16,f0,f11
  f14 = RvLf(o + 301304);  // lfs f14,0(r19)
  r19 = s588;  // lwz r19,588(r1)
  s592 = RvU(f14);  // stfs f14,592(r1)
  f14 = RvLf(o + 303376);  // lfs f14,0(r19)
  r19 = s340;  // lwz r19,340(r1)
  s24 = RvU(f14);  // stfs f14,24(r1)
  f30 = f30 * f10;  // fmuls f30,f30,f10
  f14 = RvLf(o + 305448);  // lfs f14,0(r19)
  r19 = s484;  // lwz r19,484(r1)
  s600 = RvU(f14);  // stfs f14,600(r1)
  f14 = RvLf(o + 307520);  // lfs f14,0(r19)
  r19 = s348;  // lwz r19,348(r1)
  s560 = RvU(f14);  // stfs f14,560(r1)
  f14 = RvLf(o + 309592);  // lfs f14,0(r19)
  r19 = r18 + 0x18u;  // addi r19,r18,24
  s608 = RvU(f14);  // stfs f14,608(r1)
  f14 = RvF(s52);  // lfs f14,52(r1)
  r15 = RvLw(o + 36);  // lwz r15,0(r19)
  r14 = r15;  // mr r14,r15
  r16 = r15 - r16;  // subf r16,r16,r15
  r14 = r14 - r17;  // subf r14,r17,r14
  r15 = r16 & 0x3FFFu;  // clrlwi r15,r16,18
  r16 = r14 & 0x3FFFu;  // clrlwi r16,r14,18
  r15 = r15 + 0x2u;  // addi r15,r15,2
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r15 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r15,r15,2,0,29
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f10 = RvLf(o + (36u + r15));  // lfsx f10,r15,r19
  f15 = RvLf(o + (36u + r16));  // lfsx f15,r16,r19
  f10 = f10 * f11;  // fmuls f10,f10,f11
  s20 = RvU(f15);  // stfs f15,20(r1)
  f15 = f30 + f31;  // fadds f15,f30,f31
  f15 = f15 * f14;  // fmuls f15,f15,f14
  s544 = RvU(f15);  // stfs f15,544(r1)
  f15 = RvF(s20);  // lfs f15,20(r1)
  f10 = RvFma(f16, f15, f10);  // fmadds f10,f16,f15,f10
  RvSf(o + 32, f10);  // stfs f10,20(r18)
  if (!c6gt) goto L_82410F14;  // ble cr6,0x82410f14
  f10 = RvF(s16);  // lfs f10,16(r1)
  f11 = f11 - f10;  // fsubs f11,f11,f10
  goto L_82410F34;  // b 0x82410f34
L_82410F14:
  r16 = h78;  // lwz r16,16(r18)
  c6lt = r16 < r17; c6gt = r16 > r17; c6eq = r16 == r17;  // cmplw cr6,r16,r17
  if (c6eq) goto L_82410F28;  // beq cr6,0x82410f28
  f11 = f0;  // fmr f11,f0
  goto L_82410F2C;  // b 0x82410f2c
L_82410F28:
  f11 = f29;  // fmr f11,f29
L_82410F2C:
  RvSw(o + 24, r17);  // stw r17,12(r18)
  RvSw(o + 20, r16);  // stw r16,8(r18)
L_82410F34:
  RvSf(o + 16, f11);  // stfs f11,4(r18)
  r18 = RvLw(o + 36);  // lwz r18,0(r19)
  f10 = RvF(s28);  // lfs f10,28(r1)
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  RvSf(o + (36u + r18), f10);  // stfsx f10,r18,r19
  r18 = RvLw(o + 36);  // lwz r18,0(r19)
  r18 = r18 + 0x1u;  // addi r18,r18,1
  r18 = r18 & 0x3FFFu;  // clrlwi r18,r18,18
  RvSw(o + 36, r18);  // stw r18,0(r19)
  r18 = s556;  // lwz r18,556(r1)
  r19 = r18 + 0x18u;  // addi r19,r18,24
  r14 = RvLw(o + 65592);  // lwz r14,12(r18)
  f11 = RvLf(o + 65584);  // lfs f11,4(r18)
  r17 = RvLw(o + 65588);  // lwz r17,8(r18)
  f15 = f0 - f11;  // fsubs f15,f0,f11
  r16 = RvLw(o + 65604);  // lwz r16,0(r19)
  c6lt = f11 < f29; c6gt = f11 > f29; c6eq = f11 == f29;  // fcmpu cr6,f11,f29
  r15 = r16;  // mr r15,r16
  r16 = r16 - r14;  // subf r16,r14,r16
  r16 = r16 & 0x3FFFu;  // clrlwi r16,r16,18
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f10 = RvLf(o + (65604u + r16));  // lfsx f10,r16,r19
  r16 = r15 - r17;  // subf r16,r17,r15
  f10 = f10 * f11;  // fmuls f10,f10,f11
  r16 = r16 & 0x3FFFu;  // clrlwi r16,r16,18
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f16 = RvLf(o + (65604u + r16));  // lfsx f16,r16,r19
  f10 = RvFma(f15, f16, f10);  // fmadds f10,f15,f16,f10
  RvSf(o + 65600, f10);  // stfs f10,20(r18)
  if (!c6gt) goto L_82410FC4;  // ble cr6,0x82410fc4
  f10 = RvF(s16);  // lfs f10,16(r1)
  f11 = f11 - f10;  // fsubs f11,f11,f10
  goto L_82410FE4;  // b 0x82410fe4
L_82410FC4:
  r16 = h10098;  // lwz r16,16(r18)
  c6lt = r16 < r17; c6gt = r16 > r17; c6eq = r16 == r17;  // cmplw cr6,r16,r17
  if (c6eq) goto L_82410FD8;  // beq cr6,0x82410fd8
  f11 = f0;  // fmr f11,f0
  goto L_82410FDC;  // b 0x82410fdc
L_82410FD8:
  f11 = f29;  // fmr f11,f29
L_82410FDC:
  RvSw(o + 65592, r17);  // stw r17,12(r18)
  RvSw(o + 65588, r16);  // stw r16,8(r18)
L_82410FE4:
  RvSf(o + 65584, f11);  // stfs f11,4(r18)
  r18 = RvLw(o + 65604);  // lwz r18,0(r19)
  f10 = RvF(s40);  // lfs f10,40(r1)
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  RvSf(o + (65604u + r18), f10);  // stfsx f10,r18,r19
  r18 = RvLw(o + 65604);  // lwz r18,0(r19)
  r18 = r18 + 0x1u;  // addi r18,r18,1
  r18 = r18 & 0x3FFFu;  // clrlwi r18,r18,18
  RvSw(o + 65604, r18);  // stw r18,0(r19)
  f11 = RvF(h200c4);  // lfs f11,28(r25)
  f14 = f0 - f11;  // fsubs f14,f0,f11
  f10 = RvLf(o + 131164);  // lfs f10,16(r25)
  f16 = RvF(h200c0);  // lfs f16,24(r25)
  f11 = f10 * f11;  // fmuls f11,f10,f11
  f15 = RvLf(o + 131168);  // lfs f15,20(r25)
  f16 = f14 * f16;  // fmuls f16,f14,f16
  f9 = RvFma(f16, f9, f11);  // fmadds f9,f16,f9,f11
  RvSf(o + 131164, f9);  // stfs f9,16(r25)
  f11 = RvF(h200c4);  // lfs f11,28(r25)
  f16 = f0 - f11;  // fsubs f16,f0,f11
  f9 = RvF(h200c0);  // lfs f9,24(r25)
  f11 = f15 * f11;  // fmuls f11,f15,f11
  f9 = f16 * f9;  // fmuls f9,f16,f9
  f11 = RvFma(f9, f10, f11);  // fmadds f11,f9,f10,f11
  RvSf(o + 131168, f11);  // stfs f11,20(r25)
  f11 = RvF(h200e4);  // lfs f11,28(r24)
  f15 = f0 - f11;  // fsubs f15,f0,f11
  f10 = RvLf(o + 131196);  // lfs f10,16(r24)
  f9 = RvF(h200e0);  // lfs f9,24(r24)
  f11 = f10 * f11;  // fmuls f11,f10,f11
  f16 = RvLf(o + 131200);  // lfs f16,20(r24)
  f9 = f15 * f9;  // fmuls f9,f15,f9
  f11 = RvFma(f9, f22, f11);  // fmadds f11,f9,f22,f11
  RvSf(o + 131196, f11);  // stfs f11,16(r24)
  f11 = RvF(h200e4);  // lfs f11,28(r24)
  f22 = f0 - f11;  // fsubs f22,f0,f11
  f9 = RvF(h200e0);  // lfs f9,24(r24)
  f11 = f16 * f11;  // fmuls f11,f16,f11
  f9 = f22 * f9;  // fmuls f9,f22,f9
  f11 = RvFma(f9, f10, f11);  // fmadds f11,f9,f10,f11
  RvSf(o + 131200, f11);  // stfs f11,20(r24)
  r19 = RvLw(o + 131256);  // lwz r19,0(r11)
  f22 = RvF(h200f4);  // lfs f22,4(r7)
  r16 = h200f0;  // lwz r16,0(r7)
  f16 = RvF(h20100);  // lfs f16,16(r7)
  r17 = r19;  // mr r17,r19
  r15 = h200fc;  // lwz r15,12(r7)
  r18 = r19;  // mr r18,r19
  r14 = h20108;  // lwz r14,24(r7)
  r19 = r19 - r16;  // subf r19,r16,r19
  f15 = RvF(h2010c);  // lfs f15,28(r7)
  r18 = r18 - r15;  // subf r18,r15,r18
  r16 = r17 - r14;  // subf r16,r14,r17
  r17 = r19 & 0x1FFu;  // clrlwi r17,r19,23
  r18 = r18 & 0x1FFu;  // clrlwi r18,r18,23
  r19 = r16 & 0x1FFu;  // clrlwi r19,r16,23
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f9 = RvLf(o + (131256u + r19));  // lfsx f9,r19,r11
  f10 = RvLf(o + (131256u + r18));  // lfsx f10,r18,r11
  f9 = f9 * f15;  // fmuls f9,f9,f15
  f11 = RvLf(o + (131256u + r17));  // lfsx f11,r17,r11
  f10 = f10 * f16;  // fmuls f10,f10,f16
  f11 = f11 * f22;  // fmuls f11,f11,f22
  RvSf(o + 131240, f10);  // stfs f10,20(r7)
  RvSf(o + 131228, f11);  // stfs f11,8(r7)
  r18 = s84;  // lwz r18,84(r1)
  RvSf(o + 131252, f9);  // stfs f9,32(r7)
  r19 = RvLw(o + 131256);  // lwz r19,0(r11)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (131256u + r19), f21);  // stfsx f21,r19,r11
  r19 = RvLw(o + 131256);  // lwz r19,0(r11)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0x1FFu;  // clrlwi r19,r19,23
  RvSw(o + 131256, r19);  // stw r19,0(r11)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r16 = h2091c;  // lwz r16,0(r18)
  f10 = RvF(h20924);  // lfs f10,8(r18)
  f9 = RvF(h20920);  // lfs f9,4(r18)
  r17 = RvLw(o + 133328);  // lwz r17,0(r19)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r15 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r15,r17,2,0,29
  r17 = RvLw(o + 133328);  // lwz r17,0(r19)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0x7Fu;  // clrlwi r17,r17,25
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (133328u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f10, f11, f28);  // fmadds f10,f10,f11,f28
  RvSf(o + (133328u + r15), f10);  // stfsx f10,r15,r19
  r17 = RvLw(o + 133328);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7Fu;  // clrlwi r17,r17,25
  RvSw(o + 133328, r17);  // stw r17,0(r19)
  f11 = RvFma(f10, f9, f11);  // fmadds f11,f10,f9,f11
  RvSf(o + 133324, f11);  // stfs f11,12(r18)
  r19 = RvLw(o + 133884);  // lwz r19,0(r10)
  r16 = h20b34;  // lwz r16,0(r6)
  f28 = RvF(h20b38);  // lfs f28,4(r6)
  r17 = r19;  // mr r17,r19
  r15 = h20b40;  // lwz r15,12(r6)
  r18 = r19;  // mr r18,r19
  r14 = h20b4c;  // lwz r14,24(r6)
  r19 = r19 - r16;  // subf r19,r16,r19
  f22 = RvF(h20b44);  // lfs f22,16(r6)
  r16 = r17 - r14;  // subf r16,r14,r17
  f21 = RvF(h20b50);  // lfs f21,28(r6)
  r18 = r18 - r15;  // subf r18,r15,r18
  r17 = r19 & 0x7FFu;  // clrlwi r17,r19,21
  r18 = r18 & 0x7FFu;  // clrlwi r18,r18,21
  r19 = r16 & 0x7FFu;  // clrlwi r19,r16,21
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f11 = RvLf(o + (133884u + r17));  // lfsx f11,r17,r10
  f9 = RvLf(o + (133884u + r19));  // lfsx f9,r19,r10
  f11 = f11 * f28;  // fmuls f11,f11,f28
  f10 = RvLf(o + (133884u + r18));  // lfsx f10,r18,r10
  f9 = f9 * f21;  // fmuls f9,f9,f21
  f10 = f10 * f22;  // fmuls f10,f10,f22
  RvSf(o + 133856, f11);  // stfs f11,8(r6)
  RvSf(o + 133868, f10);  // stfs f10,20(r6)
  r18 = s88;  // lwz r18,88(r1)
  RvSf(o + 133880, f9);  // stfs f9,32(r6)
  r19 = RvLw(o + 133884);  // lwz r19,0(r10)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (133884u + r19), f2);  // stfsx f2,r19,r10
  r19 = RvLw(o + 133884);  // lwz r19,0(r10)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0x7FFu;  // clrlwi r19,r19,21
  RvSw(o + 133884, r19);  // stw r19,0(r10)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r16 = h22b60;  // lwz r16,0(r18)
  f2 = RvF(h22b68);  // lfs f2,8(r18)
  f9 = RvF(h22b64);  // lfs f9,4(r18)
  r17 = RvLw(o + 142100);  // lwz r17,0(r19)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0xFFu;  // clrlwi r17,r17,24
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r16 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r16,r17,2,0,29
  r17 = RvLw(o + 142100);  // lwz r17,0(r19)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (142100u + r16));  // lfsx f11,r16,r19
  f10 = RvFma(f11, f2, f27);  // fmadds f10,f11,f2,f27
  RvSf(o + (142100u + r17), f10);  // stfsx f10,r17,r19
  r17 = RvLw(o + 142100);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0xFFu;  // clrlwi r17,r17,24
  f11 = RvFma(f9, f10, f11);  // fmadds f11,f9,f10,f11
  RvSw(o + 142100, r17);  // stw r17,0(r19)
  RvSf(o + 142096, f11);  // stfs f11,12(r18)
  r18 = s96;  // lwz r18,96(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h22f78;  // lwz r15,0(r18)
  f2 = RvF(h22f80);  // lfs f2,8(r18)
  f9 = RvF(h22f7c);  // lfs f9,4(r18)
  r16 = RvLw(o + 143148);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (143148u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f11, f2, f4);  // fmadds f10,f11,f2,f4
  RvSf(o + (143148u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 143148);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 143148, r17);  // stw r17,0(r19)
  f11 = RvFma(f10, f9, f11);  // fmadds f11,f10,f9,f11
  RvSf(o + 143144, f11);  // stfs f11,12(r18)
  r19 = RvLw(o + 145228);  // lwz r19,0(r31)
  r17 = h23790;  // lwz r17,0(r23)
  f4 = RvF(h23794);  // lfs f4,4(r23)
  r18 = r19;  // mr r18,r19
  r16 = h2379c;  // lwz r16,12(r23)
  r19 = r19 - r17;  // subf r19,r17,r19
  f2 = RvF(h237a0);  // lfs f2,16(r23)
  r17 = r18 - r16;  // subf r17,r16,r18
  r18 = r19 & 0x3FFu;  // clrlwi r18,r19,22
  r19 = r17 & 0x3FFu;  // clrlwi r19,r17,22
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (145228u + r18));  // lfsx f11,r18,r31
  f10 = RvLf(o + (145228u + r19));  // lfsx f10,r19,r31
  f11 = f4 * f11;  // fmuls f11,f4,f11
  f10 = f2 * f10;  // fmuls f10,f2,f10
  RvSf(o + 145212, f11);  // stfs f11,8(r23)
  RvSf(o + 145224, f10);  // stfs f10,20(r23)
  r19 = RvLw(o + 145228);  // lwz r19,0(r31)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (145228u + r19), f19);  // stfsx f19,r19,r31
  r19 = RvLw(o + 145228);  // lwz r19,0(r31)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0x3FFu;  // clrlwi r19,r19,22
  RvSw(o + 145228, r19);  // stw r19,0(r31)
  f9 = RvF(h247bc);  // lfs f9,4(r5)
  r19 = RvLw(o + 149376);  // lwz r19,0(r9)
  f4 = RvF(h247c8);  // lfs f4,16(r5)
  r18 = h247b8;  // lwz r18,0(r5)
  f2 = RvF(h247d4);  // lfs f2,28(r5)
  r17 = h247d0;  // lwz r17,24(r5)
  r19 = r19 - r18;  // subf r19,r18,r19
  r18 = h247c4;  // lwz r18,12(r5)
  r19 = r19 & 0x1FFu;  // clrlwi r19,r19,23
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (149376u + r19));  // lfsx f11,r19,r9
  r19 = RvLw(o + 149376);  // lwz r19,0(r9)
  f9 = f11 * f9;  // fmuls f9,f11,f9
  r16 = r19;  // mr r16,r19
  r19 = r19 - r18;  // subf r19,r18,r19
  r17 = r16 - r17;  // subf r17,r17,r16
  r18 = r19 & 0x1FFu;  // clrlwi r18,r19,23
  r19 = r17 & 0x1FFu;  // clrlwi r19,r17,23
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (149376u + r18));  // lfsx f11,r18,r9
  f10 = RvLf(o + (149376u + r19));  // lfsx f10,r19,r9
  f4 = f4 * f11;  // fmuls f4,f4,f11
  f2 = f10 * f2;  // fmuls f2,f10,f2
  RvSf(o + 149348, f9);  // stfs f9,8(r5)
  RvSf(o + 149360, f4);  // stfs f4,20(r5)
  RvSf(o + 149372, f2);  // stfs f2,32(r5)
  r19 = RvLw(o + 149376);  // lwz r19,0(r9)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r18 = s104;  // lwz r18,104(r1)
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (149376u + r19), f20);  // stfsx f20,r19,r9
  r19 = RvLw(o + 149376);  // lwz r19,0(r9)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0x1FFu;  // clrlwi r19,r19,23
  RvSw(o + 149376, r19);  // stw r19,0(r9)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h24fe4;  // lwz r15,0(r18)
  f10 = RvF(h24fec);  // lfs f10,8(r18)
  f9 = RvF(h24fe8);  // lfs f9,4(r18)
  r16 = RvLw(o + 151448);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x7Fu;  // clrlwi r17,r16,25
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (151448u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f10, f11, f26);  // fmadds f10,f10,f11,f26
  RvSf(o + (151448u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 151448);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7Fu;  // clrlwi r17,r17,25
  RvSw(o + 151448, r17);  // stw r17,0(r19)
  f11 = RvFma(f10, f9, f11);  // fmadds f11,f10,f9,f11
  RvSf(o + 151444, f11);  // stfs f11,12(r18)
  r19 = RvLw(o + 152004);  // lwz r19,0(r8)
  r18 = h251fc;  // lwz r18,0(r4)
  f4 = RvF(h25200);  // lfs f4,4(r4)
  r17 = r19;  // mr r17,r19
  r16 = h25208;  // lwz r16,12(r4)
  r19 = r19 - r18;  // subf r19,r18,r19
  f9 = RvF(h25218);  // lfs f9,28(r4)
  r15 = r17;  // rotlwi r15,r17,0
  f2 = RvF(h2520c);  // lfs f2,16(r4)
  r17 = r17 - r16;  // subf r17,r16,r17
  r16 = h25214;  // lwz r16,24(r4)
  r18 = r19 & 0x7FFu;  // clrlwi r18,r19,21
  r19 = r17 & 0x7FFu;  // clrlwi r19,r17,21
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (152004u + r18));  // lfsx f11,r18,r8
  r18 = s112;  // lwz r18,112(r1)
  f10 = RvLf(o + (152004u + r19));  // lfsx f10,r19,r8
  r19 = r15 - r16;  // subf r19,r16,r15
  f4 = f4 * f11;  // fmuls f4,f4,f11
  r19 = r19 & 0x7FFu;  // clrlwi r19,r19,21
  f2 = f10 * f2;  // fmuls f2,f10,f2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (152004u + r19));  // lfsx f11,r19,r8
  f11 = f9 * f11;  // fmuls f11,f9,f11
  RvSf(o + 151976, f4);  // stfs f4,8(r4)
  RvSf(o + 151988, f2);  // stfs f2,20(r4)
  RvSf(o + 152000, f11);  // stfs f11,32(r4)
  r19 = RvLw(o + 152004);  // lwz r19,0(r8)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (152004u + r19), f3);  // stfsx f3,r19,r8
  r19 = RvLw(o + 152004);  // lwz r19,0(r8)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0x7FFu;  // clrlwi r19,r19,21
  RvSw(o + 152004, r19);  // stw r19,0(r8)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h27228;  // lwz r15,0(r18)
  f10 = RvF(h27230);  // lfs f10,8(r18)
  f9 = RvF(h2722c);  // lfs f9,4(r18)
  r16 = RvLw(o + 160220);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0xFFu;  // clrlwi r17,r16,24
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (160220u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f11, f10, f25);  // fmadds f10,f11,f10,f25
  RvSf(o + (160220u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 160220);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0xFFu;  // clrlwi r17,r17,24
  RvSw(o + 160220, r17);  // stw r17,0(r19)
  f11 = RvFma(f9, f10, f11);  // fmadds f11,f9,f10,f11
  RvSf(o + 160216, f11);  // stfs f11,12(r18)
  r18 = s120;  // lwz r18,120(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h27640;  // lwz r15,0(r18)
  f4 = RvF(h27648);  // lfs f4,8(r18)
  f3 = RvF(h27644);  // lfs f3,4(r18)
  r16 = RvLw(o + 161268);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (161268u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f11, f4, f1);  // fmadds f10,f11,f4,f1
  RvSf(o + (161268u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 161268);  // lwz r17,0(r19)
  f4 = RvF(s32);  // lfs f4,32(r1)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 161268, r17);  // stw r17,0(r19)
  f11 = RvFma(f10, f3, f11);  // fmadds f11,f10,f3,f11
  RvSf(o + 161264, f11);  // stfs f11,12(r18)
  r19 = RvLw(o + 163348);  // lwz r19,0(r30)
  r18 = h27e58;  // lwz r18,0(r22)
  f2 = RvF(h27e5c);  // lfs f2,4(r22)
  f1 = RvF(h27e68);  // lfs f1,16(r22)
  r19 = r19 - r18;  // subf r19,r18,r19
  r18 = RvLw(o + 163348);  // lwz r18,0(r30)
  r19 = r19 & 0x3FFu;  // clrlwi r19,r19,22
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (163348u + r19));  // lfsx f11,r19,r30
  r19 = h27e64;  // lwz r19,12(r22)
  f9 = f2 * f11;  // fmuls f9,f2,f11
  f2 = RvF(s128);  // lfs f2,128(r1)
  r19 = r18 - r19;  // subf r19,r19,r18
  r18 = s136;  // lwz r18,136(r1)
  f11 = f6 + f4;  // fadds f11,f6,f4
  r19 = r19 & 0x3FFu;  // clrlwi r19,r19,22
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f10 = RvLf(o + (163348u + r19));  // lfsx f10,r19,r30
  f3 = f10 * f1;  // fmuls f3,f10,f1
  RvSf(o + 163332, f9);  // stfs f9,8(r22)
  RvSf(o + 163344, f3);  // stfs f3,20(r22)
  r19 = RvLw(o + 163348);  // lwz r19,0(r30)
  f3 = RvF(s144);  // lfs f3,144(r1)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (163348u + r19), f2);  // stfsx f2,r19,r30
  r19 = RvLw(o + 163348);  // lwz r19,0(r30)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0x3FFu;  // clrlwi r19,r19,22
  RvSw(o + 163348, r19);  // stw r19,0(r30)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h28e78;  // lwz r15,0(r18)
  f1 = RvF(h28e80);  // lfs f1,8(r18)
  f4 = RvF(h28e7c);  // lfs f4,4(r18)
  r16 = RvLw(o + 167468);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f10 = RvLf(o + (167468u + r17));  // lfsx f10,r17,r19
  f2 = RvFma(f10, f1, f3);  // fmadds f2,f10,f1,f3
  f1 = RvF(s152);  // lfs f1,152(r1)
  f9 = f2 + f1;  // fadds f9,f2,f1
  RvSf(o + (167468u + r16), f9);  // stfsx f9,r16,r19
  r17 = RvLw(o + 167468);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  f10 = RvFma(f4, f9, f10);  // fmadds f10,f4,f9,f10
  f3 = RvF(s168);  // lfs f3,168(r1)
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 167468, r17);  // stw r17,0(r19)
  RvSf(o + 167464, f10);  // stfs f10,12(r18)
  r18 = s160;  // lwz r18,160(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h29690;  // lwz r15,0(r18)
  f9 = RvF(h29698);  // lfs f9,8(r18)
  f4 = RvF(h29694);  // lfs f4,4(r18)
  r16 = RvLw(o + 169540);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f10 = RvLf(o + (169540u + r17));  // lfsx f10,r17,r19
  f9 = RvFma(f10, f9, f3);  // fmadds f9,f10,f9,f3
  RvSf(o + (169540u + r16), f9);  // stfsx f9,r16,r19
  r17 = RvLw(o + 169540);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 169540, r17);  // stw r17,0(r19)
  f10 = RvFma(f9, f4, f10);  // fmadds f10,f9,f4,f10
  r19 = s176;  // lwz r19,176(r1)
  RvSf(o + 169536, f10);  // stfs f10,12(r18)
  r18 = h29ea8;  // lwz r18,0(r19)
  f2 = RvF(h29eac);  // lfs f2,4(r19)
  r18 = r18 & 0x1u;  // clrlwi r18,r18,31
  r18 = r18 + 0x4u;  // addi r18,r18,4
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f1 = RvLf(o + (171596u + r18));  // lfsx f1,r18,r19
  r18 = r19 + 0xCu;  // addi r18,r19,12
  f10 = RvFma(f1, f2, f11);  // fmadds f10,f1,f2,f11
  f9 = RvLf(o + 171612);  // lfs f9,4(r18)
  RvSf(o + 171616, f9);  // stfs f9,8(r18)
  RvSf(o + 171612, f11);  // stfs f11,4(r18)
  RvSf(o + 171604, f10);  // stfs f10,8(r19)
  r19 = h29ec0;  // lwz r19,0(r20)
  f4 = RvF(h29ec8);  // lfs f4,8(r20)
  r18 = r19 & 0x1u;  // clrlwi r18,r19,31
  f10 = RvF(s184);  // lfs f10,184(r1)
  f3 = RvF(h29ec4);  // lfs f3,4(r20)
  r19 = r20 + 0x14u;  // addi r19,r20,20
  r18 = r18 + 0x6u;  // addi r18,r18,6
  f2 = RvF(h29ecc);  // lfs f2,12(r20)
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f1 = RvLf(o + 171644);  // lfs f1,4(r19)
  f11 = RvLf(o + (171620u + r18));  // lfsx f11,r18,r20
  f10 = RvFma(f4, f11, f10);  // fmadds f10,f4,f11,f10
  RvSf(o + 171648, f1);  // stfs f1,8(r19)
  RvSf(o + 171644, f10);  // stfs f10,4(r19)
  r19 = s192;  // lwz r19,192(r1)
  f1 = RvF(s200);  // lfs f1,200(r1)
  r18 = r19 + 0x10u;  // addi r18,r19,16
  f9 = f10 * f3;  // fmuls f9,f10,f3
  f11 = RvFma(f11, f2, f9);  // fmadds f11,f11,f2,f9
  RvSf(o + 171636, f11);  // stfs f11,16(r20)
  r17 = h29ee0;  // lwz r17,0(r19)
  f4 = RvF(h29eec);  // lfs f4,12(r19)
  f3 = RvLf(o + 171672);  // lfs f3,4(r18)
  r17 = r17 & 0x1u;  // clrlwi r17,r17,31
  r17 = r17 + 0x5u;  // addi r17,r17,5
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f2 = RvLf(o + (171652u + r17));  // lfsx f2,r17,r19
  f11 = RvFma(f2, f4, f1);  // fmadds f11,f2,f4,f1
  RvSf(o + 171676, f3);  // stfs f3,8(r18)
  RvSf(o + 171672, f11);  // stfs f11,4(r18)
  f10 = RvF(h29ee8);  // lfs f10,8(r19)
  f9 = f11 * f10;  // fmuls f9,f11,f10
  RvSf(o + 171656, f9);  // stfs f9,4(r19)
  r19 = RvLw(o + 171704);  // lwz r19,0(r29)
  f4 = RvF(h29f00);  // lfs f4,4(r21)
  r17 = h29efc;  // lwz r17,0(r21)
  f3 = RvF(h29f0c);  // lfs f3,16(r21)
  r18 = r19;  // mr r18,r19
  r16 = h29f08;  // lwz r16,12(r21)
  r19 = r19 - r17;  // subf r19,r17,r19
  r17 = r18 - r16;  // subf r17,r16,r18
  r18 = r19 & 0xFFFu;  // clrlwi r18,r19,20
  r19 = r17 & 0xFFFu;  // clrlwi r19,r17,20
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  f11 = RvLf(o + (171704u + r18));  // lfsx f11,r18,r29
  f10 = RvLf(o + (171704u + r19));  // lfsx f10,r19,r29
  f2 = f11 * f4;  // fmuls f2,f11,f4
  f1 = f3 * f10;  // fmuls f1,f3,f10
  RvSf(o + 171700, f1);  // stfs f1,20(r21)
  RvSf(o + 171688, f2);  // stfs f2,8(r21)
  r19 = RvLw(o + 171704);  // lwz r19,0(r29)
  f3 = RvF(s216);  // lfs f3,216(r1)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (171704u + r19), f24);  // stfsx f24,r19,r29
  r19 = RvLw(o + 171704);  // lwz r19,0(r29)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0xFFFu;  // clrlwi r19,r19,20
  RvSw(o + 171704, r19);  // stw r19,0(r29)
  r19 = s208;  // lwz r19,208(r1)
  r18 = h2df1c;  // lwz r18,0(r19)
  f10 = RvF(h2df20);  // lfs f10,4(r19)
  r18 = r18 & 0x1u;  // clrlwi r18,r18,31
  r18 = r18 + 0x4u;  // addi r18,r18,4
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f11 = RvLf(o + (188096u + r18));  // lfsx f11,r18,r19
  r18 = s224;  // lwz r18,224(r1)
  f9 = f11 * f10;  // fmuls f9,f11,f10
  RvSf(o + 188104, f9);  // stfs f9,8(r19)
  r19 = r19 + 0xCu;  // addi r19,r19,12
  f11 = RvF(s232);  // lfs f11,232(r1)
  f11 = f5 + f11;  // fadds f11,f5,f11
  f4 = RvLf(o + 188112);  // lfs f4,4(r19)
  RvSf(o + 188116, f4);  // stfs f4,8(r19)
  RvSf(o + 188112, f3);  // stfs f3,4(r19)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r16 = h2df34;  // lwz r16,0(r18)
  f2 = RvF(h2df3c);  // lfs f2,8(r18)
  f4 = RvF(s240);  // lfs f4,240(r1)
  f1 = RvF(h2df38);  // lfs f1,4(r18)
  r17 = RvLw(o + 188136);  // lwz r17,0(r19)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r15 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r15,r17,2,0,29
  r17 = RvLw(o + 188136);  // lwz r17,0(r19)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f10 = RvLf(o + (188136u + r17));  // lfsx f10,r17,r19
  f9 = RvFma(f10, f2, f18);  // fmadds f9,f10,f2,f18
  f9 = f9 + f4;  // fadds f9,f9,f4
  RvSf(o + (188136u + r15), f9);  // stfsx f9,r15,r19
  r17 = RvLw(o + 188136);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 188136, r17);  // stw r17,0(r19)
  f10 = RvFma(f9, f1, f10);  // fmadds f10,f9,f1,f10
  RvSf(o + 188132, f10);  // stfs f10,12(r18)
  r18 = s248;  // lwz r18,248(r1)
  f1 = RvF(s256);  // lfs f1,256(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h2e74c;  // lwz r15,0(r18)
  f3 = RvF(h2e754);  // lfs f3,8(r18)
  f2 = RvF(h2e750);  // lfs f2,4(r18)
  r16 = RvLw(o + 190208);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f10 = RvLf(o + (190208u + r17));  // lfsx f10,r17,r19
  f9 = RvFma(f10, f3, f1);  // fmadds f9,f10,f3,f1
  RvSf(o + (190208u + r16), f9);  // stfsx f9,r16,r19
  r17 = RvLw(o + 190208);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 190208, r17);  // stw r17,0(r19)
  f10 = RvFma(f9, f2, f10);  // fmadds f10,f9,f2,f10
  r19 = s264;  // lwz r19,264(r1)
  RvSf(o + 190204, f10);  // stfs f10,12(r18)
  r18 = r19 + 0xCu;  // addi r18,r19,12
  r17 = h2ef64;  // lwz r17,0(r19)
  f10 = RvF(h2ef68);  // lfs f10,4(r19)
  r17 = r17 & 0x1u;  // clrlwi r17,r17,31
  f9 = RvLf(o + 192280);  // lfs f9,4(r18)
  r17 = r17 + 0x4u;  // addi r17,r17,4
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f4 = RvLf(o + (192264u + r17));  // lfsx f4,r17,r19
  RvSf(o + 192280, f11);  // stfs f11,4(r18)
  f10 = RvFma(f4, f10, f11);  // fmadds f10,f4,f10,f11
  RvSf(o + 192284, f9);  // stfs f9,8(r18)
  RvSf(o + 192272, f10);  // stfs f10,8(r19)
  r19 = s272;  // lwz r19,272(r1)
  f4 = RvF(s280);  // lfs f4,280(r1)
  r18 = h2ef7c;  // lwz r18,0(r19)
  f3 = RvF(h2ef84);  // lfs f3,8(r19)
  f2 = RvF(h2ef80);  // lfs f2,4(r19)
  r17 = r18 & 0x1u;  // clrlwi r17,r18,31
  f1 = RvF(h2ef88);  // lfs f1,12(r19)
  r18 = r19 + 0x14u;  // addi r18,r19,20
  r17 = r17 + 0x6u;  // addi r17,r17,6
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f9 = RvLf(o + 192312);  // lfs f9,4(r18)
  f11 = RvLf(o + (192288u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f11, f3, f4);  // fmadds f10,f11,f3,f4
  RvSf(o + 192312, f10);  // stfs f10,4(r18)
  RvSf(o + 192316, f9);  // stfs f9,8(r18)
  f3 = f10 * f2;  // fmuls f3,f10,f2
  f10 = RvF(s296);  // lfs f10,296(r1)
  f11 = RvFma(f11, f1, f3);  // fmadds f11,f11,f1,f3
  RvSf(o + 192304, f11);  // stfs f11,16(r19)
  r19 = s288;  // lwz r19,288(r1)
  r18 = h2ef9c;  // lwz r18,0(r19)
  f2 = RvF(h2efa8);  // lfs f2,12(r19)
  r17 = r18 & 0x1u;  // clrlwi r17,r18,31
  r18 = r19 + 0x10u;  // addi r18,r19,16
  r17 = r17 + 0x5u;  // addi r17,r17,5
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f1 = RvLf(o + 192340);  // lfs f1,4(r18)
  f11 = RvLf(o + (192320u + r17));  // lfsx f11,r17,r19
  f11 = RvFma(f11, f2, f10);  // fmadds f11,f11,f2,f10
  RvSf(o + 192344, f1);  // stfs f1,8(r18)
  RvSf(o + 192340, f11);  // stfs f11,4(r18)
  f9 = RvF(h2efa4);  // lfs f9,8(r19)
  f4 = f11 * f9;  // fmuls f4,f11,f9
  RvSf(o + 192324, f4);  // stfs f4,4(r19)
  r19 = s304;  // lwz r19,304(r1)
  r18 = RvLw(o + 192372);  // lwz r18,0(r28)
  r17 = r18;  // mr r17,r18
  r16 = h2efb8;  // lwz r16,0(r19)
  f3 = RvF(h2efbc);  // lfs f3,4(r19)
  r15 = h2efc4;  // lwz r15,12(r19)
  f2 = RvF(h2efc8);  // lfs f2,16(r19)
  r18 = r18 - r16;  // subf r18,r16,r18
  r16 = r17 - r15;  // subf r16,r15,r17
  r17 = r18 & 0xFFFu;  // clrlwi r17,r18,20
  r18 = r16 & 0xFFFu;  // clrlwi r18,r16,20
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f11 = RvLf(o + (192372u + r17));  // lfsx f11,r17,r28
  f10 = RvLf(o + (192372u + r18));  // lfsx f10,r18,r28
  f1 = f11 * f3;  // fmuls f1,f11,f3
  f11 = f10 * f2;  // fmuls f11,f10,f2
  RvSf(o + 192356, f1);  // stfs f1,8(r19)
  RvSf(o + 192368, f11);  // stfs f11,20(r19)
  r19 = RvLw(o + 192372);  // lwz r19,0(r28)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (192372u + r19), f23);  // stfsx f23,r19,r28
  r19 = RvLw(o + 192372);  // lwz r19,0(r28)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0xFFFu;  // clrlwi r19,r19,20
  RvSw(o + 192372, r19);  // stw r19,0(r28)
  r19 = s312;  // lwz r19,312(r1)
  f10 = RvF(h32fdc);  // lfs f10,4(r19)
  r18 = h32fd8;  // lwz r18,0(r19)
  f3 = RvF(s320);  // lfs f3,320(r1)
  r18 = r18 & 0x1u;  // clrlwi r18,r18,31
  r18 = r18 + 0x4u;  // addi r18,r18,4
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f11 = RvLf(o + (208764u + r18));  // lfsx f11,r18,r19
  r18 = s328;  // lwz r18,328(r1)
  f9 = f10 * f11;  // fmuls f9,f10,f11
  RvSf(o + 208772, f9);  // stfs f9,8(r19)
  r19 = r19 + 0xCu;  // addi r19,r19,12
  f10 = RvF(s336);  // lfs f10,336(r1)
  f4 = RvLf(o + 208780);  // lfs f4,4(r19)
  RvSf(o + 208784, f4);  // stfs f4,8(r19)
  RvSf(o + 208780, f3);  // stfs f3,4(r19)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h32ff0;  // lwz r15,0(r18)
  f2 = RvF(h32ff8);  // lfs f2,8(r18)
  f1 = RvF(h32ff4);  // lfs f1,4(r18)
  f4 = RvF(s344);  // lfs f4,344(r1)
  r16 = RvLw(o + 208804);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x7FFu;  // clrlwi r17,r16,21
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (208804u + r17));  // lfsx f11,r17,r19
  f9 = RvFma(f11, f2, f10);  // fmadds f9,f11,f2,f10
  f10 = f9 + f12;  // fadds f10,f9,f12
  RvSf(o + (208804u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 208804);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  RvSw(o + 208804, r17);  // stw r17,0(r19)
  f9 = RvFma(f10, f1, f11);  // fmadds f9,f10,f1,f11
  RvSf(o + 208800, f9);  // stfs f9,12(r18)
  r18 = s352;  // lwz r18,352(r1)
  f11 = f13 + f4;  // fadds f11,f13,f4
  r19 = r18 + 0x14u;  // addi r19,r18,20
  r16 = h35008;  // lwz r16,0(r18)
  f1 = RvF(h35010);  // lfs f1,8(r18)
  f3 = RvF(h35014);  // lfs f3,12(r18)
  r17 = RvLw(o + 217024);  // lwz r17,0(r19)
  f2 = RvF(h3500c);  // lfs f2,4(r18)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r15 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r15,r17,2,0,29
  r17 = RvLw(o + 217024);  // lwz r17,0(r19)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f10 = RvLf(o + (217024u + r17));  // lfsx f10,r17,r19
  f4 = RvFma(f10, f1, f11);  // fmadds f4,f10,f1,f11
  RvSf(o + (217024u + r15), f4);  // stfsx f4,r15,r19
  r17 = RvLw(o + 217024);  // lwz r17,0(r19)
  f9 = f10 * f3;  // fmuls f9,f10,f3
  f1 = RvF(s368);  // lfs f1,368(r1)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  RvSw(o + 217024, r17);  // stw r17,0(r19)
  f9 = RvFma(f11, f2, f9);  // fmadds f9,f11,f2,f9
  RvSf(o + 217020, f9);  // stfs f9,16(r18)
  r18 = s360;  // lwz r18,360(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h37024;  // lwz r15,0(r18)
  f3 = RvF(h3702c);  // lfs f3,8(r18)
  f2 = RvF(h37028);  // lfs f2,4(r18)
  r16 = RvLw(o + 225240);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x7FFu;  // clrlwi r17,r16,21
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (225240u + r17));  // lfsx f11,r17,r19
  f10 = RvFma(f11, f3, f1);  // fmadds f10,f11,f3,f1
  RvSf(o + (225240u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 225240);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  f11 = RvFma(f10, f2, f11);  // fmadds f11,f10,f2,f11
  f3 = RvF(s384);  // lfs f3,384(r1)
  f2 = RvF(s392);  // lfs f2,392(r1)
  f1 = f6 + f2;  // fadds f1,f6,f2
  RvSw(o + 225240, r17);  // stw r17,0(r19)
  RvSf(o + 225236, f11);  // stfs f11,12(r18)
  r18 = s376;  // lwz r18,376(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h3903c;  // lwz r15,0(r18)
  f10 = RvF(h39044);  // lfs f10,8(r18)
  f9 = RvF(h39040);  // lfs f9,4(r18)
  r16 = RvLw(o + 233456);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x3FFu;  // clrlwi r17,r16,22
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f11 = RvLf(o + (233456u + r17));  // lfsx f11,r17,r19
  f4 = RvFma(f11, f10, f13);  // fmadds f4,f11,f10,f13
  f10 = f4 + f3;  // fadds f10,f4,f3
  RvSf(o + (233456u + r16), f10);  // stfsx f10,r16,r19
  r17 = RvLw(o + 233456);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x3FFu;  // clrlwi r17,r17,22
  RvSw(o + 233456, r17);  // stw r17,0(r19)
  f10 = RvFma(f10, f9, f11);  // fmadds f10,f10,f9,f11
  r19 = s408;  // lwz r19,408(r1)
  RvSf(o + 233452, f10);  // stfs f10,12(r18)
  r16 = RvLw(o + 237584);  // lwz r16,0(r27)
  f11 = RvF(s400);  // lfs f11,400(r1)
  f11 = f12 + f11;  // fadds f11,f12,f11
  r15 = r16;  // mr r15,r16
  r18 = h3a054;  // lwz r18,0(r19)
  f6 = RvF(h3a058);  // lfs f6,4(r19)
  r17 = h3a060;  // lwz r17,12(r19)
  f4 = RvF(h3a064);  // lfs f4,16(r19)
  r18 = r16 - r18;  // subf r18,r18,r16
  r16 = r15 - r17;  // subf r16,r17,r15
  r17 = r18 & 0xFFFu;  // clrlwi r17,r18,20
  r18 = r16 & 0xFFFu;  // clrlwi r18,r16,20
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f10 = RvLf(o + (237584u + r17));  // lfsx f10,r17,r27
  f9 = RvLf(o + (237584u + r18));  // lfsx f9,r18,r27
  f3 = f10 * f6;  // fmuls f3,f10,f6
  f2 = f9 * f4;  // fmuls f2,f9,f4
  RvSf(o + 237568, f3);  // stfs f3,8(r19)
  RvSf(o + 237580, f2);  // stfs f2,20(r19)
  r19 = RvLw(o + 237584);  // lwz r19,0(r27)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (237584u + r19), f1);  // stfsx f1,r19,r27
  r19 = RvLw(o + 237584);  // lwz r19,0(r27)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0xFFFu;  // clrlwi r19,r19,20
  RvSw(o + 237584, r19);  // stw r19,0(r27)
  r19 = s416;  // lwz r19,416(r1)
  r18 = h3e074;  // lwz r18,0(r19)
  f1 = RvF(h3e07c);  // lfs f1,8(r19)
  f10 = f1 * f8;  // fmuls f10,f1,f8
  f9 = RvF(h3e080);  // lfs f9,12(r19)
  r17 = r18 & 0x1u;  // clrlwi r17,r18,31
  r18 = r19 + 0x10u;  // addi r18,r19,16
  r17 = r17 + 0x5u;  // addi r17,r17,5
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f6 = RvLf(o + 253996);  // lfs f6,4(r18)
  f4 = RvLf(o + (253976u + r17));  // lfsx f4,r17,r19
  RvSf(o + 254000, f6);  // stfs f6,8(r18)
  f10 = RvFma(f4, f9, f10);  // fmadds f10,f4,f9,f10
  RvSf(o + 253996, f8);  // stfs f8,4(r18)
  r18 = s424;  // lwz r18,424(r1)
  RvSf(o + 253980, f10);  // stfs f10,4(r19)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  f3 = RvF(h3e098);  // lfs f3,8(r18)
  r15 = h3e090;  // lwz r15,0(r18)
  r16 = RvLw(o + 254020);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  f1 = RvF(s432);  // lfs f1,432(r1)
  r16 = r16 - r15;  // subf r16,r15,r16
  f2 = RvF(h3e094);  // lfs f2,4(r18)
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x7FFu;  // clrlwi r17,r16,21
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f10 = RvLf(o + (254020u + r17));  // lfsx f10,r17,r19
  f9 = RvFma(f10, f3, f1);  // fmadds f9,f10,f3,f1
  f13 = f9 + f13;  // fadds f13,f9,f13
  RvSf(o + (254020u + r16), f13);  // stfsx f13,r16,r19
  r17 = RvLw(o + 254020);  // lwz r17,0(r19)
  f9 = RvF(s456);  // lfs f9,456(r1)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  RvSw(o + 254020, r17);  // stw r17,0(r19)
  f13 = RvFma(f13, f2, f10);  // fmadds f13,f13,f2,f10
  RvSf(o + 254016, f13);  // stfs f13,12(r18)
  r18 = s440;  // lwz r18,440(r1)
  r19 = r18 + 0x14u;  // addi r19,r18,20
  r16 = h400a8;  // lwz r16,0(r18)
  f4 = RvF(h400b0);  // lfs f4,8(r18)
  f8 = RvF(h400b4);  // lfs f8,12(r18)
  r17 = RvLw(o + 262240);  // lwz r17,0(r19)
  f6 = RvF(h400ac);  // lfs f6,4(r18)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  r16 = r17 + 0x2u;  // addi r16,r17,2
  r17 = RvLw(o + 262240);  // lwz r17,0(r19)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (262240u + r16));  // lfsx f13,r16,r19
  f2 = RvFma(f13, f4, f11);  // fmadds f2,f13,f4,f11
  RvSf(o + (262240u + r17), f2);  // stfsx f2,r17,r19
  r17 = RvLw(o + 262240);  // lwz r17,0(r19)
  f3 = f13 * f8;  // fmuls f3,f13,f8
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  RvSw(o + 262240, r17);  // stw r17,0(r19)
  f10 = RvFma(f11, f6, f3);  // fmadds f10,f11,f6,f3
  RvSf(o + 262236, f10);  // stfs f10,16(r18)
  r18 = s448;  // lwz r18,448(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h420c4;  // lwz r15,0(r18)
  f1 = RvF(h420cc);  // lfs f1,8(r18)
  f10 = RvF(h420c8);  // lfs f10,4(r18)
  r16 = RvLw(o + 270456);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x7FFu;  // clrlwi r17,r16,21
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (270456u + r17));  // lfsx f13,r17,r19
  f11 = RvFma(f13, f1, f9);  // fmadds f11,f13,f1,f9
  RvSf(o + (270456u + r16), f11);  // stfsx f11,r16,r19
  r17 = RvLw(o + 270456);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x7FFu;  // clrlwi r17,r17,21
  RvSw(o + 270456, r17);  // stw r17,0(r19)
  f13 = RvFma(f11, f10, f13);  // fmadds f13,f11,f10,f13
  RvSf(o + 270452, f13);  // stfs f13,12(r18)
  r18 = s464;  // lwz r18,464(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h440dc;  // lwz r15,0(r18)
  f8 = RvF(h440e4);  // lfs f8,8(r18)
  f6 = RvF(h440e0);  // lfs f6,4(r18)
  r16 = RvLw(o + 278672);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x3FFu;  // clrlwi r17,r16,22
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (278672u + r17));  // lfsx f13,r17,r19
  f4 = RvFma(f13, f8, f12);  // fmadds f4,f13,f8,f12
  f3 = RvF(s472);  // lfs f3,472(r1)
  f12 = f4 + f3;  // fadds f12,f4,f3
  RvSf(o + (278672u + r16), f12);  // stfsx f12,r16,r19
  r17 = RvLw(o + 278672);  // lwz r17,0(r19)
  f1 = RvF(s488);  // lfs f1,488(r1)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x3FFu;  // clrlwi r17,r17,22
  RvSw(o + 278672, r17);  // stw r17,0(r19)
  f13 = RvFma(f12, f6, f13);  // fmadds f13,f12,f6,f13
  r19 = s480;  // lwz r19,480(r1)
  RvSf(o + 278668, f13);  // stfs f13,12(r18)
  r18 = RvLw(o + 282800);  // lwz r18,0(r26)
  f12 = f5 + f1;  // fadds f12,f5,f1
  r17 = h450f4;  // lwz r17,0(r19)
  f2 = RvF(h450f8);  // lfs f2,4(r19)
  f11 = RvF(h45104);  // lfs f11,16(r19)
  r18 = r18 - r17;  // subf r18,r17,r18
  r17 = RvLw(o + 282800);  // lwz r17,0(r26)
  r18 = r18 & 0xFFFu;  // clrlwi r18,r18,20
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f13 = RvLf(o + (282800u + r18));  // lfsx f13,r18,r26
  r18 = h45100;  // lwz r18,12(r19)
  f10 = f13 * f2;  // fmuls f10,f13,f2
  r18 = r17 - r18;  // subf r18,r18,r17
  r18 = r18 & 0xFFFu;  // clrlwi r18,r18,20
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  f13 = RvLf(o + (282800u + r18));  // lfsx f13,r18,r26
  f9 = f11 * f13;  // fmuls f9,f11,f13
  RvSf(o + 282784, f10);  // stfs f10,8(r19)
  RvSf(o + 282796, f9);  // stfs f9,20(r19)
  r19 = RvLw(o + 282800);  // lwz r19,0(r26)
  r19 = r19 + 0x2u;  // addi r19,r19,2
  r19 = std::rotl(r19, 2) & 0xFFFFFFFCu;  // rlwinm r19,r19,2,0,29
  RvSf(o + (282800u + r19), f12);  // stfsx f12,r19,r26
  r19 = RvLw(o + 282800);  // lwz r19,0(r26)
  r19 = r19 + 0x1u;  // addi r19,r19,1
  r19 = r19 & 0xFFFu;  // clrlwi r19,r19,20
  RvSw(o + 282800, r19);  // stw r19,0(r26)
  r19 = s496;  // lwz r19,496(r1)
  r18 = h49114;  // lwz r18,0(r19)
  f8 = RvF(h4911c);  // lfs f8,8(r19)
  f6 = f8 * f7;  // fmuls f6,f8,f7
  f5 = RvF(h49120);  // lfs f5,12(r19)
  r17 = r18 & 0x1u;  // clrlwi r17,r18,31
  r18 = r19 + 0x10u;  // addi r18,r19,16
  r17 = r17 + 0x5u;  // addi r17,r17,5
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f4 = RvLf(o + 299212);  // lfs f4,4(r18)
  f3 = RvLf(o + (299192u + r17));  // lfsx f3,r17,r19
  RvSf(o + 299216, f4);  // stfs f4,8(r18)
  f13 = RvFma(f3, f5, f6);  // fmadds f13,f3,f5,f6
  RvSf(o + 299212, f7);  // stfs f7,4(r18)
  r18 = s504;  // lwz r18,504(r1)
  RvSf(o + 299196, f13);  // stfs f13,4(r19)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h49130;  // lwz r15,0(r18)
  f2 = RvF(h49138);  // lfs f2,8(r18)
  f1 = RvF(h49134);  // lfs f1,4(r18)
  r16 = RvLw(o + 299236);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (299236u + r17));  // lfsx f13,r17,r19
  f12 = RvFma(f2, f13, f31);  // fmadds f12,f2,f13,f31
  RvSf(o + (299236u + r16), f12);  // stfsx f12,r16,r19
  r17 = RvLw(o + 299236);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 299236, r17);  // stw r17,0(r19)
  f13 = RvFma(f12, f1, f13);  // fmadds f13,f12,f1,f13
  RvSf(o + 299232, f13);  // stfs f13,12(r18)
  r18 = s512;  // lwz r18,512(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  f12 = RvF(h49950);  // lfs f12,8(r18)
  r16 = RvLw(o + 301308);  // lwz r16,0(r19)
  r15 = h49948;  // lwz r15,0(r18)
  r17 = r16;  // mr r17,r16
  f11 = RvF(h4994c);  // lfs f11,4(r18)
  r16 = r16 - r15;  // subf r16,r15,r16
  f6 = RvF(s24);  // lfs f6,24(r1)
  r15 = r17 + 0x2u;  // addi r15,r17,2
  f3 = RvF(s544);  // lfs f3,544(r1)
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (301308u + r17));  // lfsx f13,r17,r19
  f12 = RvFma(f12, f13, f17);  // fmadds f12,f12,f13,f17
  RvSf(o + (301308u + r16), f12);  // stfsx f12,r16,r19
  r17 = RvLw(o + 301308);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 301308, r17);  // stw r17,0(r19)
  f13 = RvFma(f11, f12, f13);  // fmadds f13,f11,f12,f13
  RvSf(o + 301304, f13);  // stfs f13,12(r18)
  r18 = s520;  // lwz r18,520(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r16 = h4a160;  // lwz r16,0(r18)
  f10 = RvF(h4a168);  // lfs f10,8(r18)
  f9 = RvF(h4a164);  // lfs f9,4(r18)
  r17 = RvLw(o + 303380);  // lwz r17,0(r19)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r15 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r15,r17,2,0,29
  r17 = RvLw(o + 303380);  // lwz r17,0(r19)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (303380u + r17));  // lfsx f13,r17,r19
  f12 = RvFma(f13, f10, f30);  // fmadds f12,f13,f10,f30
  RvSf(o + (303380u + r15), f12);  // stfsx f12,r15,r19
  r17 = RvLw(o + 303380);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 303380, r17);  // stw r17,0(r19)
  f13 = RvFma(f9, f12, f13);  // fmadds f13,f9,f12,f13
  RvSf(o + 303376, f13);  // stfs f13,12(r18)
  r18 = s528;  // lwz r18,528(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h4a978;  // lwz r15,0(r18)
  f8 = RvF(h4a980);  // lfs f8,8(r18)
  f7 = RvF(h4a97c);  // lfs f7,4(r18)
  r16 = RvLw(o + 305452);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (305452u + r17));  // lfsx f13,r17,r19
  f12 = RvFma(f8, f13, f6);  // fmadds f12,f8,f13,f6
  RvSf(o + (305452u + r16), f12);  // stfsx f12,r16,r19
  r17 = RvLw(o + 305452);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 305452, r17);  // stw r17,0(r19)
  f13 = RvFma(f7, f12, f13);  // fmadds f13,f7,f12,f13
  RvSf(o + 305448, f13);  // stfs f13,12(r18)
  r18 = s536;  // lwz r18,536(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r15 = h4b190;  // lwz r15,0(r18)
  f5 = RvF(h4b198);  // lfs f5,8(r18)
  f4 = RvF(h4b194);  // lfs f4,4(r18)
  r16 = RvLw(o + 307524);  // lwz r16,0(r19)
  r17 = r16;  // mr r17,r16
  r16 = r16 - r15;  // subf r16,r15,r16
  r15 = r17 + 0x2u;  // addi r15,r17,2
  r17 = r16 & 0x1FFu;  // clrlwi r17,r16,23
  r16 = std::rotl(r15, 2) & 0xFFFFFFFCu;  // rlwinm r16,r15,2,0,29
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (307524u + r17));  // lfsx f13,r17,r19
  f12 = RvFma(f5, f13, f3);  // fmadds f12,f5,f13,f3
  RvSf(o + (307524u + r16), f12);  // stfsx f12,r16,r19
  r17 = RvLw(o + 307524);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  f13 = RvFma(f12, f4, f13);  // fmadds f13,f12,f4,f13
  f12 = RvF(s560);  // lfs f12,560(r1)
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 307524, r17);  // stw r17,0(r19)
  RvSf(o + 307520, f13);  // stfs f13,12(r18)
  r18 = s552;  // lwz r18,552(r1)
  r19 = r18 + 0x10u;  // addi r19,r18,16
  r16 = h4b9a8;  // lwz r16,0(r18)
  f2 = RvF(h4b9b0);  // lfs f2,8(r18)
  f1 = RvF(h4b9ac);  // lfs f1,4(r18)
  r17 = RvLw(o + 309596);  // lwz r17,0(r19)
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r15 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r15,r17,2,0,29
  r17 = RvLw(o + 309596);  // lwz r17,0(r19)
  r17 = r17 - r16;  // subf r17,r16,r17
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  r17 = r17 + 0x2u;  // addi r17,r17,2
  r17 = std::rotl(r17, 2) & 0xFFFFFFFCu;  // rlwinm r17,r17,2,0,29
  f13 = RvLf(o + (309596u + r17));  // lfsx f13,r17,r19
  f12 = RvFma(f2, f13, f12);  // fmadds f12,f2,f13,f12
  RvSf(o + (309596u + r15), f12);  // stfsx f12,r15,r19
  r17 = RvLw(o + 309596);  // lwz r17,0(r19)
  r17 = r17 + 0x1u;  // addi r17,r17,1
  r17 = r17 & 0x1FFu;  // clrlwi r17,r17,23
  RvSw(o + 309596, r17);  // stw r17,0(r19)
  f13 = RvFma(f1, f12, f13);  // fmadds f13,f1,f12,f13
  RvSf(o + 309592, f13);  // stfs f13,12(r18)
  r18 = s568;  // lwz r18,568(r1)
  r19 = r18 + 0x18u;  // addi r19,r18,24
  r14 = RvLw(o + 311664);  // lwz r14,12(r18)
  f13 = RvLf(o + 311656);  // lfs f13,4(r18)
  r17 = RvLw(o + 311660);  // lwz r17,8(r18)
  f10 = f0 - f13;  // fsubs f10,f0,f13
  r16 = RvLw(o + 311676);  // lwz r16,0(r19)
  c6lt = f13 < f29; c6gt = f13 > f29; c6eq = f13 == f29;  // fcmpu cr6,f13,f29
  r15 = r16;  // mr r15,r16
  r16 = r16 - r14;  // subf r16,r14,r16
  r16 = r16 & 0xFFu;  // clrlwi r16,r16,24
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f12 = RvLf(o + (311676u + r16));  // lfsx f12,r16,r19
  r16 = r15 - r17;  // subf r16,r17,r15
  f9 = f13 * f12;  // fmuls f9,f13,f12
  r16 = r16 & 0xFFu;  // clrlwi r16,r16,24
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f11 = RvLf(o + (311676u + r16));  // lfsx f11,r16,r19
  f8 = RvFma(f10, f11, f9);  // fmadds f8,f10,f11,f9
  RvSf(o + 311672, f8);  // stfs f8,20(r18)
  if (!c6gt) goto L_82412134;  // ble cr6,0x82412134
  f7 = RvF(s16);  // lfs f7,16(r1)
  f6 = f13 - f7;  // fsubs f6,f13,f7
  RvSf(o + 311656, f6);  // stfs f6,4(r18)
  goto L_82412158;  // b 0x82412158
L_82412134:
  r16 = h4c1d0;  // lwz r16,16(r18)
  c6lt = r16 < r17; c6gt = r16 > r17; c6eq = r16 == r17;  // cmplw cr6,r16,r17
  if (c6eq) goto L_82412148;  // beq cr6,0x82412148
  f13 = f0;  // fmr f13,f0
  goto L_8241214C;  // b 0x8241214c
L_82412148:
  f13 = f29;  // fmr f13,f29
L_8241214C:
  RvSf(o + 311656, f13);  // stfs f13,4(r18)
  RvSw(o + 311664, r17);  // stw r17,12(r18)
  RvSw(o + 311660, r16);  // stw r16,8(r18)
L_82412158:
  r18 = RvLw(o + 311676);  // lwz r18,0(r19)
  f5 = RvF(s576);  // lfs f5,576(r1)
  r18 = r18 + 0x2u;  // addi r18,r18,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  RvSf(o + (311676u + r18), f5);  // stfsx f5,r18,r19
  r18 = RvLw(o + 311676);  // lwz r18,0(r19)
  r18 = r18 + 0x1u;  // addi r18,r18,1
  r18 = r18 & 0xFFu;  // clrlwi r18,r18,24
  RvSw(o + 311676, r18);  // stw r18,0(r19)
  r18 = s584;  // lwz r18,584(r1)
  r19 = r18 + 0x18u;  // addi r19,r18,24
  r14 = RvLw(o + 312720);  // lwz r14,12(r18)
  f13 = RvLf(o + 312712);  // lfs f13,4(r18)
  r17 = RvLw(o + 312716);  // lwz r17,8(r18)
  f4 = f0 - f13;  // fsubs f4,f0,f13
  r16 = RvLw(o + 312732);  // lwz r16,0(r19)
  c6lt = f13 < f29; c6gt = f13 > f29; c6eq = f13 == f29;  // fcmpu cr6,f13,f29
  r15 = r16;  // mr r15,r16
  r16 = r16 - r14;  // subf r16,r14,r16
  r16 = r16 & 0xFFu;  // clrlwi r16,r16,24
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f12 = RvLf(o + (312732u + r16));  // lfsx f12,r16,r19
  r16 = r15 - r17;  // subf r16,r17,r15
  f3 = f13 * f12;  // fmuls f3,f13,f12
  r16 = r16 & 0xFFu;  // clrlwi r16,r16,24
  r16 = r16 + 0x2u;  // addi r16,r16,2
  r16 = std::rotl(r16, 2) & 0xFFFFFFFCu;  // rlwinm r16,r16,2,0,29
  f11 = RvLf(o + (312732u + r16));  // lfsx f11,r16,r19
  f2 = RvFma(f4, f11, f3);  // fmadds f2,f4,f11,f3
  RvSf(o + 312728, f2);  // stfs f2,20(r18)
  if (!c6gt) goto L_824121E4;  // ble cr6,0x824121e4
  f1 = RvF(s16);  // lfs f1,16(r1)
  f13 = f13 - f1;  // fsubs f13,f13,f1
  goto L_82412204;  // b 0x82412204
L_824121E4:
  r16 = h4c5f0;  // lwz r16,16(r18)
  c6lt = r16 < r17; c6gt = r16 > r17; c6eq = r16 == r17;  // cmplw cr6,r16,r17
  if (c6eq) goto L_824121F8;  // beq cr6,0x824121f8
  f13 = f0;  // fmr f13,f0
  goto L_824121FC;  // b 0x824121fc
L_824121F8:
  f13 = f29;  // fmr f13,f29
L_824121FC:
  RvSw(o + 312720, r17);  // stw r17,12(r18)
  RvSw(o + 312716, r16);  // stw r16,8(r18)
L_82412204:
  RvSf(o + 312712, f13);  // stfs f13,4(r18)
  r18 = s64;  // lwz r18,64(r1)
  r17 = RvLw(o + 312732);  // lwz r17,0(r19)
  f9 = RvF(s48);  // lfs f9,48(r1)
  r18 = r18 + 0xFFFFFFFFu;  // addi r18,r18,-1
  f7 = RvF(s592);  // lfs f7,592(r1)
  f12 = RvF(s28);  // lfs f12,28(r1)
  c6lt = false; c6gt = r18 > 0u; c6eq = r18 == 0u;  // cmplwi cr6,r18,0
  f3 = RvF(s600);  // lfs f3,600(r1)
  f11 = RvF(s40);  // lfs f11,40(r1)
  f10 = f11 + f12;  // fadds f10,f11,f12
  s64 = r18;  // stw r18,64(r1)
  r18 = r17 + 0x2u;  // addi r18,r17,2
  r18 = std::rotl(r18, 2) & 0xFFFFFFFCu;  // rlwinm r18,r18,2,0,29
  RvSf(o + (312732u + r18), f9);  // stfsx f9,r18,r19
  r18 = RvLw(o + 312732);  // lwz r18,0(r19)
  r18 = r18 + 0x1u;  // addi r18,r18,1
  r18 = r18 & 0xFFu;  // clrlwi r18,r18,24
  RvSw(o + 312732, r18);  // stw r18,0(r19)
  f13 = RvF(h5c);  // lfs f13,92(r3)
  r19 = s964;  // lwz r19,964(r1)
  f6 = f13 * f7;  // fmuls f6,f13,f7
  f8 = f0 - f13;  // fsubs f8,f0,f13
  r15 = tc;  // lwz r15,12(r19)
  r18 = t0;  // lwz r18,0(r19)
  r17 = t4;  // lwz r17,4(r19)
  r16 = t8;  // lwz r16,8(r19)
  r14 = t10;  // lwz r14,16(r19)
  r19 = s56;  // lwz r19,56(r1)
  f5 = RvFma(f8, f12, f6);  // fmadds f5,f8,f12,f6
  RvSf(RvR(base, r19 + r18), f5);  // stfsx f5,r19,r18
  f13 = RvF(h5c);  // lfs f13,92(r3)
  f2 = f13 * f3;  // fmuls f2,f13,f3
  f5 = RvF(s616);  // lfs f5,616(r1)
  f4 = f0 - f13;  // fsubs f4,f0,f13
  f1 = RvFma(f4, f11, f2);  // fmadds f1,f4,f11,f2
  RvSf(RvR(base, r19 + r17), f1);  // stfsx f1,r19,r17
  f13 = RvF(h5c);  // lfs f13,92(r3)
  f12 = f0 - f13;  // fsubs f12,f0,f13
  f11 = RvF(s608);  // lfs f11,608(r1)
  f9 = f13 * f11;  // fmuls f9,f13,f11
  f13 = RvF(s52);  // lfs f13,52(r1)
  f2 = RvF(s624);  // lfs f2,624(r1)
  f8 = f10 * f12;  // fmuls f8,f10,f12
  f7 = RvFma(f8, f13, f9);  // fmadds f7,f8,f13,f9
  RvSf(RvR(base, r19 + r16), f7);  // stfsx f7,r19,r16
  f6 = RvF(h5c);  // lfs f6,92(r3)
  f4 = f6 * f5;  // fmuls f4,f6,f5
  RvSf(RvR(base, r19 + r15), f4);  // stfsx f4,r19,r15
  r15 = r19 + 0x4u;  // addi r15,r19,4
  f3 = RvF(h5c);  // lfs f3,92(r3)
  f1 = f3 * f2;  // fmuls f1,f3,f2
  RvSf(RvR(base, r19 + r14), f1);  // stfsx f1,r19,r14
  s56 = r15;  // stw r15,56(r1)
  if (!c6eq) goto L_82410B38;  // bne cr6,0x82410b38
L_824122E0:
  // addi r1,r1,928
  // addi r12,r1,-152
  // bl 0x82478f9c
  goto L_end;  // b 0x82478670
L_end:
  // Store cards, once per range: the object words this function stores, then the outputs.
  ::banjo::hot::Card(base, r3 + 0x6Cu, 0x4C994u);
  for (const uint32_t out : outs) ::banjo::hot::Card(base, out, 4u * n);
  return true;
}
}  // namespace n_82410420
