// Test-only adapter. test_m1_collision.py injects a verified local reference
// body in memory, then passes this translation unit to clang++ on stdin.
#include "fable_2_pch.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <array>

static unsigned referenceCalls = 0;
static unsigned overrideCalls = 0;
namespace fable2::functrace {
inline bool active = false;
inline bool enabled() { return active; }
}
#define FABLE2_FUNC_TRACE_HOOKED
#undef REX_FUNC_PROLOGUE
#define REX_FUNC_PROLOGUE() (++referenceCalls)
DECLARE_REX_FUNC(sub_82DB0650);
#include "core/hotfunc/physics/GroupFilter.h"

#ifdef TEST_OVERRIDE
#undef DEFINE_REX_FUNC
#define DEFINE_REX_FUNC(name) REX_EXTERN(__imp__##name)
extern "C" REX_FUNC(sub_82DB0650) {
  ++overrideCalls;
  __imp__sub_82DB0650(ctx, base);
}
#endif

// LOCAL_REFERENCE

static unsigned cases = 0;
static uint32_t state = 0xC0FFEEu;
static uint32_t random32() {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}
static bool check(uint32_t first, uint32_t second, uint32_t filter, uint32_t result,
                  bool trace = false) {
  static_assert(std::is_trivially_copyable_v<PPCContext>);
  alignas(32) std::array<uint8_t, 320> oldMemory{}, newMemory{};
  for (size_t j = 0; j < oldMemory.size(); j += 4) {
    const auto value = random32();
    std::memcpy(&oldMemory[j], &value, 4);
  }
  newMemory = oldMemory;
  PPCContext before{}, after{};
  const auto initial = [] { return (uint64_t(random32()) << 32) | random32(); };
  before.r3.u64 = (initial() & 0xFFFFFFFF00000000ull) | result;
  before.r4.u64 = (initial() & 0xFFFFFFFF00000000ull) | filter;
  before.r5.u64 = (initial() & 0xFFFFFFFF00000000ull) | first;
  before.r6.u64 = (initial() & 0xFFFFFFFF00000000ull) | second;
  before.r9.u64 = initial();
  before.r10.u64 = initial();
  before.r11.u64 = initial();
  before.lr = initial();
  std::memcpy(&after, &before, sizeof(before));
  fable2::functrace::active = trace;
  referenceCalls = overrideCalls = 0;
  __imp__sub_82DB0650(before, oldMemory.data());
  fable2::collision::GroupFilter(after, newMemory.data());
  ++cases;
#ifdef TEST_OVERRIDE
  const bool routed = referenceCalls == 2 && overrideCalls == 1;
#elif defined(FABLE2_DISABLE_NATIVE_COLLISION)
  const bool routed = referenceCalls == 2;
#else
  const bool routed = referenceCalls == (trace ? 2u : 1u);
#endif
  const bool ok = routed && oldMemory == newMemory &&
      std::memcmp(&before, &after, sizeof(after)) == 0;
  if (!ok) std::fprintf(stderr, "mismatch at %u: %#x %#x count %u override %u\n",
                         cases, first, second, referenceCalls, overrideCalls);
  return ok;
}

int main() {
  // All four 5-bit fields on the same-system path. An invalid row address
  // would fault if the table were accessed on this path.
  for (uint32_t a = 0; a < 1024; ++a) {
    for (uint32_t b = 0; b < 1024; ++b) {
      if (!check(0xFE01800Fu | (a << 5), 0xFE010001u | (b << 5), 0x10000000u, 3))
        return 1;
    }
  }
  for (uint32_t a = 0; a < 32; ++a) {
    for (uint32_t b = 0; b < 32; ++b) {
      for (uint32_t byte = 0; byte < 4; ++byte) {
        if (!check(a, b, 32, 32 + 52 + a * 4 + byte)) return 2;
        if (!check(0xFFFF0000u | a, 0x00010000u | b, 0xFFFFFFD0u, 312)) return 3;
      }
    }
  }
  for (unsigned i = 0; i < 8192; ++i) {
    const auto a = random32();
    const auto b = random32();
    if (!check(a, b, 64, i % 320, i % 2 == 0)) return 4;
  }
  std::printf("PASS %u reference comparisons (full PPC context and memory)\n", cases);
}
