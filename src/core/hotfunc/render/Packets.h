#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <immintrin.h>

// N8 packet copy helpers for generated command writers (Haswell AVX2). Each reads
// its entire source before any output store, even for aliases in different views.
namespace fable_n8 {
inline void ShiftMask(uint64_t& bits, unsigned count) {
  bits = count == 64 ? 0 : bits << count;
}
inline bool Flat(uint32_t address, uint32_t bytes) {
  const uint32_t end = address + bytes - 1;
  return end >= address && ((address ^ end) & 0xe0000000u) == 0;
}
inline void EmitConstants(PPCContext& ctx, uint8_t* base) {
  const unsigned count = ctx.r28.u32;
  uint32_t src = (ctx.r31.u32 + 4u) & ~15u;
  uint32_t dst = (ctx.r4.u32 + 4u) & ~15u;
  const uint32_t bytes = count * 64u;
  __m128i a, b, c, d;
  if (Flat(src,bytes) && Flat(dst,bytes)) {
    uint8_t* in = REX_RAW_ADDR(src);
    uint8_t* out = REX_RAW_ADDR(dst);
    __m256i ab, cd;
    // With no intervening guest call, only the final four vector registers
    // survive. Keep intermediate blocks in guest byte order.
    for (uint32_t i = 0; i < bytes; i += 64) {
      ab = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(in + i));
      cd = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(in + i + 32));
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + i), ab);
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + i + 32), cd);
    }
    a = _mm256_castsi256_si128(ab);
    b = _mm256_extracti128_si256(ab,1);
    c = _mm256_castsi256_si128(cd);
    d = _mm256_extracti128_si256(cd,1);
  } else {
    for (unsigned i = 0; i < count; ++i, src += 64, dst += 64) {
      a = _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(src)));
      b = _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(src + 16u)));
      c = _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(src + 32u)));
      d = _mm_load_si128(reinterpret_cast<const __m128i*>(REX_RAW_ADDR(src + 48u)));
      _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(dst)),a);
      _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(dst+16u)),b);
      _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(dst+32u)),c);
      _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(dst+48u)),d);
    }
  }
  const auto swap = _mm_loadu_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(ctx.v0.u8),_mm_shuffle_epi8(a,swap));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(ctx.v13.u8),_mm_shuffle_epi8(b,swap));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(ctx.v12.u8),_mm_shuffle_epi8(c,swap));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(ctx.v11.u8),_mm_shuffle_epi8(d,swap));
  ctx.r4.u64 += bytes;
  ctx.r31.u64 += bytes;
  ShiftMask(ctx.r30.u64,count);
  ctx.r28.u64 = 0;
}
inline void EmitFetch(PPCContext& ctx, uint8_t* base) {
  const unsigned count = ctx.r26.u32;
  const uint32_t bytes = count*24u;
  uint32_t src = ctx.r30.u32+4u;
  uint32_t dst = ctx.r4.u32+4u;
  if (Flat(src,bytes) && Flat(dst,bytes)) {
    uint8_t* in=REX_RAW_ADDR(src);
    uint8_t* out=REX_RAW_ADDR(dst);
    __m128i ab;
    uint64_t c;
    for(uint32_t i=0;i<bytes;i+=24) {
      ab=_mm_loadu_si128(reinterpret_cast<const __m128i*>(in+i));
      std::memcpy(&c,in+i+16,8);
      _mm_storeu_si128(reinterpret_cast<__m128i*>(out+i),ab);
      std::memcpy(out+i+16,&c,8);
    }
    ctx.r10.u64 = __builtin_bswap64(uint64_t(_mm_cvtsi128_si64(ab)));
    ctx.r9.u64 = __builtin_bswap64(uint64_t(_mm_extract_epi64(ab,1)));
    ctx.r8.u64 = __builtin_bswap64(c);
  } else {
    for(unsigned i=0;i<count;++i,src+=24,dst+=24) {
      ctx.r10.u64=REX_LOAD_U64(src);
      ctx.r9.u64=REX_LOAD_U64(src+8u);
      ctx.r8.u64=REX_LOAD_U64(src+16u);
      REX_STORE_U64(dst,ctx.r10.u64);
      REX_STORE_U64(dst+8u,ctx.r9.u64);
      REX_STORE_U64(dst+16u,ctx.r8.u64);
    }
  }
  ctx.r30.u64 += bytes;
  ctx.r4.u64 += bytes;
  ShiftMask(ctx.r31.u64,count);
  ctx.r26.u64 = 0;
}
}

