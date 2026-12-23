#pragma once

// Include after the generated fable_2_pch.h (Fable II 1.7.0).
#include <atomic>
#include <cassert>
#include <cstdint>
#include <mutex>

namespace fable_n1 {

// Only the reservation loop in Release_RefCounted_829FF648. Both guest
// lock macros use the same process-lifetime recursive mutex. Once acquired,
// a nonzero PPC nesting depth can only belong to this thread, even when a
// host caller already owns the mutex without having entered a PPC lock.
inline void ReleaseDecrement829FF668(PPCContext& ctx, uint8_t* base, uint32_t& ea, PPCXERRegister& xer, PPCCRRegister& cr0, PPCRegister& reserved) {
  static auto& mutex = rex::thread::global_critical_region::mutex();
  auto& depth = ppc_global_lock_count_();
  do {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    std::lock_guard<std::recursive_mutex> locked(mutex);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    ctx.msr = (ctx.r13.u32 & 0x8020u) | (ctx.msr & ~0x8020u);
    ctx.r9.u64 = depth.fetch_add(1) ? 0u : 0x8000u;

    ea = ctx.r11.u32;
    auto* const word = reinterpret_cast<uint32_t*>(REX_RAW_ADDR(ea));
    reserved.u32 = *word;
    ctx.r10.u64 = __builtin_bswap32(reserved.u32);
    --ctx.r10.s64;
    cr0.lt = 0;
    cr0.gt = 0;
    cr0.eq = __sync_bool_compare_and_swap(
        word, reserved.s32, __builtin_bswap32(ctx.r10.s32));
    cr0.so = xer.so;

    std::atomic_thread_fence(std::memory_order_seq_cst);
    ctx.msr = (ctx.r9.u32 & 0x8020u) | (ctx.msr & ~0x8020u);
    [[maybe_unused]] const auto previous = depth.fetch_sub(1);
    assert(previous >= 1);
  } while (!cr0.eq);
}

#ifndef REX_CONFIG_CR_AS_LOCAL
inline void ReleaseDecrement829FF668(PPCContext& ctx, uint8_t* base, uint32_t& ea) {
  ReleaseDecrement829FF668(ctx, base, ea, ctx.xer, ctx.cr0, ctx.reserved);
}
#endif

}  // namespace fable_n1
