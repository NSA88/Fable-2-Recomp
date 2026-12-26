#pragma once

#include <atomic>
#include <cstdint>

namespace fable2::pool {

// The guest saves its interrupt state immediately before entering the global
// region. Under its recursive mutex, depth 1 after entry means depth 0 before
// entry. There is no guest access or branch between these two operations.
// Keep each guest reservation, same-value CAS, failure retry and MSR restore.
template <class State, class Raw, class Enter, class Leave, class CompareExchange>
inline void Acquire(State& c, Raw raw, Enter enter, Leave leave, CompareExchange compare) {
  c.r9.u64 = 0;
  c.r10.u64 = 1;
  c.r8.u64 = 0;
  for (;;) {
    std::atomic_thread_fence(std::memory_order_seq_cst);
    c.r7.u64 = enter() == 1 ? 0x8000 : 0;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    c.msr = (c.r13.u32 & 0x8020) | (c.msr & ~0x8020);
    uint32_t* word = raw(c.r3.u32);
    const uint32_t observed = __atomic_load_n(word, __ATOMIC_RELAXED);
    c.r11.u64 = __builtin_bswap32(observed);
    const bool success = compare(word, observed, observed ? observed : __builtin_bswap32(1u));
    std::atomic_thread_fence(std::memory_order_seq_cst);
    c.msr = (c.r7.u32 & 0x8020) | (c.msr & ~0x8020);
    leave();
    if (!observed && success) return;
    if (observed) {
      ++c.r8.u64;
      // The original db16cyc instruction is a pause hint, not a yield.
#if defined(__i386__) || defined(__x86_64__)
      if (c.r8.u32 > 40) __builtin_ia32_pause();
#endif
    }
  }
}

// Both the fixed-size allocator and the variable-size allocator search
// half-open address ranges. The size is read only after the lower bound
// matches. The upper comparison is 32-bit even when the addition carries.
template <unsigned SizeOffset, unsigned LinkOffset, class State, class Register, class Read>
inline bool Owns(State& c, Register& node, uint32_t pool, uint32_t address, Read read) {
  do {
    c.r11.u64 = read(node.u32);
    if (address >= c.r11.u32) {
      c.r10.u64 = read(pool + SizeOffset);
      c.r11.u64 += c.r10.u64;
      if (address < c.r11.u32) return true;
    }
    node.u64 = read(node.u32 + LinkOffset);
  } while (node.u32);
  return false;
}

// A page transitions out of the available list when full or retired.
// Reinsert a formerly full page before the first page at a higher address.
// Keep the original stores even if the predecessor search reaches the end.
template <bool Insert, class State, class Register, class Read, class Write>
inline void Available(State& c, Register& previous, uint32_t page, Read read, Write write) {
  const uint32_t head = c.r31.u32 + 16;
  c.r11.u64 = read(head);
  previous.u64 = 0;
  while (c.r11.u32 && (Insert ? c.r11.u32 < page : c.r11.u32 != page)) {
    previous.u64 = c.r11.u64;
    c.r11.u64 = read(c.r11.u32 + 8);
  }
  if constexpr (Insert) {
    write(page + 8, c.r11.u32);
  } else {
    c.r11.u64 = read(page + 8);
    write(previous.u32 ? previous.u32 + 8 : head, c.r11.u32);
  }
}
}  // namespace fable2::pool
