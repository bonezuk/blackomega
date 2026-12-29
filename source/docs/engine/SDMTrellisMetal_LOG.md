# SDMTrellisMetal LOG

## STATE

- DONE.
- Machine: MacBookPro-M1Pro.
- Steps done: 0 to 9.
- Final version: V7 for both path counts. Low 437 M steps/s, High 266 M steps/s (512 trellises); High V7 is as fast as V6. Iterations stopped after 3 without an improvement.
- Step 0 count: gate A 132 passed, 0 failed, 16 skipped (8 lane SIMD, not supported on this CPU).
- Not run: MSVC, GCC, real Intel Mac, other Apple GPUs, and the CUDA fixes of step 1.

## Iterations

| No. | Idea | Low ratio | High ratio | Result | Commit |
|-----|------|-----------|------------|--------|--------|
| 1 | A lane per path, table for duplicates, rank by counting, push | - | - | start: 272 / 100 M steps/s | step 6 |
| 2 | Search the cost that separates the survivors; move only second survivors | 1.316, 1.316 | 2.446, 2.447 | improved, both | f9385f3 |
| 3 | Less threadgroup memory; minimum by fixed shuffles for Low | 1.032, 1.031 | 1.019, 1.010 | improved, Low | 185ab3c |
| 4 | Fewer branches: first tries of the search unrolled | 1.106, 1.105 | 1.019, 1.020 | improved, Low | fab3ebf |
| 5 | Output word once per read of samples; next sample early (Low) | 1.041, 1.041 | 1.041, 1.040 | improved, both | 814cce0 |
| 6 | First tries of the search without bounds | 1.015, 1.014 | 1.049, 1.043 | improved, High | 5a55b17 |
| 7 | V6 with quad shuffles and integer comparison of costs | 1.028, 1.028 | 1.001, 1.014 | improved, Low | 1301518 |
| 8 | Start the search from a smoothed threshold, corrected for the live candidates | 0.999, 0.999 | 0.977, 0.978 | no improvement | f29d9be |
| 9 | Cost in fewer operations; give without a branch (High) | 1.007, 1.006 | 1.024 (5/7), 1.007 | no improvement | 3059761 |
| 10 | Read samples for two parts at a time | 0.988, 0.988 | 0.993, 0.995 | no improvement | 24c72a5 |

## Step 0 - check the start (2026-12-28)

- Branch macos_fft_smdtrellis_1, tree clean, spec already committed (f911276), Metal compiler works.
- First gate A: 131 passed, 1 failed, FIRConvolutionAddOverlapFFTWFloat.filterBankQtConcurrent, which
  fails at random (12 of 40 runs, every time by rounding only, about 1e-6).
- Cause: on macOS these filters use vDSP by default. vDSP_DFT_Execute rounds differently when its work
  buffer is not on a 64 byte boundary, and the scratch vector in FFTvDSP.mm was only sure of 16.
- Fixed in FFTvDSP.mm with Stuart's agreement, in a commit of its own. The test: 0 of 40 runs fail.
- Gate A: 132 passed, 0 failed.
- Gate A runs the suites that read files alone, and then the SDMTrellisBlock suites, which use no files,
  as 5 shards (allowed by AGENTS.local.md). The shards must be started one after the other: all copies
  delete and create the same temporary folder while they start.

## Step 1 - the two CUDA fixes (2026-12-28)

- SDMTrellisCUDATest.packBytesMSB passes isLSB = false. initSDMTrellisBlockCUDA passes baseFrequency to
  its call for the CPU copy. New test SDMTrellisCUDATest.initBlockOnDeviceKeepsBaseFrequency.
- NOT COMPILED AND NOT RUN: no CUDA here. Checked by reading; the Release build here is not affected.
- Stuart runs on a CUDA machine:
  --gtest_filter='SDMTrellisCUDATest.packBytes*:SDMTrellisCUDATest.initBlockOnDevice*'

## Step 2 - the shared device and queue (2026-12-28)

- New inc/OmegaMetalCommon.h and src/OmegaMetalCommon.mm: omegaMetalDevice(), omegaMetalQueue().
  FIRConvolutionAddOverlapMetal.mm uses them; nothing else in it changed.
- Gate A: 132 passed, 0 failed.

