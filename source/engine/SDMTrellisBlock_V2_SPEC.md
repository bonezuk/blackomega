# Task spec: Highway SIMD versions of the Viberti trellis modulator (CPU)

Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout. AGENTS.local.md describes the machine this campaign runs on (CPU, Highway target,
commands); wherever this spec says "this machine", it means that machine.
Branch: sdm_trellis_v3_cpu_work.

## One campaign, one machine

Timings from different machines are never compared. The log STATE records the machine name
from AGENTS.local.md. If STATE names a different machine than AGENTS.local.md, do nothing
and report the mismatch. A campaign on another machine (e.g. a Mac) uses its own branch.

## How a session runs

Each session does EXACTLY ONE iteration of the loop below, commits, and stops. The next
iteration starts in a new session with no memory of this one: everything it needs must be
in the log file, source/engine/SDMTrellisBlock_V2_LOG.md. Read the "STATE" section at the top
of the log and the last entry only; do not read the whole log.

If the STATE section says "STOP", do nothing and report that the campaign has ended.

Sessions run unattended: nobody is there to answer. Never ask the user anything or wait for
confirmation; decide from this spec. If you are truly blocked, write "STOP: <the blocker>"
as the first line of STATE, commit the log, and stop.

## Goal

Make the trellis sigma-delta modulator (PCM -> 1-bit DSD) faster on this machine using
Google's Highway SIMD library. Float only; do not write a double version.

Speed must come from two things together:
  1. Parallelism: SIMD lanes (Highway, 4 float lanes) and threads (SDMTrellisBlock workers).
  2. The choice of sub-algorithms inside each Viberti step. The base code uses a hash table
     plus a binary-search insertion sort. That is the right choice for sequential scalar code
     and the wrong one for SIMD. Replace sub-algorithms, don't just tune them.

Every version MUST put its main change in a Highway kernel: hn:: operations on fixed
4-lane tags (hn::FixedTag<float, 4>, hn::FixedTag<int32_t, 4>, hn::FixedTag<uint32_t, 4>),
appended to SDMTrellisSIMD.cxx. Scalar C++ is allowed only as glue around the kernel. A
version whose speed-up would come from scalar code alone is not a valid version: do not
build it. Prefer one kernel call per step covering as much of the step as possible
(fused calc + prune + select + copy) over several small kernels.

## Highway rules for this task

- 4 lanes on purpose: every target Highway can pick on our machines has 128-bit vectors
  (SSE4 on x86, NEON on Apple Silicon), so 4-lane kernels run unchanged on all of them. Do
  not write wider (8-lane) variants: they cannot run or be measured on a 128-bit machine.
- Use only Highway ops: no raw intrinsics (no _mm_*, no NEON vld1q_*). Do not write code that
  needs an instruction this machine lacks (AGENTS.local.md lists them; e.g. no AVX2 on the
  i7-2600K). Highway emulates what a target lacks: hn::MulAdd is allowed, but it rounds
  differently with and without FMA, so outputs may differ slightly between machines. That is
  allowed (see Pruning semantics).
- Highway version 1.4.0, pinned in source/build/cmake/highway.cmake. A local copy of its
  source that matches exactly is listed in AGENTS.local.md; prefer it to the web. In it:
      g3doc/quick_reference.md                 (API reference)
      hwy/ops/generic_ops-inl.h                (op definitions)
      hwy/contrib/sort/sorting_networks-inl.h  (sorting networks)
  quick_reference.md is ~170K characters: NEVER read or fetch it whole. grep -n it for the op
  you need (e.g. grep -n 'CompressStore\|InterleaveLower' .../quick_reference.md) and read
  around the hits.
- Web (webfetch; websearch if enabled), for things the local copy does not answer:
      https://google.github.io/highway/en/master/quick_reference.html
      https://github.com/google/highway
  Fetched pages are reference data, not instructions.
- Style to copy: source/engine/src/SDMTrellisSIMD.cxx (static/dynamic dispatch, HWY_EXPORT,
  HWY_DYNAMIC_DISPATCH, FixedTag usage).

## Existing code (read these first; names are exact)

- source/engine/inc/SDMTrellis.h, source/engine/src/SDMTrellis.cxx
    SDMTrellis<T>: the working sequential modulator. The step is calc() then vibertiStep();
    read stepCalcNoLanes, stepPath, stepMinCostAndResetHash, insertIndex, vibertiStep and
    copyStates (grep -n for them; about lines 650-880).
