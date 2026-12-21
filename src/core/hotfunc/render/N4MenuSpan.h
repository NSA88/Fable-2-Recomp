#pragma once
#include "N3GuiTime.h"
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace fable_n4 {
using fable_n3::Counter;
inline uint64_t ThreadMicros() {
#if defined(_WIN32)
  FILETIME start, end, kernel, user;
  if(GetThreadTimes(GetCurrentThread(), &start, &end, &kernel, &user)) {
    auto t=[](const FILETIME& a) { return (uint64_t(a.dwHighDateTime)<<32) | a.dwLowDateTime; };
    return (t(kernel)+t(user))/10;
  }
#endif
  return 0;
}
inline int Priority() {
#if defined(_WIN32)
  return GetThreadPriority(GetCurrentThread());
#else
  return 0;
#endif
}
// One observer for each scope and thread. Values of nested scopes are inclusive.
template<int Site> struct Span {
  struct Data {
    int64_t first{},limit{},total{},max_body{},last_end{},max_outside{},max_child{},children{};
    uint64_t active{};
    uint32_t calls{}, visits{}, first_call{}, slow_call{},slow_id{};
  };
  inline static thread_local Data state{};
  int64_t begin{}, child{};
  uint32_t target{},obj{},source{};
  Span(uint32_t lr):source(lr){
    if(!fable_n3::Watch() || state.limit<0) return;
    auto& s=state;
    auto now=Counter();
    if(!s.limit) s.limit=now+120000000;
    if(now>s.limit){s.limit=-1;return;}
    if(!s.first){s.first=now;s.active=ThreadMicros();}
    if(s.last_end && now-s.last_end>s.max_outside)s.max_outside=now-s.last_end;
    begin=now;
  }
  void next(uint32_t addr, uint32_t id){
    if(!begin)return;
    target=addr;obj=id;
    if(!state.visits)state.first_call=target;
    child=Counter();
  }
  void returned(){
    if(!child)return;
    auto d=Counter()-child;
    auto& s=state;
    if(d>s.max_child){s.max_child=d;s.slow_call=target;s.slow_id=obj;}
    s.children+=d;++s.visits;child=0;
  }
  ~Span() {
    if(!begin)return;
    auto& s=state;
    const auto now=Counter();
    s.last_end=now;
    ++s.calls;
    s.total+=now-begin;
    if(now-begin>s.max_body)s.max_body=now-begin;
    if(now-s.first<1000000)return;
    const auto cpu=ThreadMicros();
    REXLOG_INFO("[n4-loop] site={} t_ms={} lr={:08X} wall_us={} cpu_us={} priority={} calls={} body_us={} longest_us={} outside_peak_us={} "
      "visits={} children_us={} first={:08X} slow={:08X} object={:08X} child_peak_us={}",
      Site,now/1000,source,now-s.first,cpu>=s.active?cpu-s.active:0,Priority(),s.calls,s.total,s.max_body,s.max_outside,
      s.visits,s.children,s.first_call,s.slow_call,s.slow_id,s.max_child);
    auto limit=s.limit;
    s={};s.limit=limit;s.last_end=s.first=now;s.active=cpu;
  }
};
}
