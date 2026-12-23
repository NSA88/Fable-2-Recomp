// CPU-only pacing for the translated renderer. No change to guest state or deadlines.
#pragma once
#include <chrono>
#include <cstdint>
#include <cstdlib>
#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#endif

namespace fable_n1 {
inline bool Env(const char* name) {
#if defined(_MSC_VER)
  size_t len = 0;
  char value[8]{};
  return !::getenv_s(&len, value, sizeof(value), name) && value[0]=='1' && !value[1];
#else
  const char* value = std::getenv(name);
  return value && value[0]=='1' && !value[1];
#endif
}
inline bool Profile() {
  static const bool enabled = Env("FABLE_N1_PROFILE");
  return enabled;
}
inline bool NativeReleaseEnabled() {
  static const bool enabled = !Env("FABLE_N1_NO_REF");
  return enabled;
}
inline bool PauseEnabled() {
  static const bool enabled = !Env("FABLE_N1_NO_POLL");
  return enabled;
}
inline void PauseRetry(uint32_t retries) {
#if defined(_M_X64) || defined(__x86_64__)
  // Keep the first four retries immediate. Do not hand a complete time slice
  // to another thread or introduce a kernel wait in the guest critical section.
  if (retries > 4 && PauseEnabled()) {
    for (unsigned i = 0; i < (retries > 32 ? 16u : 4u); ++i) _mm_pause();
  }
#else
  (void)retries;
#endif
}
using Clock = std::chrono::steady_clock;
enum Phase { BeforeSwap, FrameWait, Progress };
struct PhaseStats {
  uint64_t calls = 0, retries = 0, us = 0, max_us = 0;
};
struct Window {
  PhaseStats phase[3]{};
  uint64_t refs = 0;
  Clock::time_point start{};
  void flush() {
    const auto now = Clock::now();
    if (start == Clock::time_point{}) start = now;
    if (now - start < std::chrono::seconds(5)) return;
    const auto& a = phase[BeforeSwap];
    const auto& b = phase[FrameWait];
    const auto& c = phase[Progress];
    REXLOG_INFO("[n1-game] pause={} native_ref={} pre_calls={} pre_retries={} pre_us={} "
                "pre_max_us={} limit_calls={} limit_us={} limit_max_us={} check_calls={} "
                "check_retries={} check_us={} check_max_us={} refs_on_thread={}",
                int(PauseEnabled()), int(NativeReleaseEnabled()), a.calls, a.retries, a.us,
                a.max_us, b.calls, b.us, b.max_us, c.calls, c.retries, c.us, c.max_us, refs);
    *this = {};
    start = now;
  }
};
inline Window& thread_window() {
  thread_local Window window;
  return window;
}
struct Timer {
  Clock::time_point start{};
  uint32_t retries = 0;
  void begin() {
    retries = 0;
    if (Profile()) start = Clock::now();
  }
  void finish(Phase p) {
    if (!Profile()) return;
    const auto us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count());
    auto& s = thread_window().phase[p];
    ++s.calls;
    s.retries += retries;
    s.us += us;
    if (us > s.max_us) s.max_us = us;
  }
};
}  // namespace fable_n1
