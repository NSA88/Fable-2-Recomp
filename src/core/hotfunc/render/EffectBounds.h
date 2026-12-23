// Include after fable_2_pch.h. Insert BoundsPrefix(ctx, base) just before
// loc_8322A5F8 in sub_8322A4A8, outside the generated back edge.
#pragma once

#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)
#include <immintrin.h>

namespace fable2::fx {
namespace bounds_detail {
// Plain guest RAM only. Do not stride across the MMIO or physical map boundary.
inline bool PlainRange(uint32_t first, uint32_t count) {
  const uint64_t end = uint64_t(first) + uint64_t(count) * 16;
  if (first & 15u) return false;
  return end <= 0x7f000000ULL ||
         (first >= 0x80000000u && end <= 0xe0000000ULL) ||
         (first >= 0xe0000000u && end <= 0x100000000ULL);
}
}  // namespace bounds_detail

inline void BoundsPrefix(PPCContext& ctx, uint8_t* base) {
#pragma clang fp contract(off) reassociate(off)
  const uint32_t n = ctx.r11.u32;
  const uint32_t src = ctx.r10.u32;
  const uint32_t stack = ctx.r1.u32 + 80u;
  // For very small sets the transpose and range checks cost more than they save.
  if (n < 4 || !bounds_detail::PlainRange(src, n) ||
      !bounds_detail::PlainRange(stack, 1)) return;
  // Preserve the exact trap point in contexts with unmasked SSE exceptions.
  if ((ctx.fpscr.csr & 0x1f80u) != 0x1f80u || (_mm_getcsr() & 0x1f80u) != 0x1f80u) return;

  // With aligned stack, lvx/lvlx reverse all bytes. vperm then indexes each
  // vector in guest order, so its low nibble indexes raw RAM directly.
  // High control bits are ignored. Bit 4 picks the constant stack input.
  const __m128i ctrl = _mm_load_si128(reinterpret_cast<const __m128i*>(ctx.v7.u8));
  const __m128i idx = _mm_and_si128(ctrl, _mm_set1_epi8(15));
  const __m128i select = _mm_and_si128(_mm_slli_epi32(ctrl, 3), _mm_set1_epi8(-128));
  const __m128i fromSrc = _mm_or_si128(idx, select);
  const __m128i fromStack = _mm_xor_si128(fromSrc, _mm_set1_epi8(-128));
  const __m128i constant = _mm_shuffle_epi8(
      _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(stack))), fromStack);
  const auto* data = REX_RAW_ADDR(src);

  // The three vmrghw instructions assemble these four rows in x86 order.
  __m128 c0 = _mm_load_ps(ctx.v9.f32), c1 = _mm_load_ps(ctx.v10.f32);
  __m128 c2 = _mm_load_ps(ctx.v11.f32), c3 = _mm_load_ps(ctx.v12.f32);
  _MM_TRANSPOSE4_PS(c0, c1, c2, c3);
  __m128 lower = _mm_load_ps(ctx.v0.f32), upper = _mm_load_ps(ctx.v13.f32);
  ctx.fpscr.enableFlushMode();
  uint32_t i = 0;
  for (; i < n - 1; ++i) {
    const auto raw = _mm_load_si128(reinterpret_cast<const __m128i*>(data + i * 16u));
    const auto p = _mm_castsi128_ps(_mm_or_si128(_mm_shuffle_epi8(raw, fromSrc), constant));
    // Four parallel DPPS, ordered as (p0*c0+p1*c1)+(p2*c2+p3*c3).
    const auto lo = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(p,p,0x00), c0),
                               _mm_mul_ps(_mm_shuffle_ps(p,p,0x55), c1));
    const auto hi = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(p,p,0xaa), c2),
                               _mm_mul_ps(_mm_shuffle_ps(p,p,0xff), c3));
    const auto q = _mm_add_ps(lo, hi);
    // DPPS may select different NaN payloads. Leave this point and all
    // successors to the generated code. No extrema have changed for it yet.
    const auto bits = _mm_and_si128(_mm_castps_si128(q), _mm_set1_epi32(0x7fffffff));
    if (_mm_movemask_epi8(_mm_cmpgt_epi32(bits, _mm_set1_epi32(0x7f7fffff)))) break;
    lower = _mm_min_ps(lower, q);
    upper = _mm_max_ps(upper, q);
  }

  // At least one iteration remains. It rewrites all scratch registers,
  // condition fields and carry. Preserve both full-width pointer/counter values.
  _mm_store_ps(ctx.v0.f32, lower);
  _mm_store_ps(ctx.v13.f32, upper);
  ctx.r10.u64 += uint64_t(i) * 16;
  ctx.r11.u64 -= i;
}
}  // namespace fable2::fx
#else
namespace fable2::fx {
inline void BoundsPrefix(PPCContext&, uint8_t*) {}
}  // namespace fable2::fx
#endif
