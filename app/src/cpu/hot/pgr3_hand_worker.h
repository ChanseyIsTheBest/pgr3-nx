// pgr3-nx (2026-12-02): hand-written natives of the game's worker threads (the animation worker XT@822819E8; the
// loader XT@82252AB0 and the worker XT@8228E150 have none, see below). The rules: pgr3_hand_common.h. Included inside
// `namespace banjo::hand` at the end of banjo_hand_natives.h; no #include lines.
//
// Notes, the profile evidence and the functions NOT written (sub_821B12D0, the LZX decoder of the two XT@82252AB0
// threads: not a wait loop; sub_8226E568, sub_8227D090, sub_82282810, sub_823BBE18, sub_823BB6E0):
// docs/pgr3-natives-worker-main.md. hand.txt lines: hand_worker_main.draft.txt.

// ---------------------------------------------------------------------------------------------------------------------
// The helpers this batch's two headers share (pgr3_hand_main.h has the same block; whichever is read first defines
// them).
// ---------------------------------------------------------------------------------------------------------------------
#ifndef PGR3_WM_HELPERS
#define PGR3_WM_HELPERS
namespace pgr3wm {

template <class S>
[[gnu::always_inline]] inline bool W32(S& s, uint8_t* base, uint32_t a, uint32_t v) {  // stack word
  if (!s.Note(a, 4)) [[unlikely]] return false;
  const uint32_t b = __builtin_bswap32(v);
  std::memcpy(::banjo::hot::Raw(base, a), &b, 4);
  return true;
}
template <class S>
[[gnu::always_inline]] inline bool W32C(S& s, uint8_t* base, uint32_t a, uint32_t v) {  // heap word, carded
  if (!W32(s, base, a, v)) [[unlikely]] return false;
  ::banjo::hot::Card(base, a, 4);
  return true;
}
template <class S>
[[gnu::always_inline]] inline bool W8C(S& s, uint8_t* base, uint32_t a, uint32_t v) {  // heap byte, carded
  if (!s.Note(a, 1)) [[unlikely]] return false;
  *::banjo::hot::Raw(base, a) = uint8_t(v);
  ::banjo::hot::Card(base, a, 1);
  return true;
}
template <class S>
[[gnu::always_inline]] inline bool W64(S& s, uint8_t* base, uint32_t a, uint64_t v) {  // stack doubleword
  if (!s.Note(a, 8)) [[unlikely]] return false;
  const uint64_t b = __builtin_bswap64(v);
  std::memcpy(::banjo::hot::Raw(base, a), &b, 8);
  return true;
}
template <class S>
[[gnu::always_inline]] inline bool WBytes(S& s, uint8_t* base, uint32_t a, const void* p, uint32_t n) {
  if (!s.Note(a, n)) [[unlikely]] return false;
  std::memcpy(::banjo::hot::Raw(base, a), p, n);
  return true;
}
[[gnu::always_inline]] inline bool Overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m) {
  return n != 0 && m != 0 && a < b + m && b < a + n;
}
[[gnu::always_inline]] inline void SetV(PPCVRegister& v, uint32_t e0, uint32_t e1, uint32_t e2, uint32_t e3) {
  v.u32[3] = e0;
  v.u32[2] = e1;
  v.u32[1] = e2;
  v.u32[0] = e3;
}
inline constexpr uint32_t kSign = 0x80000000u;

}  // namespace pgr3wm
#endif  // PGR3_WM_HELPERS

