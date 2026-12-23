// Hand-tuned overrides for 0x82214F08 and 0x821F0108 in Fable II 1.7.0.
// Use against the generated fable_2_pch.h whose REX_CHECK_GLOBAL_LOCK
// acquires the same recursive mutex as REX_ENTER_GLOBAL_LOCK.
#include "fable_2_pch.h"

extern "C" void Release_RefCounted_821C67D8(PPCContext&, uint8_t*);

namespace {

// At lock acquisition, a nonzero PPC depth can only belong to this
// thread. The previous fetch_add value therefore gives the exact result
// of REX_CHECK_GLOBAL_LOCK without a second lock/unlock cycle. The SDK
// mutex is a process-lifetime function static (src/core/mutex.cpp).
template<int Delta>
inline void update_refcount(PPCContext& ctx, uint8_t* base, uint32_t guest_addr) {
  static_assert(Delta == -1 || Delta == 1);
  static std::recursive_mutex& mutex = rex::thread::global_critical_region::mutex();
  auto& depth = ppc_global_lock_count_();
  auto* const word = reinterpret_cast<uint32_t*>(REX_RAW_ADDR(guest_addr));
  do {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    std::lock_guard<std::recursive_mutex> locked(mutex);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    ctx.msr = (ctx.r13.u32 & 0x8020u) | (ctx.msr & ~0x8020u);
    ctx.r9.u64 = depth.fetch_add(1) ? 0u : 0x8000u;

    // Preserve the entire PPC reservation, 64-bit arithmetic, wraparound
    // of the stored big-endian word, and CR0/XER semantics on each retry.
    ctx.reserved.u32 = *word;
    ctx.r10.u64 = __builtin_bswap32(ctx.reserved.u32);
    ctx.r10.s64 += Delta;
    ctx.cr0.lt = 0;
    ctx.cr0.gt = 0;
    ctx.cr0.eq = __sync_bool_compare_and_swap(
        word, ctx.reserved.s32, __builtin_bswap32(ctx.r10.s32));
    ctx.cr0.so = ctx.xer.so;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    ctx.msr = (ctx.r9.u32 & 0x8020u) | (ctx.msr & ~0x8020u);
    [[maybe_unused]] const auto old_depth = depth.fetch_sub(1);
    assert(old_depth >= 1);
  } while (!ctx.cr0.eq);
}

// Keep the guest stack image and register loads exactly as generated,
// including the low-word-only stwu update and the full-width addi.
template<bool Save30>
inline void push_frame(PPCContext& ctx, uint8_t* base) {
  constexpr uint32_t size = Save30 ? 112u : 96u;
  ctx.r12.u64 = ctx.lr;
  REX_STORE_U32(ctx.r1.u32 - 8, ctx.r12.u32);
  if constexpr (Save30) {
    REX_STORE_U64(ctx.r1.u32 - 24, ctx.r30.u64);
  }
  REX_STORE_U64(ctx.r1.u32 - 16, ctx.r31.u64);
  const uint32_t next = ctx.r1.u32 - size;
  REX_STORE_U32(next, ctx.r1.u32);
  ctx.r1.u32 = next;
  ctx.r31.u64 = ctx.r3.u64;
}

template<bool Save30>
inline void pop_frame(PPCContext& ctx, uint8_t* base) {
  ctx.r1.s64 += Save30 ? 112 : 96;
  ctx.r12.u64 = REX_LOAD_U32(ctx.r1.u32 - 8);
  ctx.lr = ctx.r12.u64;
  if constexpr (Save30) {
    ctx.r30.u64 = REX_LOAD_U64(ctx.r1.u32 - 24);
  }
  ctx.r31.u64 = REX_LOAD_U64(ctx.r1.u32 - 16);
}
}  // namespace

extern "C" void DestructRefCounted_82214F08(PPCContext& __restrict ctx, uint8_t* base) {
  REX_FUNC_PROLOGUE();
  push_frame<false>(ctx, base);
  ctx.lr = 0x82214F20;
  Release_RefCounted_821C67D8(ctx, base);
  ctx.r11.s64 = -2092367872;  // lis r11,-31927
  ctx.r8.s64 = ctx.r11.s64 + 28344;
  update_refcount<-1>(ctx, base, ctx.r8.u32);
  ctx.r7.s64 = 0;
  REX_STORE_U32(ctx.r31.u32, ctx.r7.u32);
  pop_frame<false>(ctx, base);
}

extern "C" void CopyAssign_RefCounted_821F0108(PPCContext& __restrict ctx, uint8_t* base) {
  REX_FUNC_PROLOGUE();
  push_frame<true>(ctx, base);
  ctx.r11.s64 = -2092367872;
  ctx.r8.s64 = 0;
  ctx.r30.u64 = ctx.r4.u64;
  ctx.r7.s64 = ctx.r11.s64 + 28344;
  // The slot is cleared even on self-assignment. The later volatile read
  // is intentional and may observe an intervening write.
  REX_STORE_U32(ctx.r31.u32, ctx.r8.u32);
  update_refcount<1>(ctx, base, ctx.r7.u32);
  ctx.cr6.compare<uint32_t>(ctx.r30.u32, ctx.r31.u32, ctx.xer);
  if (!ctx.cr6.eq) {
    ctx.r11.u64 = REX_LOAD_U32(ctx.r31.u32);
    ctx.cr6.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
    if (!ctx.cr6.eq) {
      ctx.r3.u64 = ctx.r31.u64;
      ctx.lr = 0x821F016C;
      Release_RefCounted_821C67D8(ctx, base);
    }
    ctx.r11.u64 = REX_LOAD_U32(ctx.r30.u32);
    ctx.cr6.compare<uint32_t>(ctx.r11.u32, 0, ctx.xer);
    if (!ctx.cr6.eq) {
      REX_STORE_U32(ctx.r31.u32, ctx.r11.u32);
      ctx.r11.s64 += 12;
      update_refcount<1>(ctx, base, ctx.r11.u32);
    }
  }
  ctx.r3.u64 = ctx.r31.u64;
  pop_frame<true>(ctx, base);
}
