#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <immintrin.h>

// N8 packet copy helpers for generated command writers (SSSE3 or AVX2). Each reads
// its entire source before any output store, even for aliases in different views.
namespace fable_n8 {
inline void ShiftMask(uint64_t& bits, unsigned count) {
  bits = count == 64 ? 0 : bits << count;
}
inline bool Flat(uint32_t address, uint32_t bytes) {
  const uint32_t end = address + bytes - 1;
  if (!bytes || end < address) return false;
  // A raw host span must not straddle MMIO, separate XEX views or the
  // final unmapped 4 KiB of the skewed physical view.
  if (address < 0x80000000u) return end < 0x7f000000u;
  if (address < 0xa0000000u) return ((address ^ end) >> 28) == 0;
  return end < 0xfffff000u && ((address ^ end) >> 29) == 0;
}
// Copy in guest order. Source and destination may alias through different
// guest views, so load the complete current block before publishing it.
// The caller only materializes the last block's volatile register values.
struct ConstantTail {
#if defined(__AVX2__)
  __m256i ab, cd;
#else
  __m128i a, b, c, d;
#endif
  void publish(PPCContext& ctx) const {
    const auto swap = _mm_loadu_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
    auto put = [swap](uint8_t* v, __m128i word) {
      _mm_storeu_si128(reinterpret_cast<__m128i*>(v), _mm_shuffle_epi8(word, swap));
    };
#if defined(__AVX2__)
    put(ctx.v0.u8, _mm256_castsi256_si128(ab));
    put(ctx.v13.u8, _mm256_extracti128_si256(ab, 1));
    put(ctx.v12.u8, _mm256_castsi256_si128(cd));
    put(ctx.v11.u8, _mm256_extracti128_si256(cd, 1));
#else
    put(ctx.v0.u8, a);
    put(ctx.v13.u8, b);
    put(ctx.v12.u8, c);
    put(ctx.v11.u8, d);
#endif
  }
};
inline ConstantTail CopyConstants(const uint8_t* src, uint8_t* dst, unsigned count) {
  ConstantTail tail;
  do {
#if defined(__AVX2__)
    tail.ab = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src));
    tail.cd = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + 32));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst), tail.ab);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + 32), tail.cd);
#else
    const auto* in = reinterpret_cast<const __m128i*>(src);
    auto* out = reinterpret_cast<__m128i*>(dst);
    tail = {_mm_loadu_si128(in), _mm_loadu_si128(in + 1),
            _mm_loadu_si128(in + 2), _mm_loadu_si128(in + 3)};
    _mm_storeu_si128(out, tail.a);
    _mm_storeu_si128(out + 1, tail.b);
    _mm_storeu_si128(out + 2, tail.c);
    _mm_storeu_si128(out + 3, tail.d);
#endif
    src += 64;
    dst += 64;
  } while (--count);
  return tail;
}

struct FetchTail {
  __m128i ab;
  uint64_t c;
  void publish(PPCContext& ctx) const {
    ctx.r10.u64 = __builtin_bswap64(uint64_t(_mm_cvtsi128_si64(ab)));
    ctx.r9.u64 = __builtin_bswap64(uint64_t(_mm_extract_epi64(ab, 1)));
    ctx.r8.u64 = __builtin_bswap64(c);
  }
};
inline FetchTail CopyFetch(const uint8_t* src, uint8_t* dst, unsigned count) {
  FetchTail tail;
  do {
    tail.ab = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
    std::memcpy(&tail.c, src + 16, 8);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), tail.ab);
    std::memcpy(dst + 16, &tail.c, 8);
    src += 24;
    dst += 24;
  } while (--count);
  return tail;
}

inline void EmitConstants(PPCContext& ctx, uint8_t* base) {
  const unsigned count = ctx.r28.u32;
  if (!count) return;
  uint32_t src = (ctx.r31.u32 + 4u) & ~15u;
  uint32_t dst = (ctx.r4.u32 + 4u) & ~15u;
  const uint32_t bytes = count * 64u;
  if (Flat(src,bytes) && Flat(dst,bytes)) {
    CopyConstants(REX_RAW_ADDR(src), REX_RAW_ADDR(dst), count).publish(ctx);
  } else {
    __m128i a, b, c, d;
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
#if defined(__AVX2__)
    ConstantTail{_mm256_set_m128i(b, a), _mm256_set_m128i(d, c)}.publish(ctx);
#else
    ConstantTail{a, b, c, d}.publish(ctx);
#endif
  }
  ctx.r4.u64 += bytes;
  ctx.r31.u64 += bytes;
  ShiftMask(ctx.r30.u64,count);
  ctx.r28.u64 = 0;
}
inline void EmitFetch(PPCContext& ctx, uint8_t* base) {
  const unsigned count = ctx.r26.u32;
  if (!count) return;
  const uint32_t bytes = count*24u;
  uint32_t src = ctx.r30.u32+4u;
  uint32_t dst = ctx.r4.u32+4u;
  if (Flat(src,bytes) && Flat(dst,bytes)) {
    CopyFetch(REX_RAW_ADDR(src), REX_RAW_ADDR(dst), count).publish(ctx);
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

