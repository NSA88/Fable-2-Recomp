#pragma once

#include <bit>
#include <cstdint>
#include <limits>

// Keep the world tick, camera distance and rule table live. Script changes,
// split-screen and teleports can all invalidate them within one scene.
namespace fable2::schedule {

struct Phase {
  uint32_t mixed;
  uint32_t upper;
  uint32_t offset;
};

inline Phase ActorPhase(uint32_t key) {
  const uint32_t mixed = std::rotl(key * 9377u + 9439u, 19);
  const uint32_t upper = uint32_t((uint64_t{mixed} * 0x828cbfbfu) >> 32);
  return {mixed, upper, mixed - (upper >> 7) * 251u};
}

// The remainder test deliberately uses the low word interpreted as signed.
// A guest divide by zero or a signed overflow produces a zero quotient here.
inline int32_t Quotient(uint32_t bits, uint32_t divisor_bits) {
  const auto tick = std::bit_cast<int32_t>(bits);
  const auto step = std::bit_cast<int32_t>(divisor_bits);
  if (!step || (step == -1 && tick == std::numeric_limits<int32_t>::min())) return 0;
  // Arithmetic shift rounds down. Bias negative ticks to match divw
  // (toward zero), including wrapped ticks and the minimum signed tick.
  if (step > 0 && std::has_single_bit(divisor_bits)) {
    const int32_t bias = tick < 0 ? step - 1 : 0;
    return (tick + bias) >> std::countr_zero(divisor_bits);
  }
  return tick / step;
}

struct Search {
  uint64_t cursor;
  uint32_t last, half;
};

// Lower bound on 20-byte policy records. The interpreter checks equality
// separately. Keep the last comparison key for the following guest call.
template <typename Read>
inline Search Policy(uint64_t cursor, uint32_t count, uint32_t key, Read read) {
  uint32_t last = 0, mid = 0;
  while (count != 0) {
    mid = count / 2;
    const auto probe = cursor + mid * 20u;
    last = read(uint32_t(probe));
    if (last < key) {
      cursor = probe + 20u;
      count -= mid + 1u;
    } else {
      count = mid;
    }
  }
  return {cursor, last, mid};
}

// Called only after the generated prologue, flag checks, hash lookup,
// position callback and original LOD distance query. Outputs include all
// live scratch registers so a guest hook sees the original machine state.
template <typename Context, typename Read, typename Write>
inline void Evaluate(Context& c, Read read, Write write) {
  const uint32_t end = read(c.r31.u32 + 12);
  const uint32_t begin = read(c.r31.u32 + 8);
  const uint32_t count = uint32_t(std::bit_cast<int32_t>(end - begin) >> 3);
  uint32_t index = 0;
  if (count) {
    c.fpscr.disableFlushMode();
    for (; index != count; ++index) {
      c.f0.f64 = double(std::bit_cast<float>(read(begin + 8u * index)));
      if (c.f1.f64 < c.f0.f64) break;
    }
  }
  const uint32_t hi = read(c.r30.u32 + 24);
  const uint32_t lo = read(c.r30.u32 + 20);
  const auto phase = ActorPhase(hi | lo);
  uint32_t period, tick;
  const uint32_t cycles = (phase.upper >> 7) * 251u;
  if (index == count) {
    // Includes the original empty-range fallback. Preserve the access
    // order and the spill of the selected record into the stack frame.
    period = read(end - 4u);
    tick = read(0x8331950cu);
    write(c.r1.u32 + 84u, end - 8u);
    c.r5.u64 = period;
    c.r6.u64 = cycles;
    c.r7.u64 = phase.upper >> 7;
  } else {
    tick = read(0x8331950cu);
    period = read(begin + 8u * index + 4u);
    c.r5.u64 = cycles;
    c.r6.u64 = phase.upper >> 7;
    c.r7.u64 = period;
  }
  c.r8.u64 = phase.upper;
  c.r4.u64 = uint64_t{tick} + phase.offset;
  const int32_t q = Quotient(c.r4.u32, period);
  c.r11.s64 = int64_t{q} * std::bit_cast<int32_t>(period);
  c.r10.u64 = c.r4.u64 - c.r11.u64;
  c.r9.u64 = std::countl_zero(c.r10.u32);
  c.r3.u64 = c.r10.u32 == 0;
}

// Visibility has a different cadence from AI. The caller handles stale
// entries and camera overrides before entering this four-phase gate.
template <typename Context>
inline bool Refresh(Context& c, uint32_t hi, uint32_t lo) {
  const uint32_t key = hi | lo;
  const auto phase = ActorPhase(key);
  c.r4.u64 = phase.mixed;
  c.r3.u64 = phase.upper;
  c.r10.u64 = (phase.upper >> 7) * 251u;
  c.r11.u64 = phase.offset;
  c.r9.u64 = c.r30.u64 + phase.offset;
  c.r8.s64 = c.r9.s32 >> 2;
  c.r7.s64 = c.r9.s32 / 4;
  c.r6.u64 = c.r7.u32 * 4u;
  c.r5.u64 = c.r9.u64 - c.r6.u64;
  return (c.r9.u32 & 3u) == 0;
}

// Complete the render-age decision after the optional virtual timestamp read.
// An age of 4 and an age of 30 are both in the visibility-dependent region.
template <typename Context, typename Read>
inline void FinishVisibility(Context& c, bool has_age, Read read) {
  const bool near_enough = c.r30.u8 != 0;
  if (has_age) {
    const int32_t age = c.r11.s32;
    if (age > 30) {
      c.r3.u64 = 0;
      return;
    }
    if (age < 4 && near_enough) {
      c.r11.u64 = 1;
      c.r3.u64 = 1;
      return;
    }
  }
  const bool was_visible = read(c.r31.u32 + 203) != 0;
  c.r11.u64 = was_visible && near_enough;
  c.r3.u64 = c.r11.u64;
}
}  // namespace fable2::schedule
