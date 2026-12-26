// Compare live scratch registers, link updates and lock transitions, not elapsed time.
#include "core/hotfunc/memory/Pool.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

using i32 = int32_t;
using u64 = uint64_t;
struct PPCXERRegister { bool so{}; };
union PPCRegister { uint64_t u64; int64_t s64; int32_t s32; uint32_t u32; };
struct PPCCRRegister {
  bool lt{}, eq{}, gt{}, so{};
  template <class T> void compare(T a,T b,PPCXERRegister) { lt=a<b; eq=a==b; gt=a>b; }
};
struct State {
  PPCRegister r3,r4,r5,r7,r8,r9,r10,r11,r13,r31;
  uint64_t msr;
};
namespace rex::thread {
struct global_critical_region {
  static auto& mutex() { static std::recursive_mutex m; return m; }
  static auto AcquireDirect() { return std::unique_lock(mutex()); }
};
}

struct Memory {
  std::array<uint32_t,1024> words{};
  std::vector<std::array<uint32_t,3>> trace;
  uint32_t read(uint32_t p) {
    auto x = words.at(p/4);
    trace.push_back({0,p,x});
    return x;
  }
  void write(uint32_t p,uint32_t x) {
    words.at(p/4)=x;
    trace.push_back({1,p,x});
  }
};

thread_local int busy, lost, probes;
thread_local bool real;
static bool transition(uint32_t* p,uint32_t from,uint32_t to) {
  ++probes;
  if (!real) {
    assert(*p==from);
    if (from && --busy==0) *p=0;
    if (!from && lost>0) { --lost; return false; }
  }
  return __sync_bool_compare_and_swap(p,from,to);
}
#define REX_STORE_U32(a,v) mem.write(a,v)
#define REX_LOAD_U32(a) mem.read(a)
#define REX_RAW_ADDR(a) (base + (a)/4)
#define __sync_bool_compare_and_swap(a,b,c) transition(a,b,c)
#include "pool_checked.inc"
#undef __sync_bool_compare_and_swap

int main() {
  std::mt19937 rng(82300);
  for (int i=0;i<16384;++i) {
    State seed{};
    for (auto& b : reinterpret_cast<unsigned char(&)[sizeof(State)]>(seed)) b=rng();
    // Lanes 0..15, addresses 256..736. Deliberately test hits outside
    // the list, exact boundaries, zero-size spans and wrapping limits.
    const uint32_t n=1+rng()%16;
    const uint32_t target=256+32*(rng()%(n+1));
    Memory m;
    for (uint32_t j=0;j<n;++j) {
      auto p = (256+j*32)/4;
      m.words[p]=(i%7==0 ? 0xfffffff0u : (j+1)*128u);
      m.words[p+2]=m.words[p+3]=(j+1==n ? 0 : (j+1)*32+256);
    }
    m.words[1]=m.words[5]=std::array<uint32_t,4>{0,32,128,255}[i%4];
    m.words[4]=i%11==0 ? 0 : 256;
    auto check=[&](auto old,auto next) {
      auto a=seed,b=seed;
      auto x=m,y=m;
      const auto ra=old(a,x),rb=next(b,y);
      assert(ra==rb && !std::memcmp(&a,&b,sizeof(a)));
      assert(x.words==y.words && x.trace==y.trace);
    };
    seed.r3.u64=0;
    seed.r4.u64=i%7==0 ? 0xfffffff0u : (rng()%(n+2))*128u+std::array<uint32_t,4>{0,1,31,32}[i%4];
    seed.r5.u64=seed.r9.u64=256;
    check(old95_0,next95_0);
    std::swap(seed.r3,seed.r4);
    check(old267_0,next267_0);
    seed.r31.u64=0;
    seed.r4.u64=seed.r10.u64=target;
    check(old103_0,next103_0);
    check(old150_0,next150_0);
    check(old150_1,next150_1);
    auto run=[&](auto fn) {
      busy=i%83; lost=i%3; probes=0;
      uint32_t word=busy ? (i%2 ? 0x01000000u : 7u) : 0u;
      auto c=seed;
      c.r3.u64=0;
      if (i%2) { REX_ENTER_GLOBAL_LOCK(); }
      fn(c,&word);
      assert(ppc_global_lock_count_().load()==i%2);
      if (i%2) { REX_LEAVE_GLOBAL_LOCK(); }
      assert(word==0x01000000u && probes==i%83+i%3+1);
      return c;
    };
    const auto a=run(old53),b=run(next53);
    assert(!std::memcmp(&a,&b,sizeof(a)));
  }
  alignas(64) uint32_t word=0;
  std::vector<std::thread> threads;
  std::atomic<int> inside{},done{};
  for (int t=0;t<4;++t) threads.emplace_back([&]{
    real=true;
    State c{};
    for (int i=0;i<4096;++i) {
      next53(c,&word);
      assert(inside.fetch_add(1)==0);
      ++done;
      assert(inside.fetch_sub(1)==1);
      __atomic_store_n(&word,0,__ATOMIC_RELEASE);
    }
  });
  for (auto& t:threads) t.join();
  assert(done==16384 && !word && !ppc_global_lock_count_());
  std::puts("PASS 81920 range/list comparisons, 16384 reservation sequences, 16384 contested entries");
}
