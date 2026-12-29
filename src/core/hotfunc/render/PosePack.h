#pragma once
#include <immintrin.h>
#include <cstring>
#include <cstdint>

// Xbox vpkd3d128, type 5, upper 64 bits, other half initialized to zero.
// Unlike a default F16C cast this truncates toward zero, keeps signed zero,
// and encodes magnitude >65504 or NaN as signed 0x7fff. All arithmetic is
// integer so host rounding, FTZ and DAZ do not affect the small values.
namespace fable_n8 {
inline __m128i PackFour(__m128i bits) noexcept {
  auto c=[](int x){return _mm_set1_epi32(x);};
  const auto mag=_mm_and_si128(bits,c(0x7fffffff));
  const auto sign=_mm_and_si128(_mm_srli_epi32(bits,16),c(0x8000));
  const auto exp=_mm_srli_epi32(mag,23);
  const auto hi=_mm_srli_epi32(mag,13);
  const auto normal=_mm_sub_epi32(hi,c(112<<10));
#if defined(__AVX2__)
  // AVX2 variable right shifts >= 32 give zero, just like the guest guard.
  const auto sig=_mm_or_si128(_mm_and_si128(hi,c(1023)),c(1024));
  const auto tiny=_mm_srlv_epi32(sig,_mm_sub_epi32(c(113),exp));
#else
  // Only 103..112 need a non-zero subnormal. Avoid variable vector
  // shifts on pre-AVX2 CPUs and do not depend on host float rounding.
  auto tiny = _mm_setzero_si128();
  const auto sub = _mm_and_si128(_mm_cmpgt_epi32(exp,c(102)),_mm_cmpgt_epi32(c(113),exp));
  if (_mm_movemask_epi8(sub)) {
    alignas(16) uint32_t lanes[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(lanes), mag);
    for (auto& lane : lanes) {
      const auto e = lane >> 23;
      lane = e >= 103 && e <= 112 ? (1024u | ((lane >> 13) & 1023u)) >> (113 - e) : 0;
    }
    tiny = _mm_load_si128(reinterpret_cast<const __m128i*>(lanes));
  }
#endif
  const auto val=_mm_blendv_epi8(tiny,normal,_mm_cmpgt_epi32(exp,c(112)));
  const auto result=_mm_blendv_epi8(val,c(0x7fff),_mm_cmpgt_epi32(mag,c(0x477fe000)));
  return _mm_packus_epi32(_mm_setzero_si128(),_mm_or_si128(sign,result));
}
// Pair guest words (x,y) and (z,w) without a float conversion.
inline __m128i PackPairs(uint32_t x, uint32_t y, uint32_t z, uint32_t w) noexcept {
  const auto packed = PackFour(_mm_setr_epi32(x, y, z, w));
  return _mm_shufflehi_epi16(packed, _MM_SHUFFLE(2, 3, 0, 1));
}
inline void PackRow(void* out, const void* in) noexcept {
  __m128i bits;
  std::memcpy(&bits,in,sizeof(bits));
  const auto v=PackFour(bits);
  std::memcpy(out,&v,sizeof(v));
}
}
