# Performance optimization pass: technical notes

**Status:** open (branch perf/optimization-plan) | **Commits:** 5d36d85, 97472e9, bebd512, c6d95bf; SDK 9cc9591, bdc1cfd | **Last checked against:** 97472e9

## Goal

Work through the optimization plan for Fable II Recomp without changing game behaviour, graphics, resolution, NPC/physics/animation logic or gameplay. Optimize the CPU-side paths that dominate the measured busy-scene frames and the per-frame runtime overhead, keep every change reversible, verify each area with a build and tests, and record what remains open.

The reference machine is an i7-4510U, GeForce GTX 750 Ti 2 GB and 8 GB RAM. Measurements from the PC pass (`PCPass/`) showed Lua table access and animation preparation (especially `sub_82207A90`) as large CPU costs in crowded scenes, alongside graphics-thread waits and input polling overhead. No FPS gain is claimed where only synthetic tests were run.

## What changed

### Baseline paths already present

The local baseline commits (`5d36d85`, SDK `9cc9591`) already contain the N1-N8 runtime and game experiments: command-processor wake protocol, index reuse, vertex/descriptor batching, float-constant filtering, copy batching, pipeline driver cache and persistence, frame-limiter pauses, menu/path/particle/GC hooks, and profiling through `fps_meter`, `FABLE2_NATIVE_STATS`, `EffectStats`, `log_guest_fps` and the N1/N3/N5/N6/N8 statistics. This pass left those paths in place rather than duplicating or overwriting them, and checked their gates and defaults.

### N8 crowd fast paths (`bebd512`)

`tools/n8_crowd.py` installs four build-time patches into the generated translation units. `tools/apply_recomp_patches.py` registers it and `CMakeLists.txt` makes the generated-code patch step a build dependency. Generated files are not tracked; the script validates the generated function bodies against SHA-256 hashes before and after patching and aborts on a codegen change instead of silently mixing copies.

- `fable_2_recomp.36.cpp` (`ProcessAndDispatchTypedValue_822286D0`): `FastLookup` replaces the prefetch-only linked-list walk of `HashLookupByKey_82228570` with a native loop in `src/core/hotfunc/lua/string_lookup.h` (preserves loads, register values and CR6), and `FastDispatch` inlines the reviewed dispatch body. Opt-out: `FABLE_N8_NO_LUA`.
- `fable_2_recomp.170.cpp` (`ProcessAndProcessAndProcess532_8221DF98`): copies aligned constant blocks with AVX2 loads/stores and restores the four visible guest vector registers in guest byte order (`EmitConstants` in `src/core/hotfunc/render/Packets.h`) for 1-64 blocks. Fallback stays the generated loop for unaligned/cross-view addresses. Opt-out: `FABLE_N8_NO_PACKET`.
- `fable_2_recomp.222.cpp` (`ProcessAndProcessAndProcess558_8221D2E0`): fetches 24-byte animation packets in a native loop (`EmitFetch`), only when at least two bits are set in the guest mask and the block count is 1-64; keeps the original loop otherwise. Opt-out: `FABLE_N8_NO_PACKET`.
- `fable_2_recomp.11.cpp` (`sub_82207A90`): replaces the three `vpkd3d128` half-float packing sequences with `fable_n8::PackRow` (`src/core/hotfunc/render/PosePack.h`). Integer arithmetic preserves truncation toward zero, signed zero, overflow and NaN encoding (0x7fff), independent of host FP flush/rounding mode; `ctx.fpscr.enableFlushMode()` is kept and the original block remains in the `else` branch. Opt-out: `FABLE_N8_NO_POSE`.

Helper bodies (`__savegprlr_21/26/23`, `__restgprlr_21/26/23`, `DispatchValueType_822285D8`) are extracted from the generated code with digest checks into local copies, so the patched translation units do not depend on cross-file symbols; the three `DECLARE_REX_FUNC` lines for functions called from the copied dispatch were added for the `.36.cpp` helper.

### Input device refresh (`c6d95bf`, SDK `bdc1cfd`)

`InputSystem::RefreshDevices` used to allocate five vectors, stable-sort the device list and copy every `DeviceInfo` (including controller name/GUID strings) on every `GetState`/`GetCapabilities`/`GetKeystroke`/`SetState` call. The SDK now:

- reuses scratch vectors for the enumerated devices, owners, fresh flags, order and per-call device ID queries, so a warm poll performs no heap allocation;
- checks in `src/input/device_refresh.h` (`AssignDeviceOrdinals`) whether the enumerated sequence already matches the stored ordered list before sorting or rebuilding it;
- updates name/GUID/owner metadata in place without rebuilding when the list is unchanged;
- keeps the original policy exactly on change: carry forward ordinals by device id, give new physical pads the lowest free ordinal, park synthetic devices at `UINT32_MAX`, stable-sort by ordinal, forget removed devices in the active tracker and notify the assignment only on membership changes.

