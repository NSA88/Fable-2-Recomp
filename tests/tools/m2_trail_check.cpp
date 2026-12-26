// Compare the active native prefix plus its translated tail with the
// unmodified loop. Use real shared pages, including both Xbox alias pairs.
// The driver supplies the three private generated loops at test time.
#include "fable_2_pch.h"
#include <windows.h>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>
#include <type_traits>
#define FABLE_FX_TEST 1
#include "core/hotfunc/render/NativeTrail.h"
using namespace fable2::fx::trail;

constexpr unsigned capacity = 65536;
constexpr uint32_t mirrors[] = {0, 0x80000000u, 0x90000000u, 0xa0000000u, 0xc0000000u};

// Only these five 64 KiB views are mapped. The large reservation is
// immediately released and never committed.
struct Arena {
  uint8_t* base = nullptr;
  HANDLE slabs[3]{};
  Arena() {
    for (auto& h : slabs) {
      h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, capacity, nullptr);
      if (!h) std::abort();
    }
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
      auto* region = static_cast<uint8_t*>(
          VirtualAlloc(nullptr, 0xc0010000ULL, MEM_RESERVE, PAGE_NOACCESS));
      if (!region || !VirtualFree(region, 0, MEM_RELEASE)) std::abort();
      unsigned i = 0;
      for (; i < std::size(mirrors); ++i) {
        if (!MapViewOfFileEx(slabs[(i+1)/2], FILE_MAP_WRITE, 0, 0, capacity, region+mirrors[i]))
          break;
      }
      if (i == std::size(mirrors)) {
        base = region;
        return;
      }
      while (i) UnmapViewOfFile(region+mirrors[--i]);
    }
    std::abort();
  }
  ~Arena() {
    for (auto address : mirrors) UnmapViewOfFile(base + address);
    for (auto h : slabs) CloseHandle(h);
  }
  bool equals(const Arena& rhs) const {
    for (auto offset : {mirrors[0], mirrors[1], mirrors[3]})
      if (std::memcmp(base+offset, rhs.base+offset, capacity)) return false;
    return true;
  }
};

static unsigned prefixes;
// GENERATED_LOOPS

