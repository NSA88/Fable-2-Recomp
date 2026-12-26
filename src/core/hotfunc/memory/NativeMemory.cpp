// Native memcpy / memmove / memset for the game's CRT memory routines.
//
// These SDK-runtime routines are called from thousands of sites (memcpy
// 0x82CA2C60: ~1300 direct callers, memset 0x82CA3190: ~670) during loading
// and every frame. Recompiled, they copy 1-4 bytes per guest instruction;
// here they become one host memcpy/memset/memmove on guest RAM.
//
//   0x82CA2C60 MemCpy_SdkRuntime   memcpy(r3 dst, r4 src, r5 n) -> r3 = dst.
//                                  Saves dst with `std r3,-8(r1)` (done here too).
//   0x82CA30E8 MemCpy_Aligned      same copy, r3 left = dst, no stack write.
//   0x82CAA2E0 MemMove_SdkRuntime  memmove(r3 dst, r4 src, r5 n) -> r3 = dst.
//   0x82CA3190 MemSet_SdkRuntime   memset(r3 dst, r4 value, r5 n) -> r3 = dst.
//
// Overlapping forward copies are safe for memmove when dst < src within
// one guest mapping. Other overlapping memcpy cases keep PPC copy order.
// Distinct guest views can name the same data. The original implementation
// handles those aliases and MMIO, mapping boundaries and address wrap.
#include "fable_2_pch.h"

#include <cstring>

extern "C" void __imp__MemCpy_SdkRuntime_82CA2C60(PPCContext& ctx, uint8_t* base);
extern "C" void __imp__MemCpy_Aligned_82CA30E8(PPCContext& ctx, uint8_t* base);
extern "C" void __imp__MemMove_SdkRuntime_82CAA2E0(PPCContext& ctx, uint8_t* base);
extern "C" void __imp__MemSet_SdkRuntime_82CA3190(PPCContext& ctx, uint8_t* base);

