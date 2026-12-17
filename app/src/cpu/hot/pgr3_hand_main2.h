// pgr3-nx (2026-12-02, the user: "write a whole bunch of hand natives"): hand-written natives of the Main XThread, batch 2 (822291F0, 82249D70, 82246A88, 8222E470, 82251088, 8222A1B0).
// The rules: pgr3_hand_common.h. Included inside `namespace banjo::hand` at the end of banjo_hand_natives.h; no
// #include lines. hand.txt lines: the draft file of the same name (.draft.txt), merged by hand.
#pragma once

// ---------------------------------------------------------------------------------------------------------------------
// sub_82251088 - the per-entry update pass over the track's object table (Main XThread). r3 = the manager. 0x3D8
// bytes: 278 instructions, ten guest calls.
//
// What it does: after sub_821A1590 (r3 = 0x8259681C) and sub_82250C58 (r3 = the manager), walks entries i = 0 ..
// *(manager + 36) - 1 (104-byte records from *(manager + 28), 4-byte records from *(manager + 180), the i-th word of
// each row of *(manager + 264)). An entry is visited only when bit i & 7 of byte i >> 3 of the bitmap at
// *(manager + 232) is set; a visited entry runs the state machine below (its flag bytes at +4..+6, the members
// sub_8222E020, sub_82250D60, sub_8222E420, sub_8222DD40, sub_822300C8, sub_822509E0, sub_82250F08, sub_82252B68) and
// may clear its own bit.
//
// Console (con44, Tokyo driving, the current build): 148 of 3673 Main XThread samples (4.0 % of the thread, 2.2 % of a
// core), the thread's hottest guest function. 74 of the 148 in the skipped entries' path: the bitmap pointer reloaded
// (21 on `ldr w1, [x4, #232]`), the bitmap byte (32 on its `ldrb`), the count reloaded at the loop's end (12) and the
// branch back (10). Most entries are not visited.
// What the native removes: a run of entries whose bits are clear is passed over a bitmap byte at a time (eight
// entries a load, one load for the pointer and one for the count a run), without the per-entry loads, shifts and
// branches. A visited entry runs the original's statements in the original's order (transcribed from the generated
// code: the same loads, stores, calls and context registers).
// Exactness: every guest byte (the back chain as the copy writes it, the members' and the body's stores, carded as the
// generated REX_STORE_*_C), the calls with the same arguments in the same order, and the context registers the copy
// leaves: r1, and r3-r10 (after a run of skipped entries that ends the loop, the values its last skipped entry's test
// leaves: r3 0, r4 = i & 7 as the subtraction gives it, r5 = i & ~7, r6 = r7 = i >> 3, r8 the bitmap byte, r9 the bitmap
// pointer, r10 0). The non-volatile registers stay the caller's (the copy keeps r15-r31 in locals too). Between the
// loads of one skipped run nothing of this thread stores, so the pointer and the count the copy reloads every entry
// are the values read once here.
// Declines: none.
namespace n_82251088 {

template <class C, class S>
inline bool Native(PPCContext& __restrict ctx, uint8_t* base, S& s) {
  if (!On(kN82251088)) [[unlikely]] return false;
  using pgr3::LdB;
  using pgr3::LdW;
  const uint32_t sp0 = ctx.r1.u32;
  const uint32_t sp1 = sp0 - 224u;  // stwu r1,-224(r1)
  s.Hand(kN82251088, 1);
  bool chained = true;
  REX_CHAIN_STORE(chained = pgr3wm::W32(s, base, sp1, sp0));  // the back chain, unless the build elides it
  if (!chained) [[unlikely]] return true;
  ctx.r1.u32 = sp1;

  PPCRegister r11{}, r15{}, r16{}, r17{}, r18{}, r19{}, r20{}, r21{}, r22{}, r23{}, r24{}, r25{}, r26{}, r27{}, r28{},
      r29{}, r30{}, r31{};

  r11.s64 = -2108096512;
  r31.u64 = ctx.r3.u64;
  r24.s64 = r11.s64 + 26652;
  ctx.r3.u64 = r24.u64;
  C::__imp__sub_821A1590(ctx, base, s);
  if (s.Stopped()) return true;
  ctx.r1.u32 = sp1;
  ctx.r3.u64 = r31.u64;
  r27.u64 = LdW(base, r31.u32 + 28u);
  r25.u64 = LdW(base, r31.u32 + 180u);
  C::sub_82250C58(ctx, base, s);
  if (s.Stopped()) return true;
  ctx.r1.u32 = sp1;
  r11.u64 = LdW(base, r31.u32 + 36u);
  r20.s64 = 0;
  r15.u64 = r20.u64;
  r26.u64 = r20.u64;
  if (!(r11.s32 > 0)) goto done;
  r11.s64 = -2106064896;
  r23.u64 = r20.u64;
  r17.s64 = r11.s64 + 18928;
  r11.s64 = -2106064896;
  r22.s64 = 1;
  r16.s64 = r11.s64 + 18828;
  r11.s64 = 0;
  r21.u64 = r11.u64 | 36724;

  for (;;) {
    // loc_822510F0: entry r26's bit (r26 < the count here; it only counts up from 0).
    {
      const uint32_t bm = LdW(base, r31.u32 + 232u);
      uint32_t i = r26.u32;
      uint32_t byte = LdB(base, bm + (i >> 3));
      if (!((byte >> (i & 7u)) & 1u)) {
        // A run of skipped entries: each would reload the pointer and its byte, then the count at loc_82251440. No
        // store of this thread between them: the pointer and the count read once.
        const int32_t count = int32_t(LdW(base, r31.u32 + 36u));
        uint32_t j = i + 1u;  // the next entry to look at
        uint32_t last = i;    // the last entry skipped
        while (int32_t(j) < count) {
          if ((j & 7u) == 0u) {
            byte = LdB(base, bm + (j >> 3));
            if (byte == 0u) {  // eight clear bits
              last = j + 7u;
              j += 8u;
              continue;
            }
          }
          if ((byte >> (j & 7u)) & 1u) break;
          last = j;
          ++j;
        }
        if (int32_t(j) >= count) {
          // The loop ends after skipping entry count - 1 (the last entry a skipped run covers below the count).
          last = uint32_t(count) - 1u;
          const uint32_t q = last >> 3;
          const uint32_t b = LdB(base, bm + q);
          ctx.r9.u64 = bm;
          ctx.r7.s64 = int32_t(last) >> 3;
          ctx.r6.s64 = ctx.r7.s64;
          ctx.r5.u64 = uint32_t(ctx.r6.u32 << 3);
          ctx.r8.u64 = b;
          ctx.r4.u64 = uint64_t(last) - ctx.r5.u64;
          ctx.r3.u64 = 0;  // b & (1 << (last & 7)): clear
          ctx.r10.u64 = 0;
          const uint64_t n = uint64_t(count) - uint64_t(i);
          r26.u64 = uint64_t(count);
          r23.s64 += int64_t(12u * n);
          r27.s64 += int64_t(104u * n);
          r25.s64 += int64_t(4u * n);
          (void)r23;
          goto done;
        }
        // j's bit is set: entries i .. j - 1 skipped.
        const uint64_t n = uint64_t(j) - uint64_t(i);
        r26.u64 += n;
        r23.s64 += int64_t(12u * n);
        r27.s64 += int64_t(104u * n);
        r25.s64 += int64_t(4u * n);
        i = j;
      }
      // The visited entry's test, as the copy leaves its registers.
      ctx.r10.s64 = r26.s32 >> 3;
      ctx.r9.u64 = bm;
      r11.u64 = r22.u64;
      r19.s64 = ctx.r10.s64;  // + the carry: 0, r26 >= 0
      ctx.r7.s64 = r26.s32 >> 3;
      ctx.r6.s64 = ctx.r7.s64;
      ctx.r5.u64 = uint32_t(ctx.r6.u32 << 3);
      ctx.r8.u64 = LdB(base, r19.u32 + ctx.r9.u32);
      ctx.r4.u64 = r26.u64 - ctx.r5.u64;
      r18.u64 = ctx.r4.u8 & 0x20 ? 0 : (r22.u32 << (ctx.r4.u8 & 0x3F));
      ctx.r3.u64 = ctx.r8.u64 & r18.u64;
      if (ctx.r3.s32 == 0) [[unlikely]] {
        // The bit read again here is clear (another thread cleared it since): the copy's skip.
        ctx.r10.u64 = 0;
        goto tail;
      }
      ctx.r10.u64 = r11.u32 & 0xFF;
    }
    // pgr3-nx (2026-12-15, in-run A/B 458): the next visited entry's record asked for now. On the console 0.27 ms a frame
    // of this pass does not follow the processor's clock (the two-clock profile, docs/pgr3-notes.md), on two loads: a
    // visited record's byte at +4 right below, and its word at +48 / +96 further down: a record nothing has read this
    // frame. Which record comes next is in the bitmap, a whole entry's work early: its next set bit, looked for over 16
    // bytes of it at most (bytes this pass reads itself before it ends), and the three lines the 104 bytes can lie on.
    // Prefetches only. (The generated code's rules here, prefetch_ahead.txt's 82251134 ahead 192 / 256 and 822511F0
    // ahead 104, never ran on the console: this native runs in the copy's place.)
    if (!(::banjo::renut_gpu::g_pgr3_ks_mode & 8)) [[likely]] {
      const uint32_t bitmap = LdW(base, r31.u32 + 232u);
      const int32_t entries = int32_t(LdW(base, r31.u32 + 36u));
      uint32_t j = r26.u32 + 1u;
      for (int bytes = 0; bytes < 16 && int32_t(j) < entries; ++bytes) {
        const uint32_t bits = LdB(base, bitmap + (j >> 3)) >> (j & 7u);
        if (bits) {
          j += uint32_t(__builtin_ctz(bits));
          if (int32_t(j) < entries) {
            const uint8_t* const next = ::banjo::hot::Raw(base, r27.u32 + 104u * (j - r26.u32));
            __builtin_prefetch(next), __builtin_prefetch(next + 64), __builtin_prefetch(next + 103);
          }
          break;
        }
        j = (j | 7u) + 1u;
      }
    }
    // loc_82251128 with r10 != 0.
    ctx.r9.u64 = LdB(base, r27.u32 + 4u);
    if (ctx.r9.u32 == 0) goto loc_822511F0;
    ctx.r8.u64 = LdB(base, r27.u32 + 4u);
    if (ctx.r8.u32 == 0) goto loc_8225118C;
    ctx.r7.u64 = LdB(base, r27.u32 + 6u);
    if (ctx.r7.u32 == 0) goto loc_82251170;
    ctx.r3.u64 = r27.u64;
    ctx.r1.u32 = sp1;
    C::sub_8222E020(ctx, base, s);
    if (s.Stopped()) return true;
    if (!pgr3wm::W8C(s, base, r27.u32 + 6u, r20.u8)) [[unlikely]] return true;
    r11.u64 = r22.u64;
    if (!pgr3wm::W8C(s, base, r27.u32 + 4u, r20.u8)) [[unlikely]] return true;
    goto loc_82251190;
  loc_82251170:
    ctx.r6.u64 = LdB(base, r27.u32 + 5u);
    if (ctx.r6.u32 == 0) goto loc_8225118C;
    if (!pgr3wm::W8C(s, base, r27.u32 + 5u, r20.u8)) [[unlikely]] return true;
    r11.u64 = r22.u64;
    if (!pgr3wm::W8C(s, base, r27.u32 + 4u, r20.u8)) [[unlikely]] return true;
    goto loc_82251190;
  loc_8225118C:
    r11.u64 = r20.u64;
  loc_82251190:
    ctx.r5.u64 = r11.u32 & 0xFF;
    if (ctx.r5.u32 == 0) goto loc_822511F0;
    {
      ctx.r4.u64 = LdW(base, r31.u32 + 264u);
      r11.u64 = r31.u64 + r21.u64;
      ctx.r3.u64 = LdB(base, r25.u32 + 2u);
      ctx.r9.s64 = ctx.r3.s8;
      ctx.r10.u64 = LdW(base, ctx.r4.u32 + r23.u32);
      ctx.r9.u64 = uint32_t(ctx.r9.u32 << 4);
      ctx.r10.u64 = LdW(base, ctx.r10.u32 + ctx.r9.u32);
      ctx.r9.u64 = uint32_t(ctx.r10.u32 << 2);
      ctx.r8.u64 = ctx.r10.u64 + ctx.r9.u64;
      ctx.r9.u64 = LdW(base, r24.u32 + 276u);
      ctx.r10.u64 = uint32_t(ctx.r8.u32 << 4);
      ctx.r10.u64 = ctx.r10.u64 + ctx.r9.u64;
      ctx.r9.u64 = LdW(base, ctx.r10.u32 + 32u);
      ctx.r7.s64 = ctx.r9.s64 + -1;
      if (!pgr3wm::W32C(s, base, ctx.r10.u32 + 32u, ctx.r7.u32)) [[unlikely]] return true;
      ctx.r9.u64 = LdW(base, r31.u32 + 1656u);
      ctx.r10.u64 = LdW(base, r11.u32);
      ctx.r6.s64 = ctx.r9.s64 + -1;
      ctx.r5.s64 = ctx.r10.s64 + 1;
      if (!pgr3wm::W32C(s, base, r31.u32 + 1656u, ctx.r6.u32)) [[unlikely]] return true;
      if (!pgr3wm::W32C(s, base, r11.u32, ctx.r5.u32)) [[unlikely]] return true;
    }
  loc_822511F0:
    ctx.r4.u64 = LdB(base, r27.u32 + 4u);
    if (ctx.r4.u32 != 0) goto tail;
    ctx.r4.u64 = r26.u64;
    ctx.r3.u64 = r31.u64;
    ctx.r1.u32 = sp1;
    C::sub_82250D60(ctx, base, s);
    if (s.Stopped()) return true;
    ctx.r3.u64 = LdW(base, r27.u32);
    if (ctx.r3.s32 != -1) goto loc_82251234;
    r11.u64 = LdW(base, r27.u32 + 48u);
    if (!(r11.s32 > -1)) goto loc_82251234;
    ctx.r10.u64 = LdW(base, r27.u32 + 96u);
    if (ctx.r10.s32 != -1) goto loc_82251234;
    ctx.r3.u64 = r27.u64;
    ctx.r1.u32 = sp1;
    C::__imp__sub_8222E420(ctx, base, s);
    if (s.Stopped()) return true;
  loc_82251234:
    ctx.r9.u64 = LdW(base, r27.u32 + 96u);
    if (!(ctx.r9.s32 > -1)) goto loc_82251268;
    ctx.r8.u64 = LdB(base, r27.u32 + 4u);
    if (ctx.r8.u32 != 0) goto loc_82251268;
    ctx.r7.u64 = LdB(base, r31.u32 + 1650u);
    ctx.r4.s64 = 2;
    if (ctx.r7.u32 == 0) ctx.r4.u64 = r20.u64;
    ctx.r3.s64 = r27.s64 + 56;
    ctx.r1.u32 = sp1;
    C::__imp__sub_8222DD40(ctx, base, s);
    if (s.Stopped()) return true;
  loc_82251268:
    r28.u64 = LdW(base, r27.u32);
    if (!(r28.s32 > -1)) goto loc_82251418;
    ctx.r6.u64 = LdW(base, r27.u32 + 48u);
    if (!(r28.s32 < ctx.r6.s32)) goto loc_822512C4;
    ctx.r5.u64 = LdW(base, r27.u32 + 96u);
    if (ctx.r5.s32 != -1) goto loc_82251418;
    {
      r11.u64 = LdW(base, r31.u32 + 1660u);
      // srawi + addze: the quotient rounded towards zero (the carry adds one for a negative value with a remainder).
      const int64_t ca1 = (r11.s32 < 0) & ((r11.u32 & 0xF) != 0);
      ctx.r4.s64 = r11.s32 >> 4;
      ctx.r3.s64 = ctx.r4.s64 + ca1;
      const int64_t ca2 = (r26.s32 < 0) & ((r26.u32 & 0xF) != 0);
      ctx.r10.s64 = r26.s32 >> 4;
      ctx.r9.u64 = uint32_t(ctx.r3.u32 << 4);
      ctx.r8.s64 = ctx.r10.s64 + ca2;
      ctx.r7.u64 = r11.u64 - ctx.r9.u64;
      ctx.r6.u64 = uint32_t(ctx.r8.u32 << 4);
      ctx.r5.u64 = r26.u64 - ctx.r6.u64;
      if (ctx.r7.s32 != ctx.r5.s32) goto loc_82251418;
      ctx.r3.u64 = r27.u64;
      ctx.r1.u32 = sp1;
      C::__imp__sub_822300C8(ctx, base, s);
      if (s.Stopped()) return true;
      goto loc_82251418;
    }
  loc_822512C4:
    ctx.r4.u64 = LdB(base, r25.u32 + 3u);
    ctx.r7.u64 = r22.u64;
    if (ctx.r4.u32 == 0) ctx.r7.u64 = r20.u64;
    ctx.r3.u64 = LdB(base, r25.u32);
    ctx.r5.u64 = r28.u64;
    ctx.r4.u64 = r26.u64;
    ctx.r6.s64 = ctx.r3.s8;
    ctx.r3.u64 = r31.u64;
    ctx.r1.u32 = sp1;
    C::sub_822509E0(ctx, base, s);
    if (s.Stopped()) return true;
    r11.u64 = LdW(base, r27.u32 + 96u);
    if (r11.s32 != -1) goto loc_82251418;
    ctx.r10.u64 = r15.u32 & 0xFF;
    if (ctx.r10.u32 != 0) goto loc_82251418;
    ctx.r9.u64 = LdW(base, r31.u32 + 264u);
    ctx.r8.u64 = uint32_t(r28.u32 << 4);
    ctx.r7.u64 = LdW(base, ctx.r9.u32 + r23.u32);
    r29.u64 = LdW(base, ctx.r7.u32 + ctx.r8.u32);
    if (!(r29.s32 > -1)) goto loc_82251418;
    r11.u64 = uint32_t(r29.u32 << 2);
    ctx.r10.u64 = LdW(base, r24.u32 + 276u);
    ctx.r5.u64 = r29.u64 + r11.u64;
    r11.u64 = uint32_t(ctx.r5.u32 << 4);
    ctx.r4.u64 = r11.u64 + ctx.r10.u64;
    r11.u64 = r22.u64;
    ctx.r3.u64 = LdB(base, ctx.r4.u32 + 28u);
    if (ctx.r3.u32 == 0) r11.u64 = r20.u64;
    ctx.r10.u64 = r11.u32 & 0xFF;
    if (ctx.r10.u32 == 0) goto loc_82251418;
    ctx.r9.u64 = LdB(base, r16.u32 + 4u);
    r11.u64 = uint64_t(10) - r28.u64;
    if (ctx.r9.u32 != 0) {
      r11.u64 = ctx.r6.u64 - r28.u64;
      if (r28.s32 == 0) r11.s64 = r11.s64 + 10;
      if (r11.s32 > 9) r11.s64 = 9;
    }
    // loc_82251380
    r30.u64 = uint64_t(9) - r11.u64;
    if (r30.s32 < 0) r30.u64 = r20.u64;
    // loc_82251390
    r11.s64 = int64_t(r30.u64 * uint64_t(3112));
    r11.u64 = r11.u64 + r17.u64;
    ctx.r10.u64 = LdW(base, r11.u32 + 32u);
    r11.u64 = LdW(base, r11.u32 + 36u);
    ctx.r10.s64 = ctx.r10.s64 + 1;
    if (ctx.r10.s32 == r11.s32) {
      r11.u64 = r22.u64;
    } else {
      ctx.r8.s64 = r11.s64 + 256;
      r11.u64 = r22.u64;
      if (ctx.r10.s32 != ctx.r8.s32) r11.u64 = r20.u64;
    }
    // loc_822513C8
    ctx.r7.u64 = r11.u32 & 0xFF;
    if (ctx.r7.u32 != 0) {
      // loc_8225140C
      if (r30.s32 == 0) r15.u64 = r22.u64;
      goto loc_82251418;
    }
    r11.u64 = LdW(base, r31.u32 + 1656u);
    ctx.r4.u64 = r29.u64;
    ctx.r3.u64 = r24.u64;
    if (!pgr3wm::W8C(s, base, r27.u32 + 4u, r22.u8)) [[unlikely]] return true;
    ctx.r5.s64 = r11.s64 + 1;
    if (!pgr3wm::W8C(s, base, r25.u32 + 2u, r28.u8)) [[unlikely]] return true;
    if (!pgr3wm::W32C(s, base, r31.u32 + 1656u, ctx.r5.u32)) [[unlikely]] return true;
    ctx.r1.u32 = sp1;
    C::__imp__sub_82250F08(ctx, base, s);
    if (s.Stopped()) return true;
    ctx.r6.u64 = r30.u64;
    ctx.r5.u64 = r26.u64;
    ctx.r4.u64 = r29.u64;
    ctx.r3.u64 = r31.u64;
    ctx.r1.u32 = sp1;
    C::sub_82252B68(ctx, base, s);
    if (s.Stopped()) return true;
  loc_82251418:
    ctx.r4.u64 = LdW(base, r27.u32 + 48u);
    if (ctx.r4.s32 != -1) goto tail;
    ctx.r3.u64 = LdB(base, r25.u32);
    if (ctx.r3.u32 != 255) goto tail;
    r11.u64 = LdW(base, r31.u32 + 232u);
    ctx.r10.u64 = LdB(base, r19.u32 + r11.u32);
    ctx.r9.u64 = ctx.r10.u64 & ~r18.u64;
    if (!pgr3wm::W8C(s, base, r19.u32 + r11.u32, ctx.r9.u8)) [[unlikely]] return true;
  tail:
    // loc_82251440
    r11.u64 = LdW(base, r31.u32 + 36u);
    r26.s64 = r26.s64 + 1;
    r23.s64 = r23.s64 + 12;
    r27.s64 = r27.s64 + 104;
    r25.s64 = r25.s64 + 4;
    if (!(r26.s32 < r11.s32)) break;
  }
done:
  ctx.r1.u32 = sp0;  // addi r1,r1,224
  return true;
}

}  // namespace n_82251088
