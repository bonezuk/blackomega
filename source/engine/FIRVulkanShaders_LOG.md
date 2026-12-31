# Log: the fastest shader design for the Vulkan FIR overlap-add (task spec FIRVulkanShaders.md)

## STATE

- Iteration 4 done (the vec4 overlap shader, no improvement: the kernel is bandwidth-bound), 2026-12-31. Next: step 2 continues, iteration 5: pick the idea with the largest expected gain from the ideas list (spec lines 162 to 190); of the list, "G interleaved so each lane reads one vec4" (line 181) and the first-step-of-the-inverse idea (line 165) are untried.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (8 GB), driver 620.85.02, Vulkan 1.4.357 via the NVIDIA ICD, GCC 15.2.0, CMake 4.2.3, validation layers 1.4.341.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists), as in the FIRVulkanConv task.
- Gate counts: A 22/22 and D 20 of 20 after iteration 3; C 22/22 with the validation layer, nothing printed for SYNC-HAZARD or VUID; B not run in this task yet, it comes with step 4.
- Best version: iteration 3, the split inverse chosen by N, copied to build/vkshader/best. Its two "all" times (the two compare.sh runs): 0.0564 and 0.0564 ms at 6 stages batch 8, 1.0477 and 1.0483 ms at 10 stages batch 2. Iterations in a row without improvement: 1.
- Not run: MSVC, AMD, Intel.

## Iterations

| n | idea | all ratio 6st b8 | all ratio 10st b2 | result | commit |
|---|------|------------------|-------------------|--------|--------|
| 1 | complex transforms: N/4-point complex forward with zero padding, firOctaveMultiply, N/2-point in-place inverse | 1.308, 1.309 | 1.338, 1.338 | improved | "FIR Vulkan shaders iteration 1: complex transforms, improved" |
| 2 | the barrier after each VkFFTAppend removed, VkFFT ends with one of its own | 1.000, 1.000 | 1.000, 1.000 | no improvement | "FIR Vulkan shaders iteration 2: barriers after VkFFTAppend, no improvement" |
| 3 | the complex inverse split by N: one Q-point plan run twice over the A and B halves from N = 524288 up, the N/2-point in-place plan below | 0.9965, 0.9965 | 1.0853, 1.0850 | improved | "FIR Vulkan shaders iteration 3: the inverse split by N, improved" |
| 4 | firOverlapAddComplex.comp as vec4: four samples per lane, one contiguous vec4 store, dispatch width L / 4 | 1.0000, 1.0000 | 1.0012, 1.0014 | no improvement | "FIR Vulkan shaders iteration 4: vec4 overlap, no improvement" |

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

### Iteration 1 - complex transforms (2026-12-31)

- redesign.patch applied with --3way, cleanly; firOctaveMultiply.comp git mv'd to resource/vulkan and added to engine.qrc; c_vulkanShaderVersion raised to "BlackOmega Vulkan shaders 2, VkFFT 1.3.4". Built, 32 targets.
- Gate A failed at first: freesItsMemory, late == early + exactly 2 MiB, the step 2 FIRVulkanConv signature. Cause: the complex forward and inverse plans were made with firVulkanMakeFFT directly, past the plan pool, and Free gave back only r2c, r2cHalf and c2r, so the test's 40 filters made and destroyed 80 plans and the driver kept growing.
- Fix 1 of 1: the pool key took noIn (tuple<int, int, bool, int>), FIRVulkanFFT got cacheNoIn, firVulkanTakeFFT takes noIn, the complex plans go through TakeFFT, and Free gives forward and inverse back. Gate A then 22/22 with late == early exactly (65.70 MB), gate D 20 of 20.
- compare.sh twice against build/vkshader/best: all ratios 1.3078 and 1.3085 (6st b8, 9 of 9 wins each) and 1.3378 and 1.3377 (10st b2, 9 of 9 each); ours 1.41 and 1.21. An improvement by the rule: both ratios at least 1.01 with 8 of 9 wins, the other never below 0.995. On the Mac the same design gave 1.35 and 1.29.
- Gate C: 22/22, no line with SYNC-HAZARD or VUID. The build copied to build/vkshader/best, ldd shows its own libengine.so there.
- The real path stays for plain mode and N not a power of 2, so no shader or plan was deleted; firVulkanIsComplex was not widened.
- Learned: a pooled plan's key must hold every configuration input the sizes depend on, noIn here; the exactly-2-MiB signature means plan churn, so look at who makes and destroys plans before looking at buffers.

### Iteration 2 - the barriers after VkFFTAppend (2026-12-31)

- Idea from the spec's list: VkFFT seems to end with a barrier of its own, so the omegaVulkanBarrier after each VkFFTAppend may be one too many. Read the VkFFT source (build/.../_deps/vkfft-src/vkFFT/vkFFT/vkFFT_AppManagement/vkFFT_RunApp.h): every dispatch of VkFFTAppend is followed by VkFFTSync, which is a COMPUTE to COMPUTE barrier with SHADER_WRITE to SHADER_READ|WRITE, the last dispatch included; ours is COMPUTE|TRANSFER and a superset of it. So both barriers were indeed redundant; the run has no transfer commands of its own.
- Removed both, gates A 22/22 and D 20 of 20 passed. compare.sh twice: all ratios 1.0000 and 1.0000 (6st b8) and 1.0004 and 1.0004 (10st b2), wins 3 to 7 of 9. No improvement: the barrier after an append costs nothing, because VkFFT's own last barrier has already drained the pipeline.
- Diff kept as build/vkshader/v2.diff, the cxx restored, git status clean but the log.
- Learned: a barrier that only repeats what the previous library already did is free to remove but also free to keep; it is not a source of time here. The times are in the dispatches, not in the ordering.

