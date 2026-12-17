# SDMTrellisBlock version campaign log

## STATE

- Machine: linux-i7-2600K. Highway target: SSE4 (printed once per speed test).
- c_benchmarkSampleCount: 1900000 (pinned on iteration 1; never change). noCalls: 4.
- Split (iteration 1, threads=4): step 99.6%, splice-search 0.0%, pack 0.3% → splice
  search is under 5% and is NOT overridden by any version.
- Current best version: V4 — threads=1 889966, threads=4 2836768 dsd_per_sec (ratio 3.19).
- Kept versions (latest BENCH threads=1 / threads=4):
  - V4: 889966 / 2836768, +96.5% vs V2 and +90.4% vs Baseline threads=1. Bitonic sorting
    network selection in the kernel. Gate passed but NOT bit-identical: exact cost ties
    occur at a low rate and the comparator collapses a tied payload (spec allows a
    different tie handling); worst gate difference -91.8 dB vs the -90 threshold.
  - V2: 452841 / 1506168, -3.1% vs Baseline threads=1 467516 (noise 1.3%, real: V2 slower).
  - V3: 356155 / 1167764, -21.4% vs V2 threads=1. Rank-by-counting; slowest idea so far.
- Baseline (reference class, not a campaign version): 467516 / 1542616 (best of two runs).
- Streak: 0 of 3 (V4 beat the best and reset it; the next version that fails to beat
  889966 by >2%, i.e. stays below ~907765, starts a streak).
- Tried:
  - V2 fused Highway step kernel (one 4-lane call per sample replaces the base's hash
    table + binary-search insertion-sort selection): kept, -3%.
  - V3 rank-by-counting selection in the kernel (16x16x4 broadcast compares per step):
    FAILED, -21.4%. Broadcast-heavy unrolled loops are slow on this machine.
  - V4 bitonic sorting network over 64 (costBits, slot) keys + dedup walk in the kernel:
    kept, +96.5%. 21 stages / 672 comparators of independent vector ops beat both the
    scalar select (76% of the step) and the 1024-term counting ranks.
- V4 step estimate (threads=1, ticks/step): V2 total 7983 with select 6077; V4 runs 1.97x
  faster → ~4060 total, so sort+walk ≈ 3000 ticks vs 6077 for the scalar select.
- Facts that guide the next iterations:
  - Exact cost ties DO occur (V4 is not bit-identical; V2/V3 were). A tie-exact comparator
    (total order on (costBits, slot), ~3 extra ops per comparator) would restore
    bit-identity at unknown speed cost — iteration candidate.
  - threads=4 ratio 3.19 (V2: 3.33, Baseline: 3.30): ~17% parallel overhead remains.
  - perf stat unusable (perf_event_paranoid=4); counter instrumentation is the fallback.

## Iteration 3 — V4: bitonic sorting network selection in the kernel

Idea: replace V3's counting ranks with a full bitonic sorting network over the 64
(costBits, slot) keys (16 x 4-lane vectors, slot s in vector s>>2 lane s&3), generated
code: 21 stages, 672 comparators (Min/Max + 2 IfThenElse cross-vector; partner shuffle +
mask Xor intra-lane), the slot rides along with its cost as the payload; +inf padding
sorts above every real cost; one dedup walk keeps the first candidate per state until
maxNoPaths. The network was verified in a scalar simulation and 200k random trials
against real Highway. Phases A-D are the V3 kernel verbatim. Gate: 18/18 pass, first
attempt — but NOT bit-identical like V2/V3: exact cost ties occur at a low rate (first
difference at sample 31; worst gate difference -91.8 dB vs the -90 threshold, DSD64
4-thread gate): on equal bits the intra-lane comparator collapses the tied payload, a
different tie handling the spec allows. Not fixed (the gate is the criterion; a tie-exact
total-order comparator is a later iteration candidate).

Speed (two separate program runs, best time):
  run1: V4 t1=889966 t4=2793077 | run2: V4 t1=882527 t4=2836768. TARGET SSE4.
Kept; NEW BEST: +96.5% vs V2 threads=1 (452841 → 889966), +88.3% threads=4. Streak
reset to 0 of 3. Sort+walk ≈ 3000 ticks/step vs 6077 for the scalar select: independent
comparator stages pipeline well on this machine, the opposite lesson to V3's broadcast
ranks.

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