namespace {

// See rexglue-sdk/src/system/xmemory.cpp, map_info and PhysicalHeap.
// The 8/9 XEX views alias, as do the A/C/E physical views. E is skewed
// by 4 KiB even when the OS maps files at a coarser granularity.
inline bool Flat(uint32_t a, uint32_t n) {
  if (!n) return true;
  const uint32_t last = a + (n-1);
  if (last < a) return false;
  if (a < 0x80000000u) return last < 0x7f000000u;
  if (a < 0xa0000000u) return ((a ^ last) >> 28) == 0;
  if (last >= 0xfffff000u) return false;
  return ((a ^ last) >> 29) == 0;
}

inline bool Overlap(uint32_t d, uint32_t s, uint32_t n) {
  return (d < s ? s-d : d-s) < n;
}

inline uint32_t Physical(uint32_t a) {
  return (a & 0x1fffffffu) + (a >= 0xe0000000u ? 4096u : 0u);
}

// Precondition: each span is within one view. Only test aliases across
// distinct views. Ordinary same-view overlap is handled by the caller.
inline bool Aliased(uint32_t d, uint32_t s, uint32_t n) {
  if ((d & s & 0x80000000u) == 0 || !((d ^ s) >> 28)) return false;
  if (d >= 0xa0000000u && s >= 0xa0000000u)
    return ((d ^ s) >> 29) && Overlap(Physical(d),Physical(s),n);
  if (d < 0xa0000000u && s < 0xa0000000u)
    return Overlap(d & 0x0fffffffu, s & 0x0fffffffu,n);
  return false;
}

// The ordinary virtual heap dominates small non-overlapping copies.
[[gnu::always_inline]] inline bool SafePair(uint32_t d, uint32_t s, uint32_t n) {
  const uint32_t high = d > s ? d : s;
  if (uint64_t(high)+n <= 0x7f000000ull) return true;
  return Flat(d,n) && Flat(s,n) && !Aliased(d,s,n);
}

// The 32-bit fill word the guest memset builds from r4.
inline uint32_t FillWord(uint32_t v) {
  v = (v & ~0x0000FF00u) | ((v << 8) & 0x0000FF00u);
  v = (v & ~0xFFFF0000u) | ((v << 16) & 0xFFFF0000u);
  return v;
}

// Reproduce the final volatile registers of the guest's forward copy
// without executing its per-byte or per-word loops. Only used for a
// previously guest-executed overlap, with d >= 4096 and n >= 64.
// The output now contains the original source bytes, including values
// that may no longer be present in the overlapping source region.
[[gnu::noinline]] void FinishForward(PPCContext& ctx, uint8_t* base, uint32_t d, uint32_t s, uint32_t n) {
  const uint32_t prefix = (-d) & 7;
  const uint32_t aligned_size = n - prefix;
  const uint32_t alignment = (s + prefix) & 7;
  const uint32_t width = alignment == 0 ? 8 : alignment == 4 ? 4 : 1;
  const uint32_t head = aligned_size >= 128 ? (-(d+prefix) & 127) : 0;
  const uint32_t size = aligned_size - head;
  const uint32_t tail = size & 127;
  const uint32_t limit = d + n - tail;
  ctx.xer.ca = 1;
  ctx.ctr.u64 = 0;
  ctx.r5.u64 -= prefix + head;
  ctx.cr0.compare<uint32_t>(prefix, prefix ? 4 : 0, ctx.xer);
  ctx.cr7.compare<uint32_t>(aligned_size,128,ctx.xer);
  ctx.cr6.compare<uint32_t>(alignment,4,ctx.xer);
  ctx.cr1.compare<uint32_t>(alignment,0,ctx.xer);
  if (aligned_size >= 128) {
    ctx.cr0.compare<uint32_t>(size >> 7,0,ctx.xer);
  }
  if (size >= 128) {
    // At most eight blocks are prefetched. subf r11 uses the prefetch
    // distance before the byte loop reuses r9 as a scratch register.
    const uint32_t ahead = width + ((((size-1)>>7)&7)+1)*128;
    ctx.r11.u64 = ctx.r4.u64 + ctx.r5.u64 + prefix + head - width - ahead;
    ctx.r12.u64 = ctx.r3.u64 + ctx.r5.u64 + prefix + head - width;
    ctx.cr1.compare<uint32_t>(tail,0,ctx.xer);
    ctx.r9.u64 = ahead;
    ctx.r10.u64 = 8;
    if (width==8) {
      ctx.r8.u64 = REX_LOAD_U64(limit-16);
    } else if (width==4) {
      ctx.r0.u64 = REX_LOAD_U32(limit-4);
      ctx.r8.u64 = REX_LOAD_U32(limit-8);
    } else {
      const auto word = REX_LOAD_U32(limit-4);
      ctx.r7.u64 = word;
      ctx.r8.u64 = (word >> 8) & 255;
      ctx.r9.u64 = (word >> 16) & 255;
      ctx.r10.u64 = word >> 24;
    }
    if (tail) ctx.r8.s64 = -1;
  }
  if (width == 1) {
    ctx.r4.u64 += n-1;
    ctx.cr0.compare<uint32_t>(tail,0,ctx.xer);
    ctx.r6.u64 = tail ? REX_LOAD_U8(d+n-1) : 0;
    return;
  }
  const uint32_t rem = tail & (width-1);
  const uint32_t words = tail / width;
  ctx.cr6.compare<uint32_t>(rem,0,ctx.xer);
  ctx.r6.u64 = rem;
  ctx.r7.u64 = 0;
  if (width==8) {
    ctx.cr1.compare<uint32_t>(rem,4,ctx.xer);
    if (words) ctx.r7.u64 = REX_LOAD_U64(d+n-rem-8);
    if (rem==4) {
      ctx.r4.u64 += n-12;
      ctx.r5.u64 = REX_LOAD_U32(d+n-4);
      ctx.r6.u64 = 0;
      ctx.cr0.compare<uint32_t>(0,0,ctx.xer);
      return;
    }
  } else {
    ctx.cr1.compare<uint32_t>(words,0,ctx.xer);
    if (words) ctx.r7.u64 = REX_LOAD_U32(d+n-rem-4);
  }
  if (rem) ctx.r7.u64 = REX_LOAD_U8(d+n-1);
  ctx.r4.u64 += n - (rem ? 1 : width);
}

// Keep spill collisions on the guest path (Fable-2-Recomp #311 by
// delta4o, following NSA88's #301). A physical or XEX alias can overwrite
// the saved return value even when the guest addresses look disjoint.
// The caller has already checked that dst is a single, non-wrapping span.
inline bool CoversReturnSlot(uint32_t dst, uint32_t size, uint32_t slot) {
  if (!Flat(slot, 8)) return true;
  if (!size) return false;
  if (dst >= 0xa0000000u && slot >= 0xa0000000u) {
    dst = Physical(dst);
    slot = Physical(slot);
  } else if ((dst >> 29) == 4 && (slot >> 29) == 4) {
    dst &= 0x0fffffffu;
    slot &= 0x0fffffffu;
  }
  return uint64_t(dst) + size > slot && uint64_t(slot) + 8 > dst;
}

[[gnu::noinline]] void CopyMappedOrOverlapping(PPCContext& __restrict ctx, uint8_t* base) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  const bool overlap = Overlap(d,s,n);
  // A short, 8-byte-aligned copy is already cheap in the generated code.
  if (!SafePair(d,s,n) || CoversReturnSlot(d, n, ctx.r1.u32 - 8) || (overlap &&
      (d >= s || d < 4096 || n < 64 || (n < 128 && ((s-d)&7)==0)))) [[unlikely]] {
    return __imp__MemCpy_SdkRuntime_82CA2C60(ctx,base);
  }
  // Preserve the guest spill and reload on the remaining native copies.
  REX_STORE_U64(ctx.r1.u32-8,ctx.r3.u64);
  if (overlap) [[unlikely]] {
    std::memmove(REX_RAW_ADDR(d),REX_RAW_ADDR(s),n);
    FinishForward(ctx,base,d,s,n);
  } else {
    std::memcpy(REX_RAW_ADDR(d),REX_RAW_ADDR(s),n);
  }
  ctx.r3.u64 = REX_LOAD_U64(ctx.r1.u32-8);
}

}  // namespace

