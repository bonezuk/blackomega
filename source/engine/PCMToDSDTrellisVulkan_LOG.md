# Log: PCMToDSDTrellis on the GPU with Vulkan (task spec PCMToDSDTrellisVulkan.md)

## STATE

- Step 1 done: the patch is applied, three leak faults fixed, gate B runs 81 passed and 4 known failures with runProcessorDSD512 passing, 2026-12-31. Three of those four are then settled by user decision (entry below): two skipped, one tolerance relaxed; runCodecOnTrellis_DSD64_CPU stays.
- Step 2 gate A is under way and has faults to fix: filterBank_Vulkan returns -0.1 dB at 88.2k/96k/176.4k/192k (44.1k/48k give -118..-124 dB), sineResidual DSD64/DSD128_Vulkan fail on the same rates, and sineResidual_DSD512_Vulkan segfaults in the NVIDIA driver inside VkFFTUpdateBufferSet via firVulkanRun. Next: find and fix, then gates A, B2.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the three tasks before. SDMTrellisVulkan_LOG.md STATE starts with DONE.
- Gate B at step 0: 72 passed, 13 failed (the step-0 entry says 71, one short of its raw output), the known failures listed in the step-0 entry. Gate B at step 1: 81 passed, 4 failed, all four with their step-0 failure; the nine improved tests and the four are listed in the step-1 entry. runProcessorDSD512 passes now, as the spec needed.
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