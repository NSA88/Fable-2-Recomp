#pragma once
#include <immintrin.h>
#include <cstring>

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
  // AVX2 variable right shifts >= 32 give zero, just like the guest guard.
  const auto sig=_mm_or_si128(_mm_and_si128(hi,c(1023)),c(1024));
  const auto tiny=_mm_srlv_epi32(sig,_mm_sub_epi32(c(113),exp));
  const auto val=_mm_blendv_epi8(tiny,normal,_mm_cmpgt_epi32(exp,c(112)));
  const auto result=_mm_blendv_epi8(val,c(0x7fff),_mm_cmpgt_epi32(mag,c(0x477fe000)));
  return _mm_packus_epi32(_mm_setzero_si128(),_mm_or_si128(sign,result));
}
inline void PackRow(void* out, const void* in) noexcept {
  __m128i bits;
  std::memcpy(&bits,in,sizeof(bits));
  const auto v=PackFour(bits);
  std::memcpy(out,&v,sizeof(v));
}
}
