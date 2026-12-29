# Task spec: the block Viterbi trellis on the GPU with Metal (macOS)

Status: FOR APPROVAL. Work starts only when Stuart says so.
Run by Claude Code. Read AGENTS.md and AGENTS.local.md first: their build, test and git rules
apply throughout.
Branch: macos_fft_smdtrellis_1. Log: source/engine/SDMTrellisMetal_LOG.md (format at the end).

## Goal

1. A Metal version of the V2 block trellis of SDMTrellisCUDA, macOS only: PCM at the DSD rate in,
   packed DSD bytes out. It has two quality settings, as CUDA and the SIMD version have: Low (16
   paths) and High (32 paths).
2. A unit test for every kernel, as in SDMTrellisCUDATest.cxx.
3. Then make the trellis kernel as fast as possible in measured iterations. Each iteration that is
   faster replaces the best so far. Stop after 3 iterations in a row without an improvement.
4. At the end only the fastest implementation is left.

Not in this task: PCMToDSDTrellis, PCMToDSD, PCMUpscale (the next task connects them); the older
CUDA kernels (runSDMTrellis, sdmCUDATrellisRun, sdmCUDATrellisRunSingle); Metal 4.

## Rules

- Do steps 0 to 9 in order. Every step and every iteration ends with a build, its gate, a log
  entry and a commit.
- Stop and tell Stuart if: step 0 fails; a test from before this task breaks and 5 different fixes
  do not help; or a gate can only be passed by changing its limit.
- Never, to get a pass or a speed-up: loosen a limit, skip or weaken a test, or shorten a warm-up,
  an overlap or a path count. A faster kernel that fails a gate is not an improvement.
- Do not modify: any CUDA file; the CPU and SIMD trellis; SDMTestUtils.*; any test file from before
  this task; PCMToDSD*, PCMUpscale*. The only exceptions are the two CUDA fixes of step 1, in
  SDMTrellisCUDA.cu and SDMTrellisCUDATest.cxx, and the shared queue of step 2.
- Never run two copies of OmegaUnitTests, or a build and a timing, at the same time.
- Commits: stage files by name; never push. Message "SDM Metal step <n>: <what>" or
  "SDM Metal iteration <n>: <idea>, <improved|no improvement>", ending with the line
  Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>

## How it maps from CUDA

| CUDA                                    | Here                                                      |
|-----------------------------------------|-----------------------------------------------------------|
| warp, 32 lanes                          | SIMD-group. 32 wide on Apple7; checked at run time        |
| one lane per candidate                  | one lane per surviving path, which makes both candidates  |
| 32 lanes: 16 paths; 64 lanes: 32 paths  | Low: two trellises in one SIMD-group; High: one           |
| tensor core state update                | the few non-zero filter terms, in float                   |
| __match_any_sync for duplicates         | a table in threadgroup memory                             |
| bitonic sort (32) / rank count (64)     | rank count for both                                       |
| double integrator sums                  | 64-bit integers, exact                                    |
| one launch per run                      | many short command buffers, with the state saved between  |
| one byte per DSD sample                 | one bit per DSD sample                                    |

Survivors always have different trellis states, so two candidates can only have the same next
state if their parents differ in the top state bit alone. Every parent therefore has at most one
possible partner, and one table look-up finds it.

## Files

- source/engine/inc/SDMTrellisMetal.h: the API. No Apple types.
- source/engine/src/SDMTrellisMetal.mm: ARC, like FIRConvolutionAddOverlapMetal.mm.
- source/engine/src/SDMTrellisMetalCommon.h: shader functions shared by the .metal files, and the
  parameter structs shared with the .mm (with static_assert on their sizes).
- source/engine/src/SDMTrellisMetal.metal: the kernels of the pipeline.
- source/engine/src/SDMTrellisMetalTest.metal: small kernels that expose the shader functions to
  the unit tests.
- source/engine/src/SDMTrellisMetal_V<n>.metal: one file per iteration. Gone after step 8.
- source/engine/inc/OmegaMetalCommon.h, src/OmegaMetalCommon.mm: the shared device and queue.
- source/engine/test/SDMTrellisMetalTest.cxx: in TEST_OBJECTIVE_SOURCE.
Everything is inside #if defined(OMEGA_MACOSX), and in CMake under if (OMEGA_MACOSX). The shaders
are pre-built and embedded with EmbedMetalLib.cmake, as for the FIR filters: MSL 3.1, -Wall
-Werror.

