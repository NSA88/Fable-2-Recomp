#pragma once
#include "probe.h"

namespace rm3 {
struct Counts {
  uint32_t constants, state, fetch, fallback, textures, scopes, transitions;
};
inline thread_local Counts counts{};

// Only two coarse outer dispatchers are timed. Nested calls overlap.
// No atomics, timestamps or I/O on individual packet writes.
struct Stage {
#if defined(_WIN32) && defined(FABLE2_M4_TRACE)
  Counts before = counts;
  uint64_t start = rm1::now();
  void end(uint32_t parent, uint32_t site, uint32_t target) const {
    auto t = rm1::now();
    uint32_t elapsed = uint32_t(t - start);
    if (elapsed < 250 && counts.constants == before.constants &&
        counts.state == before.state && counts.fetch == before.fetch &&
        counts.fallback == before.fallback && counts.textures == before.textures &&
        counts.scopes == before.scopes && counts.transitions == before.transitions) return;
    rm1::log<0>({t,GetCurrentThreadId(),41,
        {elapsed,parent,site,target,counts.constants-before.constants,
         counts.state-before.state,counts.fetch-before.fetch,
         counts.fallback-before.fallback,counts.textures-before.textures,
         counts.scopes-before.scopes,counts.transitions-before.transitions}});
  }
#else
  void end(uint32_t, uint32_t, uint32_t) const {}
#endif
};
}  // namespace rm3
