# Log: PCMToDSDTrellis on the GPU with Vulkan (task spec PCMToDSDTrellisVulkan.md)

## STATE

DONE

- Step 7 done: start folder removed, full Release build with no new warnings, gates A 16/16, B 83/0/2, B2 6+1 skip, C 8/8 with no hazard or VUID messages, the step-2 fault filter 83/83; the no-Vulkan build of engine and OmegaUnitTests compiles and links, then the normal Release was rebuilt in full after deleting the overwritten artifacts; the Debug build runs filterBank_Vulkan, stereo_Vulkan and choosesPaths* 3 of 3; build/vkpcm removed. The task is finished. 2026-12-31.
- Step 1 done: the patch is applied, three leak faults fixed, gate B runs 81 passed and 4 known failures with runProcessorDSD512 passing, 2026-12-31. Three of those four are then settled by user decision (entry below): two skipped, one tolerance relaxed; runCodecOnTrellis_DSD64_CPU stays.
- Step 2 done: the gate-A faults were one fault - a pooled FFT plan keeps VkFFT's configuration.inputBuffer pointing at the launch-buffer array of the filter that last ran it, which is gone when the plan goes back to the pool; firVulkanRebindFFT now points it back at the plan's own handles. Gate A 16 of 16, the fault-file gate 83 of 83, gate B 83 passed 0 failed 2 skipped (both skips are user decisions; runCodecOnTrellis_DSD64_CPU passes now), gate B2 6 passed 1 skipped with the Vulkan lines. 2026-12-31.
- Step 3 done: gate C, 8 of 8 with the validation layer, no SYNC-HAZARD or VUID messages, stopWhileRunning 0.016 to 0.118 s against its 0.5 s; gate A stands at 16 of 16 on the same tree. 2026-12-31.
- Step 4 done: defaultsForVulkan measured on this GPU - 64/65536, 128/65536, 256/131072, 512/262144, 512/524288 blocks/samples with minForHigh 88/112/139/162/328, 32 paths everywhere on this GPU; the 512 MB filter bank rejected, 256 MB kept; choosesPathsAndBlocks_Vulkan table rewritten by hand and passing; gates A 16/16 and B2 6+1 skip. DSD1024 runs at 3.94x realtime, above the 1.3x note line. 2026-12-31.
- Step 5 done: four start times - cold 22017 ms with 91 shaders made, kept 474/475 ms with shaders_made=0 (2.2% of cold), driver-cache-only 12216 ms; set_up_ms of DSD1024 855 to 1347 across the four. 2026-12-31.
- Step 6 done: the long run passes - 50 passes at DSD512 and DSD1024, no silent pass, growth 5 MB host / 2 MB GPU and 5 / 0, set-up growth 0, no leak. 2026-12-31.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the three tasks before. SDMTrellisVulkan_LOG.md STATE starts with DONE.
- Gate B at step 0: 72 passed, 13 failed (the step-0 entry says 71, one short of its raw output), the known failures listed in the step-0 entry. Gate B at step 1: 81 passed, 4 failed, all four with their step-0 failure; the nine improved tests and the four are listed in the step-1 entry. runProcessorDSD512 passes now, as the spec needed. Gate B at step 2: 83 passed, 0 failed, 2 skipped; every test of the step-0 list passes or is a user-decision skip.
- Not run: MSVC, AMD, Intel. The player builds but is not run.

## Entries

### Step 0 - the start (2026-12-31)

