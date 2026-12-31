# Log: the block trellis on the GPU with Vulkan (task spec SDMTrellisVulkan.md)

## STATE

- Step 1 done (files in place, wiring applied, qrc and CMakeLists wired, Release build clean, gate B 22/22), 2026-12-31. Two commits: ab62934 the renames and this log, 5f63184 the wiring — the wiring edits were made after the renames were staged and only git add of the log ran before the first commit; AGENTS.md forbids amend, so the wiring went in as its own commit. Next: step 2 — run gate A1 and fix what fails, then A2.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the two FIR tasks.
- Gate counts: B 22/22 at step 0. A1 (40), A2 (21), C and D come with step 2.
- L: not yet, it comes with step 5. Best version: none yet, version A of step 5 starts it. Iterations in a row without improvement: 0.
- Not run: MSVC, AMD, Intel.

## Iterations

| n | idea | ratio 16 paths | ratio 32 paths | result | commit |
|---|------|----------------|----------------|--------|--------|

## Entries

### Step 0 - the start (2026-12-31)

- Checks: branch origin/vulkan_fft_sdmtrellis_1 (the sandbox name for the task branch), git status --short prints nothing, FIRVulkanShaders_LOG.md STATE starts with DONE (that task finished at c388c07); SDMTrellisVulkan_start/ holds compare.sh, wiring.patch and the folders candidates, inc, resource, src and test; the Release build is up to date (ninja: no work to do); gate B 22/22.
- The CUDA trellis's final speeds (SDMTrellisCUDA_SM75_LOG.md): Low 368.9M and High 167.4M DSD/sec (DSD256 V2, 32 and 64 lanes), version 1 was 344.4M and 156.1M. What the CUDA iterations taught about this GPU: the half-a-row-per-lane MMA design improved 1.0710 and 1.0711 (7 of 7 both), while taking s[3] from cState instead of a shuffle (0.9744, 0.9774), nStateA via shuffle instead of a matrix read-back (1.0193, 1.0017, real +1.4 % but below the bar) and the cost straight from the old states (0.9989, 1.0000) all did not: shuffles and shared-memory reads are much alike in cost here, and the harness's median spread is under 0.2 %, so a 2 % bar is meaningful.
- The CUDA task's memory facts for this 8 GB card: DSD512 and DSD1024 runBlockTrellis cannot run here (4.5 and 9 GiB nominal); this task's gate A2 compares whole runs against the CPU and must watch its memory the same way.
- From FIRVulkanShaders: the FIR chain is bandwidth-bound at about 90 % of peak, the speed noise is 2 to 5 % per run and only compare.sh medians of pairs decide, and the first run after new shaders or plans is inflated by the cold cache (compare.sh warms up twice, so its medians are warm).
- Learned: the start is whole and the two predecessor tasks left their machine facts in their logs; the trellis task starts with a clean tree, a warm build and known gates.

### Step 1 - files in place and build (2026-12-31)

- git mv of the 15 files (inc, src, test, resource/vulkan) into place; the start folder keeps candidates/ and wiring.patch.
- wiring.patch: its OmegaVulkanCommon.h and FIRConvolutionAddOverlapVulkan.cxx hunks no longer applied (the FIR file moved in the FIRVulkanShaders iterations, the header gained the OMEGA_VULKAN_HIDDEN block), so those two were applied by hand at the same places; the OmegaVulkanCommon.cxx and OmegaVulkanShaders.cxx hunks applied clean with git apply. The FIR corrections are in: omegaVulkanCopyFIROutput, and the free-wait correction (a filter whose output another filter still reads is no longer freed too early: firVulkanRun now stamps deviceIn's lastNumber).
- engine.qrc: the 11 sdm files added under /vulkan; source/test/CMakeLists.txt: SDMTrellisVulkanTest.cxx added to the Vulkan tests.
- Configure (new .cxx), Release build: exit 0, no new warnings — only the 24 pre-existing nvlink librt/libpthread/libdl ones.
- Gate B 22/22 (OmegaVulkan* and FIRConvolutionAddOverlapVulkan, no speed).