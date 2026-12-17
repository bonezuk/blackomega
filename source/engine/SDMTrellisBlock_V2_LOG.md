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
- Baseline (reference class, not a campaign version): 467516 / 1542616 (best of two runs).
- Streak: 0 of 3 (V2 is the current best version; no version has failed to beat it).
- Tried:
  - V2 fused Highway step kernel (one 4-lane call per sample replaces the base's hash
    table + binary-search insertion-sort selection): kept, -3%.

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
