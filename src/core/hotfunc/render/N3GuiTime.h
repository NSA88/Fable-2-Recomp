#pragma once
// Read-only on guest state. Keep consecutive readings from each clock separate.
// Time spans include the interval from the previous window's last sample.
#include <cstdint>
#include <chrono>
#include <cstdlib>
#include <rex/logging.h>
namespace fable_n3 {
inline bool Watch() {
  static const bool watch = [] {
    auto s=std::getenv("FABLE_N3_MENU");
    return s && s[0]=='1' && !s[1];
  }();
  return watch;
}
inline int64_t Counter() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline thread_local uint32_t first_target{};
struct Observation {
  int64_t start{}, last{}, max_gap{}, limit{};
  double first{}, prev{}, largest{}, sum{};
  uint32_t key{}, extra{}, calls{}, still{}, back{}, big{};
};
template<int Site> inline void Clock(const char* label, uint32_t key, double time,
       uint32_t extra=0, double factor=1., double observed=0., double arg=0.) {
  if (!Watch()) return;
  static thread_local Observation samples[Site==108 ? 32 : 1];
  auto& s=samples[Site==108 ? ((key>>5)^(key>>12)^(extra>>2))&31 : 0];
  if (s.limit < 0) return;
  const auto now=Counter();
  if (!s.limit) s.limit=now+180000000;
  if (now>s.limit) { s.limit=-1; return; }
  if (!s.start || s.key!=key || s.extra!=extra) {
    s={now,now,0,s.limit,time,time,0,0,key,extra};
    return;
  }
  const auto gap=now-s.last;
  if(gap>s.max_gap) s.max_gap=gap;
  s.big+=gap>50000;
  const double change=time-s.prev;
  ++s.calls; s.still+=change==0; s.back+=change<0;
  if(change>s.largest) s.largest=change;
  s.last=now; s.prev=time; s.sum+=observed;
  if (now-s.start < 1000000) return;
  const double wall=(now-s.start)*1.e-6;
  REXLOG_INFO("[n3-clock] name={} t_ms={} key={:08X} target={:08X} host={:.6f} n={} hz={:.3f} "
    "value={:.6f} change={:.6f} rate={:.6f} scale={:.3f} sum_dt={:.6f} arg={:.4f} "
    "repeat={} back={} max_step={:.5f} max_ms={:.3f} gt50={}",
    label,now/1000,key,extra,wall,s.calls,s.calls/wall,time,time-s.first,
    (time-s.first)/wall,factor,s.sum,arg,s.still,s.back,s.largest,s.max_gap*0.001,s.big);
  s={now,now,0,s.limit,time,time,0,0,key,extra};
}
// Local curve times may wrap and use different units. Never combine object IDs.
struct CurveSlot {
  uint64_t key{};
  int32_t first{},last{};
  uint32_t n{},moves{},resets{};
  int64_t start{},end{};
};
inline void Curve(uint32_t owner,uint32_t attr,int32_t pos) {
  if(!Watch()) return;
  static thread_local CurveSlot a[64]{};
  static thread_local int64_t begin{},until{};
  if(until<0) return;
  auto now=Counter();
  if(!begin) {begin=now;until=now+100000000;}
  if(now>until){ until=-1; return; }
  if(now-begin>=1000000) {
    auto best=a;
    for (auto& x:a)
      if(x.moves>best->moves || (x.moves==best->moves && x.n>best->n)) best=&x;
    if(best->n>1) REXLOG_INFO("[n3-curve] t_ms={} key={:016X} n={} moves={} back={} start={} end={} span_ms={}",
       now/1000,best->key,best->n,best->moves,best->resets,best->first,best->last,(best->end-best->start)/1000);
    for(auto& x:a) x={};
    begin=now;
  }
  auto& slot=a[((attr>>4)^(attr>>10)^(owner>>5))&63];
  uint64_t key=(uint64_t(owner)<<32)|attr;
  if(!slot.n) slot={key,pos,pos,1,0,0,now,now};
  else if(slot.key==key) {
    ++slot.n; slot.moves+=pos>slot.last; slot.resets+=pos<slot.last;
    slot.last=pos; slot.end=now;
  }
}
} // namespace fable_n3