### Iteration 3 - the split inverse, chosen by N (2026-12-31)

- Idea from the spec's list, with the choice by data->N of line 122: the N/2-point inverse of the complex path becomes two Q-point inverse plans over the A and B halves of the product, A[k] = V[k] + V[k + Q] and B[k] = (V[k] - V[k + Q]) exp(i pi k / Q), read at the offsets 0 and Q complex points of each block's region (specifyOffsetsAtLaunch, one plan, two appends).
- Run everywhere at first: gates A 22/22 and D 20 of 20 after one fix, but compare.sh gave all ratios 0.9706 and 0.9723 at 6 stages batch 8, below the 0.995 floor, and 1.0711 and 1.0716 at 10 stages: the extra dispatch loses about 3 % at the small sizes and wins about 7 % at the large ones. The per-stage times show 87 % of the inverse time sits at N >= 524288, so the split was kept only there: c_firSplitInverseN = 524288 in the cxx, the same number in the shader, the plan pool key took the split flag, omegaVulkanRemakeFFT accepts the 6-part key, firOctaveMultiply.comp writes A/B above it and the natural order below, firOverlapAddComplex.comp reads the split layout, and the overlap shader is chosen with the plans.
- Fix 1 of 1, in the everywhere version: the mirror bin B at Q - k used -conj(w^k) instead of -w^k = exp(i pi (Q - k) / Q); gate A went 15 of 22 to 22 of 22.
- The GLSL cache is keyed by the shader text and the full-path plan keys and configuration did not change, so the number needed no further raise: c_vulkanShaderVersion was already raised to 3 earlier in this iteration, for the split plans' key and configuration.
- Gates: optimised-build check passed, A 22/22, D 20 of 20. compare.sh twice against build/vkshader/best: all ratios 0.9965 and 0.9965 (6st b8, wins 0 of 9) and 1.0853 and 1.0850 (10st b2, 9 of 9 each); ours 0.9877 and 0.9981. An improvement by the rule: one ratio at least 1.01 with 8 of 9 wins, the other not below 0.995.
- Gate C: 22/22, no line with SYNC-HAZARD or VUID. The build copied to build/vkshader/best, ldd shows its own libengine.so there. Nothing became unused: both inverse paths and both overlap shaders are used, so nothing was deleted.
- Learned: the split inverse is worth its extra dispatch only where the transform is large; at the small sizes the uniform branch in the multiply shader costs about 0.3 % (6st b8 all 0.9965, above the floor but the one number to watch).

### Iteration 4 - the vec4 overlap shader (2026-12-31)

- Ruled out before implementing, by inspection: disableReorderFourStep (the spec conditions it on the FFTs of the largest L taking most of the time; the largest stage's forward + inverse is only about 31 % of the 10b2 chain and about 33 % at 6b8, not "most", and it would need VkFFT's four-step permutation reproduced in GLSL), and the VkFFT configuration knobs (it already sets coalescedMemory 32, useLUT 1 and useLUT_4step 1 for NVIDIA, and swapTo2/3Stage4Step never trigger for our sizes).
- Idea implemented: firOverlapAddComplex.comp makes four samples per lane, 4j .. 4j + 3 = A[j].x, A[j].y, B[j].x and B[j].y, with one contiguous vec4 store and the dispatch width L / 256 groups of 256 lanes over L / 4 lanes; no per-sample choice between the A and B halves and no lane on a different path from its neighbours. L is a multiple of 4 on the complex path. Chosen over the G-interleave idea because the overlap is 13 to 14 % of the 10b2 chain; an expected about 4 % was the basis.
- Bug found on the way, and it is the one to remember: gate A failed 21 of 22, largeSizes with maxErr 1.52, about the size of the signal. A standalone program against libengine (L = 524288, M = 524289, three single-block calls) reproduced it: call 0 exact, calls 1 and 2 wrong by exactly tailIn. The tail is written to tailOut with the gain already applied, as in the shader before, but the rewritten shader added tailIn to the block too after multiplying by p.gain, so the octave upscale's gain of 2 landed twice on every carried sample. The shader before added tailIn as it was. Fixed by adding tailIn without the gain; the standalone program then gave 0 bad samples on all three calls.
- Gates after the fix: optimised-build check passed, A 22/22, D 20 of 20.
- compare.sh twice against build/vkshader/best: all ratios 1.0000 and 1.0000 (6st b8, wins 1 of 9 and 0 of 9; 6b8 never splits, so it is untouched, as expected) and 1.0012 and 1.0014 (10st b2, 9 of 9 and 8 of 9). Not an improvement by the rule: the 10st b2 ratio is far below 1.01, the win count only shows the 0.1 % is real and not noise.
- Learned: the overlap kernel is bandwidth-bound, not instruction-bound. vec4 moves the same bytes, N floats read and L floats written, with fewer memory instructions, and the time does not move (about 0.1 %). The expected 4 % assumed the per-sample A/B choice and the scalar store were the cost; they are not. vec4 only pays when it moves fewer bytes, which this shader cannot do: the y layout is fixed by the inverse transform's output. The same reasoning applies to any further vec4 idea on the overlap; what is left there is removing work or bytes, not widening the access.
- The diff is kept as build/vkshader/v4.diff; both files were restored, the committed build is unchanged (still iteration 3, 5c3f3e8).