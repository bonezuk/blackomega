# SDMTrellisBlock version campaign log

## STATE

- Machine: linux-i7-2600K. Highway target: SSE4 (printed once per speed test).
- c_benchmarkSampleCount: 1900000 (pinned on iteration 1; never change). noCalls: 4.
- Split (iteration 1, threads=4): step 99.6%, splice-search 0.0%, pack 0.3% → splice
  search is under 5% and is NOT overridden by any version.
- Current best version: V2 — threads=1 452841, threads=4 1506168 dsd_per_sec (ratio 3.33).
- Kept versions (latest BENCH threads=1 / threads=4):
  - V2: 452841 / 1506168, i.e. -3.1% vs Baseline threads=1 467516 (noise between the
    two Baseline runs 1.3%, so a real difference; V2 is slower than Baseline).
  - V3: 356155 / 1167764 (-21.4% vs V2 threads=1). Rank-by-counting selection kernel;
    gate passed bit-identical. Kept (<=4 versions), but the slowest idea so far.
- Baseline (reference class, not a campaign version): 467516 / 1542616 (best of two runs).
- Streak: 1 of 3 (V3 failed to beat V2; V4 must beat 452841 by >2% to reset the streak).
- Tried:
  - V2 fused Highway step kernel (one 4-lane call per sample replaces the base's hash
    table + binary-search insertion-sort selection): kept, -3%.
  - V3 rank-by-counting selection in the kernel (16x16x4 broadcast compares per step):
    FAILED, -21.4%. Broadcast-heavy unrolled loops are slow on this machine.
- Measured V2 step split (threads=1, ticks/step): kernel 1039 (13%), hash reset 224 (3%),
  scalar select 6077 (76%), copy 643 (8%), total 7983. Select-loop counters (DSD64, 1T):
  cand/step 62.13, earlySkip 11.96, hashSkip 5.96, binSearch 44.22 (~4 iters each),
  shiftIters 319/step, replace 2.27, final list 31.80 (cap 32). Binary search + insertion
  shift of the sorted survivor list is the dominant term (~4600 of 6077 ticks).
- Iteration 3 (V4) plan: replace the scalar sorted-list maintenance with a full bitonic
  sorting network over 64 packed (costBits, idx) keys in the kernel, then a scalar
  dedup walk (sorted order -> first occurrence of each state is cheapest; cap maxNoPaths).

## Iteration 2 — V3: rank-by-counting selection kernel

Idea: keep V2's phases A-D (calc, path history, min/output-bit, prune+compact) and replace
the scalar selection with in-kernel rank-by-counting: for every compacted candidate count
how many other candidates have a lower (costBits, idx) key (costs stored as raw uint32 via
hn::BitCast so all comparisons share one mask type); keep candidates with rank < maxNoPaths
after dedup, in rank order. Hash reset moved into the kernel (phase B2). Gate: 12/12 pass
first attempt, V3 bit-identical (-300.0 dB) vs SDMTrellis and SDMTrellisBlock at
DSD64/128/256.

Speed (two separate program runs, best time):
  run1: V3 t1=356155 t4=1167764 | run2: V3 t1=352827 t4=1164060. TARGET SSE4.
Kept (3 versions <= 4, nothing to prune). -21.4% vs V2 threads=1: LOST. The 16x16x4 =
1024 broadcast-compare rank bodies are too slow here (GCC may not unroll -> runtime
branches, I-cache pressure, dependent accumulate chain). Lesson: avoid large
broadcast-heavy unrolled loops on this machine; prefer small loop-based stages.

## Iteration 1 — V2: fused Highway step kernel

Idea: the base picks survivors with a hash table plus a binary-search insertion sort per
candidate; V2 does the whole step in ONE fused 4-lane Highway kernel (calc via the filter
template, path step, min/output-bit scan, prune + hn::CompressStore compact) and rebuilds
the capped cost-ascending distinct-state list in scalar glue over the compacted list
(base selection semantics; slot-order scan, so ties may keep a different candidate —
allowed). Gate: 6/6 pass, bit-identical vs SDMTrellis (1 thread) and SDMTrellisBlock
(4 threads) at DSD64/128/256 (firstDifference=-1, noDifferences=0, differenceDB=-300.0).
Fix attempt 1 (test-only): the harness fed packed bytes to sdmTestDSDStreamsEquivalent,
which compares one bit per byte; both streams are now unpacked first.

Speed (1 warm-up + 5 runs, best time; two separate program runs):
  run1: Baseline t1=467516 t4=1542101 | V2 t1=452841 t4=1506069
  run2: Baseline t1=461216 t4=1542616 | V2 t1=447052 t4=1506168
Kept (only version, nothing to prune). V2 threads=1 is -3.1% vs Baseline; tie margin
max(2%, 1.3%) = 2% → real difference, V2 slower. Learned:
1. The first glue deduped survivors and fell back to the base step when >32 survived;
   that fired often. The capped sorted-list glue removed it: V2 t1 375344 → 452841.
2. The fused kernel is still ~3% behind the scalar base on SSE4 — the replaced selection
   was already tight. Next: dedup/cap inside the kernel (parent-pair test from the CUDA
   notes) so the glue pass disappears; check CompressStore cost on SSE4.
3. threads=4 is ≈3.3× threads=1 for BOTH versions → ~17% parallel overhead that is
   independent of the step algorithm (joins/balance); measure it in a later iteration.
