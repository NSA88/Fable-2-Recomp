#pragma once
// Disc 0.0.0.26 only. Observe, never wait on or consume a guest event.
// A worker and a world update own separate windows. Reports are emitted
// only after their critical regions. Never add nested or cross-thread times.
#include <cstdint>
#include <cstdlib>
#include <chrono>
#ifndef FABLE_N5_PATH_TEST
#include <rex/logging.h>
#endif
namespace fable_n5::path {
inline bool Enabled() {
  static const bool enabled=[] {
    const char* v=std::getenv("FABLE_N5_PATH");
    return v && v[0]=='1' && v[1]==0;
  }();
  return enabled;
}
struct Clock {
  static int64_t Read() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
  }
};
struct Counter {
  uint64_t count{}, total{}, peak{}, above30{};
  void add(uint64_t us) {
    ++count;
    total+=us;
    if(us>peak) peak=us;
    above30+=us>30000;
  }
};
struct Window {
  int64_t first{};
  Counter acquire{}, finished{}, batch{}, callback{};
  uint64_t searches{};
};
inline thread_local Window state{};
enum class Step { Acquire, Finished, Batch, Callback };
template<Step step, class Source=Clock> struct Measure {
  int64_t start;
  Measure():start(Enabled()?Source::Read():-1) {}
  ~Measure() {
    if(start<0) return;
    auto now=Source::Read();
    if(now<start) return;
    if(!state.first) state.first=start;
    auto elapsed=static_cast<uint64_t>(now-start);
    if constexpr(step==Step::Acquire) state.acquire.add(elapsed);
    if constexpr(step==Step::Finished) state.finished.add(elapsed);
    if constexpr(step==Step::Batch) state.batch.add(elapsed);
    if constexpr(step==Step::Callback) state.callback.add(elapsed);
  }
};
inline void Searches(uint32_t count) {
  if(Enabled()) state.searches+=count;
}
template<class Source=Clock> inline void Emit(bool worker) {
  if(!Enabled() || !state.first) return;
  const auto now=Source::Read();
  const auto span=now-state.first;
  if(span<2000000) return;
  if(worker) {
    REXLOG_INFO("[n5-pf] worker=1 t_ms={} span_us={} batches={} searches={} batch_us={} batch_peak_us={} over30={} callbacks={} callback_lock_us={} callback_peak_us={}",
      now/1000,span,state.batch.count,state.searches,state.batch.total,state.batch.peak,
      state.batch.above30,state.callback.count,state.callback.total,state.callback.peak);
  } else {
    REXLOG_INFO("[n5-pf] worker=0 t_ms={} span_us={} locks={} lock_us={} lock_peak_us={} waits={} wait_us={} wait_peak_us={} over30={}",
      now/1000,span,state.acquire.count,state.acquire.total,state.acquire.peak,
      state.finished.count,state.finished.total,state.finished.peak,state.finished.above30);
  }
  state={};
  state.first=now;
}
}
