# Performance optimization pass: overview

**Status:** open (branch perf/optimization-plan) | **Commits:** 5d36d85, 97472e9, bebd512, c6d95bf; SDK 9cc9591, bdc1cfd | **Last checked against:** 97472e9

## What it does

Fable II spends a large part of a frame on the CPU in busy scenes: Lua table lookups, copying animation packets and packing pose data for the crowd, plus repeated input polling and graphics-thread waiting. This pass adds verified native fast paths for the busiest crowd/animation calls, avoids re-sorting the input device list on every poll, and documents the performance paths already present in the local runtime baseline.

## What's different now

- **Crowd and animation CPU work.** The Lua string lookup, animation packet copies and pose packing routines have native C++ fast paths for the common cases. Their original generated code remains the fallback for unsupported inputs and can be selected for comparisons with `FABLE_N8_NO_LUA`, `FABLE_N8_NO_PACKET` and `FABLE_N8_NO_POSE`.
- **Input polling.** When no controller is connected or disconnected, the device list is kept as it is instead of being rebuilt and sorted on every poll. Device order, guest user assignment and hot-plug behaviour are unchanged.
- **Frame pacing and graphics.** The existing local runtime paths for Vulkan command wake-up, vertex/descriptor batches, pipeline caching and frame-limiter waiting are kept and checked; no new behaviour was added there.

No graphics, resolution, NPC, physics, animation or gameplay features were reduced or disabled. There are no new gameplay settings to configure for the fast paths; the environment switches above are only for A/B testing and diagnostics.

## What players need to do

Nothing. The built release contains the changes. The `FABLE_N8_NO_*` switches are optional test aids and are not needed in normal play.

## Known issues and limits

- The game's real frame rate was not measured for this pass on the reference machine; only synthetic correctness and timing tests and builds were run here. A playtest on the target hardware is still needed to see the effect in busy scenes.
- The native pose and packet helpers target AVX2-capable x86-64 CPUs (the Haswell reference machine has AVX2). They are not a general non-AVX2 build.
- A first-time Vulkan pipeline compilation can still cause a long single frame; the cache reduces repeat occurrences but cannot hide a driver compile that has never been seen before.
- Audio underruns remain possible during very long frame hitches; the release start wrapper now uses the same 16-frame queue, high-priority audio worker and disabled XMA worker wake/mix yield that the earlier N8 tests used. Lua interpreter time not spent in table lookup also remains open and is listed in the technical notes.