## Step 3 - structures, set-up, integrator sums (2026-12-28)

- New SDMTrellisMetal.h, .mm, .metal, SDMTrellisMetalCommon.h, SDMTrellisMetalTest.metal and .cxx. The
  shaders include SDMTrellisMetal.h, so the CPU and the GPU use one definition of the structures.
- The trellis data holds only the 32 survivors, not the 64 candidates of the CUDA struct.
- Gate B: 10 passed. Gate C: 10 passed, no validation messages.

## Step 4 - version 1 of the trellis (2026-12-28)

- SDMTrellisMetal_V1.metal: the step as functions, one per test. SDMTrellisMetalKernels.h: the kernel
  that runs it, and the test kernels, compiled for every version. Segments of about 30 ms.
- First gate B: 40 of 41. runBlockTrellisDSD512_Low failed: with 16 paths the modulator itself goes
  unstable now and then at full scale. Metal lost block 9 and the CPU block 17. Metal alone, blocks lost of
  865 at DSD512: level 1.0 4, 0.95 1, 0.9 1, 0.8 0. At level 1.1: CPU 25 of 173, Metal 18. 32 paths: none.
- Stuart's decision: Low block tests at level 0.8, limit unchanged, and a new test
  stabilityAtHighLevel_Low (CPU 24 of 173, Metal 77 of 692).
- For Stuart: this concerns the Low setting of the CPU, and by design CUDA, versions too.
- Gate B: 42 passed. Gate C: 42 passed, no validation messages. Worst difference from the CPU -100.7 dB
  at DSD64, below -145 dB from DSD128 up.

## Step 5 - splices, packing, input from the FIR filters (2026-12-28)

- kSDMTrellisFindSplices (one thread per splice), kSDMTrellisPack (32 samples per thread, any splice
  position), sdmTrellisMetalCopyFIRToInput (a copy on the GPU, no wait; the next run checks the filter).
- For Stuart: the hand-over needed two small functions in FIRConvolutionAddOverlapMetal.mm
  (omegaMetalFIROutput, omegaMetalFIRCompleted), as its structures are private to that file. The filters
  themselves are unchanged. The spec allowed only the queue there.
- First gate B: 52 of 53. pipelineEndToEndDSD64, 16 paths: -85.5 dB, limit -90 dB. The joins of the CPU leave
  the same: against an unbroken CPU stream, worst of 12 tones, 16 paths CPU -84.6 dB, Metal -84.6 dB;
  32 paths CPU -84.3 dB, Metal -84.9 dB.
- Stuart's decision: at DSD64 -80 dB for windows with a join only, all else -90 dB, and new tests
  joinQualityDSD64_Low, _High. A window counts as having a join if it is within 32 + 2048 samples after
  one, for the low pass to settle.
- Windows without a join: -102.1 dB (16 paths), -102.4 dB (32 paths) at DSD64, -166 dB at DSD256.
- Gate B: 55 passed. Gate C: 55 passed, no validation messages. FIRConvolutionAddOverlapMetal*: 14 passed.

## Step 6 - the benchmark, iteration 1 (2026-12-28)

- speed_Compare (versions from SDM_METAL_A, SDM_METAL_B) and speed_Rates. The gates choose a version with
  SDM_METAL_LOW, SDM_METAL_HIGH.
- V1 against itself, 512 trellises: run 1 Low 1.012, High 0.999 (macOS was indexing files), run 2 Low
  1.000, High 1.009. 64 trellises: Low 66.3, High 52.4 M steps/s.
- speed_Rates, multiple of real time for stereo, whole pipeline, Low / High: DSD64 4.83 / 3.97 (32 blocks),
  DSD128 4.12 / 3.38 (64), DSD256 3.99 / 2.39 (128), DSD512 3.69 / 1.51 (512), DSD1024 1.78 / 0.85 (1024).
- So DSD1024 High is not yet fast enough. All but the trellis takes 359 ms of it, against 6664 ms.
- Gates B, C, D: 55 passed each, no validation messages.

## Iteration 2 - select, do not rank (2026-12-28)

