#pragma once

#include <cstdint>

namespace fable::commands {

// Pop one render-state scope. A callback can change the pending queue and
// the stack. Keep the sentinel, depth and queue operations in guest order.
template <class Apply>
inline void restore(PPCContext& ctx, uint8_t* base, Apply apply) {
  constexpr uint32_t countAddress = 0x83390000u + 1000;
  constexpr uint32_t pending = 0x83490000u + 3056;
  ctx.r31.u64 = ctx.r3.u64;
  const uint32_t stack = ctx.r31.u32;
  auto pop = [&] {
    const uint32_t index = REX_LOAD_U32(stack + 8196) - 1;
    REX_STORE_U32(stack + 8196, index);
    ctx.r3.u64 = REX_LOAD_U32(stack + index * 8);
    return REX_LOAD_U8(ctx.r3.u32 + 21) != 3;
  };
  if (pop()) {
    ctx.r30.s64 = -2093416448;
    ctx.r29.s64 = -2092367872 + 3056;
    ctx.r28.u64 = 1;
    uint32_t count = REX_LOAD_U32(countAddress);
    do {
      const auto entry = ctx.r3.u32;
      const uint32_t depth = REX_LOAD_U32(stack + 8192);
      const uint32_t scopes = REX_LOAD_U32(entry + 8);
      const bool immediate = REX_LOAD_U8(entry + 12) != 0;
      REX_STORE_U32(entry + 8, scopes - depth);
      const uint32_t top = REX_LOAD_U32(stack + 8196);
      const bool queued = REX_LOAD_U8(entry + 20) != 0;
      const uint32_t value = REX_LOAD_U32(stack + top * 8 + 4);
      REX_STORE_U32(entry + 4, value);
      if (immediate && queued) {
        ctx.lr = 0x8221F4FC;
        apply(ctx, base);
        count = REX_LOAD_U32(countAddress);
      } else if (!immediate && !queued) {
        REX_STORE_U8(entry + 20, 1);
        const uint32_t offset = count++ * 4;
        REX_STORE_U32(countAddress, count);
        REX_STORE_U32(pending + offset, entry);
      }
    } while (pop());
  }
  const uint32_t depth = REX_LOAD_U32(stack + 8192);
  REX_STORE_U32(stack + 8192, depth >> 1);
}

}  // namespace fable::commands
