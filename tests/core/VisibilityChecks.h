#pragma once

// Called by the M3 command differential suite, with the original two
// plane routines supplied by the hash-checked local generated sources.
namespace compare {
inline void visibilityChecks() {
  using namespace fable::scene;
  PPCVRegister inputVector{}, unpacked{};
  for (trial = 0; trial < 65536; ++trial) {
    for (unsigned lane = 0; lane < 8; ++lane)
      inputVector.u16[lane] = uint16_t(trial + lane * 17011);
    unpackBounds(unpacked, inputVector);
    for (unsigned lane = 0; lane < 4; ++lane) {
      const uint32_t h = inputVector.u16[lane];
      const uint32_t expected = ((h & 0x8000) << 16) |
          ((h & 0x7c00) ? (((h & 0x7c00) + 0x1c000) << 13) | ((h & 1023) << 13) : 0u);
      CHECK(unpacked.u32[lane] == expected);
    }
  }
  puts("PASS all 65536 packed bounds in all four lanes");
  const uint32_t edge[] = {0, 0x80000000, 1, 0x80000001, 0x3f800000,
                           0xbf800000, 0x7f800000, 0xff800000, 0x7fc01234, 0x7f800001};
  for (trial = 0; trial < 8192; ++trial) {
    auto state = init();
    state.r3.u64 = 0x18000 + trial % 16;
    state.r6.u64 = rng();
    state.r7.u64 = rng();
    state.r8.u64 = rng();
    auto number = [&]() -> uint32_t {
      if (trial % 4 == 0) return edge[rng() % 10];
      if (trial % 4 == 1) return uint32_t(rng());
      return std::bit_cast<uint32_t>(float(int(rng() % 65) - 32) / 8.0f);
    };
    for (int j = 0; j < 4; ++j) {
      state.v1.u32[j] = number();
      state.v2.u32[j] = number();
    }
    const uint32_t count = trial % 18;
    REX_STORE_U32(state.r3.u32 + 256, count == 17 ? UINT32_MAX : count);
    for (int j = 0; j < 64; ++j) REX_STORE_U32(0x18000 + j * 4, number());
    for (bool inside : {false, true}) {
      auto ref = state, got = state;
      if (inside) {
        referenceInside(ref, base);
        testPlanes<true>(got, base);
      } else {
        referenceIntersects(ref, base);
        testPlanes<false>(got, base);
      }
      CHECK(ref.r3.u64 == got.r3.u64 && ref.r6.u64 == got.r6.u64);
      CHECK(ref.r7.u64 == got.r7.u64 && ref.r8.u64 == got.r8.u64);
      CHECK(ref.r9.u64 == got.r9.u64 && ref.r10.u64 == got.r10.u64 &&
            ref.r11.u64 == got.r11.u64);
      CHECK(!std::memcmp(&ref.fpscr, &got.fpscr, sizeof(ref.fpscr)));
      CHECK(!std::memcmp(&ref.v0, &got.v0, 14 * sizeof(PPCVRegister)));
    }
  }
  puts("PASS 16384 visibility comparisons including signed zero, NaN and plane order");
}
}  // namespace compare
