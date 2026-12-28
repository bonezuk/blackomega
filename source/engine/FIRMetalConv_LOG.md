# FIRMetalConv LOG

## STATE

- Machine: MacBookPro-M1Pro. Task: FIR overlap-add on the GPU with Metal, macOS only.
- Steps done: 0, 1, 2. Next: step 3 (more tests).
- Step 0: gate A 108 passed, 0 failed. Branch macos_fft_smdtrellis_1, tree clean;
  FIRvDSPConv LOG is DONE; Metal toolchain 32023.883 present.
- Not run: MSVC, GCC, real Intel Mac, Apple GPUs other than M1 Pro.

## Step 0 - check the start (2026-12-28)

- git branch --show-current: macos_fft_smdtrellis_1; git status --short: empty.
- FIRvDSPConv_LOG.md STATE first line DONE; source/engine/inc/FFTvDSP.h exists.
- xcrun -sdk macosx metal --version: Apple metal version 32023.883.
- Release build: no work to do (already built at FIRvDSPConv step 5).
- Gate A: 108 passed, 0 failed (91 from FIRvDSPConv gate A, plus the 13
  FIRConvolutionAddOverlapVDSP and 4 FFTvDSP tests this gate includes).
- No commit at step 0, per the spec; this entry goes in with step 1.

## Step 1 - the shaders and their build (2026-12-28)

- New src/FIRConvolutionAddOverlapMetal.metal: the four kernels of the spec, arithmetic
  unchanged, repo style, a comment per kernel like its CUDA kernel's.
- New source/build/cmake/EmbedMetalLib.cmake: metallib bytes to a C++ source, as the
  spec gives it.
- source/engine/CMakeLists.txt, in the existing if (OMEGA_MACOSX) block: find_program
  xcrun + metal --version check with the xcodebuild -downloadComponent message;
  add_custom_command (metal -std=metal3.1 -mmacosx-version-min=14.4 -Wall -Werror,
  metallib, embed as g_firConvMetalLib), DEPENDS the .metal and the .cmake; the
  generated .cxx appended to ENGINE_SOURCE.
- Checks: the build makes .air, .metallib and the embedded .cxx; nm shows
  g_firConvMetalLib and its size in both CPU slices of libengine.dylib; a deliberate
  error in the .metal stops the build (put back afterwards); restoring the .metal
  rebuilt it, and a second build said "no work to do".
- Gate A: 108 passed, 0 failed.
- Learned: the CMake dev warnings at configure are pre-existing (FetchContent
  timestamps), not from this block.
- Commit: "FIR Metal step 1: shaders, pre-built and embedded in the engine".

## Step 2 - the implementation (2026-12-28)

- New inc/FIRConvolutionAddOverlapMetal.h (the spec's API) and src/FIRConvolutionAddOverlapMetal.mm:
  shared context via std::call_once, MPSGraph FFT executables per filter (at most 8 batch
  sizes, newest dropped after waiting for the last run, half plan added lazily like CUDA),
  CPU double filter spectrum via FFTvDSP<tfloat64> x 0.5/N, one MPSCommandBuffer per run
  (raw kernels + MPSGraph in issue order), CopyToHost waits and checks the whole chain.
- CMake: the .mm appended to ENGINE_SOURCE with -fobjc-arc (only this file); find_library
  Metal, MetalPerformanceShaders, MetalPerformanceShadersGraph in OmegaEnviroment.cmake;
  linked PRIVATE in the engine's OMEGA_MACOSX block.
- New test/FIRConvolutionAddOverlapMetalTest.cxx: the four CUDA tests ported, float buffers,
  THE LIMIT 4e-6 * max(1, P) found first and checked once, coefficients freed; listed in
  TEST_OBJECTIVE_SOURCE.
- Gates: A 108 passed. B 4 passed, no SKIPPED, ratios 0.088 / 0.088 / 0.176 / 0.170.
  C: validation on, no error or failed lines. D (arch -x86_64): 4 passed, same ratios.
- Commit: "FIR Metal step 2: overlap-add on the GPU with MPSGraph FFTs".