static unsigned cases;
template<Layout L, typename Loop>
static bool compare(Arena& a, Arena& b, Loop loop, uint32_t n, unsigned scenario, uint32_t head,
                    uint32_t mask, unsigned variant) {
  constexpr unsigned stride = L==Linear48?48:L==Ring32?32:96;
  constexpr unsigned offset = L==Ring32?0:16;
  constexpr uint32_t owner=0x1000, stream=0x1400, sp=0x2000, rate=0x3000, settings=0x3100;
  constexpr uint32_t perm=0x3800, points=0x4000, directions=0x5000, targetAt=0x6000;
  const uint32_t readView = mirrors[scenario/5], writeView = mirrors[scenario%5];
  const uint32_t slot = L==Linear48 ? 1 : (head+1)&mask;
  // Writing the first vertex clobbers the next target exactly when
  // the two views share the same underlying bytes.
  const uint32_t target = targetAt + readView;
  const uint32_t output = targetAt + 32u - slot*stride - offset + writeView;
  const bool alias = (scenario/5+1)/2 == (scenario%5+1)/2;
  auto* base = a.base;
  for (auto x : {mirrors[0],mirrors[1],mirrors[3]}) std::memset(base+x,0,capacity);
  REX_STORE_U32(owner+340,n);
  REX_STORE_U32(owner+448,settings);
  REX_STORE_U32(owner+456,points);
  REX_STORE_U32(owner+472,directions);
  REX_STORE_U32(owner+488,target);
  REX_STORE_U32(stream+4,output);
  REX_STORE_U32(stream+16,head);
  REX_STORE_U32(stream+28,mask);
  const auto store = [&](uint32_t at, float value) {
    REX_STORE_U32(at,std::bit_cast<uint32_t>(value));
  };
  store(owner+528,0.5f);
  store(rate+40,0.5f);
  store(settings+236,0.5f);
  store(sp-(L==Ring32?144:128),2.0f);
  for (int j=0;j<16;++j) base[perm+j] = (j+variant)%32;
  for (unsigned i=0;i<n;++i) {
    for (int j=0;j<4;++j) {
      const auto x = float(int(i%3)-1)*6.0f+j*0.25f;
      store(points+i*16+4*j,x);
      store(target+i*16+4*j,x+0.125f);
      store(directions+i*16+4*j,0.5f);
    }
  }
  for (auto x : {mirrors[0],mirrors[1],mirrors[3]}) std::memcpy(b.base+x,base+x,capacity);

  static_assert(std::is_trivially_copyable_v<PPCContext>);
  PPCContext before{}, after{};
  before.fpscr.csr = _mm_getcsr();
  before.r1.u64 = sp;
  before.r3.u64 = owner;
  before.r4.u64 = stream;
  before.r11.u64 = 16;
  if constexpr (L==Linear48) {
    before.r6.u64=48; before.r8.u64=1; before.r9.u64=owner+320; before.r10.u64=owner+304;
    before.r28.u64=rate; before.r29.u64=perm; before.r30.u64=owner+528; before.r31.u64=16;
  } else {
    before.r10.u64=1; before.r8.u64=owner+320; before.r9.u64=owner+304;
    if constexpr (L==Ring32) {
      before.r29.u64=rate; before.r30.u64=perm; before.r31.u64=owner+528;
    } else {
      before.r27.u64=rate; before.r28.u64=perm; before.r29.u64=owner+528; before.r30.u64=16;
    }
  }
  for (int j=0;j<4;++j) {
    before.v12.f32[j] = 1.5f;
    before.v13.f32[j] = -0.0f;
  }
  std::memcpy(&after,&before,sizeof(after));
  const uint32_t control = _mm_getcsr();
  loop(before,a.base,false);
  const uint32_t expected = _mm_getcsr();
  _mm_setcsr(control);
  const unsigned previous=prefixes;
  loop(after,b.base,true);
  const uint32_t actual = _mm_getcsr();
  _mm_setcsr(control);
  ++cases;
  const bool sameState = !std::memcmp(&before,&after,sizeof(before));
  const bool sameRam = a.equals(b);
  const bool used = prefixes != previous;
  const bool want = !alias && n>=9;
  if (!(sameState && sameRam && actual==expected && used==want)) {
    std::fprintf(stderr,
      "layout=%d n=%u input=%08x output=%08x state=%d ram=%d csr=%x/%x prefix=%d expected=%d\n",
      int(L),n,target,output,sameState,sameRam,expected,actual,used,want);
    return false;
  }
  return true;
}

int main() {
  for (auto bound : {0x7f000000u,0x90000000u,0xa0000000u,0xc0000000u,0xe0000000u}) {
    if (!Block{bound-16,16}.valid() || Block{bound-16,32}.valid()) return 1;
  }
  if (Block{0x7f000000u,16}.valid() || Block{0xfffffff0u,32}.valid() ||
      Block{0x8fff0000u,16}.overlaps({0x9fff0010u,16}) ||
      !Block{0xbfff0000u,32}.overlaps({0xdfff0010u,16})) return 1;
  Arena a,b;
  bool pass=true;
  for (unsigned scenario=0;scenario<25;++scenario) {
    for (auto n : {8u,9u,10u,17u,32u}) {
      for (auto variant : {0u,5u,17u}) {
        pass &= compare<Linear48>(a,b,linear,n,scenario,0,0,variant);
        for (auto head : {0u,31u,0xffffffffu}) {
          pass &= compare<Ring32>(a,b,ring32,n,scenario,head,31,variant);
          pass &= compare<Ring96>(a,b,ring96,n,scenario,head,31,variant);
        }
      }
    }
  }
  if (!pass) return 1;
  std::printf("PASS %u translated loop comparisons, %u native prefixes\n", cases, prefixes);
}