// ---------------------------------------------------------------------------------------------------------------------
// sub_8227BE80 - the skeleton's hierarchy pass (XT@822819E8, the animation worker; a leaf, 287 instructions).
// r3 = the pose: +0 the skeleton (int8 parent index of bone i at +4+i; with +884 set, a scale vector at +80+28i),
// +4 the local records, +16 the global records (28 bytes a bone: a rotation quaternion, then a translation);
// r4 = the first bone (0: bone 0's record is copied as it is, lfs/stfs word by word, and the pass starts at 1),
// r5 = the last bone (inclusive). For each bone, with L its local record and P its parent's global record:
//   q = L.q (x) P.q                 four vmsum4fp128 of sign-flipped lanes of L.q with permutations of P.q;
//   t = rot(P.q, lt) + P.t          eight more: R = P.q (x) (lt, 0), then R (x) conj-like P.q, plus P.t;
// lt = L.t, or with +884 set L.t * rsqrte(|L.t|^2) * |S| (|S| = |S|^2 * rsqrte(|S|^2), 0 when |S|^2 is 0).
// Stores: q with stvlx/stvrx at G (16 bytes), t with three stvewx at G+16 (word-aligned), the loop's pointers and
// counter in the red zone (r1-80..r1-48), r3/r5/r4 at r1+20/+36/+28, eight zero bytes at r1-8 (the local r31).
//
// Console (con4_stereo, race, XT@822819E8): 45 of its 758 samples (1.7 % of a core), a member of the sub_8227D090
// copy; flat over the twelve vmsum4fp128 a bone (fmul + two faddp + the vrlimi128/vmrghw lane moves around them), the
// stvlx/stvrx and stvewx stores with a card check each, the pointers and the counter stored and reloaded through the
// red zone every bone.
// What the native removes: each group of four vmsum4fp128 is one transposed product: lane j of the result is
// ((a3*b3 + a2*b2) + (a1*b1 + a0*b0)) with a_k lane k of the left quaternion (its sign flipped where the original's
// vxor / vrlimi128 flip it) and b_k the original's permutation of the right one: the same products (left operand
// first), the same sums in the same order as the dot-product form, 4 fmul + 3 fadd instead of 4 x (fmul + 2 faddp)
// and the merges (the expressions were taken from the listing by a symbolic trace, both paths, and compared lane by
// lane: docs/pgr3-natives-worker-main.md); q and t leave as two 16-byte stores (28 bytes, one card range); the red
// zone is written once, with the last bone's values; the rsqrte estimates are the generated code's REX_VRSQRTEFP.
// Exactness: every byte the original writes (bone 0's words with rex::ppc::QuietSingleBits, the red zone's final
// values, the 8 zero bytes under REX_DEAD_SAVE); registers r3-r10 and f8-f13 as the original leaves them (hand.txt
// exact=); NOT reproduced: v0-v13, the last bone's vector scratch (both callers, sub_8227C300's two sites, write them
// before reading them; LiveOut keeps them only because it cannot prove that). v28-v31 are the generated code's locals.
// Declines (nothing written yet): the global records not 4-aligned (stvewx), a first bone < 0 or more than 65536
// bones or the last at INT32_MAX (the original's counter would wrap), a record range that wraps 4 GB or crosses the
// physical view, a record range on the stack slots r1-80..r1+40, the global records over the pose's +0..+20 or +884.
namespace n_8227BE80 {

// The sign-flip lanes of a_k for the three products (bit j: lane j flipped), k = 0..3; b_k = the right operand
// reversed (k = 0), halves swapped (1), pairs swapped (2), as it is (3).
inline constexpr uint8_t kFlipQ[4] = {0x0C, 0x09, 0x0A, 0x00};  // q = L.q (x) P.q
inline constexpr uint8_t kFlipR[4] = {0x03, 0x06, 0x05, 0x00};  // R = P.q (x) (lt, 0)
inline constexpr uint8_t kFlipT[4] = {0x04, 0x01, 0x02, 0x00};  // t = R (x) P.q (+ P.t)

#if defined(__aarch64__)
struct Masks {
  uint32x4_t q[3], r[3], t[3];
};
[[gnu::always_inline]] inline uint32x4_t SignLanes(uint8_t bits) {
  const uint32_t t[4] = {bits & 1u ? pgr3wm::kSign : 0u, bits & 2u ? pgr3wm::kSign : 0u,
                         bits & 4u ? pgr3wm::kSign : 0u, bits & 8u ? pgr3wm::kSign : 0u};
  return vld1q_u32(t);
}
[[gnu::always_inline]] inline float32x4_t Flip(float32x4_t v, uint32x4_t m) {
  return vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(v), m));
}
[[gnu::always_inline]] inline float32x4_t Rev(float32x4_t v) { return vrev64q_f32(vextq_f32(v, v, 2)); }
// Lane j: ((a3*b3 + a2*b2) + (a1*b1 + a0*b0)), a_k = lane k of a (flipped by m[k]), b_k = b permuted as above.
[[gnu::always_inline]] inline float32x4_t Prod(float32x4_t a, float32x4_t b, const uint32x4_t* m) {
  const float32x4_t m3 = vmulq_f32(vdupq_laneq_f32(a, 3), b);
  const float32x4_t m2 = vmulq_f32(Flip(vdupq_laneq_f32(a, 2), m[2]), vrev64q_f32(b));
  const float32x4_t m1 = vmulq_f32(Flip(vdupq_laneq_f32(a, 1), m[1]), vextq_f32(b, b, 2));
  const float32x4_t m0 = vmulq_f32(Flip(vdupq_laneq_f32(a, 0), m[0]), Rev(b));
  return vaddq_f32(vaddq_f32(m3, m2), vaddq_f32(m1, m0));
}
#else
[[gnu::always_inline]] inline float Fl(float x, unsigned flip) {
  return pgr3::Bits(pgr3::Word(x) ^ (flip ? pgr3wm::kSign : 0u));
}
[[gnu::always_inline]] inline void Prod(const float* a, const float* b, const uint8_t* fl, float* out) {
  for (int j = 0; j < 4; ++j) {
    const float m3 = Fl(a[3], (fl[3] >> j) & 1u) * b[j];
    const float m2 = Fl(a[2], (fl[2] >> j) & 1u) * b[j ^ 1];
    const float m1 = Fl(a[1], (fl[1] >> j) & 1u) * b[(j + 2) & 3];
    const float m0 = Fl(a[0], (fl[0] >> j) & 1u) * b[3 - j];
    out[j] = (m3 + m2) + (m1 + m0);
  }
}
#endif

