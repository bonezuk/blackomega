# Log: the CUDA trellis on Turing GPUs (sm_75), task spec SDMTrellisCUDA_SM75.md

## STATE

- Machine linux-i7-2600K, GPU RTX 2080 SUPER (sm_75), driver 620.85.02, nvcc 12.4.131, CUDA build OMEGA_USE_CUDA=ON, arch list holds 75.
- Branch here is origin/vulkan_fft_sdmtrellis_1: the sandbox name for the task branch (no branch named vulkan_fft_sdmtrellis_1 exists; the spec commit ef25efb is in this branch's history, aae5216 is an ancestor). Tree was clean at start.
- Steps done: 0 (baseline). Next: step 1, the sm_75 functions.
- Baseline gate A: with the official filter, 30 OK, 3 FAILED, then segfault in runBlockTrellisDSD64_32Lane (run stops). Diagnostic minus ComputeSpeed and runBlockTrellis: 40 tests, 35 pass, 4 fail (calculateStateAndCostUsingTensorCoreFP32_32Lane/_64Lane, compareProcessRun, findSplice).
- Baseline gate B: 42 tests, 17 pass, 25 fail: runCodecOnTrellis DSD64/128/256/512, all 20 sineResidual (the four DSD1024 ones fail in initInterleaved, memory-related, watch in step 2), failure_CUDA. No SKIPPED.
- sm_86 machine code before: build/sm75/sm86_before.txt, 45 Function lines.
- Best version: none yet. Iterations run: 0, in a row without improvement: 0.
- Not run: sm_80 and up, MSVC.

## Iterations

| n | idea | Low ratio | High ratio | result | commit |
|---|------|-----------|------------|--------|--------|

## Entries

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