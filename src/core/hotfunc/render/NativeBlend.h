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
// Each 128-bit lane has the exact guest dot-product and rounding order for
// one bone. Never pack two bones if the second reads the first output.
inline __m256 load_pair(const uint8_t* first, const uint8_t* second, __m256i reverse) {
  const auto rows = _mm256_set_m128i(
      _mm_load_si128(reinterpret_cast<const __m128i*>(second)),
      _mm_load_si128(reinterpret_cast<const __m128i*>(first)));
  return _mm256_castsi256_ps(_mm256_shuffle_epi8(rows,reverse));
}
inline void store_pair(uint8_t* out, __m256 row, __m256i reverse, bool two) {
  const auto rows = _mm256_shuffle_epi8(_mm256_castps_si256(row), reverse);
  _mm_store_si128(reinterpret_cast<__m128i*>(out), _mm256_castsi256_si128(rows));
  if (two) _mm_store_si128(reinterpret_cast<__m128i*>(out+48), _mm256_extracti128_si256(rows,1));
}
inline __m256 blend_row(__m256 a, __m256 b, __m256 t) {
#pragma clang fp contract(off) reassociate(off)
  return _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(b, a), t), a);
}
inline __m256 make_row(__m256 r, __m256 x, __m256 y, __m256 z, __m256 p) {
  // The original DPPS results are placed in lanes 3, 2 and 1.
  auto a = _mm256_unpackhi_ps(_mm256_dp_ps(r,z,0xff), _mm256_dp_ps(r,x,0xff));
  auto b = _mm256_unpackhi_ps(p, _mm256_dp_ps(r,y,0xff));
  return _mm256_unpackhi_ps(b,a);
}
inline __m256 toggle(__m256 v, __m256 sign, __m256 mask) {
  return _mm256_xor_ps(v, _mm256_andnot_ps(mask,sign));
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

  const auto mask = _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  const auto reverse = _mm256_broadcastsi128_si256(mask);
  auto unpack_constant = [&](uint32_t addr) {
    const auto row = Unpack(REX_RAW_ADDR(addr), mask);
    return _mm256_set_m128(row, row);
  };
  const auto sign = unpack_constant(masks);
  const auto m0 = unpack_constant(masks+96);
  const auto m1 = unpack_constant(masks+128);
  const auto m2 = unpack_constant(masks+112);
  // One scalar conversion for the run, preserving the original flush modes.
  ctx.fpscr.disableFlushMode();
  const auto t = _mm256_set1_ps(float(ctx.f31.f64));
  ctx.fpscr.enableFlushModeUnconditional();
  uint32_t i=0;
  while (i+1<count) {
    if (i) {
      next = REX_LOAD_U32(map+4*i+4);
      if (next >= 1024) break;
    }
    // Leave the final mapped bone in each run to the original loop.
    // Duplicate the first input for tails or aliases, storing only one matrix.
    const uint32_t after = i+2<count ? REX_LOAD_U32(map+4*i+8) : 1024;
    const uint32_t target = dst+48*i;
    const bool two = after < 1024 && disjoint(target,48,prev+48*next,48)
                                   && disjoint(target,48,curr+48*next,48);
    const uint32_t other = two ? next : index;
    const auto* a = REX_RAW_ADDR(prev + index*48);
    const auto* b = REX_RAW_ADDR(curr + index*48);
    const auto* a2 = REX_RAW_ADDR(prev + other*48);
    const auto* b2 = REX_RAW_ADDR(curr + other*48);
    const auto qa = load_pair(a,a2,reverse), qb = load_pair(b,b2,reverse);
    const auto positive = _mm256_cmp_ps(_mm256_dp_ps(qa,qb,0xff), _mm256_setzero_ps(), _CMP_GE_OS);
    const auto adjust = _mm256_andnot_ps(positive,_mm256_set1_ps(-0.0f));
    const auto l = blend_row(qa, _mm256_xor_ps(qb,adjust), t);
    const auto p = blend_row(load_pair(a+16,a2+16,reverse),load_pair(b+16,b2+16,reverse),t);
    const auto s = blend_row(load_pair(a+32,a2+32,reverse),load_pair(b+32,b2+32,reverse),t);
    const auto inv = _mm256_div_ps(_mm256_set1_ps(1), _mm256_sqrt_ps(_mm256_dp_ps(l,l,0xff)));
    const auto q = _mm256_mul_ps(l,inv);

    // Reproduce Bone_BuildMatrix_8222E208 using the game's own masks.
    const auto u = _mm256_permute_ps(q,0x1b);
    const auto v = _mm256_permute_ps(q,0x4e);
    const auto w = _mm256_permute_ps(q,0xb1);
    const auto x = _mm256_mul_ps(toggle(u,sign,m0), _mm256_permute_ps(s,0xff));
    const auto y = _mm256_mul_ps(toggle(v,sign,m1), _mm256_permute_ps(s,0xaa));
    const auto z = _mm256_mul_ps(toggle(w,sign,m2), _mm256_permute_ps(s,0x55));
    const auto r0 = make_row(toggle(u,sign,m2),x,y,z,_mm256_permute_ps(p,0xff));
    const auto r1 = make_row(toggle(v,sign,m0),x,y,z,_mm256_permute_ps(p,0xaa));
    const auto r2 = make_row(toggle(w,sign,m1),x,y,z,_mm256_permute_ps(p,0x55));
    const auto exp = _mm256_set1_epi32(0x7f800000);
    const auto max_exp = _mm256_max_epi32(_mm256_and_si256(exp,_mm256_castps_si256(r0)),
        _mm256_max_epi32(_mm256_and_si256(exp,_mm256_castps_si256(r1)),
                      _mm256_and_si256(exp,_mm256_castps_si256(r2))));
    if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(max_exp,exp))) break;
    auto* out = REX_RAW_ADDR(target);
    store_pair(out,r0,reverse,two);
    store_pair(out+16,r1,reverse,two);
    store_pair(out+32,r2,reverse,two);
    index = two ? after : next;
    i += two ? 2 : 1;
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