// vrsqrtefp of a splat, as the generated code computes it (REX_VRSQRTEFP: the fast estimate on the Switch).
[[gnu::always_inline]] inline float Rsqrte(float x) {
  return simde_mm_cvtss_f32(REX_VRSQRTEFP(simde_mm_set1_ps(x)));
}

template <class S>
inline bool Native(PPCContext& __restrict ctx, uint8_t* base, S& s) {
  if (!On(kN8227BE80)) [[unlikely]] return false;
  using pgr3::LdB;
  using pgr3::LdW;
  using pgr3wm::Overlap;
  const uint32_t sp = ctx.r1.u32;
  const uint64_t r3e = ctx.r3.u64, r4e = ctx.r4.u64, r5e = ctx.r5.u64;
  const uint32_t th = uint32_t(r3e);
  const bool root = int32_t(uint32_t(r4e)) == 0;
  const int32_t first = root ? 1 : int32_t(uint32_t(r4e));
  const int32_t last = int32_t(uint32_t(r5e));
  const uint32_t skel = LdW(base, th), lrec = LdW(base, th + 4u), grec = LdW(base, th + 16u);
  const bool scaled = LdB(base, th + 884u) != 0;

  // Declines, before anything is written.
  const uint64_t stk = uint64_t(sp) - 80u, stkn = 120;  // r1-80 .. r1+40: every stack slot the pass touches
  if ((grec & 3u) != 0 || sp < 80u || stk + stkn > 0x100000000ull) [[unlikely]] return false;
  if (Overlap(th, 20, stk, stkn) || Overlap(uint64_t(th) + 884u, 1, stk, stkn)) [[unlikely]] return false;
  if (root) {
    if (!detail::Straight(lrec, 28) || !detail::Straight(grec, 28) || Overlap(grec, 28, stk, stkn) ||
        Overlap(lrec, 28, stk, stkn) || Overlap(grec, 28, th, 20) || Overlap(grec, 28, uint64_t(th) + 884u, 1))
        [[unlikely]]
      return false;
  }
  const bool runs = first <= last;
  if (runs) {
    if (first < 0 || last == INT32_MAX || int64_t(last) - first >= 65536) [[unlikely]] return false;
    const uint64_t n = uint64_t(int64_t(last) - first + 1);
    const uint64_t g0 = uint64_t(grec) + 28u * uint64_t(first), l0 = uint64_t(lrec) + 28u * uint64_t(first);
    const uint64_t pl = uint64_t(grec) - 3584u, pn = 7168;  // parents: grec + 28 * [-128, 127]
    const uint64_t b0 = uint64_t(skel) + 4u + uint64_t(first);
    if (g0 + 28u * n > 0x100000000ull || l0 + 28u * n > 0x100000000ull || grec < 3584u ||
        pl + pn > 0x100000000ull || b0 + n > 0x100000000ull)
        [[unlikely]]
      return false;
    if (!detail::Straight(uint32_t(g0), uint32_t(28u * n)) || !detail::Straight(uint32_t(l0), uint32_t(28u * n)) ||
        !detail::Straight(uint32_t(pl), uint32_t(pn)) || !detail::Straight(uint32_t(b0), uint32_t(n)))
        [[unlikely]]
      return false;
    if (Overlap(g0, 28u * n, stk, stkn) || Overlap(l0, 28u * n, stk, stkn) || Overlap(pl, pn, stk, stkn) ||
        Overlap(b0, n, stk, stkn) || Overlap(g0, 28u * n, th, 20) || Overlap(g0, 28u * n, uint64_t(th) + 884u, 1))
        [[unlikely]]
      return false;
    if (scaled) {
      const uint64_t s0 = uint64_t(skel) + 80u + 28u * uint64_t(first);
      if (s0 + 28u * n > 0x100000000ull || !detail::Straight(uint32_t(s0), uint32_t(28u * n)) ||
          Overlap(s0, 28u * n, stk, stkn))
          [[unlikely]]
        return false;
    }
  }
  s.Hand(kN8227BE80, runs ? uint32_t(last - first + 1) : 0u);

  // The entry's stores: std r31,-8(r1) (the generated code's local r31: zero), stw r3,20 / r5,36 / r4,28.
  bool ok = true;
  REX_DEAD_SAVE(ok = pgr3wm::W64(s, base, sp - 8u, 0));
  if (!ok) [[unlikely]] return true;
  if (!pgr3wm::W32(s, base, sp + 20u, uint32_t(r3e)) || !pgr3wm::W32(s, base, sp + 36u, uint32_t(r5e)) ||
      !pgr3wm::W32(s, base, sp + 28u, uint32_t(r4e)))
      [[unlikely]]
    return true;
  uint64_t r8 = ctx.r8.u64, r9 = ctx.r9.u64;
  if (root) {
    // Bone 0: lfs / stfs word by word (each stored word quieted as the generated code's stfs), f13..f8 the last six.
    r9 = lrec;
    r8 = grec;
    double f[7];
    for (uint32_t k = 0; k < 7; ++k) {
      const uint32_t w = LdW(base, lrec + 4u * k);
      f[k] = rex::ppc::SingleToDoublePure(w);
      if (k == 0 && !pgr3wm::W32(s, base, sp + 28u, 1)) [[unlikely]] return true;
      if (!pgr3wm::W32C(s, base, grec + 4u * k, rex::ppc::QuietSingleBits(w))) [[unlikely]] return true;
    }
    ctx.f13.f64 = f[1];
    ctx.f12.f64 = f[2];
    ctx.f11.f64 = f[3];
    ctx.f10.f64 = f[4];
    ctx.f9.f64 = f[5];
    ctx.f8.f64 = f[6];
  }
  // The scale byte is read after bone 0's copy (the declines exclude an overlap, so it is the value read above).
  // The counter's first store: r1-72 (scaled) or r1-68.
  const uint32_t slotI = scaled ? sp - 72u : sp - 68u;
  if (!pgr3wm::W32(s, base, slotI, uint32_t(first))) [[unlikely]] return true;
  if (!runs) {
    ctx.r8.u64 = r8;
    ctx.r9.u64 = r9;
    ctx.r10.u64 = scaled ? (root ? 1u : r4e) : 0u;  // mr r10,r11 / the byte
    return true;
  }

  uint32_t gLast = 0, lLast = 0, pLast = 0, pbLast = 0;
#if defined(__aarch64__)
  Masks m;
  for (int k = 0; k < 3; ++k) {
    m.q[k] = SignLanes(kFlipQ[k]);
    m.r[k] = SignLanes(kFlipR[k]);
    m.t[k] = SignLanes(kFlipT[k]);
  }
  const float32x4_t zero = vdupq_n_f32(0.0f);
#endif
  for (int32_t i = first;; ++i) {
    const uint32_t u = uint32_t(i);
    const uint32_t pb = LdB(base, skel + u + 4u);
    const uint32_t L = lrec + 28u * u, G = grec + 28u * u, P = grec + uint32_t(28 * int32_t(int8_t(pb)));
    ctx.fpscr.enableFlushMode();
#if defined(__aarch64__)
    const float32x4_t lq = pgr3::Ld4(::banjo::hot::Raw(base, L));
    const float32x4_t pq = pgr3::Ld4(::banjo::hot::Raw(base, P));
    float32x4_t ltz = vextq_f32(pgr3::Ld4(::banjo::hot::Raw(base, L + 12u)), zero, 1);  // L.t, +0
    const float32x4_t pt = vextq_f32(pgr3::Ld4(::banjo::hot::Raw(base, P + 12u)), zero, 1);
    if (scaled) {
      const uint32_t sa = skel + 80u + 28u * u;
      const float s0 = pgr3::Bits(LdW(base, sa)), s1 = pgr3::Bits(LdW(base, sa + 4u)),
                  s2 = pgr3::Bits(LdW(base, sa + 8u));
      const float sq2 = s2 * s2, sq1 = s1 * s1, sq0 = s0 * s0;
      const float ss = (0.0f + sq2) + (sq1 + sq0);  // vmsum3fp128 v0,v0,v0
      const float lt0 = vgetq_lane_f32(ltz, 0), lt1 = vgetq_lane_f32(ltz, 1), lt2 = vgetq_lane_f32(ltz, 2);
      const float lq2 = lt2 * lt2, lq1 = lt1 * lt1, lq0 = lt0 * lt0;
      const float ll = (0.0f + lq2) + (lq1 + lq0);  // vmsum3fp128 v10,v13,v13
      const float sr = ss * Rsqrte(ss);             // vmulfp128 v9,v0,v9
      const float scale = ss == 0.0f ? ss : sr;      // vcmpeqfp + vsel
      const float32x4_t lr = vmulq_f32(ltz, vdupq_n_f32(Rsqrte(ll)));  // vmulfp128 v13,v13,v10
      ltz = vsetq_lane_f32(0.0f, vmulq_f32(lr, vdupq_n_f32(scale)), 3);  // vmulfp128 v1,v13,v11; into (.., 0)
    }
    const float32x4_t q = Prod(lq, pq, m.q);
    const float32x4_t r = Prod(pq, ltz, m.r);
    const float32x4_t t = vaddq_f32(Prod(r, pq, m.t), pt);
    if (!s.Note(G, 28)) [[unlikely]] return true;
    ::banjo::hot::Card(base, G, 28);
    pgr3::St4(::banjo::hot::Raw(base, G), q);
    pgr3::St4(::banjo::hot::Raw(base, G + 12u), vextq_f32(q, t, 3));  // q.w again, t.x, t.y, t.z
#else
    float lq[4], pq[4], ltz[4], pt[4], q[4], r[4], t[4];
    for (uint32_t k = 0; k < 4; ++k) {
      lq[k] = pgr3::Bits(LdW(base, L + 4u * k));
      pq[k] = pgr3::Bits(LdW(base, P + 4u * k));
    }
    for (uint32_t k = 0; k < 3; ++k) {
      ltz[k] = pgr3::Bits(LdW(base, L + 16u + 4u * k));
      pt[k] = pgr3::Bits(LdW(base, P + 16u + 4u * k));
    }
    ltz[3] = 0.0f;
    pt[3] = 0.0f;
    if (scaled) {
      const uint32_t sa = skel + 80u + 28u * u;
      const float s0 = pgr3::Bits(LdW(base, sa)), s1 = pgr3::Bits(LdW(base, sa + 4u)),
                  s2 = pgr3::Bits(LdW(base, sa + 8u));
      const float sq2 = s2 * s2, sq1 = s1 * s1, sq0 = s0 * s0;
      const float ss = (0.0f + sq2) + (sq1 + sq0);
      const float lq2 = ltz[2] * ltz[2], lq1 = ltz[1] * ltz[1], lq0 = ltz[0] * ltz[0];
      const float ll = (0.0f + lq2) + (lq1 + lq0);
      const float sr = ss * Rsqrte(ss);
      const float scale = ss == 0.0f ? ss : sr;
      const float rl = Rsqrte(ll);
      for (int k = 0; k < 3; ++k) {
        const float a = ltz[k] * rl;
        ltz[k] = a * scale;
      }
    }
    Prod(lq, pq, kFlipQ, q);
    Prod(pq, ltz, kFlipR, r);
    Prod(r, pq, kFlipT, t);
    if (!s.Note(G, 28)) [[unlikely]] return true;
    ::banjo::hot::Card(base, G, 28);
    for (uint32_t k = 0; k < 4; ++k) {
      const uint32_t w = __builtin_bswap32(pgr3::Word(q[k]));
      std::memcpy(::banjo::hot::Raw(base, G + 4u * k), &w, 4);
    }
    for (uint32_t k = 0; k < 3; ++k) {
      const float tk = t[k] + pt[k];
      const uint32_t w = __builtin_bswap32(pgr3::Word(tk));
      std::memcpy(::banjo::hot::Raw(base, G + 16u + 4u * k), &w, 4);
    }
#endif
    gLast = G;
    lLast = L;
    pLast = P;
    pbLast = pb;
    if (i == last) break;
  }

  // The red zone with the last bone's values, the registers as the original's last bone leaves them.
  const uint32_t ilast = uint32_t(last);
  if (scaled) {
    if (!pgr3wm::W32(s, base, sp - 80u, gLast) || !pgr3wm::W32(s, base, sp - 64u, lLast) ||
        !pgr3wm::W32(s, base, sp - 60u, pLast) || !pgr3wm::W32(s, base, sp - 72u, ilast + 1u))
        [[unlikely]]
      return true;
    ctx.r3.u64 = 12;
    ctx.r4.u64 = 16;
    ctx.r5.u64 = uint32_t(r5e);
    ctx.r6.u64 = ilast;
    ctx.r7.u64 = 8;
    ctx.r8.u64 = 4;
    ctx.r9.u64 = gLast;
    ctx.r10.u64 = uint64_t(ilast) + 1u;
  } else {
    if (!pgr3wm::W32(s, base, sp - 56u, uint32_t(int32_t(int8_t(pbLast)))) ||
        !pgr3wm::W32(s, base, sp - 52u, lLast) || !pgr3wm::W32(s, base, sp - 48u, pLast) ||
        !pgr3wm::W32(s, base, sp - 76u, gLast) || !pgr3wm::W32(s, base, sp - 68u, ilast + 1u))
        [[unlikely]]
      return true;
    ctx.r3.u64 = 16;
    ctx.r4.u64 = pbLast;
    ctx.r5.u64 = uint32_t(r5e);
    ctx.r6.u64 = ilast;
    ctx.r7.u64 = gLast;
    ctx.r8.u64 = gLast;
    ctx.r9.u64 = 8;
    ctx.r10.u64 = 4;
  }
  return true;
}

}  // namespace n_8227BE80