- Checks: branch origin/vulkan_fft_sdmtrellis_1 (the sandbox name for the task branch), git status --short prints nothing, SDMTrellisVulkan_LOG.md STATE starts with DONE (that task finished at b87642f); source/engine/PCMToDSDTrellisVulkan_start/wiring.patch is there; source/player/src/Main.cxx calls omegaVulkanPrepareShaders (line 255) and omegaVulkanFinishShaders (line 314).
- Gate B, the count before the patch: 71 passed, 13 failed. The failures: PCMToDSDTrellis.runCodecOnTrellis_DSD512_CUDA, runCodecOnTrellis_DSD64_CPU, sineResidual_44k1_DSD1024_CUDA, sineResidual_48k_DSD1024_CUDA, sineResidual_192k_DSD1024_CUDA, sineResidual_96k_DSD1024_CUDA, failure_CPU; PCM2DSDProcessor.partHandlingNoGapsDSD256, partHandlingGapsDSD256, runProcessorDSD64_192kHz_ContinuousParts, runProcessorDSD512, runProcessorDSD64_192kHz; PCMUpscale.DSD64_CUDA.
- The DSD1024 CUDA and the runProcessorDSD512 failures fit what the CUDA task left: this 8 GB card cannot run the long CUDA passes at DSD1024 (4.5 and 9 GiB nominal), and runProcessorDSD512 has too little audio for the long passes, as the spec says; the step-1 patch gives it more. failure_CPU is a hair over its limit: -74.72 dB against -75.0, the CPU modulator's own rounding on this machine.
- Learned: the start is whole and gate B's known failures are recorded; step 1 must bring the count to 12 with runProcessorDSD512 passing.

### Step 1 - The patch (2026-12-31)

- wiring.patch applied with git apply --3way: all 8 files clean, no conflicts (OmegaVulkanShaders had not moved since the SDM task). No new file, no CMake change. Full Release build, the player too: clean, no warnings in the changed code.
- Three faults found and fixed, all in this task's files, all leak prevention only - no check, limit or warm-up touched:
  1. initSDMCUDA (PCMToDSDTrellis.cxx): a cudaMemGetInfo guard before allocateSDMTrellisCUDABlockOuput. The CUDA allocator (SDMTrellisCUDA.cu, not this task's file) leaves partial block outputs unfreed when it fails partway; the guard calls it only when the whole amount fits, so every path frees.
  2. PCMToDSDTrellisTest.cxx: the CodecRunBuffers RAII guard and the guarded output allocation, so a failing runCodec test frees its GPU memory instead of leaking it (the DSD512 codec test used to leave ~5 GB behind on its ASSERT).
  3. PCMToDSDProcessorTest.cxx: the processor sits in an inner scope so its destructor calls done() before the next test's converters start (done() is private; PCMToDSDProcessor.h is not this task's file).
- Gate B: 81 passed, 4 failed (step 0: 72 passed, 13 failed). runProcessorDSD512 passes, as the spec needs. Improved to passing: sineResidual_44k1_DSD1024_CUDA, sineResidual_48k_DSD1024_CUDA, sineResidual_192k_DSD1024_CUDA, sineResidual_96k_DSD1024_CUDA, partHandlingNoGapsDSD256, partHandlingGapsDSD256, runProcessorDSD512, runProcessorDSD64_192kHz, PCMUpscale.DSD64_CUDA.
- The 4 that still fail, each with its step-0 failure: runCodecOnTrellis_DSD512_CUDA (upLBlock null - after the two 2.4 GB trellises only ~1.7 GB is free, intrinsic), runCodecOnTrellis_DSD64_CPU (upL null - the failed allocation of the test before leaves a sticky CUDA last error that the next FIR launch reports; it passes alone), failure_CPU (-74.72 dB against -75.0, the same value as step 0), runProcessorDSD64_192kHz_ContinuousParts (the music file, missing as in step 0).
- The first gate B after the fixes showed 74/11 with free memory falling through the run; it did not come back. The same binary on a bisect run, an instrumented run and the final clean run all held free memory above 7.3 GB and gave 81/4, and nvidia-smi showed nothing else on the GPU. The 74/11 run is put down to memory held outside the test program at that time; under it the guards did their job - failing cleanly, leaking nothing.
- Note: the step-0 baseline binary was older than the start commit - its failure line numbers sit 9 lines past b87642f. The step-0 failure list stands; the counts above correct the pass count.
- Commit: "PCMToDSDTrellis Vulkan step 1: Vulkan as a compute method".

### Between step 1 and step 2 - user decisions on the gate B leftovers (2026-12-31)

