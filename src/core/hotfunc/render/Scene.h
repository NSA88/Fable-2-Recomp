#pragma once

#include <rex/thread/guest_signal.h>
#include "DrawList.h"

// Include after the generated PPC context and guest memory macros.
namespace fable::scene {

struct ResourcePoll {
  uint32_t retries = 0, sleeps = 0, signals = 0;
  static constexpr uint32_t getter = 0x82C6F840;

  void retry(uint8_t* base, uint32_t self, uint32_t target) {
    // Stay on the alertable guest path for short handoffs and all other
    // virtual methods. Always run the original yield after the bounded wait.
    if (++retries <= 32 || target != getter) return;
    using Signal = rex::thread::GuestSignal;
    auto result = Signal::WaitWhile(REX_RAW_ADDR(self + 48), std::chrono::milliseconds(1), [&] {
      return REX_LOAD_U32(self + 48) == 0;
    });
    sleeps += result != Signal::Result::ready;
    signals += result == Signal::Result::notified;
  }
};

inline void poll(PPCContext& ctx, uint8_t* base, uint32_t target) {
  if (target == ResourcePoll::getter) {
    ctx.r3.u64 = REX_LOAD_U32(ctx.r3.u32 + 48);
  } else {
    REX_CALL_INDIRECT_FUNC(target);
  }
}

// Only collapse a proven tail forwarder. Re-read the handle and both tables
// on every call because request() may replace the active resource.
template <uint32_t slot, uint32_t forwarder>
inline void dispatch(PPCContext& ctx, uint8_t* base, uint32_t lr) {
  ctx.r3.u64 = REX_LOAD_U32(ctx.r31.u32 + ctx.r29.u32);
  auto table = REX_LOAD_U32(ctx.r3.u32);
  auto target = REX_LOAD_U32(table + slot);
  if constexpr (slot == 12) {
    ctx.r7.u64 = table;
    ctx.r6.u64 = target;
  } else {
    ctx.r11.u64 = table;
    ctx.r10.u64 = target;
  }
  if (target == forwarder) {
    ctx.r3.u64 = REX_LOAD_U32(ctx.r3.u32 + 16);
    ctx.r11.u64 = REX_LOAD_U32(ctx.r3.u32);
    target = REX_LOAD_U32(ctx.r11.u32 + slot);
    ctx.r10.u64 = target;
  }
  ctx.lr = lr;
  REX_CALL_INDIRECT_FUNC(target);
}

inline void prepare(PPCContext& ctx, uint8_t* base) {
  const int lod = ctx.r4.s32;
  ctx.r31.u64 = ctx.r3.u64;
  ctx.r30.u64 = lod < 0 ? 0 : lod > 2 ? 2 : lod;
  ctx.r8.u64 = 41 + ctx.r30.u64;
  ctx.r29.u64 = 4 * ctx.r8.u64;
  dispatch<12, 0x82B4EC90>(ctx, base, 0x82AB7D18);
  if (ctx.r3.u32 != 1) {
    ctx.r4.u64 = 3;
    dispatch<36, 0x82B4EF10>(ctx, base, 0x82AB7D38);
  }
  dispatch<16, 0x82B4EBF0>(ctx, base, 0x82AB7D4C);
}

inline bool sortDraws(PPCContext& ctx, uint8_t* base) {
  uint32_t first = ctx.r3.u32, end = ctx.r4.u32, n = ctx.r5.u32;
  if (!first || (first & 3) || end <= first || end - first > INT32_MAX ||
      uint64_t(n) * 24 != end - first ||
      REX_PHYS_HOST_OFFSET(first) != REX_PHYS_HOST_OFFSET(end - 1))
    return false;
  if (n > 1) ctx.fpscr.disableFlushMode();
  DrawList(REX_RAW_ADDR(first)).run(n, n);
  return true;
}

// Guest VMX pack mode 5 truncates; host IEEE half conversion rounds and
// represents overflow differently. Keep signed zero and the guest sentinel.
inline uint32_t packedHalf(uint32_t bits) {
  uint32_t sign = (bits >> 16) & 0x8000, magnitude = bits & 0x7fffffff;
  if (magnitude > 0x477fe000) return sign | 0x7fff;
  if (magnitude >= 0x38800000) return sign | ((magnitude - 0x38000000) >> 13);
  uint32_t exponent = magnitude >> 23;
  if (exponent < 103) return sign;
  return sign | ((0x400 | ((magnitude >> 13) & 1023)) >> (113 - exponent));
}

inline bool packPrefix(PPCContext& ctx, uint8_t* base) {
  // Leave the final iteration to VMX for live-out vector and FPSCR state.
  // Read the descriptor after each store, just like the original loop.
  const uint32_t count = ctx.r7.u32;
  if (ctx.r7.s32 < 2 || ctx.r3.u64 + 8ull * count > UINT32_MAX ||
      ctx.r9.u64 + 24ull * count > UINT32_MAX) return true;
  const uint32_t end = ctx.r3.u32 + count * 8;
  if (ctx.r3.u32 < ctx.r30.u32 + 8ull && ctx.r30.u32 < end) return true;
  while (ctx.r8.u32 + 1 < count) {
    uint32_t in = ctx.r9.u32 + ctx.r11.u32, out = ctx.r3.u32;
    if ((in | out) & 3) break;
    uint32_t x = packedHalf(REX_LOAD_U32(in));
    uint32_t y = packedHalf(REX_LOAD_U32(in + 4));
    uint32_t z = packedHalf(REX_LOAD_U32(in + 8));
    uint32_t w = packedHalf(REX_LOAD_U32(in + 12));
    REX_STORE_U32(out, (x << 16) | y);
    REX_STORE_U32(out + 4, (z << 16) | w);
    ctx.r3.u64 += 8;
    ++ctx.r8.u64;
    ctx.r11.u64 += 24;
    ctx.r9.u64 = REX_LOAD_U32(ctx.r30.u32);
    ctx.r7.u64 = REX_LOAD_U32(ctx.r29.u32);
    if (ctx.r7.u32 - ctx.r9.u32 != count * 24) {
      ctx.r6.u64 = ctx.r7.u64 - ctx.r9.u64;
      ctx.r5.u64 = uint32_t(ctx.r6.s32 / 24);
      return ctx.r8.u32 < ctx.r5.u32;
    }
  }
  return true;
}

}  // namespace fable::scene
