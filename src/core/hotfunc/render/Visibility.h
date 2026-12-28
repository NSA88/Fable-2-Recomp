#pragma once

#include <cstdint>
#include <immintrin.h>

namespace fable::scene {

// VMX unpack mode 20 treats exponent 31 as finite, and exponent 0 as
// signed zero. An IEEE binary16 conversion would change both cases.
inline void unpackBounds(PPCVRegister& out, const PPCVRegister& in) {
  const __m128i x = _mm_cvtepu16_epi32(_mm_loadl_epi64(
      reinterpret_cast<const __m128i*>(in.u16)));
  const __m128i sign = _mm_slli_epi32(_mm_and_si128(x, _mm_set1_epi32(0x8000)), 16);
  const __m128i magnitude = _mm_and_si128(x, _mm_set1_epi32(0x7fff));
  const __m128i normal = _mm_cmpgt_epi32(magnitude, _mm_set1_epi32(0x3ff));
  const __m128i value = _mm_slli_epi32(_mm_add_epi32(magnitude, _mm_set1_epi32(0x1c000)), 13);
  _mm_store_si128(reinterpret_cast<__m128i*>(out.u32),
                  _mm_or_si128(sign, _mm_and_si128(normal, value)));
}

// 82236338 (intersects) and 82201DE8 (fully inside). Keep the original
// two passes, their early exits, and the same DPPS order. In each pass
// only the final visited plane's transient vectors escape to the caller.
template <bool inside>
inline void testPlanes(PPCContext& ctx, uint8_t* base) {
  const uint64_t address = ctx.r3.u64;
  const uint32_t count = REX_LOAD_U32(uint32_t(address) + 256);
  ctx.r9.u64 = count;
  ctx.r10.u64 = address;
  ctx.r11.u64 = 0;
  ctx.r3.u64 = 1;
  if (int32_t(count) <= 0) return;

  const __m128 lo = _mm_load_ps(ctx.v1.f32);
  const __m128 hi = _mm_load_ps(ctx.v2.f32);
  const __m128 zero = _mm_setzero_ps();
  const __m128 sign = _mm_castsi128_ps(_mm_set1_epi32(INT32_MIN));
  const __m128i swap = _mm_loadu_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  __m128 plane, mask, offset, threshold, corner, dot, result;
  uint32_t i = 0;
  int flags;
  ctx.fpscr.enableFlushMode();
  do {
    const uint32_t ea = (uint32_t(address) + 16 * i) & ~15u;
    plane = _mm_castsi128_ps(_mm_shuffle_epi8(
        _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(ea))), swap));
    mask = inside ? _mm_cmpgt_ps(plane, zero) : _mm_cmpge_ps(plane, zero);
    offset = _mm_shuffle_ps(plane, plane, 0);
    threshold = _mm_xor_ps(offset, sign);
    corner = inside ? _mm_blendv_ps(hi, lo, mask) : _mm_blendv_ps(lo, hi, mask);
    dot = _mm_dp_ps(corner, plane, 0xef);
    result = inside ? _mm_cmpge_ps(dot, threshold) : _mm_cmpgt_ps(threshold, dot);
    flags = _mm_movemask_ps(result);
    if (inside ? flags != 15 : flags == 15) break;
  } while (++i < count);

  ctx.r3.u64 = i == count;
  ctx.r10.u64 = address + 16ull * i;
  ctx.r11.u64 = i;
  ctx.r8.u64 = flags == 15 ? 128 : flags == 0 ? 32 : 0;
  _mm_store_ps(ctx.v13.f32, sign);
  _mm_store_ps(ctx.v0.f32, zero);
  _mm_store_ps(ctx.v12.f32, plane);
  _mm_store_ps(ctx.v10.f32, mask);
  _mm_store_ps(ctx.v8.f32, offset);
  _mm_store_ps(ctx.v7.f32, threshold);
  if constexpr (inside) {
    ctx.r7.u64 = ~ctx.r8.u64;
    ctx.r6.u64 = (ctx.r7.u64 >> 7) & 1;
    _mm_store_ps(ctx.v6.f32, corner);
    _mm_store_ps(ctx.v5.f32, dot);
    _mm_store_ps(ctx.v4.f32, result);
  } else {
    ctx.r7.u64 = ctx.r8.u64 >> 7;
    _mm_store_ps(ctx.v6.f32, _mm_xor_ps(mask, _mm_castsi128_ps(_mm_set1_epi32(-1))));
    _mm_store_ps(ctx.v5.f32, corner);
    _mm_store_ps(ctx.v4.f32, dot);
    _mm_store_ps(ctx.v3.f32, result);
  }
}

}  // namespace fable::scene