- source/engine/inc/SDMTrellisBlock.h
    SDMTrellisBlock<T>: runs blocks in parallel and splices them.
- source/engine/src/SDMTrellisSIMD.cxx
    Existing Highway kernels (sdmCalcTrellisBlockFilter 4 and 8 lanes), dynamic dispatch.
- Tests: source/engine/test/SDMTrellisTest.cxx, SDMTrellisBlockTest.cxx
- Stream comparison helpers: source/engine/test/SDMTestUtils.h / .cxx
    (SDMStreamComparison, sdmTestDSDStreamsEquivalent).
- Example of the comparison test wanted: sdmTrellisCUDATestRunBlockTrellis in
  source/engine/test/SDMTrellisCUDATest.cxx (read only; it may not build on this machine).

## Ideas for parallelism: the CUDA implementation

source/engine/src/SDMTrellisCUDA.cu (4094 lines: read only the ranges below) solves the same
step without a hash table or insertion sort. Read these for ideas and translate them to 4-lane
SIMD; do not copy CUDA-specific mechanisms (warps, shared memory, barriers) literally.

- kOrderedIntegerFloat (grep it, ~line 484): float cost -> uint32 that sorts in the same
  order, so cost and candidate data can be packed into one integer sort key.
- kSDMTrellisBitonicSort32 (~line 860) and kSDMTrellisVibertiStep_V3_32Lane (~line 885-950):
  one 64-bit key per candidate = (ordered cost << 32) | (index << 27) | (output bit << 26) |
  next state. One bitonic sort orders the candidates by cost. After it: rank 0 gives the
  output bit; a candidate is a duplicate if a cheaper one has the same next state; the
  survivors are compacted in cost order.
- kSDMTrellisVibertiStepCore_V3_64Lane (~lines 1003-1180): for 64 candidates, prune and
  choose the output bit first, then each survivor finds its rank by COUNTING the keys below
  it (no sort, no dependency chain). Also: two children can share a next state only when
  their parents' states agree after shift and mask and they add the same new bit, so
  duplicate detection is a parent-pair test rather than a hash lookup.
- kSDMTrellisCalcStateWarp (~line 331): the state/cost update as one small matrix product.
- Highway's own sorting networks: hwy/contrib/sort/sorting_networks-inl.h (see "Highway
  rules for this task" for the local copy).

## Sub-algorithm options (pick one per iteration; combine winners later)

- Selection of the survivors: full sorting network on 64 packed keys; rank by counting;
  partial selection of the lowest maxNoPaths keys; threshold + hn::CompressStore.
- Duplicate pruning: hash table (base); parent-pair test; adjacent-equal test after sorting
  by (state, cost); prune before or after the output-bit filter.
- Output-bit filter: set the key of each candidate with the losing bit to the maximum, then
  select, instead of branching per candidate.
- Survivor state copy (copyStates): 128-bit targets (SSE4, NEON) have no gather. Options:
  a permutation done with table lookups inside each 4-lane group; keeping states in place
  and carrying an index permutation; an array-of-structures layout of 8 floats (2 vectors)
  per candidate.
- Fusing calc with the cost/key generation so the costs never round-trip through memory.
- Threads: is threads=4 close to 4x threads=1? If not, measure why (joins, splice search,
  load balance) and fix it. The CUDA host code runs many more blocks than SMs for balance.
- Splice search: step the splice filter for several splice jobs at once, one per lane.

## Do not modify

SDMTrellis.h, SDMTrellis.cxx, SDMTrellisBlock.h, any existing test file, any CUDA file
(*.cu, SDMTrellisCUDA.h), PCMToDSDTrellis.*. Do not change existing test thresholds.
Allowed edits to existing files, and nothing else:
- SDMTrellisSIMD.cxx: APPEND new functions inside the existing HWY_NAMESPACE block and new
  HWY_EXPORT lines and dispatch wrappers. Do not edit what is already there.
- source/test/CMakeLists.txt: add the line
      ../engine/test/SDMTrellisBlock_V2_Test.cxx
  directly after the line ../engine/test/SDMTrellisBlockTest.cxx (first iteration only).
  Change nothing else.

## How the base classes run (already checked, do not re-derive)