`tests/native/test_device_refresh.cpp` covers first refresh, unchanged refresh, unplugging without promotion, lowest-free ordinal for new/reconnected pads, reordered synthetic devices without membership change, empty set and scratch reuse.

### Areas checked without further changes

- **VBlank/interrupt:** `n1_vblank::Enabled` was tested on MSVC: an unset variable and `"0"` are false, `"1"` and other non-empty values are true. `FABLE_N3_EXPERIMENTAL_GROUPS` is therefore off by default and `FABLE_N1_PROFILE` is off unless requested. Interrupt window profiling (`[n1-irq]`) and VBlank drain profiling (`[n1-vblank]`) in `function_dispatcher.cpp`/`graphics_system.cpp` have no cost when disabled; `PreciseSleeper` and the VBlank drain keep guest deadlines unchanged. No behaviour change made.
- **Frame limiter:** `FrameLimiterWait_82242628` pauses only after short polls and preserves guest registers/memory; `N1Frame.h` keeps first retries immediate inside the guest critical section. No change made because the existing spin/pause policy was deliberately chosen for dual-core hardware.
- **Pipeline cache:** shared driver cache, N8 persistence/checkpointing and cost-prioritised prewarm already exist; first-time driver pipeline compiles still block by design (`async_pipeline_wait`). A new unknown pipeline can still cause a long frame; changing that would require placeholder rendering and was not done.
- **Audio:** frame pipe, gap ramp, worker priority and XMA AVX2 paths are already present and gated by config/env. No new change made to the audio code itself. Investigation of the dropouts after switching to the release tree found that the new start wrapper was launching with the SDK defaults (`audio_maxqframes=8` = 42.7 ms, normal-priority audio worker, `xma_kick_wakes_worker=true`, `audio_volume_mask_yield=true`), while the earlier N8 test wrappers had explicitly passed the low-end audio profile: `--audio_maxqframes=16`, `--audio_worker_high_priority=true`, `--xma_kick_wakes_worker=false`, `--audio_volume_mask_yield=false`. At ~26 FPS with 50+ ms frame hitches the 8-frame buffer and normal-priority worker are too small to bridge a hitch, and the per-kick worker wake plus per-mix yield add avoidable audio-thread contention. The release start wrapper now passes the same four options as the earlier N8 tests and enables `FABLE2_AUDIO_STATS=1` so the next run records `[audio-flow]` windows (`underruns`, `missing_ms`, `depth`, `dropped`, `max_callback_ms`). The first run without them showed no audio error in the log, but `FABLE2_AUDIO_STATS` was off, so only the known N8 dropout reports (112-121 ms missing per minute in the N8 comparison) and the omitted flags support the diagnosis; the `[audio-flow]` values from the next run are still needed to quantify the remaining gaps.

## Files

- `tools/n8_crowd.py`, `tools/apply_recomp_patches.py`, `CMakeLists.txt`
- `src/core/hotfunc/lua/string_lookup.h`, `src/core/hotfunc/render/Packets.h`, `src/core/hotfunc/render/PosePack.h`
- SDK `src/input/device_refresh.h`, `src/input/input_system.cpp`, `include/rex/input/input_system.h`
- `tests/native/test_device_refresh.cpp`, `tests/run_native_tests.cmd`

No manifest names were added or renamed; existing game function names above were already in the manifest.

## Verification

- Release build: `ninja -C out/build/win-amd64-release -j2 fable_2` succeeded after the N8 integration and again after the input refresh; the SDK runtime was rebuilt with ninja and staged into the build output.
- Native tests: `tests/run_native_tests.cmd` passed all suites after the input change (log `PCPass/native-tests-input.log`), including 67 assertions in `device_refresh` (8 sections) and the earlier N8 baseline suites (`PCPass/native-tests-n8.log`).
- N8 synthetic checks from the reviewed work: four runs of 12,000 comparison cases matched memory, registers and simulated neighbour calls; the synthetic 82207A90 benchmark was 2.02-2.16x faster; the split Lua lookup samples averaged about 547 ns before and 395 ns after. The game-build integration itself re-verified the generated body digests at build time.
- Input refresh: unit tests cover all ordering and hot-plug cases; the helper preserves the previous algorithm's results. No game-run timing was measured for this change.

## Not tested and remaining bottlenecks

- No in-game FPS measurement for the combined branch was done here; the tester still needs to compare busy scenes (for example Bowerstone) against the baseline, and can A/B the N8 paths with `FABLE_N8_NO_LUA`, `FABLE_N8_NO_PACKET`, `FABLE_N8_NO_POSE`.
- AVX2 is assumed by the packet/pose helpers; non-AVX2 CPUs are not supported by this fast path.
- First-use Vulkan pipeline builds, GPU draw/tessellation cost in very crowded scenes, Lua interpreter work outside table lookup, audio underruns and graphics-thread waits are still open bottlenecks.
- The input refresh optimizes ordering and allocation only; SDL device enumeration still copies controller metadata on each poll, which is small compared with a frame.
