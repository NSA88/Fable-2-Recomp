// Fable II disc, sub_832288F8. Call once before each original loop label.
// The original final iteration writes all scratch registers and local flags.
#pragma once

#include <cstdint>
#include <cstdlib>

#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)
#include <immintrin.h>

namespace fable2::fx::n5_particle {

inline bool Enabled() {
  static const bool enabled = [] {
    const char* s = std::getenv("FABLE_N5_PARTICLES");
    return s && s[0] == '1' && !s[1];
  }();
  return enabled;
}

inline bool Finite(__m128 v) {
  const __m128i mask = _mm_set1_epi32(0x7f800000);
  const __m128i exponents = _mm_and_si128(_mm_castps_si128(v), mask);
  return !_mm_movemask_epi8(_mm_cmpeq_epi32(exponents, mask));
}

// 832289E0. The emitted branch is signed <=, so initial r8 is the last
// index, not the count. Keep the repeated volatile guest reads in sequence:
// a vector store can change a pointer or the bound for this very iteration.
inline bool FillPrefix(PPCContext& ctx, uint8_t* base, uint32_t& ea,
                       const PPCXERRegister& xer, PPCCRRegister& cr6) {
#pragma clang fp contract(off) reassociate(off)
  const uint32_t initial = ctx.r8.u32;
  if (initial < 7 || initial > 65535 || ctx.r10.u64 || ctx.r11.u64 || !Enabled()) return false;
  __m128 value = _mm_load_ps(ctx.v0.f32);
  const __m128 step = _mm_load_ps(ctx.v127.f32);
  // Preserve NaN operand selection and precise unmasked FP exception sites.
  if (!Finite(value) || !Finite(step) || (ctx.fpscr.csr & 0x1f80u) != 0x1f80u ||
      (_mm_getcsr() & 0x1f80u) != 0x1f80u) return false;

  const uint32_t self = ctx.r31.u32;
  const auto reverse = _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  for (uint32_t i = 0; i < initial; ++i) {
    const uint32_t target = REX_LOAD_U32(self + 488);
    const uint32_t at = (target + i * 16u) & ~15u;
    _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(at)),
                    _mm_shuffle_epi8(_mm_castps_si128(value), reverse));
    const uint32_t params = REX_LOAD_U32(self + 448);
    ctx.fpscr.enableFlushMode();
    value = _mm_add_ps(value, step);
    const uint32_t last = REX_LOAD_U32(params + 228);
    if (static_cast<int32_t>(i + 1) > static_cast<int32_t>(last)) [[unlikely]] {
      // The bound shrank. The original loop would already have exited.
      ea = at;
      ctx.r7.u64 = last;
      ctx.r8.u64 = params;
      ctx.r9.u64 = target;
      ctx.r10.u64 = (i + 1) * 16u;
      ctx.r11.u64 = i + 1;
      _mm_store_ps(ctx.v0.f32, value);
      cr6.compare<int32_t>(ctx.r11.s32, ctx.r7.s32, xer);
      return true;
    }
  }
  ctx.r10.u64 = initial * 16u;
  ctx.r11.u64 = initial;
  _mm_store_ps(ctx.v0.f32, value);
  return false;
}

// 83228A20. lvx then stvx cancel the two identical byte reversals. Keep one
// aligned load then one aligned store per point, including overlapping runs.
// Use the original 32-bit address arithmetic and aperture adjustment each time.
inline void CopyPrefix(PPCContext& ctx, uint8_t* base) {
  const uint32_t n = ctx.r10.u32;
  if (n < 8 || n > 65536 || ctx.r11.u64 || !Enabled()) return;
  const uint32_t input = ctx.r30.u32;
  const uint32_t self = ctx.r31.u32;
  for (uint32_t i = 0; i < n - 1; ++i) {
    const uint32_t from = (REX_LOAD_U32(input + 4) + i * 16u) & ~15u;
    const uint32_t to = (REX_LOAD_U32(self + 488) + i * 16u) & ~15u;
    const auto value = _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(from)));
    _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(to)), value);
  }
  ctx.r10.u64 -= n - 1;
  ctx.r11.u64 = (n - 1) * 16u;
}
}  // namespace fable2::fx::n5_particle

#else
namespace fable2::fx::n5_particle {
inline bool FillPrefix(PPCContext&, uint8_t*, uint32_t&, const PPCXERRegister&, PPCCRRegister&) {
  return false;
}
inline void CopyPrefix(PPCContext&, uint8_t*) {}
}  // namespace fable2::fx::n5_particle
#endif
