#pragma once

#include "Packets.h"

namespace fable::commands {

// Each mask bit selects one register, six fetch words or sixteen float words.
// Cursor points at the last written dword. Fallback must precede every store:
// a split packet can publish the current buffer and switch to another one.
enum class Payload : uint32_t { state = 1, fetch = 6, constants = 16 };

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
  // Upper bound covers the maximum padding per run and the fetch trailer.
  const unsigned runs = std::popcount(bits & ~(bits >> 1));
  const uint32_t reserve = std::popcount(bits) * width * 4 + overhead * runs + (fetch ? 16 : 0);
  if ((cursor & 3) || cursor >= limit || limit - cursor <= reserve ||
      !fable_n8::Flat(cursor, reserve + 1) || !fable_n8::Flat(input, 64 * width * 4))
    return false;

  // N8's AVX2 helpers also set the guest's final vector registers. Borrow
  // their local cursors while keeping the caller's nonvolatile GPRs intact.
  const auto saved26 = ctx.r26.u64, saved28 = ctx.r28.u64;
  const auto saved30 = ctx.r30.u64, saved31 = ctx.r31.u64;
  unsigned index = 0;
  do {
    const unsigned skip = std::countl_zero(bits);
    bits <<= skip;
    index += skip;
    const unsigned count = std::countl_one(bits);
    const unsigned words = width * count;
    const uint32_t source = input + index * width * 4;
    const uint32_t start = reg + index * width;
    if constexpr (constants) {
      // The first vector starts at cursor+8, after the packet header.
      while ((cursor + 8) & 15) {
        cursor += 4;
        REX_STORE_U32(cursor, 0x80000000u);
      }
    } else if constexpr (fetch) {
      REX_STORE_U32(cursor + 4, 0x80000000u);
      cursor += cursor & 7;
    }
    cursor += 4;
    REX_STORE_U32(cursor, ((words - 1) << 16) | start);
    if constexpr (constants) {
      ctx.r28.u64 = count;
      ctx.r30.u64 = bits;
      ctx.r31.u64 = source - 4;
      ctx.r4.u64 = cursor;
      fable_n8::EmitConstants(ctx, base);
    } else if constexpr (fetch) {
      ctx.r26.u64 = count;
      ctx.r30.u64 = source - 4;
      ctx.r31.u64 = bits;
      ctx.r4.u64 = cursor;
      fable_n8::EmitFetch(ctx, base);
    } else {
      // Preserve load/store order, including guest pages monitored by the SDK.
      for (unsigned i = 0; i < words; ++i) {
        const auto word = REX_LOAD_U32(source + i * 4);
        REX_STORE_U32(cursor + 4 + i * 4, word);
      }
    }
    cursor += 4 * words;
    index += count;
    fable_n8::ShiftMask(bits, count);
  } while (bits);

  ctx.r26.u64 = saved26;
  ctx.r28.u64 = saved28;
  ctx.r30.u64 = saved30;
  ctx.r31.u64 = saved31;
  ctx.r4.u64 = cursor;
  if constexpr (fetch) {
    constexpr uint64_t trailer = uint64_t{37} << 44;
    REX_STORE_U32(device + 48, cursor + 16);
    REX_STORE_U64(cursor + 4, trailer);
    REX_STORE_U64(cursor + 12, trailer);
  } else {
    ctx.r5.u64 = reg + index * width;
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
