#pragma once

#include <cstdint>
#include <cstdlib>

namespace fable2::streaming {

// Opt out per process. Keep the original loop at each site as a fallback.
inline bool NativePrefixEnabled() {
  static const bool enabled = [] {
    const char* off = std::getenv("FABLE_M1_NO_PREFIX");
    return !(off && off[0] == '1' && off[1] == '\0');
  }();
  return enabled;
}

// The root has already been tested by the caller. Read exactly one decision
// bit, one child index and one terminal flag per edge. Do not fetch ahead,
// assume a depth limit, or cache a word across volatile guest accesses.
template <uint32_t Site>
inline void DecodePrefix(PPCContext& ctx, uint8_t* base, PPCXERRegister& xer,
                         PPCCRRegister& cr6) {
  constexpr bool first = Site == 0x82B8C434 || Site == 0x82B8C5AC ||
                         Site == 0x82B8C6CC || Site == 0x82B8C830;
  constexpr bool use_r11 = first || Site == 0x82B8D3F8;
  constexpr bool use_r7 = Site == 0x82B8D898 || Site == 0x82B8D908;
  const uint32_t stream = first ? ctx.r27.u32 : ctx.r22.u32;
  const uint64_t table = use_r7 ? ctx.r7.u64 : Site == 0x82B8D74C ? ctx.r8.u64 : ctx.r9.u64;
  uint64_t node = use_r11 ? ctx.r11.u64 : ctx.r10.u64;
  uint64_t cursor = first ? ctx.r31.u64 : ctx.r24.u64;
  uint32_t position, shift, offset, word, shifted, field, child, terminal;
  do {
    position = uint32_t(cursor++);
    shift = position & 31;
    // The guest derives a byte offset with an arithmetic shift right by 5,
    // followed by a left shift by 2. Only the address wraps to 32 bits.
    offset = uint32_t(int32_t(position) >> 5) << 2;
    word = REX_LOAD_U32(stream + offset);
    shifted = word >> shift;
    field = 4 + (shifted & 1);
    child = REX_LOAD_U16(uint32_t(node) + 2 * field);
    node = table + 12 * child;
    terminal = REX_LOAD_U8(uint32_t(node));
  } while (!terminal);

  // The sites share the tree layout but have different register assignments.
  // Only the final iteration's temporary values survive the back edge.
  xer.ca = (position >> 31) && shift;
  cr6.compare<uint32_t>(terminal, 0, xer);
  if constexpr (first) ctx.r31.u64 = cursor;
  else ctx.r24.u64 = cursor;
  if constexpr (use_r11) ctx.r11.u64 = node;
  else ctx.r10.u64 = node;

  if constexpr (Site == 0x82B8C434) {
    ctx.r3.u64 = 2 * field;
    ctx.r4.u64 = field;
    ctx.r5.u64 = shifted;
    ctx.r6.u64 = word;
    ctx.r7.u64 = offset;
    ctx.r8.u64 = shift;
    ctx.r10.u64 = terminal;
  } else if constexpr (Site == 0x82B8C5AC) {
    ctx.r6.u64 = 3 * child;
    ctx.r7.u64 = 2 * field;
    ctx.r8.u64 = field;
    ctx.r10.u64 = terminal;
  } else if constexpr (Site == 0x82B8C6CC) {
    ctx.r3.u64 = shifted;
    ctx.r6.u64 = terminal;
    ctx.r7.u64 = 3 * child;
    ctx.r8.u64 = 2 * field;
    ctx.r10.u64 = 2 * child;
  } else if constexpr (Site == 0x82B8C830) {
    ctx.r3.u64 = 3 * child;
    ctx.r4.u64 = 2 * field;
    ctx.r5.u64 = field;
    ctx.r10.u64 = terminal;
  } else if constexpr (Site == 0x82B8D3F8) {
    ctx.r3.u64 = terminal;
    ctx.r4.u64 = 3 * child;
    ctx.r6.u64 = child;
    ctx.r8.u64 = 2 * field;
    ctx.r10.u64 = field;
  } else if constexpr (Site == 0x82B8D74C) {
    ctx.r3.u64 = terminal;
    ctx.r4.u64 = 3 * child;
    ctx.r6.u64 = child;
    ctx.r7.u64 = 2 * field;
    ctx.r9.u64 = field;
  } else if constexpr (Site == 0x82B8D7CC) {
    ctx.r3.u64 = 3 * child;
    ctx.r4.u64 = child;
    ctx.r8.u64 = terminal;
  } else if constexpr (Site == 0x82B8D898) {
    ctx.r5.u64 = 3 * child;
    ctx.r6.u64 = terminal;
  } else {
    static_assert(Site == 0x82B8D908, "Unexpected texture decoder register layout");
    ctx.r6.u64 = terminal;
    ctx.r14.u64 = shift;
  }
}

}  // namespace fable2::streaming
