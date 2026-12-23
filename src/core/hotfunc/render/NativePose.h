// Accelerate the final 3x4 matrix pass in Pose_BlendForDraw_8222E300.
// Only the prefix runs here. The original loop finishes the final bone and
// leaves all vector registers, condition fields and PPC scratch state intact.
#pragma once
#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)
#include <immintrin.h>
#include <atomic>
#include <cstdlib>

namespace fable2::pose {
inline __m128 Unpack(const uint8_t* mem, __m128i reverse) {
  return _mm_castsi128_ps(_mm_shuffle_epi8(
      _mm_load_si128(reinterpret_cast<const __m128i*>(mem)), reverse));
}

inline void Pack(uint8_t* mem, __m128 row, __m128i reverse) {
  _mm_store_si128(reinterpret_cast<__m128i*>(mem),
                  _mm_shuffle_epi8(_mm_castps_si128(row), reverse));
}

// Four DPPS results in parallel. In x86 lane order the original transpose
// places the implicit column first, followed by rows 2, 1 and 0. Keep the
// two pair sums separate, including signed zero and the guest's flush mode.
inline __m128 ComposeRow(__m128 implicit, __m128 r2, __m128 r1, __m128 r0, __m128 y) {
#pragma clang fp contract(off) reassociate(off)
  const auto lo = _mm_add_ps(_mm_mul_ps(implicit, _mm_shuffle_ps(y,y,0x00)),
                             _mm_mul_ps(r2, _mm_shuffle_ps(y,y,0x55)));
  const auto hi = _mm_add_ps(_mm_mul_ps(r1, _mm_shuffle_ps(y,y,0xaa)),
                             _mm_mul_ps(r0, _mm_shuffle_ps(y,y,0xff)));
  return _mm_add_ps(lo, hi);
}

inline bool FlatMatrix(uint32_t addr) {
  // The original lvx/stvx aligns down. Leave nonstandard layouts, MMIO,
  // physical mapping boundary crossings and wrapping to the generated code.
  if ((addr & 15u) || addr > 0xffffffd0u) return false;
  return addr <= 0x7effffd0u || (addr >= 0x80000000u && addr <= 0xdfffffd0u)
      || addr >= 0xe0000000u;
}

inline void ComposePrefix(PPCContext& ctx, uint8_t* base) {
  if (ctx.r9.u32 <= 1) return;
  const auto reverse = _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  const __m128i ones = _mm_load_si128(reinterpret_cast<const __m128i*>(ctx.v12.u8));
  const __m128i zero = _mm_load_si128(reinterpret_cast<const __m128i*>(ctx.v13.u8));
  const uint32_t first = ctx.r9.u32;
  // vcfux before the loop enables flush-to-zero. The guest updates both
  // pointers each iteration. In particular, do not cache the palette pointer.
  while (ctx.r9.u32 > 1) {
    const auto mask = _mm_castps_si128(Unpack(REX_RAW_ADDR(ctx.r6.u32 & ~15u), reverse));
    const auto implicit = _mm_castsi128_ps(_mm_or_si128(_mm_andnot_si128(mask, ones),
                                                        _mm_and_si128(mask, zero)));
    const uint32_t palette = REX_LOAD_U32(ctx.r31.u32 + 628u);
    const uint32_t src = ctx.r11.u32 - 32u;
    const uint32_t dst = palette + ctx.r5.u32 + ctx.r11.u32;
    if (!FlatMatrix(src) || !FlatMatrix(dst)) break;
    const auto* from = REX_RAW_ADDR(src);
    auto* to = REX_RAW_ADDR(dst);
    const auto r2 = Unpack(from+32, reverse);
    const auto r0 = Unpack(from, reverse);
    const auto r1 = Unpack(from+16, reverse);
    // Materialize all results before storing, including overlapping matrices.
    const auto a = ComposeRow(implicit, r2,r1,r0, Unpack(to,reverse));
    const auto b = ComposeRow(implicit, r2,r1,r0, Unpack(to+16,reverse));
    const auto c = ComposeRow(implicit, r2,r1,r0, Unpack(to+32,reverse));
    const auto abs = _mm_set1_epi32(0x7fffffff);
    const auto max_abs = _mm_max_epu32(_mm_and_si128(abs, _mm_castps_si128(a)),
          _mm_max_epu32(_mm_and_si128(abs, _mm_castps_si128(b)),
                        _mm_and_si128(abs, _mm_castps_si128(c))));
    // The DPPS hardware's NaN payload selection is architecture-specific.
    // Retry this bone unchanged if any result was nonfinite.
    if (_mm_movemask_epi8(_mm_cmpgt_epi32(max_abs, _mm_set1_epi32(0x7f7fffff)))) break;
    Pack(to, a, reverse);
    Pack(to+16, b, reverse);
    Pack(to+32, c, reverse);
    ctx.r11.u64 += 48;
    --ctx.r9.u64;
  }
#if !defined(FABLE2_POSE_TEST)
  static const bool trace = std::getenv("FABLE2_NATIVE_STATS") != nullptr;
  if (trace) {
    static std::atomic<uint64_t> total{0};
    const uint32_t done = first - ctx.r9.u32;
    const uint64_t before = total.fetch_add(done, std::memory_order_relaxed);
    if (done && (!before || ((before ^ (before+done)) >> 18))) {
      REXLOG_INFO("[native-pose] {} bone matrices processed", before+done);
    }
  }
#endif
}
}  // namespace fable2::pose
#endif
