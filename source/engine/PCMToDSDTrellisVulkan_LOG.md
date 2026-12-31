# Log: PCMToDSDTrellis on the GPU with Vulkan (task spec PCMToDSDTrellisVulkan.md)

## STATE

- Step 0 done: the start is whole, gate B ran with 71 passed and 13 known failures, 2026-12-31. Next: step 1, the patch.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the three tasks before. SDMTrellisVulkan_LOG.md STATE starts with DONE.
- Gate B at step 0: 71 passed, 13 failed, the known failures listed in the step-0 entry. runProcessorDSD512 is among them, as the spec says; the step-1 patch must make it pass.
- Not run: MSVC, AMD, Intel, the player.

## Entries

### Step 0 - the start (2026-12-31)

- Checks: branch origin/vulkan_fft_sdmtrellis_1 (the sandbox name for the task branch), git status --short prints nothing, SDMTrellisVulkan_LOG.md STATE starts with DONE (that task finished at b87642f); source/engine/PCMToDSDTrellisVulkan_start/wiring.patch is there; source/player/src/Main.cxx calls omegaVulkanPrepareShaders (line 255) and omegaVulkanFinishShaders (line 314).
- Gate B, the count before the patch: 71 passed, 13 failed. The failures: PCMToDSDTrellis.runCodecOnTrellis_DSD512_CUDA, runCodecOnTrellis_DSD64_CPU, sineResidual_44k1_DSD1024_CUDA, sineResidual_48k_DSD1024_CUDA, sineResidual_192k_DSD1024_CUDA, sineResidual_96k_DSD1024_CUDA, failure_CPU; PCM2DSDProcessor.partHandlingNoGapsDSD256, partHandlingGapsDSD256, runProcessorDSD64_192kHz_ContinuousParts, runProcessorDSD512, runProcessorDSD64_192kHz; PCMUpscale.DSD64_CUDA.
- The DSD1024 CUDA and the runProcessorDSD512 failures fit what the CUDA task left: this 8 GB card cannot run the long CUDA passes at DSD1024 (4.5 and 9 GiB nominal), and runProcessorDSD512 has too little audio for the long passes, as the spec says; the step-1 patch gives it more. failure_CPU is a hair over its limit: -74.72 dB against -75.0, the CPU modulator's own rounding on this machine.
- Learned: the start is whole and gate B's known failures are recorded; step 1 must bring the count to 12 with runProcessorDSD512 passing.