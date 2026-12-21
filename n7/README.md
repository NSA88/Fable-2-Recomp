# N7 for Fable II Recomp

Build the game and its matching ReXGlue runtime together for **Windows x64 and Vulkan**. Start with [a fresh checkout](#1-get-the-source) or [run a build you already made](#4-run-n7). You supply the game files. This is a source release.

| Area | What changes |
| --- | --- |
| Menus and scripting | GameFace caches menu targets at every aspect ratio, including windowed, borderless and exclusive fullscreen modes. The menu and game world each have a separate incremental Lua collector optimization. String lookup skips a redundant table walk. |
| Audio | The mixer worker avoids an extra wait. The SDK changes SDL audio buffering, XMA decoding and Windows thread scheduling. |
| Graphics | Vulkan reuses descriptors and cached pipeline state, batches updates and handles presentation recovery. The SDK also changes skinning, terrain processing and frame pacing. |
| Streaming and animation | Read-only file views serve selected animation and archive reads. Native code handles common pose, particle and effect loops. A separate optional helper preloads a bounded set of file ranges. |

Some paths are compiled into the runtime. Others are selected at launch. Local co-op controls and the experimental NPC rule are **off by default**. Frame times depend on the scene, hardware, driver and cache state. A 60 FPS limit does not guarantee 60 frames per second.

## 1. Get the source

Use a Windows x64 developer shell with Git, Python 3.11 or newer, CMake 3.25 or newer, Ninja, LLVM 22 with Clang, LLD, `llvm-rc` and `llvm-mt`, Visual Studio 2022 C++ Build Tools and the Windows SDK. Check that the compiler, linker and SDK paths are available in that shell. The examples use PowerShell 7.4 or newer to stop on native command failures. Follow the build steps in the same session.

The measured development build used `-march=haswell -mtune=haswell`. The commands below target that same instruction set. Your CPU must support the Haswell instructions, including AVX2, FMA, F16C, BMI1 and BMI2, and Windows must support AVX context switching. Older CPUs can fail with an illegal instruction. Keep fast math disabled for the native animation and effect paths.

```powershell
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
git clone --config core.autocrlf=false --branch n7/full --single-branch https://github.com/NSA88/Fable-2-Recomp.git n7-build
Set-Location -LiteralPath n7-build
git -c core.autocrlf=false submodule update --init --recursive
python -B n7/prepare_sdk.py
```

The game changes are already in this branch, based on [Fable II Recomp 1.7.0](https://github.com/himdo/Fable-2-Recomp/tree/5162170370008b38fc88c6dd71af532548e1476e). The [preparation script](prepare_sdk.py) checks the [pinned SDK revision](https://github.com/himdo/rexglue-sdk/tree/bc85af4a544709b3d87d12099332e4671c511224), applies [the SDK patch](rexglue-sdk.patch) and generates the SIMD terrain include from the SDK's scalar source. Start with a clean SDK checkout. The older `tools/setup_sdk_src.cmd` and `thirdparty/rexglue-sdk-local.patch` target a different SDK setup. Skip both. Run `python -B n7/prepare_sdk.py --check` to verify an already prepared checkout without changing it.

Use a separate working copy of the extracted **Fable II GOTY USA/Europe** disc. Follow the [upstream extraction instructions](../README.md#playing-the-game), then copy your own `default.xex` and `data` folder into the checkout beside [fable_2_manifest.toml](../fable_2_manifest.toml). Keep your original dump and saves separate. The build stages scripts into the local `data/scripts/recomp` directory and updates `data/dir.manifest`.

## 2. Build the runtime and Vulkan plugin

```powershell
$project = (Get-Location).Path
$sdk = Join-Path $project 'thirdparty/rexglue-sdk'
$native = Join-Path $project 'out/n7-sdk-build'
$stage = Join-Path $project 'out/tooling/runtime-sdk/win-amd64'
$flags = '-march=haswell -mtune=haswell -ffp-contract=off -fms-compatibility-version=19.44'
$sdkArgs = @(
    '-S', $sdk, '-B', $native, '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=clang', '-DCMAKE_CXX_COMPILER=clang++',
    "-DCMAKE_C_FLAGS=$flags", "-DCMAKE_CXX_FLAGS=$flags",
    '-DCMAKE_RC_COMPILER=llvm-rc', '-DCMAKE_LINKER=lld-link', '-DCMAKE_MT=llvm-mt',
    '-DREXGLUE_USE_D3D12=ON', '-DREXGLUE_USE_VULKAN=ON',
    '-DREXGLUE_ENABLE_TRACY=OFF', '-DREXGLUE_ENABLE_FIDELITYFX=OFF',
    '-DREXGLUE_BUILD_TESTS=OFF', '-DREXGLUE_REGISTER_PACKAGE=OFF',
    "-DCMAKE_INSTALL_PREFIX=$stage"
)
cmake @sdkArgs
cmake --build $native --parallel 2
cmake --install $native --prefix $stage
python -B tools/stage_renderer_sdk.py $sdk $stage --configuration Release --codegen-stamp generated/default/codegen.stamp
```

## 3. Recompile the game

```powershell
$tool = Join-Path $stage 'bin/rexglue.exe'
& $tool codegen fable_2_manifest.toml
$build = Join-Path $project 'out/build/win-amd64-release'
$gameArgs = @(
    '--preset', 'win-amd64-release',
    "-DCMAKE_PREFIX_PATH=$stage", "-Drexglue_DIR=$stage/lib/cmake/rexglue",
    "-DREXGLUE_SDK_ROOT=$stage", "-DREXGLUE_SDK_SOURCE=$sdk", "-DFABLE2_CODEGEN_TOOL=$tool",
    "-DCMAKE_C_FLAGS=$flags", "-DCMAKE_CXX_FLAGS=$flags", '-DCMAKE_LINKER=lld-link',
    '-DCMAKE_MT=llvm-mt', '-DFABLE2_NO_PE_CLEAN=ON', '-DFABLE2_STAGE_LOCAL_RUNTIME=ON'
)
$env:FABLE2_RECOMP_PATCHES = '1'
cmake @gameArgs
if (!(Test-Path -LiteralPath 'generated/default/sources.cmake')) {
    cmake --build $build --target fable_2_codegen --parallel 2
    cmake @gameArgs
}
cmake --build $build --target fable_2 --parallel 2
```

The build applies optimizations to locally generated code, including the wait policy for visibility queries. Several passes check the exact function bodies they expect. If a check fails, verify the [game edition](../constants/game_versions.json), SDK revision, toolchain and manifest before rebuilding. Other editions can produce different code. Keep the checks intact.

Keep `fable_2.exe`, `rexruntime.dll`, `rexgpu-xenos.dll` and `rexgpu-xenos-vulkan.dll` from the same build together. Staging copies the locally built graphics plugin under both names. Replacing these files with an upstream release or running a stock launcher update can remove the N7 changes.

### Optional preloader

[The preloader](windows/Vorladen.cpp) reads the ranges listed in [plan.inc](windows/plan.inc). Its memory budget shrinks under pressure. Build it from the checkout root and place the executable in the game's build directory. The working directory for `--probe` and `--preload` must be the content root containing `data`.

```powershell
Push-Location -LiteralPath $build
try {
    cl /nologo /std:c++20 /EHsc /O2 /MT /Fe:Vorladen.exe "$project/n7/windows/Vorladen.cpp"
    & ./Vorladen.exe --selftest
} finally {
    Pop-Location
}
& "$build/Vorladen.exe" --probe
```

The self-test checks memory budgeting. The probe opens the four expected files and reads a page from each. Both startup methods below automatically run `Vorladen.exe --preload` if the executable is beside `fable_2.exe`. For a custom launcher, run `& "$build/Vorladen.exe" --preload` from the content root just before starting the game. Leave the launcher's separate full-data preload setting off when testing the smaller preloader in isolation.

## 4. Run N7

Choose either the [PowerShell starter](#powershell-starter) or the [Play button in the rebuilt launcher](#play-button-in-the-rebuilt-launcher). They use separate profile locations in the examples below. Back up your saves before experimenting with gameplay options or replacing a build.

### PowerShell starter

Run [Start-N7.ps1](windows/Start-N7.ps1) from the checkout root. Set `Bin` to the directory containing the built executable and `Content` to the folder containing your extracted `default.xex` and `data`. On first use, the script needs the [configuration template](../config/fable2_config.toml) at `config/fable2_config.toml` in the checkout or a copy of `fable2_config.toml` beside the executable.

Use a new or empty `Profile` directory for your first run. The script creates the directory and its `.n7-profile` marker on launch. Later runs can reuse that profile with the same villager setting. Keep a separate profile for `-Villagers`. Switching co-op on or off does not require a separate profile. The example stores saves outside the checkout.

```powershell
$project = (Get-Location).Path
$run = @{
    Bin = Join-Path $project 'out/build/win-amd64-release'
    Content = $project
    Profile = Join-Path (Split-Path -Parent $project) 'N7-Profile'
}
& ./n7/windows/Start-N7.ps1 @run -CheckOnly
& ./n7/windows/Start-N7.ps1 @run
```

The first command reports the executable, profile, rules, arguments and whether the preloader is present. The second launches the game with Vulkan, 1× internal resolution and a 60 FPS cap. If you see flickering textures or shadows, close the game and repeat the launch with `-SynchronizedGpu` to restore the frame-start GPU wait. When comparing performance, restart the game and use the same save, camera position, route and shader cache state.

| Optional switch | Behavior |
| --- | --- |
| `-Coop` | Press **End** for the in-game device menu. Use the mouse, arrow keys or D-pad. Apply with **Enter** or **A**, cancel with **Esc** or **B**. Press **F6** in the game world to invite player two. The menu accepts each controller once. Both players can share the keyboard using WASD and the numeric keypad. In N7 the shared prompts follow player one. Choose a combined controller and keyboard slot for automatic switching. Small stick drift and idle devices do not change the prompts. |
| `-Villagers` | Enables an experimental change to protection and targeting flags for ordinary child villagers. The script checks current quest and family ties. Future quest dependencies can still be affected. Use a separate profile. Switching this off leaves existing saved changes in place. |
| `-SynchronizedGpu` | Waits for the GPU at the start of each frame. This may reduce throughput. |
| `-CheckOnly` | Validates the setup without writing a profile or starting the game. |
| `-UseProfileGraphics` | Uses an existing profile's `fable_2.toml`. Its renderer must be `xenos-vulkan`. |

### Play button in the rebuilt launcher

With the .NET 8 SDK installed, build [Fable2Launcher](../launcher/README.md) from this branch. In a fresh game build, place the launcher next to `fable_2.exe` and copy the starter to `n7/windows/Start-N7.ps1` **relative to the launcher**. The CMake build supplies `fable2_config.toml` beside the game executable.

```powershell
$build = Join-Path (Get-Location).Path 'out/build/win-amd64-release'
& ./launcher/build-launcher.cmd
Copy-Item -LiteralPath 'out/tests/launcher-build/Fable2Launcher.exe' -Destination $build
$scripts = Join-Path $build 'n7/windows'
New-Item -ItemType Directory -Force -Path $scripts | Out-Null
Copy-Item -LiteralPath 'n7/windows/Start-N7.ps1' -Destination $scripts
New-Item -ItemType File -Path (Join-Path $build 'n7-enabled.txt') | Out-Null
```

Create `n7-enabled.txt` only once, directly beside `Fable2Launcher.exe`. Leave it empty for the standard N7 options. To select extra options, put any of `Coop`, `Villagers` and `SynchronizedGpu` on separate lines, without leading hyphens. The launcher accepts blank lines and lines beginning with `#`. Unknown options prevent launch. Restart the launcher after editing the file.

Open the rebuilt `Fable2Launcher.exe` and check for **N7** in the window title. Select the extracted content directory, keep the renderer on **Vulkan** and click **Play Fable II**. A new N7 profile starts at 1280×720 with 1× render scale, both limits at 60 FPS and VSync off. Only **Play** calls the starter through Windows PowerShell 5.1. It passes the binary directory, content directory, profile, `-UseProfileGraphics` and the switches selected in the marker file. The system execution policy still applies.

The launcher uses `n7/profiles/standard` for single-player and co-op, and `n7/profiles/modified` for `Villagers`, relative to its own directory. Each profile keeps its own graphics and advanced settings, including `fable_2.toml` and `launcher-settings.toml`. Back up both profile folders before cleaning that output directory. Removing `n7-enabled.txt` restores the launcher's ordinary Play behavior. Compiled optimizations remain in the N7 executable and SDK.

### Runtime settings for custom launchers

For a custom launcher, set `RECOMPLAUNCHER_DATA` and the working directory to the dedicated profile. Supply `--game_data_root` with the full content path as a single argument. The direct PowerShell starter uses `--gpu_plugin=xenos-vulkan --resolution_scale=1 --frame_limit=60 --host_frame_limit=60 --guest_vblank_pacing=false --gpu_sync_at_frame_start=false --fable_ring_progress=true`. It sets `FABLE2_CONSOLE=0` to disable the file console. Keep profiling flags unset for normal play.

| Area | Environment variables set to `1` |
| --- | --- |
| Menu and Lua | `FABLE_N4_CURVES`, `FABLE_N6_MENU`, `FABLE_N7_MENU`, `FABLE_N7_GC`, `FABLE_N7_WORLD_GC`, `FABLE_N7_LOOKUP` |
| Drawing and cache | `FABLE_N6_DRAW`, `FABLE_N6_COPY`, `FABLE_N6_CACHE` |
| Streaming and effects | `FABLE2_STREAM_CACHE`, `FABLE_N5_STREAM`, `FABLE_N5_PARTICLES`, `FABLE_N5_FX` |
| Disable experimental vblank grouping | `FABLE_N1_NO_PACING` |

For co-op, set `FABLE_N7_PADS=1`, `FABLE_N6_F6=1`, `FABLE2_PRIMARY_SLOT_REMAP=0` and point `FABLE_N7_PAD_FILE` at a writable absolute path inside the profile. Use these values for the existing keys in `fable2_config.toml`. Photo mode moves to **P** to free **F6** for joining.

```toml
[input]
enable_coop = true
coop_join_in_game_only = true
coop_player2_profile = true
device_assignment = "P1:gamepad1,P2:gamepad2"
player1_device = "gamepad1"
player2_device = "gamepad2"

[photo_mode]
toggle_key = "P"
```

For the standard single-player configuration, leave the co-op flags unset, set `enable_coop = false` and restore `toggle_key = "F6"`. The starter uses `device_assignment = "P1:keyboard,P2:gamepad1"`, `player1_device = "keyboard"` and `player2_device = "gamepad1"` when co-op is off.

The independent NPC option uses `FABLE_N7_NPC=1` and [n7_villagers.lua](../src/lua/n7_villagers.lua). Leave the variable unset for normal rules. Use a fresh process for each configuration.

## 5. Verify the setup

The [test guide](../tests/README.md) covers the test environment. From the repository root, use a Python 3.11+ virtual environment with [the test dependencies](../tests/requirements.txt). Install `lupa` there to exercise the embedded menu script under Lua 5.1. These checks use synthetic inputs and need no game files.

```powershell
python -B tools/generate_game_versions.py --check
python -B -m pytest tests/core/test_gameface_menu.py tests/lua/test_fit_window_ui.py tests/tools/test_n7_codegen.py
```

After launch, look in the selected profile's `logs` directory for a new game log. If only the original installation's logs change, verify which executable you opened and whether `n7-enabled.txt` is beside the rebuilt launcher. An FPS counter alone cannot tell you which build is running.

In the game, start at 16:9, open a menu with a video preview, resize to another aspect ratio and return to 16:9. Check the HUD and pause transition. For a world test, listen for audio gaps and watch frame times while moving through the same crowded area twice.

### Scope and credits

The SDK patch and terrain generator were checked against the pinned source. A development build ran on one Windows system. A complete fresh build and gameplay test of this branch are still pending. No game files, saves or generated guest code are supplied.

The [companion mod installer sources](launcher/README.md) require locally prepared resources and binary deltas matching their manifest. The rebuilt Fable2Launcher and the PowerShell starter work independently of this installer. See [credits and licenses](CREDITS.md) for attribution and redistribution notices.
