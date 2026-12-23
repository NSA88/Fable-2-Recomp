#pragma once

// Opt-in diagnostics only. MainRenderLoop owns the boot and reporting state.
// The HF check may run on another thread. Never log or query clocks under its lock.
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <rex/chrono/clock.h>
#include <rex/logging.h>
#include "fable2_ui_events.h"

namespace fable2::n3menu {

inline bool Enabled() {
  static const bool enabled = [] {
    const char* value = std::getenv("FABLE_N3_MENU");
    return value && std::strcmp(value, "1") == 0;
  }();
  return enabled;
}

inline int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Pulse {
  int64_t last = 0, max_gap = 0;
  uint64_t count = 0, over50 = 0;
  void Record(int64_t now) {
    ++count;
    if (last && now > last) {
      const auto gap = now - last;
      if (gap > max_gap) max_gap = gap;
      over50 += gap > 50000;
    }
    if (now > last) last = now;
  }
  Pulse Take() {
    const auto sample = *this;
    // Keep the previous timestamp to count stalls across a window boundary.
    count = over50 = 0;
    max_gap = 0;
    return sample;
  }
};

struct Monitor {
  std::mutex hf_mutex;
  Pulse hf, render;
  int step = -1, window_step = -1;
  int64_t entered_ms = 0, start_us = 0;
  uint64_t ticks = 0, frequency = 0;
};
inline Monitor& State() {
  static Monitor m;
  return m;
}

inline const char* Name(int step) {
  constexpr const char* names[] = {"title", "title_answer", "main_menu", "load_game",
                                   "load_start", "loading"};
  return step >= 0 && step <= 5 ? names[step] : "idle";
}

// These are console automaton transitions, not inferred screen changes.
inline void Transition(int step, int64_t ms, const char* result = "running") {
  if (!Enabled()) return;
  auto& m = State();
  if (ms < 0) ms = uievents::NowMs();
  REXLOG_INFO("[n3-menu] boot t_ms={} exit={}:{} enter={}:{} elapsed_ms={} result={}",
              ms, m.step, Name(m.step), step, Name(step),
              m.step < 0 ? 0 : ms - m.entered_ms, result);
  m.step = step;
  m.entered_ms = ms;
}

inline void HfCheck() {
  if (!Enabled()) return;
  auto& m = State();
  const auto now = NowUs();
  std::lock_guard lock(m.hf_mutex);
  m.hf.Record(now);
}

inline void Render() {
  if (!Enabled()) return;
  using Guest = rex::chrono::Clock;
  auto& m = State();
  const auto now = NowUs();
  const auto elapsed_us = now - m.start_us;
  m.render.Record(now);
  if (m.start_us && elapsed_us < 1000000) return;
  Pulse hf;
  {
    std::lock_guard lock(m.hf_mutex);
    hf = m.hf.Take();
  }
  const auto render = m.render.Take();
  const auto ticks = Guest::QueryGuestTickCount();
  const auto frequency = Guest::guest_tick_frequency();
  if (m.start_us) {
    const double host = elapsed_us / 1e6;
    const bool valid = frequency && frequency == m.frequency && ticks >= m.ticks;
    const double guest = valid ? double(ticks - m.ticks) / double(frequency) : -1.0;
    // Actual Gameface timestamps distinguish playing from a stalled boot command.
    const auto finished = uievents::LastFired("FINISHED_TRANSITIONING_TO_GAME");
    REXLOG_INFO("[n3-menu] sample t_ms={} from_step={} step={} phase={} finished_ms={} "
                "host_s={:.6f} guest_s={:.6f} guest_per_host={:.4f} guest_hz={} "
                "hf_checks={} hf_hz={:.2f} hf_max_ms={:.2f} hf_gt50={} "
                "render_calls={} render_hz={:.2f} render_max_ms={:.2f} render_gt50={}",
                now / 1000, m.window_step, m.step, Name(m.step), finished,
                host, guest, valid ? guest / host : -1.0, frequency,
                hf.count, hf.count / host, hf.max_gap / 1000.0, hf.over50,
                render.count, render.count / host, render.max_gap / 1000.0, render.over50);
  }
  m.start_us = now;
  m.ticks = ticks;
  m.frequency = frequency;
  m.window_step = m.step;
}

}  // namespace fable2::n3menu
