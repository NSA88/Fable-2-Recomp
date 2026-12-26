#pragma once

#include <cstdint>
#include <cstdlib>

namespace fable2::streaming {

inline bool NativeResidencyEnabled() {
  static const bool enabled = [] {
    const char* off = std::getenv("FABLE_M1_NO_RESIDENCY");
    return !(off && off[0] == '1' && off[1] == '\0');
  }();
  return enabled;
}

// Rotate entries in the intrusive list, stopping before the first candidate
// needing guest checks. Only the register temporaries are held locally. All
// guest accesses (including repeated reads and transient zeroes) are ordered.
inline bool RotateCandidates(PPCContext& ctx, uint8_t* base, PPCXERRegister& xer,
                             PPCCRRegister& cr6) {
  constexpr uint32_t owner = 8, prev = 12, next = 16, stamp = 24;
  const uint32_t list = ctx.r27.u32, sentinel = ctx.r22.u32;
  uint64_t visited = ctx.r24.u64;
  uint64_t a = ctx.r11.u64, b = ctx.r10.u64, c = ctx.r9.u64;
  uint64_t tail = ctx.r8.u64, link = ctx.r7.u64;
  uint32_t entry;
  bool candidate = false;

  for (;;) {
    entry = REX_LOAD_U32(list + 20);
    if (entry == sentinel || !entry) {
      cr6.compare<uint32_t>(entry, entry, xer);
      break;
    }
    a = REX_LOAD_U32(entry + owner);
    if (a) {
      a = REX_LOAD_U32(entry + next);
      if (a) {
        b = REX_LOAD_U32(entry + prev);
        c = REX_LOAD_U32(uint32_t(b) + next);
        if (c == entry) {
          c = REX_LOAD_U32(uint32_t(a) + prev);
          if (c == entry) {
            REX_STORE_U32(uint32_t(b) + next, uint32_t(a));
            a = REX_LOAD_U32(entry + next);
            b = REX_LOAD_U32(entry + prev);
            REX_STORE_U32(uint32_t(a) + prev, uint32_t(b));
          }
        }
        REX_STORE_U32(entry + prev, ctx.r25.u32);
        REX_STORE_U32(entry + next, ctx.r25.u32);
      }
      a = REX_LOAD_U32(entry + owner);
      b = a + 4;
      c = REX_LOAD_U32(uint32_t(a) + 16);
      REX_STORE_U32(entry + next, uint32_t(b));
      tail = c;
      REX_STORE_U32(entry + prev, uint32_t(c));
      REX_STORE_U32(uint32_t(tail) + next, entry);
      link = REX_LOAD_U32(entry + next);
      REX_STORE_U32(uint32_t(link) + prev, entry);
    }

    a = REX_LOAD_U32(entry + owner);
    if (!a) {
      cr6.compare<uint32_t>(0, 0, xer);
      candidate = true;
      break;
    }
    a = REX_LOAD_U32(uint32_t(a) + 40);
    b = REX_LOAD_U32(entry + stamp);
    c = a - b;
    if (uint32_t(c)) {
      cr6.compare<int32_t>(int32_t(c), 0, xer);
      candidate = true;
      break;
    }
    a = REX_LOAD_U32(list + 52);
    if (uint32_t(++visited) >= uint32_t(a)) {
      cr6.compare<uint32_t>(uint32_t(visited), uint32_t(a), xer);
      break;
    }
  }

  ctx.r31.u64 = entry;
  ctx.r24.u64 = visited;
  ctx.r11.u64 = a;
  ctx.r10.u64 = b;
  ctx.r9.u64 = c;
  ctx.r8.u64 = tail;
  ctx.r7.u64 = link;
  return candidate;
}

}  // namespace fable2::streaming
