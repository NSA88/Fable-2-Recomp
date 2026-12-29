#pragma once

#include "Packets.h"

namespace fable::commands {

// Each mask bit selects one register, six fetch words or sixteen float words.
// Cursor points at the last written dword. Fallback must precede every store:
// a split packet can publish the current buffer and switch to another one.
enum class Payload : uint32_t { state = 1, fetch = 6, constants = 16 };

// A state run has at most 64 words. Flat() is checked by emit before
// any writes. Aliased guest views preserve the low 12 bits. Require
// disjoint offsets and no page crossings, even for different guest VAs.
// Otherwise retain the original forward, word-at-a-time semantics.
inline bool CanGroupState(uint32_t src, uint32_t dst, unsigned bytes) {
  const unsigned a = src & 4095, b = dst & 4095;
  return a + bytes <= 4096 && b + bytes <= 4096 &&
         (a + bytes <= b || b + bytes <= a);
}

inline void CopyState(uint8_t* base, uint32_t src, uint32_t dst, unsigned words) {
  unsigned i = 0;
  if (words >= 4 && CanGroupState(src, dst, words * 4)) {
    // Already in guest byte order. No byte swaps or reads past a run.
    for (; i + 4 <= words; i += 4) {
      __m128i block;
      std::memcpy(&block, REX_RAW_ADDR(src + 4 * i), 16);
      std::memcpy(REX_RAW_ADDR(dst + 4 * i), &block, 16);
    }
  }
  for (; i < words; ++i) {
    const auto word = REX_LOAD_U32(src + i * 4);
    REX_STORE_U32(dst + i * 4, word);
  }
}

template <Payload kind>
inline bool emit(PPCContext& ctx, uint8_t* base) {
  constexpr bool constants = kind == Payload::constants;
  constexpr bool fetch = kind == Payload::fetch;
  constexpr unsigned width = unsigned(kind);
  constexpr unsigned overhead = constants ? 16 : fetch ? 8 : 4;
  const uint32_t device = ctx.r3.u32;
  const uint32_t input = fetch ? device + 1152 : ctx.r6.u32;
  const uint32_t reg = fetch ? 18432 : ctx.r5.u32;
  uint64_t bits = ctx.r4.u64;
  if (!bits || (input & (constants ? 15 : 3))) return false;
  uint32_t cursor = REX_LOAD_U32(device + 48);
  const uint32_t limit = REX_LOAD_U32(device + 52);
  // At most 32 separate runs. In the interior of a command buffer, a
  // conservative bound avoids both population counts. Near the end of a
  // buffer or memory view use the exact same reservation as the old writer.
  constexpr uint32_t maximum = 64 * width * 4 + 32 * overhead + (fetch ? 16 : 0);
  if ((cursor & 3) || cursor >= limit || !fable_n8::Flat(input, 64 * width * 4))
    return false;
  if (limit - cursor <= maximum || !fable_n8::Flat(cursor, maximum + 1)) {
    const unsigned runs = std::popcount(bits & ~(bits >> 1));
    const uint32_t reserve = std::popcount(bits) * width * 4 + overhead * runs + (fetch ? 16 : 0);
    if (limit - cursor <= reserve || !fable_n8::Flat(cursor, reserve + 1)) return false;
  }

  // The range check above covers every run. Keep packet-local indices in
  // host registers and publish only the final chunk to the PPC context.
  fable_n8::ConstantTail last_constants;
  fable_n8::FetchTail last_fetch;
  unsigned end_index;
  do {
    // Keep an absolute register index. Only the leading run is consumed.
    // 1..64 set bits means neither of these shifts can be by 64.
    const unsigned index = std::countl_zero(bits);
    const unsigned count = std::countl_one(bits << index);
    end_index = index + count;
    // Clear the prefix with a single variable shift, including end_index=64.
    bits &= (UINT64_MAX >> 1) >> (end_index - 1);
    const unsigned words = width * count;
    const uint32_t source = input + index * width * 4;
    const uint32_t header = ((words - 1) << 16) | (reg + index * width);
    if constexpr (constants) {
      // The first group can have any dword alignment. Every subsequent
      // group begins on a vector boundary, with three NOPs and a header.
      const uint32_t pad = (8u - cursor) & 15u;
      if (pad == 12) {
        const auto prefix = _mm_setr_epi32(128, 128, 128, __builtin_bswap32(header));
        _mm_store_si128(reinterpret_cast<__m128i*>(REX_RAW_ADDR(cursor + 4)), prefix);
      } else {
        if (pad >= 4) REX_STORE_U32(cursor + 4, 0x80000000u);
        if (pad == 8) REX_STORE_U32(cursor + 8, 0x80000000u);
        REX_STORE_U32(cursor + pad + 4, header);
      }
      cursor += pad + 4;
    } else {
      if constexpr (fetch) {
        if (cursor & 4) {
          REX_STORE_U32(cursor + 4, 0x80000000u);
          cursor += 4;
        }
      }
      cursor += 4;
      REX_STORE_U32(cursor, header);
    }
    if constexpr (constants) {
      last_constants = fable_n8::CopyConstants(REX_RAW_ADDR(source), REX_RAW_ADDR(cursor + 4), count);
    } else if constexpr (fetch) {
      last_fetch = fable_n8::CopyFetch(REX_RAW_ADDR(source), REX_RAW_ADDR(cursor + 4), count);
    } else {
      CopyState(base, source, cursor + 4, words);
    }
    cursor += 4 * words;
  } while (bits);

  if constexpr (constants) last_constants.publish(ctx);
  if constexpr (fetch) last_fetch.publish(ctx);
  ctx.r4.u64 = cursor;
  if constexpr (fetch) {
    constexpr uint64_t trailer = uint64_t{37} << 44;
    REX_STORE_U32(device + 48, cursor + 16);
    REX_STORE_U64(cursor + 4, trailer);
    REX_STORE_U64(cursor + 12, trailer);
  } else {
    ctx.r5.u64 = reg + end_index * width;
    REX_STORE_U32(device + 48, cursor);
  }
  return true;
}

// Rebuild the six fetch words without losing device-owned sampler fields.
// The previous texture still goes through the guest's release/retirement path.
inline void bindTexture(PPCContext& ctx, uint8_t* base) {
  const uint32_t device = ctx.r31.u32, texture = ctx.r5.u32;
  const uint32_t slot = ctx.r4.u32;
  const uint32_t out = device + 1152 + 24 * slot;
  const uint32_t mip = REX_LOAD_U32(texture + 48);
  const uint32_t page = REX_LOAD_U32(texture + 32);
  const uint32_t sampler = REX_LOAD_U32(texture + 44);
  const uint32_t layout = REX_LOAD_U32(texture + 28);
  const uint32_t size = REX_LOAD_U32(texture + 36);
  const uint32_t format = REX_LOAD_U32(texture + 40);
  auto pageCarry = [](uint32_t x) { return ((x >> 20) + 512u) & 0x1000u; };
  const uint32_t word0 = (layout & ~0x3ffc00u) | (REX_LOAD_U32(out) & 0x3ffc00u);
  uint32_t word4 = (sampler & 0x3fcu) | (REX_LOAD_U32(out + 16) & ~0x3fcu);
  const uint32_t word1 = (((page & 0x1fffffffu) + pageCarry(page)) & ~0x800u) |
                         (REX_LOAD_U32(out + 4) & 0x800u);
  const uint32_t word3 = (format & ~0x7ff80000u) | (REX_LOAD_U32(out + 12) & 0x7ff80000u);
  const uint32_t word5 = ((mip & 0x1ffffe00u) + pageCarry(mip)) | (REX_LOAD_U32(out + 20) & 511);
  REX_STORE_U32(out + 8, size);
  uint32_t low = REX_LOAD_U8(device + slot + 11950);
  REX_STORE_U32(out + 16, word4);
  REX_STORE_U32(out, word0);
  REX_STORE_U32(out + 4, word1);
  REX_STORE_U32(out + 12, word3);
  REX_STORE_U32(out + 20, word5);
  const uint32_t requested = (sampler >> 2) & 15;
  if (requested > low) low = requested;
  const uint32_t upper = (REX_LOAD_U32(texture + 44) >> 6) & 15;
  uint32_t high = REX_LOAD_U8(device + slot + 11976);
  word4 = (word4 & ~0x3cu) | ((low & 15) << 2);
  REX_STORE_U32(out + 16, word4);
  if (upper < high) high = upper;
  const auto mask = REX_LOAD_U64(device + 24);
  REX_STORE_U32(out + 16, (word4 & ~0x3c0u) | (high << 6));
  REX_STORE_U64(device + 24, mask | ctx.r6.u64);
  ctx.r3.u64 = word1;
  ctx.r4.u64 = requested;
}

}  // namespace fable::commands
