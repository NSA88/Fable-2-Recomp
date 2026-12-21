#pragma once
#include <chrono>
#include <cstdint>
#include <cstdlib>

namespace fable_n6_menu {

inline bool Flag(const char* name) {
  const char* s = std::getenv(name);
  return s && s[0] == '1' && s[1] == 0;
}
inline bool Enabled() {
  static const bool enabled = Flag("FABLE_N6_MENU");
  return enabled;
}
inline bool Measuring() {
  static const bool enabled = Flag("FABLE_N6_MENU_STATS");
  return enabled;
}

// Disc 0x822AC6BC..0x822AC744, entered only after the nonempty list test.
// The original volatile accesses may alias. In particular a write can change
// the next pointer, flags, attribute count, or end of the element list.
template<class Context>
inline void ResetAttributes(Context& ctx, uint8_t* base) {
  const uint32_t list = ctx.r3.u32;
  uint64_t slot = ctx.r9.u64;
  uint64_t last_masked = 0, end;
  uint32_t last_word, size, first;
  uint32_t last_count = 0;
  bool touched_count = false;
  do {
    uint32_t item = REX_LOAD_U32(static_cast<uint32_t>(slot));
    last_word = REX_LOAD_U16(item + 28u) & 0x7fffu;
    REX_STORE_U16(item + 28u, static_cast<uint16_t>(last_word));
    item = REX_LOAD_U32(static_cast<uint32_t>(slot));
    last_masked = 0;
    if (REX_LOAD_U8(item + 31u) != 0) {
      uint32_t index = 0;
      do {
        const uint32_t offset = (REX_LOAD_U16(item + 28u) & 1u) ? 68u : 32u;
        const uint32_t attr = item + offset + index * 8u;
        last_word = REX_LOAD_U32(attr);
        // rlwinm replicates the original word into the high half of r6.
        last_masked = (uint64_t(last_word) << 32) | (last_word & ~2u);
        REX_STORE_U32(attr, static_cast<uint32_t>(last_masked));
        item = REX_LOAD_U32(static_cast<uint32_t>(slot));
        last_count = REX_LOAD_U8(item + 31u);
      } while (++index < last_count);
      touched_count = true;
    }
    size = REX_LOAD_U32(list + 40u) << 2;
    slot += 4;
    first = REX_LOAD_U32(list + 32u);
    end = uint64_t(size) + first;
  } while (static_cast<uint32_t>(slot) != static_cast<uint32_t>(end));
  if (touched_count) ctx.r5.u64 = last_count;
  ctx.r6.u64 = last_masked;
  ctx.r7.u64 = last_word;
  ctx.r8.u64 = end;
  ctx.r9.u64 = slot;
  ctx.r10.u64 = size;
  ctx.r11.u64 = first;
}

// Disc 0x82284474. The caller selected the first attribute (+32 or +68)
// and supplied a nonzero byte count. Preserve the first hit and every read.
template<class Context>
inline bool FindAttribute(Context& ctx, uint8_t* base) {
  const uint32_t start = ctx.r8.u32, wanted = ctx.r4.u32, count = ctx.r9.u32;
  uint32_t index = 0, offset, word;
  do {
    offset = index << 3;
    word = REX_LOAD_U32(start + offset);
    if ((word >> 5) == wanted) break;
  } while (++index < count);
  ctx.r5.u64 = word >> 5;
  ctx.r6.u64 = word;
  ctx.r7.u64 = offset;
  ctx.r10.u64 = index;
  ctx.r11.u64 = index;
  return index < count;
}

enum Stage { Setup, Reset, Lists, Events, Timeline, Plan, Service, Lua, StageCount };
struct Totals {
  uint32_t object{}, calls{}, inactive{};
  int64_t ns[StageCount]{}, peak{};
};
struct Batch {
  int64_t start{}, limit{};
  // No allocations per call. Index 8 collects additional objects explicitly.
  Totals slots[9]{};
  Totals& select(uint32_t object) {
    for (unsigned i = 0; i < 8; ++i) {
      auto& slot = slots[i];
      if (!slot.calls || slot.object == object) {
        slot.object = object;
        return slot;
      }
    }
    return slots[8];
  }
  void report(int64_t now) const {
    for (unsigned i = 0; i < 9; ++i) {
      const auto& s = slots[i];
      if (!s.calls) continue;
      REXLOG_INFO("[n6-presentation] t_ms={} wall_us={} native={} object={:08X} overflow={} "
                  "calls={} inactive={} peak_us={} setup_us={} reset_us={} lists_us={} "
                  "events_us={} timeline_us={} plan_us={} service_us={} lua_us={}",
        now/1000000, (now-start)/1000, int(Enabled()), s.object, int(i==8),
        s.calls, s.inactive, s.peak/1000, s.ns[Setup]/1000, s.ns[Reset]/1000,
        s.ns[Lists]/1000, s.ns[Events]/1000, s.ns[Timeline]/1000, s.ns[Plan]/1000,
        s.ns[Service]/1000, s.ns[Lua]/1000);
    }
  }
};
struct Clock {
  static int64_t now() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
  }
};

// One set of nonoverlapping phase timers inside CGameface's virtual +4 call.
// Close the window at entry, before an update, so the reporting overhead
// is not charged to any particular presentation stage.
template<class Time = Clock>
struct Presentation {
  inline static thread_local Batch batch{};
  Totals* slot{};
  int64_t begin{}, last{};
  Stage phase{Setup};

  Presentation(uint32_t caller, uint32_t object) {
    if (caller != 0x822BE638u || !Measuring() || batch.limit < 0) return;
    auto now = Time::now();
    if (!batch.limit) {
      batch.start = now;
      batch.limit = now + 120000000000LL;
    } else if (now - batch.start >= 1000000000LL || now >= batch.limit) {
      batch.report(now);
      const auto limit = batch.limit;
      batch = {};
      if (now >= limit) { batch.limit = -1; return; }
      batch.limit = limit;
      batch.start = now = Time::now();
    }
    slot = &batch.select(object);
    ++slot->calls;
    begin = last = now;
  }
  void noteTarget(uint32_t address) const {
    // At this call site ctr is the method. LR is the continuation after it.
    if (!slot) return;
    static thread_local uint32_t previous = 0;
    static thread_local unsigned reports = 0;
    if (previous != address && reports < 8) {
      previous = address;
      ++reports;
      REXLOG_INFO("[n7-menu] callback={:08X} return=822AC83C", address);
    }
  }
  void mark(Stage next) {
    if (!slot) return;
    const auto now = Time::now();
    slot->ns[phase] += now - last;
    last = now;
    phase = next;
  }
  void finish() {
    if (!slot) return;
    if (phase == Setup) ++slot->inactive;
    mark(StageCount);
    const auto cost = last - begin;
    if (cost > slot->peak) slot->peak = cost;
    slot = nullptr;
  }
};
}  // namespace fable_n6_menu