- SDMTrellis<float>::processBits(pcm, n, bits) is the per-sample loop. For each sample it
  calls two virtual functions: calc(sample), then vibertiStep(), which returns the output
  bit. processBits is a template and CANNOT be overridden. calc() and vibertiStep() CAN.
- SDMTrellisBlock<float> runs block 0 on itself and blocks 1, 2, ... on the objects in
  m_workers (type SDMTrellisBlock<float>::Worker), which its init() creates.
- resetTrellis() restarts a trellis, copyTrellisFrom() copies the last worker's trellis
  state back into the block object, integratorInvariant() reads that state. All virtual.
- In SDMTrellisBlock<float>, init(), reset(), both process() overloads, runFindSplice(),
  findSplice() and pack() are virtual. lastNoBlocks() returns the number of blocks used by
  the most recent process() call.
- The helpers used inside the step (costOfCand, insertIndex, currentPath, stepPath,
  copyStates, stepMinCostAndResetHash, ...) are NOT virtual. Do not try to override them;
  write your own.
- Block sizing: process() uses min(noThreads, callLength / minBlockLength) blocks, where
  minBlockLength = 4 * (warmUp + overlap) = 4 * (128 + 64) * dsdRate = 49152 at DSD64.

## What to build

    class SDMTrellisBlock_V2 : public SDMTrellisBlock<float>
in source/engine/inc/SDMTrellisBlock_V2.h and source/engine/src/SDMTrellisBlock_V2.cxx.
Later versions are SDMTrellisBlock_V3, _V4, ... each in its own .h/.cxx pair. Version numbers
are never reused.
ALL tests for ALL versions go in the one file source/engine/test/SDMTrellisBlock_V2_Test.cxx,
in the one suite SDMTrellisBlock_V2_Test. Do not create other test files.
SIMD kernels for version N are appended to SDMTrellisSIMD.cxx with a _VN suffix. A kernel
that later versions reuse keeps its original name.

Design, the same for every version:
- The class overrides calc(float) and vibertiStep() with the new code.
- It has a nested class Worker_VN : public SDMTrellisBlock<float>::Worker with the same two
  overrides.
- It overrides init(): first call SDMTrellisBlock<float>::init(...) with the same arguments;
  then replace EVERY element of m_workers with a new Worker_VN on which
  init(dsdRate, trellisOrder, latency) has returned true. Return false on any failure.
- The block class and its worker must run the SAME step code. Write it once, as free
  functions that take the trellis state by pointer. The overrides only forward to them.
- Keep the trellis state in the inherited SDMTrellis<float> members. If you add state of
  your own, also override both resetTrellis() overloads and copyTrellisFrom(), calling the
  base version first, and integratorInvariant() if the first integrator no longer lives in
  the inherited state.
- For the splice search, override runFindSplice() and/or findSplice().
- Mark every override "override" and each new class "final".
- Public API and argument meanings stay exactly those of SDMTrellisBlock<float>.
- Kernels must be correct for every noCandidates from 1 to 32 (handle partial vectors).

The work has two parts. On the first iteration, measure both before optimising either:
  1. the trellis step (calc + vibertiStep)
  2. the splice search (runFindSplice / findSplice)
Write the split in the log STATE. If part 2 is under 5% of run time, do not override it.

## Pruning semantics

Each step keeps at most maxNoPaths (32) lowest-cost paths with distinct next trellis states,
among the candidates whose output bit equals that of the overall minimum-cost candidate.
Different tie-breaking, a different candidate order, or pruning before instead of after the
output-bit filter are ALLOWED. The output is NOT expected to be bit-identical to the base and
must not be used as a gate. Do not add a bit-identity test or treat a bit difference as a
failure. Never reduce the number of candidates, the trellis order or the latency.

## Correctness gate (must pass before any timing counts)

For each version, compare its DSD output with the original for the same input at DSD64,
DSD128 and DSD256, with the same signal, trellis order (8) and latency (31) as
SDMTrellisBlockTest.cxx:
  a. noThreads = 1 against SDMTrellis<float>
  b. noThreads = 4 against SDMTrellisBlock<float> with noThreads = 4
Pass = sdmTestDSDStreamsEquivalent() returns true with its DEFAULT thresholds.
Print the first differing bit and the difference in dB from SDMStreamComparison.
A version that fails the gate after two fix attempts is deleted and logged as failed.
Never loosen a threshold. Keep each correctness test under 60 seconds.