## API

The CUDA names with Metal in place of CUDA, and the same meaning, except as noted:

- enum SDMTrellisMetalPaths { e_sdmMetalPathsLow = 16, e_sdmMetalPathsHigh = 32 }, where CUDA has
  bool is32Lane. The values are those of SDMTrellisBlockSIMD::Paths.
- isSDMTrellisMetalAvailable(). False without an Apple7 GPU or with a SIMD-group width other than
  32 for any trellis pipeline. All allocate functions then return nullptr.
- SDMTrellisDataMetal, SDMTrellisBlockMetal, SDMTrellisSpliceFilterMetal, SDMTrellisBlockDataMetal:
  the fields of the CUDA structs, but the filter as a[8], g[4], and partialSum as int64_t in 2.62
  fixed point.
- Block data lives in shared memory: the pointer from allocateSDMTrellisMetalBlockData can be read
  and written by the CPU between runs, so no copy functions are needed.
- SDMTrellisInputMetal: a float buffer for noSamples samples in GPU memory. It is filled from host
  memory (float) or from a FIRConvMetalBuffer at a given offset; the second does not wait for the
  GPU. This is the device memory that PCMToDSDTrellis will fill in the next task.
- SDMTrellisBlockOutputMetal: one buffer, 1 bit per sample. Sample k of a block is bit (k & 31) of
  its word (k >> 5). sdmTrellisMetalOutputBit(output, block, k) reads one, for tests.
- initSDMTrellisMetal, initSDMTrellisSpliceFilterMetal, initSDMTrellisBlockMetal,
  sdmTrellisMetalCalcBlockSize, sdmTrellisMetalBlockOutputSize, allocate / free / reallocIfRequired
  for the output: as in CUDA. initSDMTrellisBlockMetal must use baseFrequency for the splice filter;
  test it for 44100 and 48000.
- sdmTrellisMetalQueryBlockDimensions(int noChannels, paths): the number of blocks per channel that
  fills the GPU, from step 9's measurements scaled by the number of GPU cores.
- bool runSDMTrellisMetal(SDMTrellisBlockDataMetal *, const SDMTrellisInputMetal *,
  SDMTrellisBlockOutputMetal *, int noBlocks, paths): waits for the end, as in CUDA, and then
  copies lastTrellis to trellis.
- sdmTrellisMetalFindSplices, sdmTrellisMetalPack, sdmTrellisMetalPackByBlock: as in CUDA. The pack
  stage joins the blocks at their splices and writes bytes with the first sample in bit 0 (isLSB
  true) or bit 7 (isLSB false).
Limits: order 4 to 13; at most 4096 blocks; the DSD rates of getTrellisBaseFilter.

## The kernels of the pipeline

1. kSDMTrellisBlockPartialSums: for each block the sum of in * gain up to the start of the next one.
   float * float is exact in 48 bits, so each product goes into 2.62 fixed point without rounding
   (below 2^-62 it is dropped) and the sum wraps on purpose: the integrator is only needed mod 2.
2. kSDMTrellisRun: all blocks, one segment. The first segment sets the state up: block 0 from
   trellis, the others from the first integrator, J0 + sum of partialSum[0..b) - (start & 1),
   mod 2, in [-1, 1). The CPU works out J0 (integratorInvariant) in double. Every segment ends by
   saving the state, and the last one writes lastTrellis for the last block.
3. kSDMTrellisFindSplices: for each splice, the 8th order filter over the difference of the two
   blocks, and the position of the lowest energy.
4. kSDMTrellisPack.

Segments: as many steps per command buffer as keep it near 30 ms, at most 100 ms, on this machine.
All are committed at once; only the last is waited for. Output must not depend on their length.
Blocks have different lengths. In Low, two of them share a SIMD-group: the one that ends first must
keep its state unchanged from then on, and a last single block gets an idle partner.

## Version 1 of the trellis step

Tested outside the repository on an M1 Pro. Against a CPU reference with the same decision latency,
sdmTestDSDStreamsEquivalent passes at DSD64 to DSD1024 with 16 and 32 paths; the worst window was
-101 dB at DSD64 and below -146 dB from DSD128 up (limit -90 dB). 512 trellises at once ran at 272
million steps per second for Low and 100 for High; a direct port of the CUDA V3 kernels ran at about
55 and 75.