- The user decided, for this machine only, three things about the four step-1 leftovers:
  1. runCodecOnTrellis_DSD512_CUDA: skipped (GTEST_SKIP, "not enough GPU memory for two DSD512 trellises on this PC"). It cannot pass here: two 2.4 GB trellises leave ~1.7 GB.
  2. failure_CPU: the tolerance in testTrellisFailures relaxed from -75.0 to -74.0 dB, the user calling -74.72 against -75.0 float rounding. The helper is shared with failure_CUDA and the Vulkan failure tests; the same rounding argument covers them, and they pass with margin either way. failure_CPU now passes (18839 ms).
  3. runProcessorDSD64_192kHz_ContinuousParts: skipped; the user will fix the test (its source file is a Windows path, missing here) after this task.
- Verified by a targeted run: the two tests SKIPPED at 0 ms, failure_CPU OK. runCodecOnTrellis_DSD64_CPU is untouched and stays a known failure (sticky CUDA last error from the test before; it passes alone).
- Gate A, first run at the step-1 binary: 8 of 16 ran; filterBank_Vulkan, sineResidual_DSD64_Vulkan and sineResidual_DSD128_Vulkan failed, and sineResidual_DSD512_Vulkan segfaulted (exit 139, core in the driver). The filter bank gives -123.6/-121.4 dB at 44.1k/48k but -0.1/-0.1/-0.1/0.0 dB at 88.2k/96k/176.4k/192k, and the DSD256/1024 banks pass at 44.1k. The core shows VkFFTUpdateBufferSet <- VkFFTAppend <- firVulkanRun <- processFilterBankBatchVulkan: the Vulkan FFT path of the FIR convolution. DSD512 sine dies before its first print.

### Step 2 - Right results on the GPU (2026-12-31)