extern "C" void MemCpy_SdkRuntime_82CA2C60(PPCContext& __restrict ctx, uint8_t* base) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  const uint32_t spill = ctx.r1.u32-8;
  const uint32_t high = d>s ? d : s;
  // Inside the virtual heap, spill intersects dst iff it starts in
  // [d-7,d+n). The first comparison bounds n so n+7 cannot wrap.
  if (uint64_t(high)+n > 0x7f000000ull || Overlap(d,s,n) ||
      spill - d + 7u < n + 7u) [[unlikely]] {
    return CopyMappedOrOverlapping(ctx,base);
  }
  REX_STORE_U64(spill,ctx.r3.u64);
  std::memcpy(base+d,base+s,n);
}

extern "C" void MemCpy_Aligned_82CA30E8(PPCContext& __restrict ctx, uint8_t* base) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  if (Overlap(d,s,n) || !SafePair(d,s,n))
    return __imp__MemCpy_Aligned_82CA30E8(ctx,base);
  std::memcpy(REX_RAW_ADDR(d),REX_RAW_ADDR(s),n);
}

extern "C" void MemMove_SdkRuntime_82CAA2E0(PPCContext& __restrict ctx, uint8_t* base) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  ctx.cr0.compare<int32_t>(ctx.r3.s32,ctx.r4.s32,ctx.xer);
  if (ctx.cr0.eq) return;
  if (ctx.cr0.lt) return MemCpy_SdkRuntime_82CA2C60(ctx,base);
  if (!SafePair(d,s,n) || ctx.r5.u64 != n)
    return __imp__MemMove_SdkRuntime_82CAA2E0(ctx,base);
  std::memmove(REX_RAW_ADDR(d),REX_RAW_ADDR(s),n);
}

extern "C" void MemSet_SdkRuntime_82CA3190(PPCContext& __restrict ctx, uint8_t* base) {
  const uint32_t d = ctx.r3.u32, n = ctx.r5.u32;
  const uint32_t word = FillWord(ctx.r4.u32);
  const uint8_t byte = static_cast<uint8_t>(word);
  if (word != byte * 0x01010101u || !Flat(d, n)) {
    __imp__MemSet_SdkRuntime_82CA3190(ctx, base);
    return;
  }
  std::memset(REX_RAW_ADDR(d), byte, n);
}
