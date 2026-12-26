// Compare the local translated function with the array specialization.
// The driver injects the verified source bodies on stdin, never into this file.
#include "fable_2_pch.h"
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <immintrin.h>

static std::array<uint32_t,32> reads{};
static unsigned readCount, calls, overrides;
static uint32_t guestWord(uint8_t* base, uint32_t address) {
  if (readCount == reads.size()) std::abort();
  reads[readCount++] = address;
  // Only the guest zero constant is outside the private 4 KiB arena.
  if (address == 0x820994b4u) return 0;
  if (address > 4092) {
    std::fprintf(stderr,"unexpected address %#x\n",address);
    std::abort();
  }
  return REX_LOAD_U32(address);
}
#undef REX_LOAD_U32
#define REX_LOAD_U32(x) guestWord(base,static_cast<uint32_t>(x))
#undef REX_FUNC_PROLOGUE
#define REX_FUNC_PROLOGUE() (++calls)
namespace fable2::functrace {
inline bool active = false;
inline bool enabled() { return active; }
}
#define FABLE2_FUNC_TRACE_HOOKED
#include "core/hotfunc/lua/ArraySlot.h"

#pragma push_macro("DEFINE_REX_FUNC")
#undef DEFINE_REX_FUNC
#define DEFINE_REX_FUNC(name) static void reference(PPCContext& __restrict ctx, uint8_t* base)
// BASELINE
#pragma pop_macro("DEFINE_REX_FUNC")

#ifdef TEST_OVERRIDE
#undef DEFINE_REX_FUNC
#define DEFINE_REX_FUNC(name) REX_EXTERN(__imp__##name)
extern "C" REX_FUNC(ProcessAndComputeElementOffset_82229260) {
  ++overrides;
  __imp__ProcessAndComputeElementOffset_82229260(ctx, base);
}
#endif
// UPDATED

static unsigned cases = 0;
static bool one(uint32_t key, uint32_t length, int path, uint32_t array, bool trace) {
  alignas(32) std::array<uint8_t,4096> a{}, b{};
  auto* base = a.data();
  constexpr uint32_t table = 64, nodes = 256, second = 576;
  REX_STORE_U32(table+8, 8);
  REX_STORE_U32(table+16, array);
  REX_STORE_U32(table+20, nodes);
  REX_STORE_U32(table+32, length);
  const uint32_t bits = std::bit_cast<uint32_t>(float(static_cast<int32_t>(key)));
  const uint32_t different = std::bit_cast<uint32_t>(float(0.5));
  for (uint32_t slot=0;slot<8;++slot) {
    const auto at=nodes+20*slot;
    REX_STORE_U32(at+8, path == 0 ? bits : different);
    REX_STORE_U32(at+12, path == 3 ? 4 : 3);
    REX_STORE_U32(at+16, path == 2 ? 0 : second);
  }
  REX_STORE_U32(second+8, path == 1 ? bits : different);
  REX_STORE_U32(second+12, 3);
  REX_STORE_U32(second+16, 0);
  b = a;
  static_assert(std::is_trivially_copyable_v<PPCContext>);
  PPCContext before{}, after{};
  before.r1.u64 = 2048;
  before.r3.u64 = table | 0xABCDEF0000000000ull;
  before.r4.u64 = key | 0x1100000000ull;
  before.r5.u64 = before.r6.u64 = before.r7.u64 = before.r8.u64 = UINT64_MAX;
  before.r9.u64 = before.r10.u64 = before.r11.u64 = 0x1234FACE1234FACEull;
  before.f0.u64 = 0xFEED11112222CDCDull;
  before.f13.u64 = 0xDEADF00DDEADF00Dull;
  before.lr = 0x82001004;
  std::memcpy(&after,&before,sizeof(after));

  fable2::functrace::active = trace;
  const auto control = _mm_getcsr();
  calls = overrides = readCount = 0;
  reads.fill(0);
  reference(before, a.data());
  const auto count=readCount;
  const auto expectedReads=reads;
  const auto expectedControl=_mm_getcsr();
  _mm_setcsr(control);
  reads.fill(0);
  calls = readCount = 0;
  fable2::lua::M1ArraySlot(after, b.data());
  const auto actualControl=_mm_getcsr();
  _mm_setcsr(control);
#ifdef TEST_OVERRIDE
  const bool routed = calls==1 && overrides==1;
#elif defined(FABLE2_DISABLE_NATIVE_ARRAY)
  const bool routed = calls==1 && overrides==0;
#else
  const bool routed = calls==unsigned(trace) && overrides==0;
#endif
  ++cases;
  const bool ok=routed && a==b && count==readCount && reads==expectedReads &&
                expectedControl==actualControl && !std::memcmp(&before,&after,sizeof(before));
  if (!ok) {
    std::fprintf(stderr,"FAIL key=%x length=%x path=%d array=%x calls=%u reads=%u,%u\n",
                 key,length,path,array,calls,count,readCount);
  }
  return ok;
}

int main() {
  constexpr uint32_t keys[] = {0,1,2,3,7,8,31,32,63,64,127,128,255,256,1023,1024,
      0x00ffffff,0x01000000,0x01000001,0x1fffffff,0x20000000,0x20000001,
      0x7fffffffu,0x80000000u,0xfffffffeu,0xffffffffu};
  for (auto k:keys) for (auto length:keys)
    for (auto array:{0u, 32u, 2048u, 0xfffffff8u})
      for (int path=0;path<4;++path) for (bool trace:{false,true})
        if (!one(k,length,path,array,trace)) return 1;
  std::printf("PASS %u cases, PPC state, guest reads, memory, MXCSR and routing\n",cases);
}
