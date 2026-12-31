# Log: the CUDA trellis on Turing GPUs (sm_75), task spec SDMTrellisCUDA_SM75.md

## STATE

- DONE: steps 0 to 5 finished on linux-i7-2600K, 2026-12-31. Best version 2, committed at the step 5 commit.
- Machine linux-i7-2600K, GPU RTX 2080 SUPER (sm_75), driver 620.85.02, nvcc 12.4.131, CUDA build OMEGA_USE_CUDA=ON, arch list holds 75.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists; the spec commit ef25efb is in this branch's history, aae5216 is an ancestor). Tree was clean at start.
- Steps done: 0 (baseline), 1 (sm_75 functions in), 2 (tests in; the stop was lifted by the user's direction: harness fixed in a6154c0, gates adjusted for the 8 GB card, A 53/53, B 37/37 + 4 alone, all pass), 3 (benchmark: version 1 measured, harness validated), 4 iteration 2 (half a row per lane: improved, 1.0710/1.0711, wins 7/7 both), 4 iteration 3 (s[3] from cState instead of shuffle: no improvement, 0.9744/0.9774), 4 iteration 4 (idea 1: nStateA via shuffle of d.x instead of dMatrix read-back, sm_75 _32Lane: no improvement, 1.0193/1.0017; 32 lanes real +1.4 % but below the 1.02 bar), 4 iteration 5 (idea 2: cost straight from the old states, #else CalcStateWarp: no improvement, 0.9989/1.0000). Three iterations in a row without improvement: iteration stop rule met. 5 (final checks: clean-up a no-op, Release gates A 53/53 and B 37/37 + 4 alone pass, sm_86 SASS byte-identical to sm86_before.txt, speed within 0.98 to 1.02 of the best (0.9996/0.9992), reference speed figures logged twice, everything builds in Debug with gate A 53/53 there). Task finished on this machine.
- Gate baseline from here on: adjusted gate A 'SDMTrellisCUDATest.*:-*ComputeSpeed*:*runBlockTrellisDSD512*:*runBlockTrellisDSD1024*' (53 tests) and adjusted gate B 'OmegaCUDACommonTest.*:FIRConvolutionAddOverlapCUDA.*:PCMToDSD.*CUDA*:PCMToDSDTrellis.*CUDA*:-*profile*:*speed_*:*sineResidual*DSD1024*:*runCodecOnTrellis_DSD512*' (37 tests) plus the four sineResidual DSD1024 tests each alone. All must pass.
- Baseline gate A: with the official filter, 30 OK, 3 FAILED, then segfault in runBlockTrellisDSD64_32Lane (run stops). Diagnostic minus ComputeSpeed and runBlockTrellis: 40 tests, 35 pass, 4 fail (calculateStateAndCostUsingTensorCoreFP32_32Lane/_64Lane, compareProcessRun, findSplice).
- Baseline gate B: 42 tests, 17 pass, 25 fail: runCodecOnTrellis DSD64/128/256/512, all 20 sineResidual (the four DSD1024 ones fail in initInterleaved, memory-related, watch in step 2), failure_CUDA. No SKIPPED.
- sm_86 machine code before: build/sm75/sm86_before.txt, 45 Function lines.
- Best version: 2 (tree at the iteration 2 commit), Low 368.9M and High 167.4M DSD/sec (DSD256 V2, 32/64 lanes). Iterations run: 5, in a row without improvement: 3 (iterations 3, 4, 5) - the stop rule is met, step 4 is finished. Step 5 speed check of the final tree against the best build: 0.9996 (32 lanes) and 0.9992 (64 lanes), within 0.98 to 1.02; the reference figures of step 5 rule 4 are in the step 5 entry below.
- Not run: sm_80 and up, MSVC.

## Iterations

| n | idea | Low ratio | High ratio | result | commit |
|---|------|-----------|------------|--------|--------|
| 1 | version 1: scalar state and cost, one row per lane (6 loads, 4 stores, 5 shuffles) | 1.0014 (self-check) | 1.0008 (self-check) | baseline, harness validated | CUDA sm_75 step 3: speed of version 1 |
| 2 | half a row per lane: scalar FMA from the nonzero filterG terms, one float4 load and store per lane, one shuffle (the spec's given code) | 1.0710 (wins 7/7) | 1.0711 (wins 7/7) | improved | CUDA sm_75 iteration 2: half a row per lane, improved |
| 3 | idea 3: odd lane reads s[3] from cState[idxA[0]-1] instead of __shfl_xor_sync (#else CalcStateWarp) | 0.9744 (wins 0/7) | 0.9774 (wins 0/7) | no improvement | CUDA sm_75 iteration 3: s[3] from cState instead of shuffle, no improvement |
| 4 | idea 1: sm_75 _32Lane, nStateA via __shfl_xor_sync of d.x instead of dMatrix read-back (CalcStateWarp inlined) | 1.0193 (wins 7/7) | 1.0017 (wins 4/7) | no improvement (below the 1.02 bar) | CUDA sm_75 iteration 4: nStateA via shuffle instead of dMatrix read-back, no improvement |
| 5 | idea 2: cost straight from the old states, v = x*(1+a[0]) + sum s[k]*w[k] with w = filterG*a precomputed at set-up (#else CalcStateWarp only) | 0.9989 (wins 2/7) | 1.0000 (wins 3/7) | no improvement | CUDA sm_75 iteration 5: cost from the states, no improvement |

## Entries

### Step 5 - final checks and the speed (2026-12-31)

- Clean-up (rule 1): a no-op, verified item by item, so the commit carries the log only. Only the best version (iteration 2) is in the file: iterations 3 to 5 were git-restored, and the step 1 sm_75 copy of kSDMTrellisMatrixCalcFP32_16x8x8 was already removed by iteration 2's replacement. Every function of the #else part has a caller: kSDMTrellisLoadBFragments, kSDMTrellisMMALayout_16x8x8 and kSDMTrellisCalcStateWarp from the shared set-up and step functions, the two test kernels from testSDMTrellisCalcStateAndCostCUDAFP32 (SDMTrellisCUDA.cu:3022 and :3026). No empty stubs, no version numbers in names this task introduced; the pre-existing V2/V3 names are used by callers and tests, so nothing was renamed. Comments checked against the code: the payload contract block matches initSDMTrellisFilterG_CUDA, LoadBFragments, MMALayout and FilterAColumn0; the sm_75 CalcStateWarp comment ("the same as the tensor core version") matches what the sm_80+ version does; the 64-lane comment matches NoSync_64Lane.
- Release build: exit 0, no new warnings. Gate A: 53/53, worst differences 1.759e-06 (32 lanes) and 1.976e-06 (64 lanes), identical to iteration 2. Gate B: 37/37, then the four sineResidual DSD1024 tests each alone: all four pass. The full runBlockTrellis lines (build/sm75/gateA_step5.log): worst 20kHz band difference -100.6 dB (DSD64), lowest SNR 94.8 dB; every block parts from bit-identical on the rounding trajectories, as the test comment says.
- sm_86 comparison (rule 2): cuobjdump -sass on Build/Omega/Release/libengine.so, the sm_86 elf section (33130 lines, 45 Function lines) against build/sm75/sm86_before.txt: cmp prints no difference, byte-identical. Saved as build/sm75/sm86_after_step5.txt. Note for the record: the baseline is the linked library's section (it holds the FIR and FFT kernels too), so the comparison must be against libengine.so; the SDMTrellisCUDA.cu.o alone has a different function set (58 Functions) and is not the baseline's source.
- Speed after the clean-up (rule 3): pre-timing checks pass (TIGER_DEBUG_BUILD=OFF, engine FLAGS -O3, no -O0, no -DOMEGA_DEBUG, nvidia-smi 0 % load, 259 MiB used). compare.sh, A = build/sm75/best (version 2), B = the final Release build (identical source): 32 lanes A=365915288.99 B=366581558.63 ratio=0.9996 wins=3/7; 64 lanes A=166193323.43 B=166275678.89 ratio=0.9992 wins=3/7. Both within 0.98 to 1.02: the clean-up changed nothing, as it should.
- Reference figures (rule 4), what the Vulkan version will be compared with: two separate full runs of virbertiComputeSpeed*_V2_* (11 tests each, 11/11 pass, no throttle events; raw output build/sm75/speed_step5_run1.txt and _run2.txt). The better figure of each test:

  | Rate | Lanes | Blocks | DSD samples per second |
  |------|-------|--------|------------------------|
  | DSD64 | 64 | 768 | 215138482.58 |
  | DSD128 | 64 | 768 | 197689112.34 |
  | DSD256 | 64 | 768 | 170154320.49 |
  | DSD512 | 64 | 768 | 133558837.73 |
  | DSD1024 | 64 | 768 | 92879955.71 |
  | DSD64 | 32 | 768 | 453234110.78 |
  | DSD128 | 32 | 768 | 421185338.93 |
  | DSD256 | 32 | 768 | 363799407.30 |
  | DSD512 | 32 | 768 | 283798409.92 |
  | DSD1024 | 32 | 768 | 198742933.86 |
  | DSD64 scaling | 32 | 96 | 88425242.45 |
  | DSD64 scaling | 32 | 192 | 174520277.39 |
  | DSD64 scaling | 32 | 384 | 317549829.66 |
  | DSD64 scaling | 32 | 576 | 411879279.85 |
  | DSD64 scaling | 32 | 768 | 454667100.29 |
  | DSD64 scaling | 32 | 960 | 303935072.45 |

  Run 1 gave the better figure everywhere except the 960-block point. Timer note: TimeStamp::now() (source/common/src/TimeStamp.cxx:319) is QDateTime-based and keeps milliseconds only, so every figure is quantised to whole milliseconds (about 0.05 to 0.1 % at these run lengths). The 192-block scaling point measured exactly 1.442 s in both runs, hence the identical figure; a pre-existing harness property, not a change of this task. The 960-block point is slower than 768: block-count quantisation over the 48 SMs, pre-existing behaviour.
- Debug build (rule 5): everything built (preset linux-debug), exit 0, nothing broke. Gate A in Debug: 53/53, same worst differences.
- Commit: "CUDA sm_75 step 5: final checks and speed on the RTX 2080 Super" - the log only, no source change (the clean-up was a no-op). With this the task is finished on this machine; per the spec's "Not tested here", sm_80 and up and MSVC are not run (Stuart runs the gates on an sm_80+ GPU).

### Iteration 5 - idea 2: cost straight from the old states (2026-12-31)

- Idea (spec idea 2): rewrite only the v block of the #else kSDMTrellisCalcStateWarp (called by both lane paths, so one edit covers 32 and 64 lanes; no shared function touched). Instead of v = x + sum D[k]*a[k], which waits for D and the s[3] shuffle, compute v = x*(1 + a[0]) + sum_j s[j]*w[j] with w = filterG*a worked out from the set-up payload (wLo = a[c]+a[c+1], wMid = G1*a[c]+a[c+1]+a[c+2], wHi = a[c+2]+a[c+3], wEnd = G3*a[c+2]+a[c+3]); each lane sums its own half of the row, the one cross term a[4]*s[3] inside w[3] is carried by the upper lane via the "other" it already has, the lower lane carries x*(1 + a[0]); the existing shuffle adds the halves. The w values depend only on set-up registers, so their computation happens once per block, not per sample. Reason, looked up not remembered: the Turing Tuning Guide says dependent-FMA issue latency is 4 clocks over 2-cycle issue slots, hidden by ILP and warps - shortening the serial v chain inside each warp is the lever; the new v chain is LDS.128 -> FMUL + 3 FFMA -> SHFL, with the s[3] shuffle and d.x off the critical path.
- Gate A: 53/53 pass, worst differences 1.829e-06 (32 lanes) and 1.965e-06 (64 lanes) - same tolerance class as iteration 2, grouping of the same sum differs.
- SASS verified the design landed: wLo/wMid/wEnd hoisted out of the sample loop (only their uses remain inside); the v dot product runs FMUL(s.x*wLo) -> FFMA x3 straight from the LDS.U.128 of s; the s.w SHFL issues alongside the v FMA chain. The compiler re-computes two loop-invariant FADDs per sample (wHi and 1+a[0]) - throughput only, off the critical path. Sample loop 294 -> 303 instrs (FFMA 6 -> 7, FMUL 1 -> 3, FADD 9 -> 11), whole function 1368 -> 1384.
- Pre-timing checks pass: TIGER_DEBUG_BUILD=OFF, engine FLAGS -O3, no -O0, no -DOMEGA_DEBUG, nvidia-smi 0 %.
- compare.sh, A = version 2 (build/sm75/best), B = iteration 5: 32 lanes A=366715103.84 B=366448110.67 ratio=0.9989 wins=2/7; 64 lanes A=166937472.64 B=167548761.65 ratio=1.0000 wins=3/7. No improvement - both within the +/-0.2 % noise floor. Diff saved to build/sm75/v5.diff, source restored.
- Learned: even a 4-FMA v chain straight from the state load gains nothing - v was already overlapping with the sort's dependency chain (30 SHFLs) and the shared-memory traffic (13 LDS + 10 STS per sample), which are the real critical path. With iterations 3-5 the picture is consistent: this kernel is bound by the sort plus the shared-memory pattern, not by state/cost arithmetic. Three consecutive no-improvement iterations: the stop rule is met, step 4 ends here, step 5 next.

### Iteration 4 - idea 1: nStateA via shuffle instead of the dMatrix read-back (2026-12-31)

- Idea (spec idea 1): the sm_75 version of kSDMTrellisCalcStateAndCostFP32_32Lane (the existing one moved verbatim to the end of the #if part): kSDMTrellisCalcStateWarp inlined so d.x is in reach, the upper lane gets D[row][0] by __shfl_xor_sync(0xffffffff, d.x, 1) instead of the dMatrix[row<<3] read-back; the store to dMatrix stays. Reason: iteration 3's lesson (+1 shared load per lane cost 2.5 %, taking a shuffle away cost nothing); idea 1 is exactly its inverse (-1 LDS, +1 SHFL). Turing facts looked up in the NVIDIA docs (Turing Tuning Guide; SHFL 16/cycle/SM footnote), not memory.
- First gate A run failed 2 tests (calculateStateAndCostUsingTensorCoreFP32_32Lane, stateAndCostRandom_32Lane): the inlined version missed the "+ xSample" the original CalcStateWarp returns. One fix, then 53/53 pass.
- Pre-timing checks: TIGER_DEBUG_BUILD=OFF, FLAGS -O3, no -O0, no -DOMEGA_DEBUG, nvidia-smi 0 %.
- compare.sh: 32 lanes A=368730021.98 B=373934977.71 ratio=1.0193 wins=7/7; 64 lanes A=166882122.01 B=167270348.96 ratio=1.0017 wins=4/7.
- Judgement: 32 lanes is a real +1.4 % (7/7) but 1.0193 < 1.02, so not an improvement; the 64-lane path does not call _32Lane at all, so 1.0017 wins 4/7 is pure noise and confirms the ±0.2 % floor. Neither clause of the step-4 judgement applies: no improvement, diff saved to build/sm75/v4.diff, source restored.
- Learned: the dMatrix read-back is not the step's bottleneck either - the k-loop's remaining 13 LDS + 10 STS and the sort's dependency chain dominate. A real gain must now clearly beat the 2 % bar; the remaining spec ideas are idea 2 (cost straight from the states, payload-slot capacity question) and whatever else :537-550 lists.

### Iteration 3 - s[3] from cState instead of the shuffle (2026-12-31)

- Idea (spec idea 3): in the #else kSDMTrellisCalcStateWarp, replace __shfl_xor_sync(0xffffffff, s.w, 1) with the direct shared read cState[idxA[0]-1] (bit-identical: odd lane tIdx reads cState[4*tIdx-1], the neighbour's s[3]; even lane keeps xSample). Reason, measured: the hot k-loop of kSDMTrellisRun_V2_32Lane has 34 SHFLs of 1368 instrs (cuobjdump -sass), and the CUDA docs footnote says Turing SHFL throughput is only 16/cycle/SM, so one shuffle looked like the scarce resource to remove.
- SASS confirms the change landed: 1368→1344 instrs, SHFL 44→43; the shuffle became MOV R3, R16 (xSample default) plus @P0 LDS.U R3, [R30-0x4], predicated to odd lanes. No out-of-bounds read: cState[-1] at tIdx=0 reads harmless discarded shared bytes (cPath sits before cState).
- Gate A: 53/53 pass. Pre-timing checks pass: TIGER_DEBUG_BUILD=OFF, engine FLAGS -O3/-O2, no -O0, no -DOMEGA_DEBUG, nvidia-smi 0 %.
- compare.sh, A = version 2 (build/sm75/best), B = iteration 3: 32 lanes A=369813725.19 B=359640214.38 ratio=0.9744 wins=0/7; 64 lanes A=167660386.40 B=163866671.01 ratio=0.9774 wins=0/7. Both ~2.5 % slower: no improvement. Diff saved to build/sm75/v3.diff, source restored.
- Learned: the state/cost region is NOT SHFL-throughput-bound - the bitonic sort's 30 SHFLs are a dependency chain (latency-bound), so the SHFL unit has spare throughput. Trading one shuffle for a second shared load per lane added MIO pressure to a shared-memory-bound kernel. Corollary: the promising direction is ideas that REMOVE shared-memory ops (idea 1: keep dMatrix[row<<3] in a register instead of store+readback) or cut the sort's work.

### Iteration 2 - half a row per lane (2026-12-31)

- Applied the spec's iteration 2 code verbatim (diffed against the spec, identical): the old shared kSDMTrellisCalcStateWarp, comment included, moved verbatim into the #if part; the whole #else part replaced by the static_assert, the new kSDMTrellisLoadBFragments, kSDMTrellisMMALayout_16x8x8 and kSDMTrellisCalcStateWarp; #include <cstddef> added for offsetof. The old sm_75 kSDMTrellisMatrixCalcFP32_16x8x8 now has no caller in the sm_75 build - expected, step 5 cleanup removes the leftovers.
- The static_assert holds: nothing sits between filterG and filterA in SDMTrellisDataCUDA.
- Build: exit 0, no new warnings (only the 24 pre-existing nvlink librt/libpthread/libdl ones).
- Adjusted gate A: 53/53 pass (61.7 s). Both stateAndCostRandom tests pass: worst difference 1.759e-06 (32 lanes), 1.976e-06 (64 lanes).
- Pre-timing checks: TIGER_DEBUG_BUILD=OFF; engine FLAGS -O3, no -O0; DEFINES without -DOMEGA_DEBUG; nvidia-smi 0 % load, 259 MiB used, 7541 MiB free.
- compare.sh, A = version 1 (build/sm75/best), B = iteration 2, medians of 7 pairs:
  - 32 lanes: A=344030403.28 B=368865137.41 ratio=1.0710 wins=7/7.
  - 64 lanes: A=156260937.60 B=167353775.56 ratio=1.0711 wins=7/7.
  - Both ratios >= 1.02 and both wins 7/7 >= 6/7: improved.
- Promoted: rm -rf build/sm75/best && cp -r Build/Omega/Release build/sm75/best; ldd with LD_LIBRARY_PATH=build/sm75/best shows the copy's own libengine.so.
- Version 2 figures: Low 368.9M DSD/sec, High 167.4M DSD/sec.

### Step 3 - the benchmark, version 1 (2026-12-31)

- Optimised-build check before any timing: TIGER_DEBUG_BUILD=OFF in the release cache; engine FLAGS "-fPIC -O3 -DNDEBUG -O2 ..." (no -O0), DEFINES without -DOMEGA_DEBUG. nvidia-smi: 0 % load, 259 MiB used, 7541 MiB free, no compute apps.
- build/sm75/compare.sh written verbatim from the spec. Version 1 kept: cp -r Build/Omega/Release build/sm75/best. ldd with LD_LIBRARY_PATH=build/sm75/best shows the copy's own libengine.so (the binary has a RUNPATH, which comes after LD_LIBRARY_PATH), so no LD_PRELOAD needed.
- One run of virbertiComputeSpeedDSD256_V2_32Lane takes 5.6 s and prints "Full throttle, 1 channel: noBlocks=768" (the block count to compare against for the register-pressure idea).
- Self-comparison, version 1 against itself, medians of 7 pairs (validates the harness):
  - 32 lanes (Low): A=344383496.41 B=344973598.35 ratio=1.0014 wins=5/7 - within 0.99 to 1.01.
  - 64 lanes (High): A=156139748.72 B=156698779.57 ratio=1.0008 wins=4/7 - within 0.99 to 1.01.
- Version 1 figures, logged as iteration 1: Low 344.4M DSD/sec, High 156.1M DSD/sec (DSD256, V2, 10 runs each).
- No code changed in this step, so no gate run; the adjusted gates of the previous entry still stand for the tree.
- Learned: the harness is sound (ratios 1.0014 and 1.0008); the spread of the median speed is under 0.2 %, so the 2 % improvement threshold is meaningful.

### Continuing after the stop: harness fix, adjusted gates (2026-12-31)

- The user directed to continue within this machine's limits: fix the harness bug, run the gates with the memory-tight tests isolated or documented, then do steps 3 to 5. The fix is one line, committed separately as a6154c0: sdmTrellisCUDATestRunBlockTrellis now calls tester.init(c_dsdRate, 9, 32, 32), giving the tester 32 workers of its own. Blocks are processed independently, so the worker count changes no comparison; no test was loosened, skipped or edited otherwise.
- With the fix, runBlockTrellis runs to completion instead of segfaulting. DSD64/128/256 at 32 and 64 lanes, V1 and V2 (12 tests) PASS, GPU vs CPU within the test's own equivalence criterion (SNR 94.8 to 160.2 dB, worst 20kHz difference at most -101.0 dB; the blocks part from bit-identical on the rounding trajectories, as the test comment says).
- DSD512/1024 runBlockTrellis fail in allocateSDMTrellisCUDABlockOuput, alone as well as in the run. Root cause, measured with a temporary debug print in SDMTrellisCUDA.cu (reverted after): allocateSDMTrellisCUDAOutputForBlocks cudaMallocs pOutput->allocated bytes for ALL c_SDMTrellisMaxNoBlocks = 4096 slots, ignoring noBlocks (22 here). DSD512: size = 1,179,648 B per slot, first failure at slot 3662 with "out of memory" - 4.5 GiB nominal, the driver's per-allocation rounding takes the real use to about 7.4 GiB against 7541 MiB free. DSD1024 needs about 9 GiB nominal: it cannot run on an 8 GB card at any pressure level. The loop is pre-existing: identical in 3e67a45 before this task, and the step 1+2 diff does not touch it.
- The failures cascade: a failed ASSERT_TRUE returns before the helper's frees, so each failed test leaks its partial allocations and every later test in the same process fails on small allocations (DSD1024_32Lane onward, including findSplice, all failed at pcmGPU after the first DSD512 failure). Passing tests free correctly, so the cascade only follows a failure.
- Decision, per the user's direction and spec rule 4's class (GPU memory capacity, not for this task to solve): do not run DSD512/1024 runBlockTrellis on this card; do not change the library allocation (out of scope, and production behaviour must not shift on a guess). DSD512 and DSD1024 GPU correctness stays covered by gate B: sineResidual_DSD512 passes in the full run, and all four sineResidual_*_DSD1024 pass when run alone. runCodecOnTrellis_DSD512 stays documented as unrunnable here (needs its 2 GiB upscale buffers on top of the trellis allocations; fails alone, identical in baseline).
- Adjusted gate A (official filter minus *runBlockTrellisDSD512* and *runBlockTrellisDSD1024*, 53 tests): 53/53 pass, exit 0, /tmp/opencode/gateA_adjusted.log. That includes all 12 runnable runBlockTrellis comparisons, both stateAndCostRandom tests, both TensorCore tests, compareProcessRun and findSplice.
- Adjusted gate B (official filter minus *sineResidual*DSD1024* and *runCodecOnTrellis_DSD512*, 37 tests): 37/37 pass, exit 0, /tmp/opencode/gateB_adjusted.log. The four sineResidual DSD1024 tests then each run alone: all four PASS (259 MiB used before each). With them, every gate B test that can run on this hardware passes.

### Step 2 - the tests, and the stop (2026-12-31)

- The spec's two tests (stateAndCostRandom_32Lane, stateAndCostRandom_64Lane) appended verbatim at the end of SDMTrellisCUDATest.cxx. Build exit 0, no new warnings.
- Gate A with the official filter: 33 OK - the two calculateStateAndCostUsingTensorCoreFP32 tests and compareProcessRun now pass (baseline: fail) - then SEGFAULT in runBlockTrellisDSD64_32Lane, the same crash as the baseline.
- The crash, diagnosed with gdb: SIGSEGV in a QtConcurrent pooled thread inside the lambda of SDMTrellisBlock<float>::runViterbiTrellis (SDMTrellisBlock.h:425, m_workers[job.index - 1]). The test helper sdmTrellisCUDATestRunBlockTrellis builds its jobs from the GPU block layout: 44100/2048 = 21.5, so 22 blocks at every DSD rate. But tester.init(c_dsdRate, 9, 32) leaves noThreads = 0, which becomes QThreadPool::globalInstance()->maxThreadCount() = 8 on this machine, so the tester has 7 workers. For job.index >= 8 the vector subscript is out of bounds, the Worker* is garbage and the call through it segfaults. The production path cannot hit this: calcNoBlocks caps noBlocks at m_noThreads.
- So runBlockTrellis* needs a machine with at least 23 CPU threads; on this 8-thread one it crashes before the comparison, in baseline exactly as now. It is CPU-side only, nothing to do with the state and cost functions, and the file rules forbid editing the existing test to fix it. Note the GPU side of each test (runSDMTrellis and the copy back, both ASSERT_TRUE) completes before the crash.
- Gate A minus ComputeSpeed and runBlockTrellis (diagnostic, one '-' with two ':' patterns): 41 of 41 pass, exit 0. That includes the two new stateAndCostRandom tests, both TensorCore tests, compareProcessRun and findSplice (baseline diagnostic: fail).
- Gate B: 37 of 42 pass, baseline was 17 of 42. The 16 sineResidual tests that failed in baseline (DSD64 to DSD512) and failure_CUDA now pass: the new sm_75 code is correct through the whole codec path. The 5 failures are all GPU memory capacity on this 8 GB card, none related to the state and cost step:
  - sineResidual_44k1/48k/96k/192k_DSD1024: initInterleaved returns false (PCMToDSDTrellisTest.cxx:552) under the memory pressure of the full gate run, no message on stderr. sineResidual_48k_DSD1024 run alone PASSES (6439 ms; nvidia-smi 259 MiB used before and after). Spec step 2 rule 4 covers exactly this: about 2.8 GB per channel, not for this task to solve.
  - runCodecOnTrellis_DSD512: allocateCUDAMemory returns NULL at PCMToDSDTrellisTest.cxx:118 (upLBlock; prefBlockSamples 1048576 x noBlocks 512 x 4 B = 2 GiB per channel) with 1798 MB free at that point. The baseline fails the same way at the same line with 1804 MB free. Same memory-capacity class as rule 4, pre-existing.
- cuobjdump -sass -arch sm_86 after the step 2 build: cmp with sm86_before.txt prints SAME (build/sm75/sm86_after_step2.txt). sm_80 and up still run the code they ran before.
- STOP per condition 4 ("a test fails that has nothing to do with the state and cost step"), following the spec's own rule 4 (DSD1024 memory: log and stop) and rule 5's pattern (a bug elsewhere: finish the other tests, log it, and stop). The other tests are finished: everything that can run on this machine passes. Steps 3 to 5 (benchmark and optimisation) not run; no iteration table entries.
- Committed with the step 2 message: the step 1 functions, the step 2 tests and this log.

### Step 1 - the sm_75 functions (2026-12-30)

- First block restructured as the spec table says: #if keeps kFloatToTF32, kSplitTF32, kMatrixMultiplyTF32_16x8x8, the TF32 kSDMTrellisLoadBFragments, kSDMTrellisMatrixCalcFP32_16x8x8 and the cute kSDMTrellisMMALayout_16x8x8; #else holds the three sm_75 functions verbatim from the spec; after the #endif, once each: kSDMTrellisFilterAColumn0 (moved with its comment, text unchanged), kSDMTrellisCalcStateWarp, _32Lane, NoSync_64Lane, _64Lane. The six empty functions are gone.
- Second block: the #if/#else/#endif and the two empty test kernels deleted, the two real test kernels kept as they were.
- Checks: grep -n "__OMEGA_CUDA_SM80" gives 2 lines (17 #define, 168 #if); grep -n "^{}" gives nothing; git diff touches only these two blocks.
- Build: exit 0, no new warnings (the 24 nvlink "Skipping incompatible ... librt/libpthread/libdl" warnings were already in the step 0 build log).
- cuobjdump -sass -arch sm_86 after the change: cmp with sm86_before.txt prints SAME. sm_80 and up run the code they ran before.
- Not committed yet: step 2 commit follows the tests.

### Step 0 - baseline on the RTX 2080 Super (2026-12-30)

- git: branch origin/vulkan_fft_sdmtrellis_1 (see STATE), status clean, spec committed at the tip. aae5216 (the line numbers' commit) is an ancestor.
- nvidia-smi at start: 241 MiB used of 8192 MiB. nvcc release 12.4, V12.4.131.
- Build: cmake --preset linux-release --target OmegaUnitTests, exit 0, no errors. Binary in Build/Omega/Release (Build/Omega/bin is the stale pre-change leftover AGENTS.md warns about; not run). LD_LIBRARY_PATH=Build/Omega/Release needed and used.
- Gate A official filter 'SDMTrellisCUDATest.*:-*ComputeSpeed*': 30 OK, 3 FAILED (calculateStateAndCostUsingTensorCoreFP32_32Lane, _64Lane, compareProcessRun), then SEGFAULT in runBlockTrellisDSD64_32Lane; the run stops there, the other 19 runBlockTrellis and all 16 ComputeSpeed tests do not run.
- Gate A diagnostic (minus ComputeSpeed and runBlockTrellis, 40 tests): 35 pass, 4 fail: the 3 above plus findSplice. findSplice runs the whole GPU trellis, so the empty state/cost functions make its splices garbage (off by 360 and 735, limit 16). Explained by the empty functions; expected to pass after step 1.
- Gate B 'OmegaCUDACommonTest.*:FIRConvolutionAddOverlapCUDA.*:PCMToDSD.*CUDA*:PCMToDSDTrellis.*CUDA*:-*profile*:*speed_*': 42 tests, 17 pass (PCMToDSD.DSD16 x6, halfLowPassFFT x4, OmegaCUDACommonTest x7), 25 fail: runCodecOnTrellis DSD64/128/256/512, sineResidual x20 (the DSD1024 ones fail at initInterleaved returning false before any trellis work - memory-related, not the empty functions), failure_CUDA (output silence, -55 dB). No test SKIPPED.
- gtest on this machine splits the filter at '-' (positive:negative), patterns inside a side at ':'. The spec's gates have one '-' each and parse as intended. A filter with two '-' sections does not exclude the second side; for diagnostics I used one '-' with two ':' patterns.
- cuobjdump -sass -arch sm_86 of libengine.so kept: build/sm75/sm86_before.txt, grep -c Function = 45.
- Learned: the baseline matches the spec's expectation, plus findSplice (uses the full GPU trellis path) and a DSD1024 initInterleaved failure in gate B to watch in step 2.