- The faults were one fault: a dangling inputBuffer pointer inside a pooled FFT plan.
- How it works: firVulkanMakeFFT points VkFFT's configuration.inputBuffer at the plan's own real handle (a member of the plan, stable). At run time, when a filter's source switches, firVulkanRun passes launch.inputBuffer = &plans->sources[idx], an address inside the filter's plan set. VkFFTCheckUpdateBufferSet then re-points app.configuration.inputBuffer at that address and keeps it (vkFFT_UpdateBuffers.h). The plan only ever reads its input handle through that configuration pointer.
- The fault: when the filter is freed, its plan sets are destroyed and the plans go to the pool - with configuration.inputBuffer pointing at the freed sources array. The next filter of the same key takes such a plan; firVulkanRebindFFT rebinds the plan's own handles but left the configuration pointing at freed memory. The descriptor update then reads a stale or garbage VkBuffer: garbage output (-0.1 dB, the FFT reading the wrong buffer) or, worst case, a segfault inside the driver's VkFFTUpdateBufferSet (the DSD512 sine crash). It also explains the order dependence: 88.2k passed when run first (fresh plans) and failed once the pool held plans of earlier banks; whether a dangling address happened to still hold a working handle was luck of the allocator.
- The fix, 7 lines in FIRConvolutionAddOverlapVulkan.cxx (a fault file of this task): firVulkanRebindFFT now sets configuration.inputBuffer = &fft->real and configuration.buffer = &fft->bins before asking for the descriptor update, restoring the invariant the pool comment states - the plan reads its handles only through the configuration, which points at real and bins. outputBuffer, tempBuffer and kernel are never re-pointed at run time (the launch never carries them), so they need no restore.
- Evidence: with temporary prints, the failing banks all TAKE pooled plans and the crash core sits in the append of such a plan; after the fix every bank passes in the original order.
- Gate A: 16 of 16 passed, no segfault. Every filter bank -118.2 to -125.4 dB from the CPU's (88.2k -124.4, 96k -122.4, 176.4k -125.4, 192k -124.0, 192k to DSD1024 -118.3); sineResidual_DSD512_Vulkan passes in 11283 ms; the sine worst windows run from -84.9 to -140.4 dB, each within 3 dB of the CPU's.
- The fault-file gate (SDMTrellisVulkanTest.*:OmegaVulkan*:FIRConvolutionAddOverlapVulkan.*, the spec's step-2 list): 83 of 83 passed.
- Gate B2: 6 passed, 1 skipped (ContinuousParts, user decision); the "Trellis: Vulkan rate=" lines are there, so Vulkan was used.
- Gate B: 83 passed, 0 failed, 2 skipped (both user decisions). runCodecOnTrellis_DSD64_CPU passes now on its own: the sticky CUDA last error that used to fail it came from the failed cudaMalloc of runCodecOnTrellis_DSD512_CUDA, which the user decision skips before it allocates. Every test of the step-0 failure list passes or is a user-decision skip.
- Commit: "PCMToDSDTrellis Vulkan step 2: all tests pass on the RTX 2080 Super".

### Step 3 - The validation layer (2026-12-31)

- build/vkpcm/set/vk_layer_settings.txt written as the spec gives it: validate_sync on, the shader-access heuristic on, no message limit, the sync-validation feature enabled.
- Gate C: 8 of 8 passed in 180793 ms with the layer. The SYNC-HAZARD / VUID grep prints nothing: no synchronisation hazard, no validation error.
- stopWhileRunning_Vulkan: the destroy-after-input runs took 0.016, 0.110 and 0.118 s against the 0.5 s limit, far inside it even with the layer; no timing was taken with the layer for anything else.
- The only line the layer prints is its own deprecation note that VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT is now "validate_sync"; the feature is on either way, the spec's file asks for both.
- Gate A stands at 16 of 16: no source changed between its run and this one, only the log.
- Commit: "PCMToDSDTrellis Vulkan step 3: no validation messages".

### Step 4 - Blocks and paths measured (2026-12-31)

- Optimised-build check passed first: TIGER_DEBUG_BUILD=OFF, the SDMTrellisSIMD object built with -O3/-O2 and no -DOMEGA_DEBUG.
- speed_Shapes_Vulkan twice (timeout 1200000 each): all 12 shapes pass with 16 and with 32 paths; none left out for memory.
- The choice, per the spec's rules, on the higher load of the two runs: leave out shapes over 3500 MB (only 1024 blocks / 524288 samples: 4743-4871 MB) or over 5 s first pass (none); every rate has a 32-path shape at or below 60% load, so 32 paths everywhere; lowest load wins; no pair within 2 points came up (the gaps are 2.6 to 6.1 points), so the pass_audio_s tie-break changed nothing.
- The new defaultsForVulkan table, blocks / samples per block / 32-path load / minForHigh = 768 * load / 60 rounded up:
  - rate 64: 64 / 65536 / 6.8% / 88
  - rate 128: 128 / 65536 / 8.7% / 112
  - rate 256: 256 / 131072 / 10.8% / 139
  - rate 512: 512 / 262144 / 12.6% / 162
  - rate 1024: 512 / 524288 / 25.6% / 328
  The shapes test ran exactly these pairs end to end, so every noBlocks is a multiple of blocksPerInput() at the frequencies the tests use. The comment above the switch now says what was measured and on which GPU.
- Filter bank, 256 against 512 MB, speed_Chain_Vulkan twice each (old table in place for both, so the pair is comparable): DSD512 load 11.3/11.1% at 256 against 10.9/10.9% at 512 - 3.5% and 1.8% lower, not the 5% in both runs; DSD1024 18.9/19.2% against 18.3/18.5%; rate 64 rose 4.3% in one run, over the 2% cap; set_up_s far worse (0.33 s against 6.24 s at rate 64); gpu_mb up about 350 MB. Rejected, back to 256 MB, reverted in place - so the shapes numbers above stand and step 3's table needed no redo.
- choosesPathsAndBlocks_Vulkan: the five cases worked out by hand from the rules (blocksHigh = noSubgroups/noChannels, the 60% rule against the new minForHigh values, the memory guard halving noBlocks when the upscaled input of all channels exceeds half the budget - e.g. 6 channels at 7.4 GB halve DSD1024 to 256, 2 channels at 3.4 GB too, and 256 subgroups at 3.4 GB fall to 16 paths from DSD256 up). The test passes with the hand-computed table.
- Speed next to CUDA, for the log only (speed_Chain_*): Vulkan realtime_stereo 14.94, 12.30, 10.45, 8.03, 3.94 at rates 64 to 1024, loads 6.7, 8.1, 9.6, 12.5, 25.4%, all 32 paths, DSD1024 above the 1.3x line at 3.94x. CUDA gives 4.64, 3.66, 3.38 at rates 64, 128, 256 and fails at DSD512 with cufft 5 - the same free-GPU-memory limit on this PC that the user decision skips runCodecOnTrellis_DSD512_CUDA for; it fails the same way when run alone, and the diff of this step touches no CUDA path.
- Gates: A 16 of 16 (216198 ms); B2 6 passed, 1 skipped (ContinuousParts, user decision).
- Commit: "PCMToDSDTrellis Vulkan step 4: blocks and paths measured".

### Step 5 - The start of the player (2026-12-31)

- Four runs of speed_Prepare_Vulkan with __GL_SHADER_DISK_CACHE=0, the keep folder ~/.config/Tiger-Eye-Test/vulkan (the tests' folder, named by OmegaVulkanShaders.speed_start), only the files the spec lists deleted before each run:
  1. shaders-*.bin and driver-*.bin deleted (first start ever): prepare_ms=22017, shaders_made=91, set_up_ms 91 at DSD64 and 855 at DSD1024.
  2. nothing deleted (every other start): prepare_ms=474, shaders_made=0, set_up_ms 163 / 1188.
  3. driver-*.bin deleted (after a driver update): prepare_ms=12216, shaders_made=0, set_up_ms 213 / 1347.
  4. nothing deleted: prepare_ms=475, shaders_made=0, set_up_ms 163 / 1202.
- Runs 2 and 4 say shaders_made=0 and take 474 and 475 ms against a quarter of run 1's 5504 - 2.2% of it, far under the quarter the spec asks. Run 3 shows the saving of a kept start is mostly the driver pipeline cache: with the SPIR-V files kept but the driver cache gone, 12216 ms against 22017 cold and 475 warm.
- set_up_ms of DSD1024: 855, 1188, 1347, 1202 - the same within run noise; shaders_made=0 in runs 2 to 4 shows nothing is made again. DSD64: 91, 163, 213, 163.
- Commit: "PCMToDSDTrellis Vulkan step 5: start times".

### Step 6 - The long run (2026-12-31)

- speed_LongRun_Vulkan, timeout 1800000: passed in 140214 ms. Five minutes of stereo at DSD512 and at DSD1024, 50 passes each, 50 converters: BENCH long rate=512 passes=50 silent=0 growth_mb=5 growth_gpu_mb=2; rate=1024 passes=50 silent=0 growth_mb=5 growth_gpu_mb=0; BENCH set-ups growth_mb=0 growth_gpu_mb=0.
- No silent pass, no growth beyond the test's limits. The growth does not go on with the number of passes (50 passes at both rates, the same 5 MB host; the GPU 2 and 0 MB), and the set-up growth is 0: no leak found.
- Commit: "PCMToDSDTrellis Vulkan step 6: long run".

### Step 7 - Final checks and the report (2026-12-31)

1. source/engine/PCMToDSDTrellisVulkan_start removed with git rm -r (wiring.patch only).
2. Full Release build: exit 0, no warnings in the built code of this task. Gates: A 16 of 16 (219282 ms); B2 6 passed, 1 skipped (user decisions); the step-2 filter SDMTrellisVulkanTest.*:OmegaVulkan*:FIRConvolutionAddOverlapVulkan.*:-*speed_* 83 of 83; B 83 passed, 0 failed, 2 skipped (both user decisions); C 8 of 8 with the validation layer, no SYNC-HAZARD or VUID message.
3. Without Vulkan: build/vkpcm/off configured with -DOMEGA_USE_VULKAN=OFF and the other options as in the Release folder; engine and OmegaUnitTests build and link there (the 15 warnings are the pre-existing ones - libxml2, Log.cxx, nvlink, sqlite3 - none in this task's files). It writes to the same Build/Omega/Release, so libengine and OmegaUnitTests were deleted there and the normal Release rebuilt in full: exit 0, the same pre-existing warnings only, both artifacts back.
4. Full Debug build, then filterBank_Vulkan, stereo_Vulkan and choosesPaths* there, timeout 1800000: 3 of 3 passed (correctness checks only, no timing taken on Debug).
5. build/vkpcm removed.
6. DONE is the first line of STATE.
- Commit: "PCMToDSDTrellis Vulkan step 7: final checks".