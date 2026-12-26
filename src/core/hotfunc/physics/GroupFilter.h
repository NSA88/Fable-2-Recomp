// Fable II, disc build. This header follows a generated fable_2_funcs.*.h.
#pragma once
#include <cstdint>

namespace fable2::collision {

// The generated public symbol is a weak alias unless replaced by a hook.
// Resolve once through volatile pointers so distinct external declarations
// cannot be folded into an unconditional inequality by the compiler.
inline bool HasGroupFilterHook() {
#if defined(__APPLE__) || defined(REXGLUE_PROFILE_GUEST_FUNCTIONS) || \
    defined(FABLE2_DISABLE_NATIVE_COLLISION)
  return true;
#else
  static const bool hooked = [] {
    auto* volatile entry = &sub_82DB0650;
    auto* volatile original = &__imp__sub_82DB0650;
    return entry != original;
  }();
  return hooked;
#endif
}

// r3 is the byte result pointer, r4 the guest filter and r5/r6 the words.
// No mutable world or layer state is cached. Preserve the original table read
// before the result write, even if the caller's result overlaps the row.
inline void GroupFilter(PPCContext& __restrict ctx, uint8_t* base) {
  if (HasGroupFilterHook()
#ifdef FABLE2_FUNC_TRACE_HOOKED
      || fable2::functrace::enabled()
#endif
  ) {
    sub_82DB0650(ctx, base);
    return;
  }
  const uint32_t first = ctx.r5.u32;
  const uint32_t second = ctx.r6.u32;
  const uint32_t system = first >> 16;
  bool enabled;
  if (system && system == (second >> 16)) {
    const auto member = [](uint32_t value) { return (value >> 5) & 31u; };
    const auto excluded = [](uint32_t value) { return (value >> 10) & 31u; };
    enabled = member(first) != excluded(second) && member(second) != excluded(first);
  } else {
    // r9 and r10 remain untouched on the same-system path. On the table
    // path retain the scratch values visible at the volatile guest read.
    ctx.r9.u64 = 1;
    ctx.r10.u64 = second & 31u;
    ctx.r11.u64 = 52u + (first & 31u) * sizeof(uint32_t);
    const uint32_t row = REX_LOAD_U32(ctx.r4.u32 + ctx.r11.u32);
    const uint32_t mask = uint32_t{1} << (second & 31u);
    ctx.r10.u64 = mask;
    enabled = (row & mask) != 0;
  }
  ctx.r11.u64 = enabled;
  REX_STORE_U8(ctx.r3.u32, ctx.r11.u8);
}

}  // namespace fable2::collision
