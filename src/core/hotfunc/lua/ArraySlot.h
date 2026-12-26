// Guest table integer lookup. Include after the generated declarations.
#pragma once
#include <cstdint>

DECLARE_REX_FUNC(ProcessAndComputeElementOffset_82229260);

namespace fable2::lua {

// Defined in the original numeric lookup TU. The generator keeps the
// existing translated hash path and its floating-point side effects there.
void M1IntegerHash(PPCContext& __restrict ctx, uint8_t* base);

inline bool M1ArrayHooked() {
#if defined(__APPLE__) || defined(REXGLUE_PROFILE_GUEST_FUNCTIONS) || \
    defined(FABLE2_DISABLE_NATIVE_ARRAY)
  return true;
#else
  static const bool hooked = [] {
    auto* volatile entry = &ProcessAndComputeElementOffset_82229260;
    auto* volatile original = &__imp__ProcessAndComputeElementOffset_82229260;
    return entry != original;
  }();
  return hooked;
#endif
}

inline void M1ArraySlot(PPCContext& __restrict ctx, uint8_t* base) {
  if (M1ArrayHooked()
#ifdef FABLE2_FUNC_TRACE_HOOKED
      || fable2::functrace::enabled()
#endif
  ) {
    ProcessAndComputeElementOffset_82229260(ctx, base);
    return;
  }
  // The bytecode dispatcher already verified that the key is integral.
  // C API callers pass an integer directly. Subtraction is unsigned in
  // the range check, so index zero reaches the ordinary hash path.
  const uint32_t table = ctx.r3.u32;
  ctx.r11.u64 = REX_LOAD_U32(table + 32u);
  ctx.r10.u64 = ctx.r4.u64 - 1u;
  if (ctx.r10.u32 >= ctx.r11.u32) {
    M1IntegerHash(ctx, base);
    return;
  }
  // The scaled index truncates to 32 bits *before* the 64-bit addition.
  // Keep the scratch registers observable at the next translated call.
  ctx.r10.u64 = REX_LOAD_U32(table + 16u);
  ctx.r11.u64 = ctx.r10.u64 + (ctx.r4.u32 << 3);
  ctx.r3.u64 = ctx.r11.u64 - 8u;
}

}  // namespace fable2::lua
