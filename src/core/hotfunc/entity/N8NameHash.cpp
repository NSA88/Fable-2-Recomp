// Hand-tuned override of the repeated game name/ID lookup at 0x821F3C28.
// The original first measures the NUL-terminated string, then rereads it.
// Fuse the two passes for stable guest strings. There is no cross-call cache.
#include "fable_2_pch.h"

#include <cstdint>
#include <cstdlib>

extern "C" void __imp__FNV1Hash_821F3C28(PPCContext& ctx, uint8_t* base);

extern "C" void FNV1Hash_821F3C28(PPCContext& __restrict ctx, uint8_t* base) {
  REX_FUNC_PROLOGUE();
  static const bool enabled = [] {
    const char* setting = std::getenv("FABLE_N8_NAME_HASH");
    return setting && setting[0] == '1' && setting[1] == '\0';
  }();
  if (!enabled) return __imp__FNV1Hash_821F3C28(ctx, base);

  constexpr uint32_t prime = 0x01000193u;
  const uint64_t start = ctx.r3.u64;
  const uint32_t first = ctx.r3.u32;
  uint32_t cursor = first;
  uint32_t hash = ctx.r4.u32;
  uint32_t prior = 0;
  uint32_t last = 0;
  // Preserve the byte-wise address translation, including unaligned strings,
  // the physical memory offset and terminators on the last valid page byte.
  while (const uint32_t byte = REX_LOAD_U8(cursor)) {
    prior = hash;
    last = byte;
    hash = (hash * prime) ^ byte;
    ++cursor;
  }

  ctx.r10.u64 = start + uint32_t(cursor - first);
  if (cursor <= first) {
    // Empty string or guest address wrap: cmplw skips the entire hash loop.
    ctx.r11.u64 = start;
    ctx.r9.u64 = 0;
    ctx.r3.u64 = ctx.r4.u64;
    return;
  }

  // Each iteration consumes only the low word. The last signed product is
  // observable in full in both r7 and r3, even when the caller only reads r3w.
  ctx.r11.u64 = ctx.r10.u64;
  ctx.r9.u64 = prime;
  ctx.r8.u64 = last;
  ctx.r7.s64 = int64_t(int32_t(prior)) * int64_t(prime);
  ctx.r3.u64 = ctx.r7.u64 ^ last;
}
