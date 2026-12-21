// Hand-tuned override for ProcessAndProcessAndProcess904_8221ACC0, Fable II.
// The original is a 4x4 matrix product used by RenderEffectInstance and
// other callers. Preserve every overwritten PPC vector, including the
// broadcast and transposition temporaries, for code that reads them later.
#include "fable_2_pch.h"
#include "EffectStats.h"

extern "C" void __imp__ProcessAndProcessAndProcess904_8221ACC0(PPCContext&, uint8_t*);

#if defined(__AVX2__)
#include <immintrin.h>
namespace {
inline bool split_window(uint32_t aligned) {
  // The only noncontiguous 64-byte ranges start 16/32/48 bytes before
  // 0xE0000000 or 0x100000000. Mask bit 29 to test both cuts at once.
  return (aligned & 0xdfffffffu) > 0xdfffffc0u;
}
inline __m128 load_row(const uint8_t* addr) {
  const auto bytes = _mm_load_si128(reinterpret_cast<const __m128i*>(addr));
  return _mm_castsi128_ps(_mm_shuffle_epi8(bytes,
      _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL))));
}
inline void store_row(uint8_t* addr, __m128 row) {
  _mm_store_si128(reinterpret_cast<__m128i*>(addr),_mm_shuffle_epi8(
      _mm_castps_si128(row),_mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL))));
}
inline void put(PPCVRegister& reg, __m128 value) {
  _mm_store_ps(reg.f32, value);
}

// x86 vector lanes run in reverse guest order after VectorMaskL.
// Each SIMD lane evaluates exactly (p0 + p1) + (p2 + p3), as in DPPS.
// Two output rows fit in one AVX register.
inline __m256 product(__m256 a, __m256 b3, __m256 b2, __m256 b1, __m256 b0) {
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif
  const auto p0 = _mm256_mul_ps(_mm256_permute_ps(a, 0x00), b3);
  const auto p1 = _mm256_mul_ps(_mm256_permute_ps(a, 0x55), b2);
  const auto p2 = _mm256_mul_ps(_mm256_permute_ps(a, 0xAA), b1);
  const auto p3 = _mm256_mul_ps(_mm256_permute_ps(a, 0xFF), b0);
  return _mm256_add_ps(_mm256_add_ps(p0,p1), _mm256_add_ps(p2,p3));
}
inline bool nonfinite(__m256 x, __m256 y) {
  const auto exp = _mm256_set1_epi32(0x7F800000);
  const auto e0 = _mm256_and_si256(_mm256_castps_si256(x),exp);
  const auto e1 = _mm256_and_si256(_mm256_castps_si256(y),exp);
  const auto bad = _mm256_cmpeq_epi32(_mm256_max_epi32(e0,e1),exp);
  return !_mm256_testz_si256(bad,bad);
}
template<size_t Lo, size_t Hi, int I0,int I1,int I2,int I3,int I4,int I5,int I6,int I7>
inline void pair_store(PPCContext& ctx, __m256 rowpair) {
  // Adjacent register pairs are 32-byte aligned starting at odd indices.
  constexpr auto offset = Lo;
  static_assert(Hi == offset + 16 && Hi + 16 <= sizeof(PPCContext));
  const auto lanes = _mm256_setr_epi32(I0,I1,I2,I3,I4,I5,I6,I7);
  const auto result = _mm256_permutevar8x32_ps(rowpair,lanes);
  std::memcpy(reinterpret_cast<unsigned char*>(&ctx) + offset, &result, sizeof(result));
}
template<int L, int H, size_t Lo, size_t Hi>
inline void dot_pair(PPCContext& ctx, __m256 rowpair) {
  pair_store<Lo,Hi,L,L,L,L,H,H,H,H>(ctx,rowpair);
}
}  // namespace
#endif

