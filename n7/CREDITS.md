# N7 source credits

This is an independent community modification of [Himdo's Fable II Recomp](https://github.com/himdo/Fable-2-Recomp/tree/5162170370008b38fc88c6dd71af532548e1476e) and the [Fable II fork of ReXGlue](https://github.com/himdo/rexglue-sdk/tree/bc85af4a544709b3d87d12099332e4671c511224). The package is limited to source changes and documentation. No rights to the game or its content are granted by the project licenses.

## Notices

- **Fable II Recomp** by Himdo. See [MIT notice](LICENSE-recomp.txt).
- **ReXGlue SDK** by Tom Clay, including work from Ben Vanik and Xenia contributors. See [BSD 3-Clause notice](LICENSE-rexglue-sdk.txt).
- **Fable2RE** by RyzenDew and Fable2RE contributors. See [project MIT notice](LICENSE-Fable2RE.txt) and [Fable2Recomp MIT notice](LICENSE-Fable2RE-Recomp.txt).

Keep the relevant license notices with redistributed source. A binary distribution also needs the applicable notices for the runtime, plugins and third-party libraries used in that build. The source package does not bundle these binaries or their dependencies.

## Adaptations and references

- Thanks to deadcoalminer and contributors to darokk's Steam Deck work. The Windows wait policy adapts [idle-spin timing](https://github.com/darokk/Fable-2-Recomp/commit/ab78a1c93f6b5a211435fa76839d870bb9c74230) and [visibility-query polling](https://github.com/darokk/Fable-2-Recomp/commit/41c1b20104d61be3eed9018fd34230a2c04446cf). The visibility loop is produced from the user's local code generation.
- The Vulkan changes adapt parts of [texture descriptor reuse](https://github.com/darokk/rexglue-sdk/commit/d67a9a662b82b72633dff985ce11b285f4652fed), [constant updates](https://github.com/darokk/rexglue-sdk/commit/853644bda28992543247320754177fb3ca2da55b), [vectorized fetch writes](https://github.com/darokk/rexglue-sdk/commit/d6e72d494613105bcb26b4cc6a3f609dddd4de42) and [terrain tessellation](https://github.com/darokk/rexglue-sdk/commit/dd39e5c25e13cac6e9525858c7fb09984ee42338). The latter includes the Python generator with explicit text encoding. The generated SIMD include is deliberately absent.
- The viewport cache was adapted for this fork from [ReXGlue's viewport work](https://github.com/rexglue/rexglue-sdk/commit/7d94ffa04beedfe78bc07fc179cf5b2657b3a23b).
- The graphics progress reporting and audio instrumentation draw on [Fable2RE's SDK patch](https://github.com/Vynx-Velvet/Fable2RE/blob/4a5de7dbef32df7384c9713a2d7fe42a470e02c6/patches/rexglue-sdk.patch#L1623-L1638) and [audio tracing](https://github.com/Vynx-Velvet/Fable2RE/blob/4a5de7dbef32df7384c9713a2d7fe42a470e02c6/Fable2Recomp/src/hooks_audio_trace.cpp).
- Return to Albion's disc configuration informed the selection of local PowerPC register classes. The package does not include that project's runtime or game files.
