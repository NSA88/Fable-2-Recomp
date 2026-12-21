// Pose_BlendForDraw_8222E300, first pass. The original loop always
// runs the last mapped bone of each run, restoring all PPC temporaries
// and the guest stack. Unmapped bones may depend on their parent.
#pragma once
#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)
#include "NativePose.h"

namespace fable2::pose::blend {
inline bool disjoint(uint32_t a, uint32_t na, uint32_t b, uint32_t nb) {
  return uint64_t(a) + na <= b || uint64_t(b) + nb <= a;
}
inline bool ordinary(uint32_t p, uint32_t n) {
  // Avoid the MMIO window, folded physical aliases and wraparound.
  return p && (p <= 0x7f000000u - n ||
               (p >= 0x80000000u && p <= 0x90000000u - n));
}
inline __m128 blend_row(__m128 a, __m128 b, __m128 t) {
#pragma clang fp contract(off) reassociate(off)
  return _mm_add_ps(_mm_mul_ps(_mm_sub_ps(b, a), t), a);
}
inline __m128 make_row(__m128 r, __m128 x, __m128 y, __m128 z, __m128 p) {
  // The original DPPS results are placed in lanes 3, 2 and 1.
  auto a = _mm_unpackhi_ps(_mm_dp_ps(r,z,0xff), _mm_dp_ps(r,x,0xff));
  auto b = _mm_unpackhi_ps(p, _mm_dp_ps(r,y,0xff));
  return _mm_unpackhi_ps(b,a);
}
inline __m128 toggle(__m128 v, __m128 sign, __m128 mask) {
  return _mm_xor_ps(v, _mm_andnot_ps(mask,sign));
}

// Entry at loc_8222E3C4. The only live results across two consecutive
// mapped iterations are the output rows and the four loop counters.
// The caller's scratch at [sp-32,sp+128) must not be observable by the
// input streams, addressing fields, mask constants or destination.
inline void Prefix(PPCContext& ctx, uint8_t* base) {
#pragma clang fp contract(off) reassociate(off)
  const uint32_t count = ctx.r21.u32;
  if (count < 3 || count > 1024 || (ctx.fpscr.csr & 0x1f80) != 0x1f80) return;
  const uint32_t scratch = ctx.r1.u32-32, slot = ctx.r20.u32+20, outSlot = ctx.r31.u32+628;
  const uint32_t prev = ctx.r24.u32, curr = ctx.r19.u32;
  constexpr uint32_t masks = 0x820a0000u-28480u;
  constexpr uint32_t extent = 1024*48;
  auto clear = [&](uint32_t p, uint32_t n) {
    return ordinary(p,n) && disjoint(scratch,160,p,n);
  };
  if ((scratch|prev|curr)&15 || !ordinary(scratch,160) || !clear(slot,4) ||
      !clear(outSlot,4) || !clear(masks,144) ||
      !clear(prev,extent) || !clear(curr,extent)) return;

  const uint32_t map = REX_LOAD_U32(slot)+ctx.r26.u32;
  if ((map&3) || !clear(map,4*count)) return;
  uint32_t index = REX_LOAD_U32(map);
  if (index >= 1024) return;
  uint32_t next = REX_LOAD_U32(map+4);
  if (next >= 1024) return;
  const uint32_t dst = REX_LOAD_U32(outSlot)+ctx.r29.u32;
  if ((dst&15) || !clear(dst,48*count) ||
      !disjoint(dst,48*count,map,4*count) || !disjoint(dst,48*count,slot,4) ||
      !disjoint(dst,48*count,outSlot,4) || !disjoint(dst,48*count,masks,144)) return;

  const auto reverse = _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  const auto sign = Unpack(REX_RAW_ADDR(masks),reverse);
  const auto m0 = Unpack(REX_RAW_ADDR(masks+96),reverse);
  const auto m1 = Unpack(REX_RAW_ADDR(masks+128),reverse);
  const auto m2 = Unpack(REX_RAW_ADDR(masks+112),reverse);
  // One scalar conversion for the run, preserving the original flush modes.
  ctx.fpscr.disableFlushMode();
  const auto t = _mm_set1_ps(float(ctx.f31.f64));
  ctx.fpscr.enableFlushModeUnconditional();
  uint32_t i=0;
  for (; i+1<count; ++i) {
    if (i) {
      next = REX_LOAD_U32(map+4*i+4);
      if (next >= 1024) break;
    }
    const auto* a = REX_RAW_ADDR(prev + index*48);
    const auto* b = REX_RAW_ADDR(curr + index*48);
    const auto qa = Unpack(a,reverse), qb = Unpack(b,reverse);
    const auto positive = _mm_cmpge_ps(_mm_dp_ps(qa,qb,0xff), _mm_setzero_ps());
    const auto adjust = _mm_andnot_ps(positive,_mm_set1_ps(-0.0f));
    const auto l = blend_row(qa, _mm_xor_ps(qb,adjust), t);
    const auto p = blend_row(Unpack(a+16,reverse),Unpack(b+16,reverse),t);
    const auto s = blend_row(Unpack(a+32,reverse),Unpack(b+32,reverse),t);
    const auto inv = _mm_div_ps(_mm_set1_ps(1), _mm_sqrt_ps(_mm_dp_ps(l,l,0xff)));
    const auto q = _mm_mul_ps(l,inv);

    // Reproduce Bone_BuildMatrix_8222E208 using the game's own masks.
    const auto u = _mm_permute_ps(q,0x1b);
    const auto v = _mm_permute_ps(q,0x4e);
    const auto w = _mm_permute_ps(q,0xb1);
    const auto x = _mm_mul_ps(toggle(u,sign,m0), _mm_permute_ps(s,0xff));
    const auto y = _mm_mul_ps(toggle(v,sign,m1), _mm_permute_ps(s,0xaa));
    const auto z = _mm_mul_ps(toggle(w,sign,m2), _mm_permute_ps(s,0x55));
    const auto r0 = make_row(toggle(u,sign,m2),x,y,z,_mm_permute_ps(p,0xff));
    const auto r1 = make_row(toggle(v,sign,m0),x,y,z,_mm_permute_ps(p,0xaa));
    const auto r2 = make_row(toggle(w,sign,m1),x,y,z,_mm_permute_ps(p,0x55));
    const auto exp = _mm_set1_epi32(0x7f800000);
    const auto max_exp = _mm_max_epi32(_mm_and_si128(exp,_mm_castps_si128(r0)),
        _mm_max_epi32(_mm_and_si128(exp,_mm_castps_si128(r1)),
                      _mm_and_si128(exp,_mm_castps_si128(r2))));
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(max_exp,exp))) break;
    auto* out = REX_RAW_ADDR(dst+48*i);
    Pack(out,r0,reverse); Pack(out+16,r1,reverse); Pack(out+32,r2,reverse);
    index = next;
  }
  ctx.r21.u64 -= i;
  ctx.r26.u64 += 4*i;
  ctx.r27.u64 += 8*i;
  ctx.r29.u64 += 48*i;
#if !defined(FABLE2_POSE_TEST)
  static const bool trace = std::getenv("FABLE2_NATIVE_STATS") != nullptr;
  if (trace && i) {
    static std::atomic<uint64_t> total{0};
    const uint64_t before = total.fetch_add(i, std::memory_order_relaxed);
    if (!before || ((before ^ (before+i)) >> 18))
      REXLOG_INFO("[native-blend] {} mapped bones processed",before+i);
  }
#endif
}
} // namespace fable2::pose::blend
#endif
