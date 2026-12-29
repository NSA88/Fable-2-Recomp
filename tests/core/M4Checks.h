#pragma once
#include "PosePack.h"
#include "../../src/core/hotfunc/entity/EntitySchedule.h"

// Included by the generated guest differential suite, after PPC macros.
namespace compare {
inline uint32_t packedHalf(uint32_t bits) {
  uint32_t sign = (bits >> 16) & 0x8000, magnitude = bits & 0x7fffffff;
  if (magnitude > 0x477fe000) return sign | 0x7fff;
  if (magnitude >= 0x38800000) return sign | ((magnitude - 0x38000000) >> 13);
  uint32_t exponent = magnitude >> 23;
  if (exponent < 103) return sign;
  return sign | ((0x400 | ((magnitude >> 13) & 1023)) >> (113 - exponent));
}

inline void m4Checks(uint8_t* base) {
  std::mt19937 rng(0x4d34);
  for (trial = 0; trial < 65536; ++trial) {
    // All signs and exponents, high mantissa bits and random low bits.
    const uint32_t x = uint32_t(trial) << 16;
    const uint32_t y = x | 65535u;
    const uint32_t z = rng(), w = rng();
    const auto pairs = fable_n8::PackPairs(x, y, z, w);
    CHECK(uint32_t(_mm_extract_epi32(pairs, 2)) == ((packedHalf(x) << 16) | packedHalf(y)));
    CHECK(uint32_t(_mm_extract_epi32(pairs, 3)) == ((packedHalf(z) << 16) | packedHalf(w)));
    CHECK(_mm_cvtsi128_si64(pairs) == 0);
    for (uint32_t period : {0u, 1u, 0xffffffffu, 1u << (trial % 32), z}) {
      const auto step = std::bit_cast<int32_t>(period);
      for (uint32_t bits : {x,y,w}) {
        const auto tick = std::bit_cast<int32_t>(bits);
        const auto expected = !step || (step == -1 && tick == INT32_MIN) ? 0 : tick / step;
        CHECK(fable2::schedule::Quotient(bits, period) == expected);
      }
    }
  }
  printf("PASS M4 packed poses and signed NPC periods\n");
  constexpr uint32_t src = 0x2100;
  CHECK(!fable::commands::CanGroupState(src, src + 4096 + 4, 16));
  CHECK(!fable::commands::CanGroupState(0x2ffc, src, 16));
  CHECK(fable::commands::CanGroupState(src, src + 256, 256));
  for (trial = 1; trial <= 64; ++trial) {
    for (int delta : {-65, -4, -1, 0, 1, 2, 4, 64, 65}) {
      uint32_t ref[200];
      for (auto& v : ref) v = rng();
      std::memcpy(base + src - 65 * 4, ref, sizeof(ref));
      for (int i = 0; i < trial; ++i) ref[65 + delta + i] = ref[65 + i];
      fable::commands::CopyState(base, src, src + delta * 4, trial);
      CHECK(!std::memcmp(base + src - 65 * 4, ref, sizeof(ref)));
    }
  }
  printf("PASS M4 guest state runs including overlap and tails\n");
}
}  // namespace compare