extern "C" void ProcessAndProcessAndProcess904_8221ACC0(
    PPCContext& __restrict ctx, uint8_t* base) {
  REX_FUNC_PROLOGUE();
#if defined(__AVX2__)
  const uint32_t d0 = ctx.r3.u32 & ~15u, a0ea = ctx.r4.u32 & ~15u, b0ea = ctx.r5.u32 & ~15u;
  // Defer unusual guest mappings and host FP traps to the generated code.
  if (split_window(a0ea) || split_window(b0ea) || split_window(d0) ||
      (ctx.fpscr.csr & 0x1F80u) != 0x1F80u) [[unlikely]] {
    return __imp__ProcessAndProcessAndProcess904_8221ACC0(ctx,base);
  }
  auto* dst = REX_RAW_ADDR(d0);
  const auto* a = REX_RAW_ADDR(a0ea);
  const auto* b = REX_RAW_ADDR(b0ea);
  // All eight reads precede the first output write, including for aliases.
  ctx.r9.s64 = 32;
  const auto b0 = load_row(b);      put(ctx.v0,b0);
  ctx.r10.s64 = 48;
  const auto a0 = load_row(a);      put(ctx.v13,a0);
  ctx.r11.s64 = 16;
  const auto b2 = load_row(b+32);   put(ctx.v12,b2);
  const auto b3 = load_row(b+48);   put(ctx.v11,b3);
  const auto t10 = _mm_unpackhi_ps(b2,b0); put(ctx.v10,t10);
  const auto b1 = load_row(b+16);   put(ctx.v9,b1);
  const auto t8 = _mm_unpacklo_ps(b2,b0); put(ctx.v8,t8);
  const auto t7 = _mm_unpackhi_ps(b3,b1); put(ctx.v7,t7);
  const auto a1 = load_row(a+16);   put(ctx.v6,a1);
  const auto t5 = _mm_unpacklo_ps(b3,b1); put(ctx.v5,t5);
  const auto a2 = load_row(a+32);   put(ctx.v4,a2);
  const auto a3 = load_row(a+48);   put(ctx.v3,a3);
  put(ctx.v2,_mm_unpackhi_ps(t7,t10));
  put(ctx.v1,_mm_unpackhi_ps(t5,t8));
  put(ctx.v31,_mm_unpacklo_ps(t7,t10));
  put(ctx.v30,_mm_unpacklo_ps(t5,t8));
  ctx.fpscr.enableFlushMode();

  const auto c3 = _mm256_set_m128(b3,b3);
  const auto c2 = _mm256_set_m128(b2,b2);
  const auto c1 = _mm256_set_m128(b1,b1);
  const auto c0 = _mm256_set_m128(b0,b0);
  const auto xy = product(_mm256_set_m128(a1,a0),c3,c2,c1,c0);
  const auto zw = product(_mm256_set_m128(a3,a2),c3,c2,c1,c0);
  // This includes finite inputs overflowing to infinity or NaN. No guest
  // memory has changed. The original overwrites all temporaries above.
  if (nonfinite(xy,zw)) [[unlikely]] {
    return __imp__ProcessAndProcessAndProcess904_8221ACC0(ctx,base);
  }

  const auto zy = _mm256_permute2f128_ps(zw,xy,0x30);
  const auto x = _mm256_castps256_ps128(xy), y = _mm256_extractf128_ps(xy,1);
  const auto z = _mm256_castps256_ps128(zw), w = _mm256_extractf128_ps(zw,1);
  put(ctx.v14,_mm_permute_ps(w,0xFF));
  dot_pair<5,6,offsetof(PPCContext,v15),offsetof(PPCContext,v16)>(ctx,zw);
  dot_pair<4,3,offsetof(PPCContext,v17),offsetof(PPCContext,v18)>(ctx,zw);
  dot_pair<1,2,offsetof(PPCContext,v19),offsetof(PPCContext,v20)>(ctx,zw);
  dot_pair<0,7,offsetof(PPCContext,v21),offsetof(PPCContext,v22)>(ctx,zy);
  dot_pair<5,6,offsetof(PPCContext,v23),offsetof(PPCContext,v24)>(ctx,xy);
  dot_pair<4,0,offsetof(PPCContext,v25),offsetof(PPCContext,v26)>(ctx,xy);
  dot_pair<2,1,offsetof(PPCContext,v27),offsetof(PPCContext,v28)>(ctx,xy);
  put(ctx.v29,_mm_permute_ps(x,0xFF));
  put(ctx.v63,_mm_permute_ps(x,0xDD));
  pair_store<offsetof(PPCContext,v61),offsetof(PPCContext,v62),4,6,4,6,0,2,0,2>(ctx,xy);
  pair_store<offsetof(PPCContext,v59),offsetof(PPCContext,v60),0,1,2,3,5,7,5,7>(ctx,xy);
  pair_store<offsetof(PPCContext,v57),offsetof(PPCContext,v58),1,3,1,3,0,2,0,2>(ctx,zw);
  put(ctx.v56,y);
  put(ctx.v55,_mm_permute_ps(w,0x88));
  put(ctx.v54,_mm_permute_ps(w,0xDD));
  store_row(dst,x);
  put(ctx.v53,z);
  put(ctx.v52,w);
  store_row(dst+16,y);
  store_row(dst+32,z);
  store_row(dst+48,w);
  fable2::fx::Report<3>(1);
#else
  __imp__ProcessAndProcessAndProcess904_8221ACC0(ctx,base);
#endif
}
