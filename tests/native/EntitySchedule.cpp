// Input: the locally generated reference and translated regions, never vendored.
#include "core/hotfunc/entity/EntitySchedule.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <random>
#include <tuple>
#include <vector>

union PPCRegister {
  uint64_t u64;
  int64_t s64;
  uint32_t u32;
  int32_t s32;
  uint8_t u8;
  float f32;
  double f64;
};
struct Flags { bool ca{}; };
struct Compare {
  bool lt{}, eq{}, gt{};
  template <class T> void compare(T a, T b, Flags) { lt=a<b; eq=a==b; gt=a>b; }
  void compare(double a, double b) { lt=a<b; eq=a==b; gt=a>b; }
};
struct FP {
  uint64_t flush;
  void disableFlushMode() { flush=0; }
};
struct State {
  PPCRegister r1,r3,r4,r5,r6,r7,r8,r9,r10,r11,r30,r31,f0,f1;
  FP fpscr;
};
struct Memory {
  std::array<uint32_t,1024> words{};
  std::vector<std::tuple<char,uint32_t,uint32_t>> trace;
  uint32_t& slot(uint32_t addr) { return words[(addr>>2)&1023]; }
  uint32_t read(uint32_t addr) {
    auto x=slot(addr); trace.emplace_back('r',addr,x); return x;
  }
  void write(uint32_t addr, uint32_t v) {
    slot(addr)=v; trace.emplace_back('w',addr,v);
  }
};
#define REX_STORE_U32(a,v) ram.write(a,v)
#define REX_LOAD_U32(a) ram.read(a)
#define REX_LOAD_U8(a) uint8_t(ram.read(a))
#include "verified_schedule_regions.inc"

int main() {
  std::mt19937 rng(0x71ed901u);
  const uint32_t edges[] = {0,1,2,3,4,5,6,30,31,251,0x7fffffffu,0x80000000u,
                            0xffffffffu,0x7fc00000u,0xff800000u,0x7f800000u,0x80000001u};
  constexpr unsigned trials=80000;
  for(unsigned i=0;i<trials;++i) {
    State initial{};
    auto* bytes=reinterpret_cast<unsigned char*>(&initial);
    for(size_t j=0;j<sizeof(initial);++j) bytes[j]=uint8_t(rng());
    initial.r1.u64=0x100;
    initial.r30.u64=0x200;
    initial.r31.u64=0x300;
    Memory ram;
    auto edge=[&](){return uint32_t(rng()%2?rng():edges[rng()%std::size(edges)]);};
    for(size_t w=0;w<ram.words.size();w+=4) ram.words[w]=rng();
    ram.slot(0x214)=edge(); ram.slot(0x218)=edge();
    ram.slot(0x8331950c)=edge();
    initial.f1.f64=double(std::bit_cast<float>(edge()));
    const uint32_t zones=rng()%24;
    const uint32_t begin=0x400;
    ram.slot(0x308)=begin;ram.slot(0x30c)=begin+zones*8;
    ram.slot(begin-4)=edge();
    for(unsigned z=0;z<zones;++z) {
      const auto limit=(i&1)?std::bit_cast<uint32_t>(float(z*z)):edge();
      ram.slot(begin+z*8)=limit;ram.slot(begin+z*8+4)=edge();
      if(z==i%zones && i%4==0) initial.f1.f64=double(std::bit_cast<float>(limit));
    }
    const auto phase=fable2::schedule::ActorPhase(ram.slot(0x214)|ram.slot(0x218));
    if(phase.offset!=phase.mixed%251u) return 2;
    if(i%128==0) {
      ram.slot(0x30c)=begin; ram.slot(begin-4)=0xffffffffu;
      ram.slot(0x8331950c)=0x80000000u-phase.offset;
    }
    auto check=[&](auto reference,auto candidate,const char* domain){
      State a=initial,b=initial;auto ma=ram,mb=ram;
      const auto result_a=reference(a,ma),result_b=candidate(b,mb);
      if(result_a!=result_b || ma.trace!=mb.trace || ma.words!=mb.words ||
         std::memcmp(&a,&b,sizeof(a))) {
        std::printf("mismatch domain=%s case=%u branch=%d/%d\n",domain,i,result_a,result_b);
        for(unsigned j=0;j<sizeof(a)/8;++j){
          uint64_t x,y;std::memcpy(&x,(char*)&a+8*j,8);std::memcpy(&y,(char*)&b+8*j,8);
          if(x!=y) std::printf("word=%u expected=%llx got=%llx\n",j,(unsigned long long)x,(unsigned long long)y);
        }
        std::exit(1);
      }
    };
    check(oldZones,newZones,"zones");
    initial.r11.u64=0x200; initial.r30.u64=edge();
    check(oldRefresh,newRefresh,"refresh");
    initial.r30.u64=i&1; initial.r11.u64=edges[(i/2)%std::size(edges)];
    ram.slot(0x300+203)=(i/35)%3;
    check(oldAge,newAge,"aged visibility");
    check(oldPlain,newPlain,"plain visibility");
    initial.r11.u64=1+rng()%33; initial.r3.u64=edge();
    initial.r9.u64=(i%3==0)?0xffffffc0:0x500;
    for(unsigned j=0;j<initial.r11.u32;++j)ram.slot(initial.r9.u32+j*20)=j/2;
    if(i%3==0)initial.r3.u64=i%17;
    check(oldSearch,newSearch,"rule search");
  }
  std::printf("PASS %u cases x 5 groups: live registers, control flow, ordered accesses, memory\n",trials);
}
