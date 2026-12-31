# Log: the fastest shader design for the Vulkan FIR overlap-add (task spec FIRVulkanShaders.md)

## STATE

- Step 0 done (start checked), 2026-12-31. Next: step 1, the measuring.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the FIRVulkanConv task.
- Gate counts: A 22/22, D 20 of 20 runs "PASSED ] 2 tests", on the Release build of FIRVulkanConv step 6 (f954983); B and C not run yet, they come with the changes.
- Best version: none yet - step 1 has not run. Its two "all" times (6 stages batch 8, 10 stages batch 2) and the count of iterations without improvement come here.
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