NP is a function constant, 16 or 32. Per lane, in registers: s[8], cost, path, ok (this lane holds a
path). base is the lane number of lane 0 of this trellis (0 or 16), l = lane - base, hm the mask of
the trellis's lanes.

```metal
static inline uint sdmBallot(bool b) { return (uint)(ulong)simd_ballot(b); }

// One step. x is the gained input sample. Returns the output bit; the same in every lane of the trellis.
template <int NP> static inline uint sdmTrellisStepV1(thread float *s, thread float &cost, thread uint &path,
	thread bool &ok, float x, constant SDMTrellisStepParams &p, uint lane, threadgroup uchar *table,
	threadgroup uint4 *keys, threadgroup float4 *nState, threadgroup float2 *nPath)
{
	const uint base = (NP == 16) ? (lane & 16) : 0;
	const uint l = lane - base;
	const uint hm = (NP == 16) ? (0xffffu << base) : ~0u;

	// next state of both candidates (they differ by +/- 1 in d[0]) and their costs
	float d[8];
	d[0] = x + s[0] - (p.g[0] * s[1]);
	d[1] = s[0] + s[1];
	d[2] = s[1] + s[2] - (p.g[1] * s[3]);
	d[3] = s[2] + s[3];
	d[4] = s[3] + s[4] - (p.g[2] * s[5]);
	d[5] = s[4] + s[5];
	d[6] = s[5] + s[6] - (p.g[3] * s[7]);
	d[7] = s[6] + s[7];
	float v = x;
	for(int j = 0; j < 8; j++)
	{
		v += p.a[j] * d[j];
	}
	const float2 c = cost + float2((v + 1.0f) * (v + 1.0f), (v - 1.0f) * (v - 1.0f));

	// the lowest cost, and the output bit of its path
	const float own = ok ? min(c.x, c.y) : 1e30f;
	float lowest;
	if(NP == 32)
	{
		lowest = simd_min(own);
	}
	else
	{
		const float m0 = simd_min((lane < 16) ? own : 1e30f);
		const float m1 = simd_min((lane < 16) ? 1e30f : own);
		lowest = (lane < 16) ? m0 : m1;
	}
	const uint bit = simd_shuffle(path, (ushort)ctz(sdmBallot(own == lowest) & hm)) >> 31;

	// duplicates: the one parent that can collide differs in the top state bit alone
	const uint topBit = 1u << (p.order - 1);
	const uint stateMask = (2 * topBit) - 1;
	const uint state = path & stateMask;
	if(ok)
	{
		table[state] = (uchar)lane;
	}
	simdgroup_barrier(mem_flags::mem_threadgroup);
	// the entry can be an old one: check that the lane is in this trellis and holds that state now
	const ushort q = (ushort)(table[state ^ topBit] & 31);
	const uint okMask = sdmBallot(ok);
	const uint otherPath = simd_shuffle(path, q);
	const float2 otherCost = simd_shuffle(c, q);
	const bool pair = ((okMask >> q) & 1) && (((otherPath ^ path) & stateMask) == topBit) && ((q & ~(NP - 1)) == base);
	const bool2 dup = pair && ((q < lane) ? (otherCost <= c) : (otherCost < c));
	const bool2 live = (ok && ((path >> 31) == bit)) && !dup;

	// rank among the live candidates; the number in the low 6 bits makes every key different
	const uint2 key = select(uint2(~0u), (as_type<uint2>(c) & ~63u) | uint2(lane, lane + 32), live);
	((threadgroup uint2 *)keys)[lane] = key;
	simdgroup_barrier(mem_flags::mem_threadgroup);
	ushort2 rank = 0;
	const int from = (NP == 16) ? (int)(base >> 1) : 0;
	for(int i = 0; i < NP / 2; i++)
	{
		const uint4 k = keys[from + i];
		const ushort4 a = ushort4(k < key.x);
		const ushort4 b = ushort4(k < key.y);
		rank.x += a.x + a.y + a.z + a.w;
		rank.y += b.x + b.y + b.z + b.w;
	}

	// every survivor goes to the lane of its rank
	const bool2 keep = live && (rank < NP);
	const uint n = popcount(sdmBallot(keep.x) & hm) + popcount(sdmBallot(keep.y) & hm);
	for(int j = 0; j < 2; j++)
	{
		if(keep[j])
		{
			const uint t = base + rank[j];
			nState[2 * t] = float4(d[0] + (j ? -1.0f : 1.0f), d[1], d[2], d[3]);
			nState[(2 * t) + 1] = float4(d[4], d[5], d[6], d[7]);
			nPath[t] = float2(c[j] - lowest, as_type<float>((path << 1) | j));
		}
	}
	simdgroup_barrier(mem_flags::mem_threadgroup);
	ok = l < n;
	const float4 h0 = nState[2 * lane];
	const float4 h1 = nState[(2 * lane) + 1];
	s[0] = h0.x; s[1] = h0.y; s[2] = h0.z; s[3] = h0.w;
	s[4] = h1.x; s[5] = h1.y; s[6] = h1.z; s[7] = h1.w;
	cost = nPath[lane].x;
	path = as_type<uint>(nPath[lane].y);
	simdgroup_barrier(mem_flags::mem_threadgroup);
	return bit;
}
```