- Measured on V1 by leaving parts out, High: ranking 65% of the step, duplicates 27%, push 18%.
- Statistics, Low / High: 28.7 / 54.1 live candidates, 2.1 / 5.2 paths with two survivors.
- So: ballots search the cost with exactly N keys below it, from that of the last step; only the second
  survivor of a path moves. Reads by simd_shuffle from a lane found at run time are slow: they go through
  threadgroup memory now. Tried and slower: sorting network (High 1.38), pull with simd_shuffle (0.98),
  duplicates by ballots.
- Exact: with ties broken by path instead of lane, and no fast math, V1 and V2 give the same bits for 512
  trellises of 65536 steps, Low and High.
- Fixed: lastTrellis took the first lanes, but survivors can now have gaps (found by runContinues_Low).
- runBlockTrellisDSD512_High lost block 7 at full scale. 32 paths do so too, V1 and V2 each 1 of 1557
  blocks, 0 of 1557 at 0.9 and 0.8. Stuart's decision: High block tests at 0.8 as well, and new test
  stabilityAtHighLevel_High.
- Gates B, C: 56 passed. Level 1.1: Low CPU 24 of 173, Metal 75 of 692; High CPU 9 of 173, Metal 55 of 692.

## Iteration 3 - threadgroup memory (2026-12-28)

- Cost of one more operation per SIMD-group and step at 512 trellises, High: simd_shuffle from a lane found
  at run time 0.64 ns, simd_min 0.27, a try of the search 0.23, 16 bytes to threadgroup memory and back
  0.14, ballot with popcount 0.12, simd_shuffle_xor 0.09, multiply-add 0.02. Barriers: nothing.
- A core runs 32 threadgroups at once if each has at most 2048 bytes. V2 Low has 2560. Now 2048 at order 9:
  states as 16 bits, sums share the memory of the costs, samples in chunks half as long.
- At 1024 trellises, as at DSD1024: Low 1.40 times V2. At 64: Low 1.00, High 0.98.
- Tried and slower: table of half the size with a verdict passed between pairs (0.97), several thresholds
  per try (0.70), interpolation (0.76). Same bits as V2 without fast math.
- High stays at V2. Gates B, C: 56 passed.

## Iteration 4 - branches (2026-12-28)

- Found when a search with an extra branch, but as many tries, ran at 0.73. So: 3 tries (Low) or 1 (High)
  without a branch before the loop, table written without a branch (Low only), one branch to receive.
- 64 trellises: Low 1.18, High 1.06 times the best before. 1024: Low 0.96, High 1.04.
- High: 1.0189 and 1.0196 against V2, under the limit of 1.02, so High stays at V2.
- Tried and no better: finish with a simd_min when one is missing (0.74), threshold relative to the lowest
  cost (more tries), steps in cost instead of bits (0.68), receiving without a branch (High 0.93).
- Same bits as V2 without fast math. Gates B, C: 56 passed.

## Iteration 5 - the loop around the step (2026-12-28)

- No read of samples crosses an output word now, so the test for a full word left the step. Low also reads
  the sample of the next step early (1.3% of its gain).
- 64 trellises: Low 1.10, High 1.11 times the best before.
- Tried and no better: finding the partner before the costs (0.98), both 16 bit masks in one word (0.98),
  other step sizes up and down (4% fewer tries at best), max_total_threads_per_threadgroup, unrolled steps.
  A constant order gives High 1%.
- Same bits as V2 without fast math. Gates B, C: 56 passed.

## Iteration 6 - cheaper first tries (2026-12-28)

- The bounds and the midpoint are about 10 operations of each try. High: 2 tries without them, with
  smaller steps, are faster although there are more tries (4.9 instead of 4.4). Low: 3 tries that record
  the bounds but never use the midpoint, 1.4%, not enough: Low stays at V5.
- Tried and no better: constant order (High 0.5%), insert_bits for the key.
- Same bits as V2 without fast math. Gates B, C: 56 passed.

## Iteration 7 - small operations (2026-12-28)

- Low gets what V6 brought (1.4%), quad_shuffle_xor for the last two steps of the lowest cost (1.0%) and
  duplicates found on the bits of the costs (0.3%). High: no change.
- Tried and no better: lowest cost by shuffles for High (0.98), counting the live candidates only when
  the first tries fail (Low 0.99, High 1.00), costs and state in one float4 (0.99). Samples in chunks of
  32 give Low 1.4%, but then it needs more than 2048 bytes, which costs far more at 1024 trellises.
