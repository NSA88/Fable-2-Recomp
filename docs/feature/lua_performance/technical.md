# GameFace and Lua performance experiments

**Status** Open for review · **Commits** Pending · **Last checked against** 5162170

## Layout

The Lua chunk embedded in `src/core/fable2_fit_window_ui.h` calls the menu layout code at every update. At 16:9 the unmodified canvas already supplies the target geometry. With `FABLE_N7_MENU=1`, keep the initial pass, the movie marker every ten updates, the pause fade camera, the original update and HUD logic. Use the zero-offset shortcut while the presentation stays at the authored aspect. The tolerance of 0.00005 covers rounding of the host's formatted aspect. All other ratios use cached operations on the actual aspect, including when returning from a resize. Each presentation has its own cache. Position tracking, slide resets, the shadow and animation settling run on every replay. A change to the aspect, tuning, card state or watched children triggers discovery. The nested targets are refreshed every 30 updates. The recursive token lookup caches misses until the layer or a watched menu branch changes. Look for [n7-layout] followed by the screen name and either native or cached in the log. The fast path does not force diagnostic tree dumps. Set `fit_window_ui_log=true` to request them.

The GUI dispatch hooks in `src/core/fable2_gui_lua.h` used to inspect the pending deque without holding its mutex. An atomic work indicator replaces those unlocked reads. Push, retry and pop publish the indicator while holding the same mutex. Draining still takes the lock before using the deque and executes Lua outside the lock. This synchronization fix is independent of the experiment switches.

## Generated calls

The two Lua implementations have different memory layouts. Reusing the offsets of one collector for the other is unsafe. The build step reads each implementation's own generated definitions, verifies a digest over the ordered function bodies and emits private inline copies for reviewed direct calls. The helper generator preserves guest memory accesses, register saves, stack adjustments and the ordering of calls. Recursive calls and edges leaving the set keep the original symbols. No generated game code is checked in.

| Switch | Entry | Generated partition | Scope |
| --- | --- | --- | --- |
| `FABLE_N7_GC` | `ProcessLoopDispatch_8227B8B8` | 177 | GameFace incremental collection |
| `FABLE_N7_WORLD_GC` | `sub_82179350` | 125 | World LuaPlus incremental collection |
| `FABLE_N7_LOOKUP` | `HashLookupByKey_82228570` | 274 | World string lookup |

The lookup's initial pointer walk only supported a PPC cache hint. The recompiler emits the hint as a comment. The actual lookup starts again from the same bucket head and overwrites r11 and cr6 before reading them. The optional branch skips the hint walk on stable, valid Lua tables. It does not cache results or change collision handling.

Only the exact string `1` opts into each path. The choice is cached on first use. The normal entry bodies remain available. The digests cover the 1.7.0 register layout and the reviewed variant with local CR, CTR and XER. A changed input requires renewed review, including whether new function overrides would be bypassed by inlining. Do not refresh hashes automatically. For a clean baseline use fresh generated files with `FABLE2_RECOMP_PATCHES=0`. That switch skips the patch step and does not undo edits in an existing build directory.

## Verification

Run the following from the source root using the project's Python test dependencies. The Lua tests additionally use the optional `lupa.lua51` module.

~~~powershell
python -m pytest tests/core/test_gameface_menu.py tests/lua/test_fit_window_ui.py tests/tools/test_n7_codegen.py tests/tools/test_apply_recomp_patches.py
~~~

The tests use synthetic functions and GUI fixtures. They cover initial and repeated passes, aspect transitions, camera and HUD updates, integrity errors and idempotent regeneration. For a local generated build, run the patch step twice and confirm the second invocation changes no files. The reviewed 1.7.0 partitions passed this check and Clang syntax checking on Windows x64.

For an in-game comparison use identical copies of the same save, cache, resolution and window shape. Measure menu logic separately from presentations. Compare one option at a time in fresh processes. Include a resize, a menu containing video, a world transition and a consistent view of the same location. A time-budgeted collector may do more work per interval without increasing the frame rate. The measurements from the combined development build cannot establish a frame-rate gain for any one switch.
