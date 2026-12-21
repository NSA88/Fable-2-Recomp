#pragma once
// The disc front-end loop and its UI work have separate schedules. Observe
// both without touching guest memory, changing a deadline, or doing any waits.
// Phase boundaries follow the front-end operations documented by Albion in
// frontend_gui_trim.cpp, gui_headless_presentation.cpp and guest_tick_pump.cpp.
#include "N4MenuSpan.h"
#include <chrono>
#include <cstdint>
#include <cstdlib>

namespace fable_n5 {
inline bool Enabled() {
  static const bool enabled = [] {
    const char* v = std::getenv("FABLE_N5_MENU");
    return v && v[0] == '1' && v[1] == 0;
  }();
  return enabled;
}

struct HostClock {
  static int64_t now() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  static uint64_t cpu() { return fable_n4::ThreadMicros(); }
};

enum Phase {
  Poll, Prepare, Gate, Face, Tick, PostTick, Front, Scene, Submit, YieldCall, Check,
  Textures, UiClock, Camera, Particles, Screen, ResetScene, Draw, UiTail, End
};
struct Sample {
  int64_t ns{}, peak{};
  uint64_t count{};
  void add(int64_t dt) {
    ++count;
    ns += dt;
    if (dt > peak) peak = dt;
  }
  int64_t us() const { return ns / 1000; }
  int64_t max_us() const { return peak / 1000; }
};

struct Window {
  Sample p[End]{};
  uint64_t idle{}, due{}, rebases{}, dropped{}, blocked{}, cpu_start{};
  int64_t first{};
  void record_due(int32_t steps) {
    if (steps <= 0) { ++idle; return; }
    ++due;
    if (steps > 2) { ++rebases; dropped += static_cast<uint32_t>(steps - 1); }
  }
  void report(int64_t now, uint64_t cpu_end) const {
    // All values are inclusive wall times. The UI breakdown is nested in Front.
    REXLOG_INFO("[n5-loop] t_ms={} wall_us={} cpu_us={} idle={} due={} rebase={} dropped={} "
                "face_calls={} ticks={} front_calls={} poll_us={} prepare_us={} gate_us={} "
                "face_us={} tick_us={} post_us={} front_us={} scene_us={} submit_us={} "
                "yield_us={} check_us={}",
      now/1000000, (now-first)/1000, cpu_end >= cpu_start ? cpu_end-cpu_start : 0,
      idle,due,rebases,dropped,p[Face].count,p[Tick].count,p[Front].count,
      p[Poll].us(),p[Prepare].us(),p[Gate].us(),p[Face].us(),p[Tick].us(),p[PostTick].us(),
      p[Front].us(),p[Scene].us(),p[Submit].us(),p[YieldCall].us(),p[Check].us());
    REXLOG_INFO("[n5-peaks] t_ms={} poll_us={} prepare_us={} gate_us={} face_us={} tick_us={} "
                "post_us={} front_us={} scene_us={} submit_us={} yield_us={} check_us={}",
      now/1000000,p[Poll].max_us(),p[Prepare].max_us(),p[Gate].max_us(),p[Face].max_us(),
      p[Tick].max_us(),p[PostTick].max_us(),p[Front].max_us(),p[Scene].max_us(),
      p[Submit].max_us(),p[YieldCall].max_us(),p[Check].max_us());
    REXLOG_INFO("[n5-ui] t_ms={} calls={} texture_gate_exits={} texture_us={} clock_us={} "
                "camera_us={} particles_us={} screen_us={} reset_us={} draw_us={} tail_us={} "
                "screen_peak_us={} draw_peak_us={}",
      now/1000000,p[Textures].count,blocked,p[Textures].us(),p[UiClock].us(),p[Camera].us(),
      p[Particles].us(),p[Screen].us(),p[ResetScene].us(),p[Draw].us(),p[UiTail].us(),
      p[Screen].max_us(),p[Draw].max_us());
  }
};

// The UI cursor is only active inside the front-end vtable call on this thread.
// Avoid timing unrelated UI work. No clock reads when disabled.
template<class Time = HostClock>
struct Trace {
  inline static thread_local Window* active{};
  Window* w{};
  Phase phase{End};
  int64_t last{};
  void mark(Phase next) {
    if (!w) return;
    auto now = Time::now();
    if (phase != End) w->p[phase].add(now - last);
    if (phase == Front) active = nullptr;
    if (next == Front) active = w;
    if (phase == Textures && next == End) ++w->blocked;
    phase = next;
    last = now;
  }
  void ui() {
    if (Enabled()) w = active;
    mark(Textures);
  }
};

template<class Time = HostClock>
struct Loop : Trace<Time> {
  using Trace<Time>::w;
  using Trace<Time>::last;
  using Trace<Time>::mark;
  Window window{};
  int64_t limit{};
  Loop() {
    if (!Enabled()) return;
    w = &window;
    window.first = Time::now();
    window.cpu_start = Time::cpu();
    limit = window.first + 120000000000LL;
    mark(Poll);
  }
  ~Loop() {
    if (Trace<Time>::active == &window) Trace<Time>::active = nullptr;
  }
  void due(int32_t steps) {
    if (!w) return;
    w->record_due(steps);
    if (steps > 0) mark(Prepare);
  }
  void finish() {
    if (!w) return;
    mark(Poll);
    if (last - w->first < 1000000000LL && last < limit) return;
    window.report(last,Time::cpu());
    if (last >= limit) { w = nullptr; return; }
    window = {};
    window.cpu_start = Time::cpu();
    window.first = last = Time::now();
  }
};
}  // namespace fable_n5