- Same bits as V2 without fast math. Gates B, C: 56 passed.

## Iteration 8 - a better start for the search (2026-12-28)

- From 32768 recorded steps: the last threshold misses the next by 1.90 rms (Low), a smoothed one by 0.67,
  with the number of live candidates 0.52; High 3.05, 1.09, 0.91. But it saves only 0.1 to 0.2 of the 4.5
  to 4.8 tries, as the last few are needed to get the count exactly right, and it costs as much.
- Gate B: 56 passed. No improvement, 1 in a row.

## Iteration 9 - the small gains together (2026-12-28)

- No improvement. At 64 trellises High is at 0.90. Also measured, below 1.01 as a rule: the filter and the
  order as constants in the shader. For that every rate and order would need its own pipelines.
- Gate B: 56 passed. No improvement, 2 in a row.

## Iteration 10 - fewer reads (2026-12-28)

- Chunks of 32 samples gave Low 1.4%, but need 64 bytes more than there are. Holding the second half in
  the lanes costs more than it saves.
- Gate B: 56 passed. No improvement, 3 in a row: STOP. Final: Low V7 437 M steps/s, 1.61 times V1; High V6
  266 M steps/s, 2.66 times V1.

## Step 8 - clean-up (2026-12-28)

- V7 is the trellis for both path counts: for High it is the same speed as its best, V6 (1.001, 1.014).
  The step is in SDMTrellisMetalStep.h, for the run kernel and the test kernels. V1 to V10, the choice
  of versions, speed_Compare and the V<n> macros are gone.
- speed_Rates: trellis time 0.992 to 1.002 of that before the clean-up.
- Gate C failed now and then: "Caused GPU Hang Error", "Impacting Interactivity". Not the kernel, but
  the way I ran the gate, as 6 processes at a time. The longest command buffer is 23 to 39 ms, about
  100 ms with shader validation, and up to 2284 ms with 6 validated processes sharing the GPU; macOS
  stops some of those. Gate C now runs as one process. Earlier gate C passes were with 6 processes.
- Tried: segments of twice the length. No faster, so taken back.
- Gates: A 132 passed, B, C, D 56 passed each.

## Step 9 - final checks (2026-12-28)

- Release, Debug and RelWithDebInfo build, no warnings from the new files.
- sdmTrellisMetalQueryBlockDimensions was still missing. It is 24 SIMD-groups per GPU core: 384 blocks
  for High and 768 for Low on 16 cores, both within 1.1% of the highest speed measured with 32 to 2048
  blocks. The number of cores comes from IOKit, which the engine now links. New test
  queryBlockDimensions.
- Gates in Release: A 132 passed; B, C, D 57 passed each. Gate B in Debug: 57 passed.
- M steps/s by number of blocks (DSD256, blocks of 65536):

| Blocks | 32 | 64 | 128 | 256 | 384 | 512 | 640 | 768 | 1024 | 1536 | 2048 |
|--------|----|----|-----|-----|-----|-----|-----|-----|------|------|------|
| Low | 46 | 94 | 181 | 273 | 381 | 437 | 464 | 467 | 425 | 471 | 466 |
| High | 46 | 90 | 143 | 234 | 269 | 265 | 242 | 258 | 253 | 264 | 269 |

- speed_Rates, whole pipeline, multiple of real time in stereo, version 1 and now (two runs, within 0.5%):

| Rate | Low V1 | Low now | High V1 | High now |
|------|--------|---------|---------|----------|
| DSD64 | 4.83 | 6.59 | 3.97 | 6.47 |
| DSD128 | 4.12 | 5.47 | 3.38 | 5.31 |
| DSD256 | 3.99 | 5.26 | 2.39 | 4.37 |
| DSD512 | 3.69 | 5.42 | 1.51 | 3.63 |
| DSD1024 | 1.78 | 2.84 | 0.85 | 1.81 |

- CPU for comparison, SDMTrellisBlockSIMD with 4 lanes at DSD64, M output samples/s: Low 4.3 on 1 thread
  and 32.4 on 10, High 2.2 and 16.5. Stereo needs 5.6 at DSD64, 45 at DSD512 and 90 at DSD1024.