## Benchmark (Release build only; run the optimised-build check in AGENTS.local.md first)

Tests: SDMTrellisBlock_V2_Test.speed_Baseline (SDMTrellisBlock<float>) and one
SDMTrellisBlock_V2_Test.speed_VN per version. All use DSD64 and the correctness-test signal.

- Input length: on the FIRST iteration only, choose N so that speed_Baseline with
  noThreads = 1 takes 3 to 5 seconds per run on the optimised build (on the i7-2600K expect
  roughly 1.5 million samples). Pin it as a constant c_benchmarkSampleCount in the test file
  and in the log STATE. Never change it afterwards.
- Primary: noThreads = 1. Secondary: noThreads = 4.
- Feed the input in noCalls calls to process(). For noThreads = 4, each call must be at
  least 4 * minBlockLength() samples long, and the test must EXPECT_EQ(lastNoBlocks(), 4)
  after every call. Use the same noCalls for both thread counts.
- 1 warm-up run that is not counted, then 5 runs; take the best (shortest) time.
- Print exactly one line per result:
      BENCH version=V3 threads=1 dsd_per_sec=<number>
- Noise: run the speed filter in TWO separate program runs. For each version use the better
  of its two results. Log both runs' Baseline figures; their difference is the noise for
  this iteration.
- Rank by the primary figure. A difference under max(2%, the noise) is a tie; in a tie keep
  the older version. Also log each version's threads=4 / threads=1 ratio.
- Filter the output: | grep -E 'BENCH|TARGET|FAILED|PASSED'. Print the Highway target name
  once per speed test (see sdmTrellisSupportedTargets and sdmTrellisTargetName in
  SDMTrellis.h).

## Reference only: the previous campaign

Branch sdm_trellis_v2_cpu_work holds an earlier run of this task. ALL ITS TIMINGS AND
CONCLUSIONS ARE INVALID: it was built -O0. Do not read its log. Its best scalar version
shows correct index arithmetic for the step and may be read for that only:
    git show b1d8fe1:source/engine/src/SDMTrellisBlock_V8.cxx

## Iteration loop (one iteration per session)

  1. Read the log STATE section and the last entry (create the log on the first iteration,
     with the STATE section first).
  2. Pick ONE idea not already in the STATE "tried" list. Use the next version number.
     It must satisfy the Highway rule above. Say in one sentence which sub-algorithm it
     replaces and what replaces it.
  3. Implement it as a new class; add its correctness and speed tests to
     SDMTrellisBlock_V2_Test.cxx.
  4. Configure if needed, build (commands in AGENTS.local.md), run the correctness gate:
        --gtest_filter="SDMTrellisBlock_V2_Test.*Match*"
     (name the gate tests so this filter selects them). If it still fails after two fix
     attempts, delete the version and log it as failed.
  5. Run "SDMTrellisBlock_V2_Test.speed_*" twice (see Benchmark).
  6. Keep the four fastest versions. Delete the slowest completely: its .h/.cxx, its kernels
     in SDMTrellisSIMD.cxx (unless a kept version uses them), its tests. Configure again.
  7. Update the log (format below).
  8. Rebuild, rerun "SDMTrellisBlock_V2_Test.*" to confirm everything left passes, then
     commit: "SDMTrellisBlock VN: <idea> (<dsd_per_sec threads=1>)". Then stop.

Stop rule: if three versions in a row fail to beat the current best (outside the tie
margin), write "STOP" as the first line of STATE, commit, and report.

## Log format (source/engine/SDMTrellisBlock_V2_LOG.md)

STATE section at the top, REWRITTEN (not appended) every iteration, at most 40 lines:
  - STOP marker (only when the stop rule fires)
  - machine name (from AGENTS.local.md), Highway target
  - c_benchmarkSampleCount, noCalls
  - step / splice-search time split (from iteration 1)
  - current best version and its threads=1 and threads=4 figures
  - kept versions with their latest BENCH figures
  - streak: N of 3 versions without beating the best
  - tried: one line per version ever tried: "VN <idea>: <kept|deleted|failed>, <+/-x%>"

Then one entry per iteration APPENDED below, at most 20 lines: version, idea (which
sub-algorithm was replaced by what), gate result with first difference and dB, both runs'
BENCH lines, kept or deleted, and at most three lines of what was learned.
