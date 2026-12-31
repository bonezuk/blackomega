# Log: the CUDA trellis on Turing GPUs (sm_75), task spec SDMTrellisCUDA_SM75.md

## STATE

- Machine linux-i7-2600K, GPU RTX 2080 SUPER (sm_75), driver 620.85.02, nvcc 12.4.131, CUDA build OMEGA_USE_CUDA=ON, arch list holds 75.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists; the spec commit ef25efb is in this branch's history, aae5216 is an ancestor). Tree was clean at start.
- Steps done: 0 (baseline), 1 (sm_75 functions in), 2 (tests in, gates run). TASK STOPS AT STEP 2, spec STOP condition 4: gate tests fail for reasons unrelated to the state and cost step (a pre-existing CPU test-harness crash in runBlockTrellis* and GPU-memory-capacity failures in gate B). Details in the step 2 entry. Steps 3 to 5 not run.
- Baseline gate A: with the official filter, 30 OK, 3 FAILED, then segfault in runBlockTrellisDSD64_32Lane (run stops). Diagnostic minus ComputeSpeed and runBlockTrellis: 40 tests, 35 pass, 4 fail (calculateStateAndCostUsingTensorCoreFP32_32Lane/_64Lane, compareProcessRun, findSplice).
- Baseline gate B: 42 tests, 17 pass, 25 fail: runCodecOnTrellis DSD64/128/256/512, all 20 sineResidual (the four DSD1024 ones fail in initInterleaved, memory-related, watch in step 2), failure_CUDA. No SKIPPED.
- sm_86 machine code before: build/sm75/sm86_before.txt, 45 Function lines.
- Best version: none yet. Iterations run: 0, in a row without improvement: 0.
- Not run: sm_80 and up, MSVC.

## Iterations

| n | idea | Low ratio | High ratio | result | commit |
|---|------|-----------|------------|--------|--------|

## Entries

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