// Compare native paths with the actual generated fragments used as the oracle.
// This file is included only by the local M3 comparison harness.
namespace compare {
void gpr_checks() {
  int count = 0;
  for (auto [ref, fast] : register_pairs) {
    for (trial = 0; trial < 96; ++trial) {
      auto a = init();
      a.r1.u64 = trial < 32 ? 0x21000 + 8 * trial : 0x22000 - (rng() & 0x7f8);
      a.r12.u64 = rng();
      for (int i = 0; i < 18; ++i) {
        uint64_t value = rng();
        std::memcpy(reinterpret_cast<uint8_t*>(&a) + offsetof(PPCContext,r14) + 8*i, &value, 8);
      }
      PPCContext b;
      std::memcpy(&b, &a, sizeof(a));
      const uint32_t start = a.r1.u32 - 192;
      uint8_t before[208], expected[208];
      for (unsigned i = 0; i < sizeof(before); i += 8) REX_STORE_U64(start + i, rng());
      std::memcpy(before, base + start, sizeof(before));
      ref(a, base);
      std::memcpy(expected, base + start, sizeof(expected));
      std::memcpy(base + start, before, sizeof(before));
      fast(b, base);
      CHECK(!std::memcmp(expected, base + start, sizeof(expected)));
      CHECK(!std::memcmp(&a, &b, sizeof(a)));
      ++count;
    }
  }
  auto ctx = init();
  for (auto sp : {0u, 32u, 0xfffffff8u, 0x7f000020u, 0x80000000u, 0xe0000100u, 0x20004u, 0x21008u}) {
    ctx.r1.u64 = sp;
    CHECK((!rex::ppc::try_gpr_lr<14,false>(ctx, base)));
    CHECK((!rex::ppc::try_gpr_lr<14,true>(ctx, base)));
  }
  printf("PASS %d register comparisons, 16 guard cases\n", count);
}
void sweep_checks() {
  constexpr uint32_t scratch = 0x18000, entries = 0x19000;
  constexpr int length = 0x3400;
  std::vector<uint8_t> initial(length), ref(length);
  int count = 0;
  for (trial = 0; trial < 1024; ++trial) {
    for (int i=0; i<length; i+=8) REX_STORE_U64(scratch+i, rng());
    for (int i=0; i<256; ++i) {
      REX_STORE_U16(entries+i*4, i*4);
      REX_STORE_U16(entries+i*4+2, rng() % (trial%5 ? 1024 : 3));
    }
    std::memcpy(initial.data(), base + scratch, length);
    int kind = 0;
    for (auto [oldFn,newFn] : sweep_pairs) {
      auto a = init();
      a.r1.u64 = 0x1b000 + (trial%4)*4;
      a.r3.u64 = rng(); a.r9.u64 = rng(); a.r12.u64 = rng();
      a.r6.u64 = trial % 1024; a.r7.u64 = 17u << (trial % 3);
      a.r28.u64 = scratch;
      for (int i = 0; i < 4; ++i) a.v0.u32[i] = uint32_t(rng());
      switch(kind++) {
        case 0: a.r11.u64 = a.r1.u32 + 96; a.r4.u64 = rng(); break;
        case 1: a.r10.u64 = scratch + trial%16; a.r11.u64 = trial%128; std::memset(&a.v0,0,16); break;
        case 2: a.r11.u64 = entries; a.r8.u64 = entries + 1024; break;
        case 3: a.r11.u64 = entries + 1020; a.r8.u64 = entries + 12; break;
        case 4: a.r11.u64 = scratch; a.r8.u64 = scratch + 4*(1+trial%512); break;
      }
      PPCContext b;
      std::memcpy(&b, &a, sizeof(a));
      std::memcpy(base + scratch, initial.data(), length);
      oldFn(a,base);
      std::memcpy(ref.data(),base + scratch,length);
      std::memcpy(base + scratch,initial.data(),length);
      newFn(b,base);
      CHECK(!std::memcmp(ref.data(),base + scratch,length));
      if (std::memcmp(&a,&b,sizeof(a))) {
        printf("sweep region %d\n",kind);
        CHECK(false);
      }
      ++count;
    }
  }
  printf("PASS %d spatial comparisons including duplicate endpoint IDs, tails and reverse traversal\n",count);
}
} // namespace compare
