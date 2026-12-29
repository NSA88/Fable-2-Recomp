# Fable II Recomp · M4

**Experimental source branch for Fable II GOTY on Windows x64.** This fork explores how much CPU work a busy scene needs before the GPU can draw it. It also changes lighting, animation, resource uploads, audio and input. It pairs a game branch with a specific ReXGlue runtime. The two belong together.

[Build M4](#build-m4-on-windows) · [Changes](#what-changed-in-the-game) · [SDK changes](https://github.com/NSA88/rexglue-sdk/blob/experimental/m4-upstream/README.md) · [Performance](#what-we-measured) · [Test it](#reproduce-a-comparison) · [Credits](#credits-and-licenses)

> **Bring your own game.** You need an extracted, supported Xbox 360 GOTY disc. This repository contains no game image, game assets or saves. The [official releases](https://github.com/himdo/Fable-2-Recomp/releases) install @himdo’s version. To try M4, use the source branch below. Back up your saves and use a separate game directory for testing.

## Exactly what is being compared

| Component | Official baseline | M4 source used for the test | Review the changes |
| --- | --- | --- | --- |
| Game | [himdo/Fable-2-Recomp `dbdd03b`](https://github.com/himdo/Fable-2-Recomp/commit/dbdd03b315c35dcdf4db67c6271c36e0239f89fa) | [`0937f51`](https://github.com/NSA88/Fable-2-Recomp/commit/0937f51d783fd299e49558ff80773e4889d57f8f) | [173 changed paths](https://github.com/NSA88/Fable-2-Recomp/compare/dbdd03b315c35dcdf4db67c6271c36e0239f89fa...0937f51d783fd299e49558ff80773e4889d57f8f) |
| Runtime and graphics | [himdo/rexglue-sdk `bd4654f`](https://github.com/himdo/rexglue-sdk/commit/bd4654f50ca6a03ad2fd3376d42b724adabe039f) | [`9654eb9`](https://github.com/NSA88/rexglue-sdk/commit/9654eb9ab6584ad1e72ba5f6c13438666839da36) | [124 changed paths](https://github.com/NSA88/rexglue-sdk/compare/bd4654f50ca6a03ad2fd3376d42b724adabe039f...9654eb9ab6584ad1e72ba5f6c13438666839da36) |

The comparisons include tests and tooling. To see the complete game file list locally, run `git diff --name-status dbdd03b 0937f51` in the clone below. For the SDK, run `git -C thirdparty/rexglue-sdk diff --name-status bd4654f 9654eb9`. They use fixed commits so that later upstream work cannot change the comparison. **M3-Upstream** is our earlier experimental build. It already includes substantial changes beyond the official game. The last step from M3-Upstream to M4 is visible separately in the [game diff](https://github.com/NSA88/Fable-2-Recomp/compare/2a8a7ef93494c26de68aecb73f090a1fdb4a7faa...0937f51d783fd299e49558ff80773e4889d57f8f) and [SDK diff](https://github.com/NSA88/rexglue-sdk/compare/d0e47bef139b3c6b32af4f83a298421338c01666...9654eb9ab6584ad1e72ba5f6c13438666839da36).

**Already in the official baseline.** The F3 performance overlay, performance history, menu layout cache, native memory and reference-count options, camera/aim inversion, the original market and crowd benchmarks, and several Vulkan and audio fixes predate this comparison. The fork integrates or extends them. See the [original project guide](https://github.com/himdo/Fable-2-Recomp/blob/dbdd03b315c35dcdf4db67c6271c36e0239f89fa/README.md) for controller mappings, game preparation, configuration and the original project history.

## Build M4 on Windows

Use an **x64 Developer Command Prompt for Visual Studio** with the C++ Build Tools and Windows SDK installed. The commands below use `cmd.exe` syntax. Install Git, Python 3.11+, CMake 3.25+, Ninja and LLVM 22+ with Clang and LLD. The optional launcher needs the .NET 8 SDK. Allow network access for the first SDK build. Use a short writable path on a drive with room for the game, dependencies, generated C++ and build output.

### 1. Get the matching sources

```bat
git clone --branch experimental/m4-upstream --single-branch https://github.com/NSA88/Fable-2-Recomp.git Fable2-M4
cd Fable2-M4
git submodule update --init -- thirdparty/rexglue-sdk
git rev-parse HEAD:thirdparty/rexglue-sdk
git -C thirdparty/rexglue-sdk rev-parse HEAD
```

The last two commands must agree. The public build pins [`ff7e5d6`](https://github.com/NSA88/rexglue-sdk/commit/ff7e5d6fca495a393d4bc07c86fc284ad91b4b4d), which includes the guest signal header used by the measured build. The table above preserves the historical comparison points. Git follows the fork URL in [.gitmodules](.gitmodules). Leave the SDK at the pinned revision. The build prepares its nested dependencies.

### 2. Supply the game and build Release

Place **copies** of `default.xex` and the matching `data\` directory in the project root beside [fable_2_manifest.toml](fable_2_manifest.toml). The build stages Lua scripts and updates the working copy of the data manifest. Keep the original extraction separate. Check [supported game versions](constants/game_versions.json) before generating code.

For the measured **Windows x64 Haswell** configuration, use a CPU supporting the Haswell instruction set, including AVX2, FMA and BMI2. In the developer prompt run

```bat
python -m pip install pefile
python tools\generate_game_versions.py --check
build_m4.cmd
```

[build_m4.cmd](build_m4.cmd) builds the pinned SDK and both renderers, runs code generation, applies the reviewed M4 transformations and links the game. It also prepares an isolated test profile. The build does not start the game. On older x86-64-v2 CPUs use `build.cmd -release fable_2` instead. This retains the source transformations, with ISA-specific fallbacks and without the Haswell measurement flags. Use a clean checkout when changing profiles.

### 3. Choose how to run it

**To reproduce the recorded M4 setup**, run `run_m4.cmd` from the repository root after `build_m4.cmd`. The [profile tool](tools/m4_profile.py) keeps its settings, saves and benchmark CSV under `out\build\win-amd64-release\m4-profile`. It preserves existing settings and reports drift. Use a separate test save. This experiment uses Vulkan, 1280×720, 1× scaling, a 60 Hz guest limit and 60 FPS host limit, two gamepads, 160% stereo boost, disabled MSAA and motion blur, and the gameplay-changing villager option described below. **Lower your audio volume before testing.**

**For ordinary play**, start the executable directly with your own settings. For Vulkan run

```bat
out\build\win-amd64-release\fable_2.exe --game_data_root="%CD%" --gpu_plugin=xenos-vulkan
```

For Direct3D 12 use the same executable with `--gpu_plugin=xenos`. Windows stages `rexruntime.dll`, `rexgpu-xenos.dll` and the Vulkan plugin alias. Leave `FABLE2_STAGE_LOCAL_RUNTIME` off unless deliberately staging an independently built local runtime. Mixing old DLLs and new headers can cause failures before the first frame.

<details>
<summary>Build checks, Linux and reproducibility limits</summary>

- If the SDK directory is empty, repeat step 1 in a Git clone. An archive download lacks the submodule checkout. For a toolchain error, check `where clang++`, `where ninja`, `cmake --version` and the x64 developer environment.
- A generated-function hash or anchor mismatch means a transformation could not verify its input. Check the game version, manifest and SDK revision. Retry from a fresh build directory. Preserve the guard and report the first failing function.
- Linux x86-64 has an inherited [build script](build.sh) using Clang 20, CMake and Ninja. With the game files in place, run `bash build.sh`. This M4 runtime comparison covered Windows and Vulkan. Linux, other architectures and D3D12 need their own validation.
- [CMake](cmake/M4.cmake) seeds the original 295-way [address assignment](tools/m4-layout.json) before generation. [The M4 pass](tools/m4_build.py) runs after the baseline [patch driver](tools/apply_recomp_patches.py). It builds 17 replacement units for scene preparation, command writing, native helpers and the two controller-menu hooks, plus a separate unit for 36 register helpers. Newer host symbols map to their original guest names through [M4Aliases.cmake](cmake/M4Aliases.cmake).
- Every build of the M4 transformations checks [298 normalized source hashes](tools/m4-units.json) from the tested link inputs. This includes the 295 guest units, initialization, registration and the register helpers. A mismatch stops the build. When migrating from an older checkout, start with a clean generated directory. Keep your game files separate. Do not refresh hashes to silence an error.
- The Haswell profile enables phase and command telemetry and checks every one of the 60,753 guest symbols in `fable_2.map` against its [tested link provider](tools/m4_link.py). Packaging preserves and verifies the 568 runtime exports in the [pinned SDK definition](https://github.com/NSA88/rexglue-sdk/blob/ff7e5d6fca495a393d4bc07c86fc284ad91b4b4d/src/system/rexruntime.def). Recorded benchmark windows append to `perf/benchmark.csv` in the profile. Matching source inputs and symbol bindings does not establish a byte-identical executable or guarantee identical frame times on another system.

</details>

## What changed in the game

### CPU work in crowded scenes

| Area | How it works and why |
| --- | --- |
| [PowerPC register handling](fable_2_manifest.toml) | Code generation keeps CTR, XER, the reservation and condition register local to translated functions. This reduces repeated context traffic. Native reference counting respects the selected register layout and nested guest locks. LR/MSR bookkeeping and non-argument/non-volatile register options stay at their baseline settings. |
| [Actor scheduling and visibility](src/core/hotfunc/entity/EntitySchedule.h) | Native code computes actor phases, searches distance rules and evaluates visibility age. M4 uses a shift for positive power-of-two periods with a bias for negative ticks, preserving signed division behavior. The camera, live rules and world tick are still read. AI and visibility retain separate schedules. |
| [LOD](tools/n8_lod.py) and [collision](src/core/hotfunc/physics/GroupFilter.h) | Inline two known frame helpers around the distance query. Keep the guest’s store order and signed stamp check. The collision filter reads mutable layer masks and respects hooked calls. These changes target repeated work in large scenes without reducing the NPC count or culling distance. |
| [Pose construction](src/core/hotfunc/render/M1Pose.h), [blending](src/core/hotfunc/render/NativeBlend.h) and [packing](src/core/hotfunc/render/PosePack.h) | Batch compatible bone operations, preserve parent dependencies and the final guest iteration, and pack four components with integer SIMD. The guest truncates and has special overflow, NaN and signed-zero behavior. Ordinary float-to-half rounding would produce different bits. |
| [Lua](src/core/hotfunc/lua/ArraySlot.h) and [name lookup](src/core/hotfunc/entity/N8NameHash.cpp) | Specialize integer table reads while keeping the hash path for other keys. Optional passes shorten repeated string walks and specialize incremental garbage collection separately for the world and GameFace. The opt-in name hash reads stable strings once, with no cross-call pointer cache. |
| [Memory](src/core/hotfunc/memory) and [object lifetime](src/core/hotfunc/refcount) | Native copy, move, fill, pool-list and release paths reduce small translated operations. Physical aliases, memory-mapped I/O, overlapping forward copies, saved return slots and lock nesting require the original order or a fallback. |
| [Texture streaming](src/core/hotfunc/streaming) | Native prefix-tree decoding, residency traversal and priority-heap operations reduce work while loading resources. The heap preserves tie order. Decoder paths avoid reading past the available stream. |

### Rendering, effects and timing

- **Scene preparation in M4.** [Scene](src/core/hotfunc/render/Scene.h) uses bounded resource polling and rechecks mutable handles. [Draw lists](src/core/hotfunc/render/DrawList.h) preserve the guest permutation for equal depths, important when transparent objects overlap. [Visibility](src/core/hotfunc/render/Visibility.h) and [sweep queries](src/core/hotfunc/render/SweepQuery.h) group comparisons while retaining endpoint order and edge cases. The native register helpers transfer bounded big-endian GPR/LR frames.
- **Command generation in M4.** [CommandWriter](src/core/hotfunc/render/CommandWriter.h) groups adjacent state, fetch and constant registers and checks packet capacity before writing. M4 copies four state words at once only for disjoint page offsets with no page crossing. Potential aliases and tails retain forward word order. [StateScope](src/core/hotfunc/render/StateScope.h) handles restoration across callbacks. This targets CPU overhead per draw while keeping buffer switches and guest-visible results.
- **Lighting and halos.** [Light modulation](src/core/hotfunc/render/LightModulation.h) smoothly interpolates per-light targets spaced two to three real seconds apart. It halves the excursion of clamped brightness and variable reach around neutral while retaining the guest random-state updates. [Fire halos](src/core/hotfunc/render/LocalFireHalo.h) use a separate warm, animated-light test, 72% size and 60% intensity, fading from 10 to 42 game units. This second adjustment affects the billboard. Ground illumination uses the separate light path. The color and animation test is a heuristic, so other warm effects deserve visual checks.
- **Particles, trails and matrices.** The [native matrix product](src/core/hotfunc/render/NativeMatrix.cpp) is linked. The measured link used the original particle, phase, bounds and trail loops across six units. M4 keeps those paths, even when the old particle switch is present. The alternative [trail](src/core/hotfunc/render/NativeTrail.h) and particle experiments remain available in the source tree.
- **Wait behavior.** The frame update inlines its guest timebase query. The [frame limiter](src/core/hotfunc/vblank/FrameLimiterWait_82242628.cpp) tries four short polls before sleeping. [Occlusion waits](src/core/hotfunc/render/OcclusionQueryWait_8220BDD8.cpp) back off after repeated checks. This avoids paying a timer wake-up for very short handoffs while still letting other threads run during longer waits. No higher frame cap is required.
- **SDK work.** The [matching runtime guide](https://github.com/NSA88/rexglue-sdk/blob/experimental/m4-upstream/README.md) covers Vulkan binding plans, queue wake-ups, pipeline and shader caches, query completion, D3D12 descriptors, HDR, file I/O, memory tracking, skinning, XMA decoding and SDL audio. Several fast paths are optional. A CPU-limited system and a GPU-limited system can respond differently.

### Menus, input and developer tools

| Area | Change and reason |
| --- | --- |
| Interface | GameFace timing, curve and attribute scans reduce repeated menu lookups. The GUI Lua queue moves pending work to avoid copies. Difficulty labels use a single snapshot while state transitions reread the live value. F5 preset selection and photo-mode movement speed are retained more consistently. |
| Controllers and prompts | Stable device ordering and reusable input buffers reduce polling work. Keyboard and controller prompts track relevant texture banks. The optional Windows co-op routing panel uses End with co-op enabled and `FABLE_N7_PADS=1`. Its input capture is coordinated with photo mode. |
| Console and sessions | A scenario is dispatched only after a complete file read and successful removal. Status and reply checks help automation detect incomplete commands. Session output formats microsecond values directly and reuses the stutter window. Extra phase tracing belongs to measurement builds. |
| Build and tests | The tooling [validates the SDK checkout and game profiles](docs/fix/build_input_validation/overview.md), checks manifest collisions and [protects hand-tuned overrides](docs/fix/generated_overrides/overview.md) even with a UTF-8 byte order mark. The [PE tools](docs/fix/pe_release_metadata/overview.md) order language and code-page resources and bound PDB path writes to the CodeView record. A [Linux fix](docs/fix/linux_benchmark_build/overview.md) changes the recursive result reader for standard-library compatibility. The test tree adds native and Python coverage for animation, streaming, Lua, collision, UI, input and benchmark automation. See [the test guide](tests/README.md). |
| Benchmark | [PR #328](https://github.com/himdo/Fable-2-Recomp/pull/328) adds six living-world camera routes, three battle scenes, a launcher shortcut, load timing and scenario tooling. The market tour and controlled crowd test already existed upstream. [All 11 scene definitions](src/core/fable2_bench_scenes.h) and [technical notes](docs/feature/benchmark/technical.md) explain their different workloads. |

<details>
<summary>Which switches were enabled in the local test?</summary>

The test profile enabled `menu_layout_cache`, `native_overlapping_copy` and `native_refcount` under `[perf]`. All three default to false in the game. Change entries in the existing section only. The profile also enabled these experiments.

| Group | Examples set to `1` | Purpose |
| --- | --- | --- |
| Lua and UI | `FABLE_N7_GC`, `FABLE_N7_WORLD_GC`, `FABLE_N7_LOOKUP`, `FABLE_N6_MENU`, `FABLE_N4_CURVES` | Measure specialized collection, string lookup and menu paths |
| Game and effects | `FABLE_N8_NAME_HASH`, `FABLE_N5_PARTICLES`, `FABLE_N8_NPC_STATS` | Name hashing and NPC counters. The particle switch is inert in the tested link |
| Renderer | `FABLE_N6_DRAW`, `FABLE_N6_COPY`, `FABLE_N8_VULKAN`, `FABLE_N8_SUBMIT` | Guarded binding and transfer paths, cache reuse and submission timing |
| Streaming | `FABLE_N5_STREAM`, `FABLE_N8_STREAM` | Windows mapping and sequential bank read-ahead |

These are examples from the test environment. They do not form a portable preset. Start with defaults and change one group at a time. Older N8 switches can overlap official runtime options.

</details>

> **Gameplay-changing option.** Leave `FABLE_N7_NPC` unset for ordinary play and comparisons. Setting it to `1` enables an experimental [villager script](src/lua/n7_villagers.lua) that can change invulnerability, targetability and attackability for eligible villagers. The free-play profile had this switch enabled in both versions. The game suppresses it during the benchmark. This is separate from the native NPC scheduling work.

## What we measured

One Windows Vulkan comparison on an i7-4510U, GTX 750 Ti 2 GB and 8 GB RAM. Both runs used the same settings. We excluded non-gameplay states and the first ten seconds of each gameplay segment, then compared the next 45 and 32 seconds respectively. All spikes inside those windows count.

| Metric over the two common windows | M3-Upstream | M4 |
| --- | ---: | ---: |
| Gameplay frames | 1,922 | 2,053 |
| Mean FPS | 24.98 | 26.69 |
| 1% low FPS | 10.32 | 11.12 |
| Process CPU ms per frame, summed across threads | 127.43 | 114.86 |
| Longest frame | 176.28 ms | 125.25 ms |
| Frames over 100 ms | 6 | 4 |
| Draw calls per frame | 3,036 | 2,617 |
| Process 3D GPU utilization | 90.96% | 92.84% |

**The camera paths differed.** M4 submitted about 14% fewer draws per frame. The observed CPU reduction cannot be attributed to the code alone. In the second window the 1% low actually fell from 14.72 to 10.78 FPS. A 0.1% low would depend on just two or three frames, so it is omitted. This was free play, with no completed controlled NPC result or official-build gameplay baseline. Stable 30 FPS remains a goal.

## Reproduce a comparison

1. Use the same save, resolution, renderer, driver and background workload. Record both Git revisions, runtime options and whether caches are cold or warm. Keep loading and warm-up separate.
2. Select **Options → Benchmark → A crowd in Memory Lane** and load the same save. The fixed camera observes 0, 5, 10, 15 and 20 guards, frozen and active, for 20 seconds per part. Save any progress first. The benchmark returns to the title without saving.
3. Compare each population against zero in the same mode. Subtract the frozen increase from the active increase to estimate extra simulation work. Animation, physics and interactions contribute to that difference. It cannot isolate AI time.
4. Repeat in alternating build order. Keep results from `perf/benchmarks/<run>/result.json` under the active data directory. Compare identical scene versions. Use longer comparable samples for 0.1% lows. The local analysis used 1,000 divided by the mean duration in milliseconds of the slowest fraction of frames.
5. Check movement, clothing, shadows, distant lights, transparent effects, audio, controller changes and window restoration. Include the region, settings and a repeatable camera position in bug reports. Keep private saves and game data out of public issues.

For a quick tooling check after installing [test dependencies](tests/requirements.txt), run `python -m pytest tests/tools/test_run_benchmark.py tests/tools/test_run_scenario.py`. The local check passed 167 Python cases and a selected native suite of 98 cases with 57,570 assertions. Two CPU configurations also passed the packet and register comparisons. These counts describe the selected checks, not a full release qualification.

## Credits and licenses

- [@himdo](https://github.com/himdo) and the [Fable II Recomp contributors](https://github.com/himdo/Fable-2-Recomp/graphs/contributors) created and maintain the project this fork builds on. The game-side code retains its [MIT license](LICENSE).
- [@delta4o](https://github.com/delta4o) contributed the [performance tracker](https://github.com/himdo/Fable-2-Recomp/pull/318), [benchmark series #329–333](https://github.com/himdo/Fable-2-Recomp/pull/333), [menu caching](https://github.com/himdo/Fable-2-Recomp/pull/310), [memory and refcount work](https://github.com/himdo/Fable-2-Recomp/pull/311), SDK improvements and reviews. [@MatrixDJ96](https://github.com/MatrixDJ96) contributed [the live benchmark](https://github.com/himdo/Fable-2-Recomp/pull/328) and work on [photo speed](https://github.com/himdo/Fable-2-Recomp/pull/342), [preset selection](https://github.com/himdo/Fable-2-Recomp/pull/341) and [F5](https://github.com/himdo/Fable-2-Recomp/pull/343).
- [@Jack-Pettersson](https://github.com/Jack-Pettersson) corrected [register flag placement](https://github.com/himdo/Fable-2-Recomp/pull/232). [@Jack-The-Gamer](https://github.com/Jack-The-Gamer) contributed [separate camera and aim controls](https://github.com/himdo/Fable-2-Recomp/pull/297). [@darokk](https://github.com/darokk) provided [yield](https://github.com/darokk/Fable-2-Recomp/commit/ab78a1c93f6b5a211435fa76839d870bb9c74230) and [occlusion wait](https://github.com/darokk/Fable-2-Recomp/commit/41c1b20104d61be3eed9018fd34230a2c04446cf) work adapted here.
- The [OpenCode optimization pass](docs/feature/perf_optimization/technical.md) supplied the N8 starting point. [@NSA88](https://github.com/NSA88) maintains this integration and contributed upstream [Lua lookup](https://github.com/himdo/Fable-2-Recomp/pull/301) and [F3 metrics](https://github.com/himdo/Fable-2-Recomp/pull/348). Code generation, integration and testing also used AI-assisted development.
- [ReXGlue](https://github.com/rexglue/rexglue-sdk), [Xenia](https://github.com/xenia-project/xenia), [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) and the [SDK contributors and third-party notices](https://github.com/NSA88/rexglue-sdk/blob/experimental/m4-upstream/README.md#credits-and-licenses) underpin this work. Preserve their license notices when redistributing source.

Fable II and its assets belong to their respective rights holders. This independent project is unaffiliated with Microsoft, Xbox or Lionhead. Do not post game downloads, keys or proprietary files.
