// Optional test counters. No logging or counting in the normal profile.
#pragma once
#include <atomic>
#include <cstdlib>
namespace fable2::fx {
template<unsigned Kind>
inline void Report(uint32_t done) {
  static const bool enabled=std::getenv("FABLE2_NATIVE_STATS")!=nullptr;
  if (!enabled || !done) return;
  static std::atomic<uint64_t> total{0};
  uint64_t before=total.fetch_add(done,std::memory_order_relaxed), now=before+done;
  if(!before || ((before^now)>>16) || (before<65536 && ((before^now)>before)))
    REXLOG_INFO("[native-fx] {}={}",Kind==1?"phase-groups":Kind==2?"bounds-points":"matrix-products",now);
}
} // namespace fable2::fx
