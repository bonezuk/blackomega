# Log: the fastest shader design for the Vulkan FIR overlap-add (task spec FIRVulkanShaders.md)

## STATE

- Step 1 done (the measuring), 2026-12-31. Next: step 2, the iterations; iteration 1 is given with its code (complex transforms).
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the FIRVulkanConv task.
- Gate counts: A 22/22 and D 20 of 20 after the step 1 change; B and C not run yet, they come with the changes.
- Best version: the step 1 measuring build, copied to build/vkshader/best. Its two "all" times (medians of the self-comparison): 0.0736 ms at 6 stages batch 8 and 1.5211 ms at 10 stages batch 2. Iterations in a row without improvement: 0.
- Not run: MSVC, AMD, Intel.

## Iterations

| n | idea | all ratio 6st b8 | all ratio 10st b2 | result | commit |
|---|------|------------------|-------------------|--------|--------|

## Entries

### Step 0 - the start (2026-12-31)

- Checks of the spec's step 0: branch origin/vulkan_fft_sdmtrellis_1 (the sandbox name for vulkan_fft_sdmtrellis_1), git status clean, FIRVulkanConv_LOG.md STATE starts with DONE (that task finished at f954983); FIRVulkanShaders_start/ holds compare.sh, timing.patch, redesign.patch, firOctaveMultiply.comp and FIRVulkanShaderSpeedTest.cxx; the Release build is up to date (ninja: no work to do).
- Gate A 22/22 on it. Gate D: 20 runs of octaveSizes and chainOnDevice, all 20 say "PASSED ] 2 tests". One failure in 20 would be a failure; there were none, and nothing was rerun for a pass.
- FIRVulkanConv step 5 read so nothing is tried twice: there, the compute-only queue family, group 64 and 128 for all shaders together with local_size_x, coalescedMemory 32/64/128, useLUT=0 and the removal of the trailing overlap barrier were each tried and rejected. Group sizes for each shader on its own, an idea of this task, were not tried there: there the group changed for all shaders at once.
- Learned: compare.sh gives each folder its own XDG_CONFIG_HOME, so the kept shaders of A and B never mix; the two "all" ratios are stages=6 batch=8 and stages=10 batch=2, medians of 9 AB/BA pairs.

### Step 1 - the measuring (2026-12-31)

- 1: timing.patch applied with --3way, cleanly to the header and the cxx: firVulkanRun had moved since the patch was made but FIRVulkanConv step 2 changed firVulkanPlanSet, not its body, so no conflict. FIRVulkanShaderSpeedTest.cxx git mv'd to source/engine/test/ and added to the Vulkan tests in source/test/CMakeLists.txt. Configured (the CMakeLists changed) and built, 33/33.
- 2: optimised-build check passed first. One run of FIRVulkanShaderSpeed.speed_stages, ms per block: 6 stages batch 8 all=0.0789 ours=0.0238, pack 0.0076 forward 0.0187 multiply 0.0083 inverse 0.0363 overlap 0.0079; 10 stages batch 2 all=1.5655 ours=0.4389, pack 0.0709 forward 0.3625 multiply 0.2133 inverse 0.7648 overlap 0.1548. VkFFT is 70 to 72 % of the chain and the inverse transform is the largest single part (49 % of the 10-stage all); the L=2097152 stage alone is about half of every part.
- 3: the build copied to build/vkshader/best, 3 folders below the root; ldd shows its own libengine.so there, so no LD_PRELOAD is needed in compare.sh.
- 4: self-comparison on the first try: all ratios 1.0000 (6st b8) and 1.0001 (10st b2), within 0.995 to 1.005. The pair medians are the baseline: 0.0736 and 1.5211 ms.
- 5: gates A 22/22 and D 20 of 20 pass on the new build; the timestamps cost nothing unless a test calls GPUTimes.
- Learned: the 10-stage chain is dominated by its largest stages, so an iteration must be judged by the medians over all 9 pairs, not by one run.