table has 2^order bytes per trellis (Low: the second trellis uses the second half). keys has 16
uint4, nState 64 float4, nPath 32 float2. The input is read NP samples at a time, one per lane, and
handed out with simd_shuffle. A lane collects 32 output bits before it writes a word.

## Unit tests

SDMTrellisMetalTest.cxx, fixture SDMTrellisMetalTest, GTEST_SKIP without an Apple GPU. Each kernel and
each shader function has its test, as in CUDA. Unless the table says otherwise a test runs for both
path counts, with the CUDA test's data and limits, against the CPU classes. If an iteration changes
how a function works, its test keeps the same data and expected values and only the test kernel
changes; if it adds a function, it adds a test.

| Test                                        | CUDA test                    | Checks |
|---------------------------------------------|------------------------------|--------|
| calculateStateAndCost                       | calculateStateAndCost...     | states and costs, 1e-5 |
| lowestCostAndOutputBit                      | minCostIndex                 | random costs, every number of paths |
| findDuplicates                              | pruneDuplicateStates...      | orders 4 to 13, with and without pairs, equal costs, old table entries, the two trellises of Low kept apart |
| rankCandidates                              | sortRankCostIndices...       | exact ranks for the key as defined, with blanks, equal costs |
| viterbiStepRandom, viterbiStepExample       | the same names, _V3          | a whole step from a given state: survivors, slots, paths, costs, states, output bit |
| calcBlockSizeFor6000BytesPref2048           | the same                     | the same numbers |
| integratorInvariant                         | the same                     | the same |
| partialSums                                 | (inside calcFirstIntegrator) | against exact sums mod 2, 1e-9; negative, tiny, zero and full scale samples |
| calcFirstIntegratorDSD64 ... DSD1024        | the same                     | 0.002 as in CUDA |
| runBlockTrellisDSD64 ... DSD1024_Low, _High | runBlockTrellis..._V2        | every block with sdmTestDSDStreamsEquivalent at its default limit, CPU latency 32 |
| runInSegments                               |                              | output and lastTrellis identical for 3 segment lengths, one not a multiple of 32 |
| runUnequalBlocks                            |                              | Low, odd number of blocks, lengths far apart: each block identical to the same block run alone |
| runContinues                                |                              | two runs joined through lastTrellis: equivalent to the CPU doing the same |
| compareProcessRun                           | the same                     | audio band error below -95 dB and within 1 dB of the CPU |
| stepSpliceFilter, spliceEnergy, findSplice  | the same                     | the CUDA limits |
| packBytesLSB, packBytesMSB                  | the same                     | exact, 100 random sets of splices; splices at every position within a byte and a word |
| packByBlock                                 |                              | exact, LSB and MSB, last block short |
| pipelineEndToEnd                            |                              | run, splice, pack at DSD64 and DSD256: the packed stream equivalent to the CPU block trellis (LSB, MSB) |
| inputFromFIRFilter                          |                              | input filled from Metal FIR filters without waiting: identical to the same samples from the host |
| invalidArguments                            |                              | orders 3 and 14, unknown rate, 0 and 4097 blocks, too small input or output: refused |

