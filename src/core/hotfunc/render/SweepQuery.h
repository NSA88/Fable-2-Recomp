#pragma once
#include "Packets.h"

namespace fable::sweep {

// 82DFC6A8 uses four 16-bit keys from the bit patterns of already clamped
// floats. Keep the guest arithmetic and its FPSCR behavior before this step.
inline void pack(PPCContext& ctx, uint8_t* base) {
  const auto lanes = _mm_load_si128(reinterpret_cast<const __m128i*>(ctx.v0.u8));
  const auto keys = _mm_and_si128(_mm_srli_epi32(lanes, 7), _mm_set1_epi32(65535));
  const auto order = _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL));
  const auto output = _mm_shuffle_epi8(keys, order);
  _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(ctx.r11.u32)), output);
  ctx.r9.u64 = uint32_t(_mm_extract_epi32(lanes, 2));
  ctx.r8.u64 = uint32_t(_mm_extract_epi32(lanes, 1));
  ctx.r7.u64 = uint32_t(_mm_cvtsi128_si32(lanes));
  ctx.r10.u64 = uint32_t(_mm_cvtsi128_si32(keys));
  ctx.r11.u64 = ctx.r28.u64 + ctx.r4.u64;
}

// Query-local masks include a sentinel block. The input count is already
// divided by 16 and nonnegative. SP and the heap need not share a guest view.
inline bool clear(PPCContext& ctx, uint8_t* base) {
  const uint32_t addr = ctx.r10.u32 & ~15u;
  const uint32_t bytes = (ctx.r11.u32 + 1u) * 16;
  if (!fable_n8::Flat(addr, bytes)) return false;
  std::memset(REX_RAW_ADDR(addr), 0, bytes);
  ctx.r10.u64 += bytes;
  ctx.r9.u64 = ctx.r10.u64 - 16;
  ctx.r11.u64 = UINT64_MAX;
  return true;
}

// Four sorted endpoints at a time. Never combine XOR updates: a single
// object can appear twice in a block or in adjacent blocks. Leave the scalar
// tail, allocation callbacks, and all hit dispatch to the original routine.
template <bool Reverse>
inline void endpoints(PPCContext& ctx, uint8_t* base, PPCCRRegister& cr, PPCXERRegister& xer) {
  constexpr int step = Reverse ? -4 : 4;
  const uint32_t flags = ctx.r28.u32;
  const uint32_t stop = ctx.r8.u32;
  const uint32_t key = ctx.r6.u32;
  const uint8_t bit = ctx.r7.u8;
  uint64_t cursor = ctx.r11.u64;
  auto toggle = [&](uint32_t id) {
    const uint8_t value = REX_LOAD_U8(flags + id) ^ bit;
    REX_STORE_U8(flags + id, value);
    return value;
  };
  uint32_t first = 0, last = 0, id = 0;
  bool any = false;
  do {
    const uint32_t p = uint32_t(cursor);
    id = REX_LOAD_U16(p + 3 * step);
    cr.compare<uint32_t>(id, key, xer);
    if (Reverse ? !cr.gt : cr.gt) break;
    first = toggle(REX_LOAD_U16(p + 2));
    toggle(REX_LOAD_U16(p + step + 2));
    toggle(REX_LOAD_U16(p + 2 * step + 2));
    id = REX_LOAD_U16(p + 3 * step + 2);
    last = toggle(id);
    cursor += 4 * step;
    any = true;
    cr.compare<uint32_t>(uint32_t(cursor), stop, xer);
  } while (Reverse ? !cr.lt : cr.lt);
  if (any) {
    ctx.r3.u64 = first;
    ctx.r9.u64 = last;
    ctx.r26.u64 = ctx.r27.u64 = ctx.r29.u64 = bit;
  }
  ctx.r10.u64 = id;
  ctx.r11.u64 = cursor;
}

// Copy each low nibble to both halves. Byte order does not affect this
// operation. Retain the last guest pair so all scratch registers match.
inline bool expand(PPCContext& ctx, uint8_t* base) {
  const uint32_t start = ctx.r11.u32;
  const uint32_t limit = ctx.r8.u32;
  if (start >= limit || limit - start > 0xfffffff8u) return false;
  const uint32_t bytes = (limit - start + 7u) & ~7u;
  if (!fable_n8::Flat(start, bytes) || start + bytes < start) return false;
  uint32_t offset = 0;
#if defined(__AVX2__)
  const auto mask = _mm256_set1_epi8(0x0f);
  for (; bytes - offset > 32; offset += 32) {
    auto* p = reinterpret_cast<__m256i*>(REX_RAW_ADDR(start + offset));
    const auto lo = _mm256_and_si256(_mm256_loadu_si256(p), mask);
    _mm256_storeu_si256(p, _mm256_or_si256(lo, _mm256_slli_epi16(lo, 4)));
  }
#else
  const auto mask = _mm_set1_epi8(0x0f);
  for (; bytes - offset > 16; offset += 16) {
    auto* p = reinterpret_cast<__m128i*>(REX_RAW_ADDR(start + offset));
    const auto lo = _mm_and_si128(_mm_loadu_si128(p), mask);
    _mm_storeu_si128(p, _mm_or_si128(lo, _mm_slli_epi16(lo, 4)));
  }
#endif
  uint32_t a, b;
  do {
    a = REX_LOAD_U32(start + offset) & 0x0f0f0f0f;
    b = REX_LOAD_U32(start + offset + 4) & 0x0f0f0f0f;
    REX_STORE_U32(start + offset, a * 17);
    REX_STORE_U32(start + offset + 4, b * 17);
    offset += 8;
  } while (offset < bytes);
  ctx.r12.u64 = 0x0f0f0f0f;
  ctx.r7.u64 = a << 4;
  ctx.r5.u64 = b << 4;
  ctx.r10.u64 = a * 17;
  ctx.r9.u64 = b * 17;
  ctx.r11.u64 += bytes;
  return true;
}
}  // namespace fable::sweep