// ---------------------------------------------------------------------------------------------------------------------
// sub_8227D688 - a pose set into an animation context (XT@822819E8; 89 instructions). r3 = the context, r4 = the
// pose (+0 the bone count n, its records from +64, 28 bytes each), r5 = a flag byte.
// It stores r4 at +0 and the flag at +884, grows the three arrays at +4, +16, +736 to n (sub_8227C8D8 twice,
// sub_8227C990: calls only when a capacity word is below n) and stores n as their sizes, zeroes +732, then copies the
// n records, each as a 16-byte lvlx/lvrx + stvlx/stvrx from pose+64+28i to *(+4)+28i and three words lvlx/lvrx +
// vspltw + stvewx from pose+80+28i to *(+4)+28i+16, the destination and the counter stored to r1+80 / r1+84 and the
// context reloaded from r1+180 every record; then sub_8227AE78 (r3 = the context, r4 = 0x8278CAD0), +748 = -1, +880 =
// the word at 0x8278CF98.
//
// Console (con4_stereo, race, XT@822819E8): 37 of 758 samples (1.3 % of a core), flat over its copy: the per-record
// copy (two unaligned vector loads and stores through the byte-reversal tables, three card-checked word stores, the
// three stack round trips) and the inlined sub_8227AE78.
// What the native removes: the record loop becomes one copy of 28 n bytes (the records are contiguous on both sides)
// with one card range; the loop's final state (r1+80, r1+84, r3-r10, v0, v12, v13) is written once.
// Exactness: the stores in the original's order up to the loop (carded where the original's are), the copy's bytes
// are the record loop's (a forward copy, chunks read before written: the same as a memmove when the destination does
// not start inside the source past its first record, declined otherwise), sub_8227AE78 runs as its copy with the
// registers the loop leaves (so the registers it does not write end as the original's), then r10 = -1 and the two
// stores. Every register the original writes is the original's: hand.txt exact= lists them all.
// Declines (nothing written yet): a capacity below n (the growth calls: the copy handles them), n >= 2^27, a
// destination not 4-aligned (stvewx), ranges that wrap or cross the physical view, the destination over the source
// past its first record, over the loop's stack slots or the context's +0..+8, the source over r1+80..r1+88, the pose's
// count word or the context's +0 / +884 / +12 / +24 / +744 aliasing what is stored before them, the stack frame over
// the context.
namespace n_8227D688 {

template <class C, class S>
inline bool Native(PPCContext& __restrict ctx, uint8_t* base, S& s) {
  if (!On(kN8227D688)) [[unlikely]] return false;
  using pgr3::LdW;
  using pgr3wm::Overlap;
  const uint32_t sp0 = ctx.r1.u32, sp1 = sp0 - 160u;
  const uint64_t r3e = ctx.r3.u64, r4e = ctx.r4.u64, r5e = ctx.r5.u64;
  const uint32_t th = uint32_t(r3e), src = uint32_t(r4e);

  // Declines, before anything is written. The stores before the loop: th+0, th+884, th+12, th+24, th+744, th+732,
  // r1+180, r1+84, the back chain at r1; the loop's: r1+80, r1+84 and the records.
  if (sp0 < 160u || Overlap(sp1, 188, th, 888)) [[unlikely]] return false;
  if (Overlap(src, 4, th, 4) || Overlap(src, 4, uint64_t(th) + 884u, 1) || Overlap(src, 4, sp1, 4)) [[unlikely]]
    return false;  // the count word is read after these three stores
  const uint32_t n = LdW(base, src);
  if (int32_t(LdW(base, th + 12u)) < int32_t(n) || int32_t(LdW(base, th + 24u)) < int32_t(n) ||
      int32_t(LdW(base, th + 744u)) < int32_t(n))
      [[unlikely]]
    return false;  // an array grows: sub_8227C8D8 / sub_8227C990
  const uint32_t dst = LdW(base, th + 4u);
  const bool loop = int32_t(n) > 0;
  if (loop) {
    const uint64_t bytes = 28ull * n;
    const uint64_t s64 = uint64_t(src) + 64u;  // src as the loop reloads it from th+0 (the value stored there)
    if (n >= (1u << 27) || (dst & 3u) != 0 || s64 + bytes > 0x100000000ull || uint64_t(dst) + bytes > 0x100000000ull)
        [[unlikely]]
      return false;
    if (!detail::Straight(uint32_t(s64), uint32_t(bytes)) || !detail::Straight(dst, uint32_t(bytes))) [[unlikely]]
      return false;
    if ((Overlap(dst, bytes, s64, bytes) && uint64_t(dst) > s64) || Overlap(dst, bytes, uint64_t(sp1) + 80u, 8) ||
        Overlap(dst, bytes, uint64_t(sp1) + 180u, 4) || Overlap(dst, bytes, th, 8) ||
        Overlap(s64, bytes, uint64_t(sp1) + 80u, 8))
        [[unlikely]]
      return false;
  }
  s.Hand(kN8227D688, n);
  const uint32_t cap3 = LdW(base, th + 744u);  // lwz r5,8(r29) of the third array, read before its store

  // The stores before the loop, in the original's order (the declines exclude the aliasing that would make the
  // loads above see them).
  bool chained = true;
  REX_CHAIN_STORE(chained = pgr3wm::W32(s, base, sp1, sp0));
  if (!chained) [[unlikely]] return true;
  ctx.r1.u32 = sp1;
  if (!pgr3wm::W32C(s, base, th, uint32_t(r4e)) || !pgr3wm::W8C(s, base, th + 884u, uint32_t(r5e) & 0xFFu))
      [[unlikely]]
    return true;
  if (!pgr3wm::W32(s, base, sp1 + 180u, th)) [[unlikely]] return true;
  if (!pgr3wm::W32C(s, base, th + 12u, n) || !pgr3wm::W32C(s, base, th + 24u, n) ||
      !pgr3wm::W32C(s, base, th + 744u, n))
      [[unlikely]]
    return true;
  ctx.r5.u64 = cap3;
  if (!pgr3wm::W32(s, base, sp1 + 84u, 0) || !pgr3wm::W32C(s, base, th + 732u, 0)) [[unlikely]] return true;

  if (loop) {
    // The record loop as one copy. The last record's three words (the loop's last lvlx/lvrx, v13/v12/v0) are read
    // first: the copy may overwrite them when the destination starts below the source.
    const uint32_t i = n - 1u;
    const uint64_t r10 = uint64_t(i) * 28u + src + 80u;  // r11 * 28 + *(th+0) + 80
    const uint32_t a12 = uint32_t(r10);
    const uint32_t w0 = LdW(base, a12), w1 = LdW(base, a12 + 4u), w2 = LdW(base, a12 + 8u);
    const uint32_t bytes = 28u * n;
    if (!s.Note(dst, bytes)) [[unlikely]] return true;
    ::banjo::hot::Card(base, dst, bytes);
    std::memmove(::banjo::hot::Raw(base, dst), ::banjo::hot::Raw(base, src + 64u), bytes);
    const uint32_t dlast = uint32_t(uint64_t(dst) + 28ull * i);  // stw r9,80(r1)
    if (!pgr3wm::W32(s, base, sp1 + 80u, dlast) || !pgr3wm::W32(s, base, sp1 + 84u, n)) [[unlikely]] return true;
    ctx.r3.u64 = dlast;  // lwz r3,80(r1)
    ctx.r4.u64 = 8;
    ctx.r5.u64 = 4;
    ctx.r6.u64 = 12;
    ctx.r7.u64 = 16;
    ctx.r8.u64 = 16;
    ctx.r9.u64 = i;      // lwz r9,84(r1)
    ctx.r10.u64 = r10;
    pgr3wm::SetV(ctx.v13, w0, w0, w0, w0);  // vspltw of elements 0, 1, 2
    pgr3wm::SetV(ctx.v12, w1, w1, w1, w1);
    pgr3wm::SetV(ctx.v0, w2, w2, w2, w2);
  }

  // sub_8227AE78 (its copy), then +748 = -1 and +880.
  ctx.r3.u64 = r3e;
  ctx.r4.s64 = int64_t(-2105999360) + -13616;
  C::sub_8227AE78(ctx, base, s);
  if (s.Stopped()) return true;
  ctx.r10.s64 = -1;
  if (!pgr3wm::W32C(s, base, th + 748u, 0xFFFFFFFFu)) [[unlikely]] return true;
  if (!pgr3wm::W32C(s, base, th + 880u, LdW(base, 0x8278CF98u))) [[unlikely]] return true;
  ctx.r1.u32 = sp0;
  return true;
}

}  // namespace n_8227D688