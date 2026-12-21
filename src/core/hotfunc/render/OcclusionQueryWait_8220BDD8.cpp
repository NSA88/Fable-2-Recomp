// Wait policy adapted from darokk/Fable-2-Recomp, commit 41c1b20 (MIT).
// The visibility test and all its guest instructions are generated locally.
#include "fable_2_pch.h"
#include <rex/cvar.h>
#include "../hotfunc_idle_sleep.h"

REXCVAR_DEFINE_INT32(occlusion_wait_sleep_us, 50, "Perf",
                     "Sleep in microseconds between repeated visibility checks")
    .range(0, 1000)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

extern "C" void N7WaitForOcclusion() {
  const auto us = REXCVAR_GET(occlusion_wait_sleep_us);
  if (us > 0) fable2::hotfunc::IdleSleepMicros(us);
}