Changed during step 4, with Stuart's agreement: with 16 paths the runBlockTrellis tests play the tone at
0.8 of full scale, limit unchanged, and since iteration 2 those with 32 paths too. At full scale the modulator with 16 paths itself becomes unstable now
and then, on the CPU as on the GPU. The test stabilityAtHighLevel_Low is added: Metal must not become
unstable more often than the CPU. stabilityAtHighLevel_High is the same for 32 paths.
Changed during step 5, with Stuart's agreement: in pipelineEndToEnd at DSD64 the windows with a join in
them have the limit -80 dB, as the joins in SDMTrellisBlockTest; all other windows, and DSD256, keep -90 dB.
At DSD64 the joins of the CPU version leave as much. The tests joinQualityDSD64_Low and _High are added:
against an unbroken CPU stream the Metal joins are at most 3 dB worse than those of the CPU.
The Metal packBytesMSB must pass isLSB = false. (The CUDA test passes true by mistake; step 1 fixes it.)
rankCandidates and viterbiStep compare with a CPU reference that uses the kernel's own key. A key may
keep fewer than the 18 leading bits of the cost's mantissa only if Stuart agrees.

## The gates

Release build of everything, no warnings from new files, then:
A) the tests from before this task that could be affected: FFTvDSP.*, FIRConvolutionAddOverlap*,
   SDMTrellisBlock*, PCMToDSD.*, without speed_*. The count of step 0 must not change. Steps 0, 2, 8
   and 9.
B) SDMTrellisMetalTest.* without speed_*. Every step from 3 on, and every iteration.
C) B with MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1: no validation errors. Steps 3 to 6, 8 and 9, and
   every iteration that is an improvement.
D) B under arch -x86_64. Steps 6, 8 and 9.

## The benchmark

Tests speed_Compare and speed_Rates. Only GPU time counts (GPUStartTime to GPUEndTime, summed over the
command buffers of kSDMTrellisRun). Same input for all: 1 kHz at -6 dB plus noise at -40 dB.
- speed_Compare runs two versions, A and B, on 512 trellises of 65536 steps, DSD256 filter, order 9:
  7 pairs, in the order AB, BA, AB, ... after a warm-up. It prints the median of the 7 ratios and how
  many pairs B won:
      BENCH compare paths=<n> A=<v> B=<v> msteps_A=<n> msteps_B=<n> ratio=<n> wins=<n>/7
  It does the same for 64 trellises. Those figures are logged but do not decide.
- speed_Rates: for the block sizes PCMToDSDTrellis uses at each DSD rate and for both path counts, the
  time of the whole pipeline (sums, trellis, splices, pack) for one channel, as a multiple of real
  time for stereo:
      BENCH rate=<n> paths=<n> blocks=<n> trellis_ms=<n> other_ms=<n> realtime_stereo=<n>
Before any timing: the optimised-build check of AGENTS.local.md, mains power (pmset -g batt), and
nothing else running. Compare the best version with itself first: the ratio must be within 0.99 to
1.01, otherwise the machine is too busy to measure on.

## The iterations (step 7)

Low and High are judged apart and may end with different designs. One iteration:
1. Pick the idea with the largest expected gain. Base it on a measurement: switch off or replace one
   part of the step at a time and see what it costs. Look up the relevant Apple documentation (Metal
   Shading Language specification, feature set tables, Metal performance guidance) rather than relying
   on memory.
2. Write it as SDMTrellisMetal_V<n>.metal, next to the best so far.
3. Gate B with the new version, all rates.
4. speed_Compare against the best so far, twice, as separate program runs.
5. It is an IMPROVEMENT for a path count if, in both runs, the ratio is at least 1.02 and it wins at
   least 6 of 7 pairs, and gate C passes. It then becomes the best for that path count.
6. Log the idea, the reason, the figures for both path counts and what was learned. Commit, also when
   it is no improvement: the kernel stays in the repository until step 8, but is not used.
An iteration counts as an improvement if it is one for either path count. Trying different constants
for one idea is one iteration, not several.
STOP when 3 iterations in a row are no improvement.

Ideas to start from; add to and re-order them from the measurements:
- Pull instead of push: each parent writes its 8 states once, and survivors read them by the number of
  their parent. Today both candidates write a copy.
- Cheaper ranking: fewer loads, 16-bit arithmetic, skipping candidates that are already out, or only
  finding which candidates survive, without their full order.
