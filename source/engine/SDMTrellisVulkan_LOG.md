# Log: the block trellis on the GPU with Vulkan (task spec SDMTrellisVulkan.md)

## STATE

- Step 4 done (the kept shaders: cold 712 ms, kept 268 and 230 ms, 0.38 and 0.32 of the cold, under the half the spec asks; the keep files written by OmegaVulkanShaders.prepare as the spec says), 2026-12-31. Next: step 5 — the optimised-build check, the speed_* tables as version A, and the copy in build/vksdm/best.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the two FIR tasks.
- Gate counts: B 22/22 at step 0 and step 2; A1 40/40 and A2 21/21 and D 20 of 20 at step 2; C 43/43 clean at step 3, proven on by the barrier removal.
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

### Step 2 - right results on the GPU (2026-12-31)

- A1 40/40 on the first run; A2 21/21; B 22/22; D 20 of 20, every run "PASSED ] 16 tests". Nothing had to be fixed.
- The "CPU vs Vulkan" lines, runBlockTrellis: DSD64 16 paths first difference at bit 41, at most -101.1 dB in the audio band; 32 paths -101.5. DSD128 16 paths bit 77, -146.4; 32 paths bit 63, -145.7. DSD256 -166.0 / -165.9; DSD512 -168.9 / -169.1; DSD1024 -170.9 / -170.0. The Mac's are at most -101 dB (DSD64) and -146 dB (DSD128): this machine matches. The bits differ from some point on because the CPU computes the filter in a different order, as the spec says.
- Unstable at level 1.1: 16 paths CPU 18 of 173, Vulkan 79 of 692; 32 paths CPU 12 of 173, Vulkan 50 of 692. The Mac's: 24 of 173 and 79 of 692 (16 paths), 9 of 173 and 34 of 692 (32). The Vulkan 16-path figure is the same as the Mac's; the CPU figures differ because the modulator goes unstable on the CPU too and the two machines round differently.
- 20kHz band error: Vulkan -107.5 dB, CPU -107.4 (16 paths); -107.3 / -107.6 (32). Whole pipeline: DSD64 -86.0 / -85.8, DSD256 -110.9 / -113.8.
- Stopped runs: after 20 ms ended 33 ms later, after 150 ms 29 ms later, after 400 ms 27 ms later — the Mac's worst is within 53 ms. A stoppable run takes 503 ms, a non-stoppable 502 ms.
- Memory during the trellis tests: early 155.53 MB, during 172.90 MB, late 155.53 MB — the whole-run tests stay well inside the 8 GB card, unlike the CUDA task's DSD512 and DSD1024 runBlockTrellis.

### Step 3 - the validation layer (2026-12-31)

- build/vksdm/set/vk_layer_settings.txt as the spec gives it. Gate C on the step-2 build: 43 tests passed (the A1 filter minus the exclusions plus the findSplice tests), and nothing for SYNC-HAZARD or VUID — no message to fix, so nothing to commit before the proof.
- The proof: the omegaVulkanBarrier(commands) at the end of SDMVulkanBlockData::toDevice commented out, rebuilt, gate C again: 221 SYNC-HAZARD-READ-AFTER-WRITE and 85 SYNC-HAZARD-WRITE-AFTER-WRITE, and five tests failing with it (calcFirstIntegratorDSD128, packBytesLSB, packBytesMSB, packByBlock, inputFromFreedFilter among them) — the race is real, not only reported. Far more than the Mac's 8: this driver's syncval sees more of the same hazard.
- git restore of the file, rebuilt, gate C again: 43/43, nothing printed. The settings file is read.

### Step 4 - the kept shaders (2026-12-31)

- The keep folder is ~/.config/Tiger-Eye-Test/vulkan (printed by OmegaVulkanShaders.speed_start), warm from the FIR tasks when this step began.
- Run 1 with shaders-*.bin and driver-*.bin deleted and __GL_SHADER_DISK_CACHE=0: BENCH start trellis_ms=712. Runs 2 and 3 with nothing deleted: 706 and 655 — no better, because nothing had written the files: with the driver disk cache off the trellis start alone saves nothing, as the spec says.
- OmegaVulkanShaders.prepare once after: it wrote driver-10de-1e81.bin (287015 B) and shaders-10de-1e81.bin (268719 B).
- With everything kept, twice: 268 and 230 ms — 0.38 and 0.32 of the first 712, less than the half the spec asks. The Mac's figures: 0.127 s, then 0.021 s twice; this machine's CPU is older, so both ends are slower, the ratio is what counts.