- Duplicates with ballots instead of the table, or together with the ranking.
- Fewer barriers, by moving more than one thing through each.
- High: 64 lanes in two SIMD-groups with this step; Low: one trellis per SIMD-group.
- Several SIMD-groups per threadgroup, to keep more trellises on the GPU at once.
- order and the filter as function constants; loops unrolled by hand; other ways to read the input.

## Steps

0. Check the start: branch, clean tree apart from this spec, gate A (record the count), the Metal
   compiler works. Commit the spec with the log.
1. The two CUDA fixes, as described under "The CUDA fixes" below. A commit of their own, with nothing
   else in it.
2. OmegaMetalCommon: the device and the one queue, taken out of FIRConvolutionAddOverlapMetal.mm, which
   then uses it. The trellis must share that queue: it is what lets it follow the FIR filters without
   waiting. No other change to the FIR code. Gate A.
3. The structs, allocation, set-up and block size functions, the partial sums, the first integrator, and
   their tests. Gates B, C.
4. Version 1 of the trellis: shader functions, test kernels, kSDMTrellisRun in segments, and all the
   tests from calculateStateAndCost to compareProcessRun. Gates B, C.
5. Splices, packing, the input from the FIR filters, and their tests. Gates B, C.
6. The benchmark, and the figures for version 1 as iteration 1. Gates B, C, D.
7. The iterations, from iteration 2.
8. Clean up: move the best version for each path count into SDMTrellisMetal.metal under names without a
   version number; delete the V<n> files, the way to choose versions, speed_Compare and test kernels
   that nothing uses. grep for "_V[0-9]" in the Metal files finds nothing. speed_Rates must give the
   same speed as before the clean-up, within 3%. Gates A to D.
9. Final checks: Release, Debug and RelWithDebInfo build; gate B in Debug; all gates in Release;
   speed_Rates twice, and once for a range of block counts, to set sdmTrellisMetalQueryBlockDimensions;
   CPU SIMD speed on all cores for comparison. DONE in the log, and a report to Stuart.

## The CUDA fixes (step 1)

Two bugs found while this spec was written. They have nothing to do with Metal, so they get their own
commit: "SDM CUDA: test MSB packing, keep the base frequency on the device".
1. SDMTrellisCUDATest.cxx, packBytesMSB: it calls testSDMTrellisPackBytes(true), so it repeats the LSB
   test and MSB packing is never tested. Pass false.
2. SDMTrellisCUDA.cu, initSDMTrellisBlockCUDA: when pData is in device memory, the call to itself for
   the CPU copy leaves out baseFrequency, so the default of 44100 is used and 48 kHz rates get the
   wrong splice filter. Pass baseFrequency. The player is not affected: PCMToDSDTrellis sets the data
   up in CPU memory.
   No test covers this. Add SDMTrellisCUDATest.initBlockOnDeviceKeepsBaseFrequency, for 44100 and
   48000 at DSD64: initSDMTrellisBlockCUDA into a CPU struct and into device memory
   (allocateSDMTrellisCUDABlockData), copy the second back, and compare the two spliceFilter members
   byte for byte. Also check that the CPU filters for 44100 and 48000 differ, so that the test cannot
   pass by accident.
Change nothing else in the CUDA files. They cannot be compiled or run on a machine without CUDA, so:
check the change by reading it, build on this machine to show that nothing else is affected, and write
in the log and in the final report that it is NOT COMPILED AND NOT RUN. Stuart checks it on a CUDA
machine with

	--gtest_filter='SDMTrellisCUDATest.packBytes*:SDMTrellisCUDATest.initBlockOnDevice*'

packBytesMSB has never tested the MSB path before, so a failure there may be an older bug in
kSDMTrellisPack rather than in this change.

## Not tested here

The CUDA fixes of step 1, Windows, Linux, a real Intel Mac, Apple GPUs other than this machine's. GPU
core counts and speeds differ, so what is fastest here may not be fastest everywhere.

## Log format

STATE first, rewritten every time, at most 15 lines: DONE or the reason for stopping; machine; steps
done and the next one; best version for Low and for High with their speed; iterations in a row without
an improvement; the count of step 0; "Not run: MSVC, GCC, real Intel Mac, other Apple GPUs, and the
CUDA fixes of step 1."
Then a table with one line per iteration: number, idea, Low ratio, High ratio, result, commit.
Then one entry per step or iteration, at most 15 lines.
