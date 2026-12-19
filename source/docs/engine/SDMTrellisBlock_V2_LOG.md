# SDMTrellisBlock version campaign log

## STATE

STOP

- Machine: linux-i7-2600K. Highway target: SSE4 (printed once per speed test).
- c_benchmarkSampleCount: 1900000 (pinned on iteration 1; never change). noCalls: 4.
- Split (iteration 1, threads=4): step 99.6%; splice search <5%, NOT overridden.
- Current best: V12 — 1391689 / 4377060 (iteration 14 best-of-2, t1/t4). Final best.
  Kept versions (same session, best-of-2 t1/t4): V11 1320575/4090747,
  V10 1260349/3922965, V8 1189793/3693084. Suite: 29 tests.
- Baseline: 471351 / 1537467; iteration 14 noise 0.53% (468869/471351).
- Streak: 3 of 3 (V13 -4.0%, V14 +1.89% tie, V15 +0.66% tie) — stop rule fired.
- Tried:
  - V2 fused Highway step kernel: kept -3%; deleted by the four-version rule.
  - V3 rank-by-counting selection: failed, -21.4%; deleted.
  - V4 bitonic (cost, slot) network + dedup walk: kept, +96.5%; deleted by rule.
  - V5 packed-key bitonic network + same-bucket fixup: kept, +15.8%; deleted.
  - V6 skip-the-fixup collision test: failed, +0.3%. Deleted.
  - V7 vectorised phase-C min scan: deleted, +1.29% tie; saved ~45 ticks.
  - V8 drop V5's same-bucket fixup: kept, +15.2%.
  - V9 fuse copyStates into the E3b walk: deleted, tie (-1.5%, superseded by V11).
  - V10 generation-tagged hash table (B2 reset removed): kept, +4.7%.
  - V11 fuse copyStates into the walk (V10 base): kept, +3.0% (V9's idea, re-picked).
  - V12 signed-view E2 intra comparators (Highway codegen): kept, +2.9%, new best.
  - V13 branchless two-phase walk (probe + copy passes): failed, -4.0% t1; deleted.
  - V14 manual unroll of the walk's 8 state copies: tie (+1.89% t1 < 2%); deleted.
  - V15 inline phase-A filter computation (HWY_INLINE copy): tie (+0.66%); deleted.
- V12 split (iteration 12 rdtsc, threads=1, ticks/step, ~22 overhead/phase):
  A ≈340, B ≈58, C ≈353, D ≈280, E1 ≈77, E2 ≈612 (23%), E3b walk+copy ≈922 (35%).
- Facts (dead ends, do not retry):
  - Fused single-pass walk beats a branchless probe/copy split (OOO overlaps probe
    loads with copy stores; the duplicate branch is predictable enough).
  - Odd-even merge sort DEAD: cross comparator is full-lane, needs lane-closed
    4-groups; OE needs unaligned 7-groups. Partial networks change the kept set.
  - Phase C near floor (branchless minss+cmovbe). Highway unsigned uint32 Lt =
    pxor sign-flip; signed int32 Lt = bare pcmpgtd (V12's win).
  - GCC at -O2 keeps short loops rolled and the filter template out of line;
    unrolled/inlined copies (V14, V15) were real codegen wins under 2% — the
    step's remaining blocks are at their floors on this CPU.
- Post-campaign (2026-12-18, machine windows-tr-3970X, MSVC, target AVX2): V8, V10
  and V11 deleted (V12 is the only version left); V12 gained an 8 lane kernel beside
  the unchanged 4 lane one, entry below. Suite: 19 tests. The figures above are the
  Linux campaign's and still stand for the 4 lane kernel.
- Post-campaign (2026-12-19, same machine): both 8 lane kernels reworked, entry below.
  t1 dsd/s: 8 lane High 2491086 -> 5225870, 8 lane Low 4029337 -> 8310610; 4 lane
  kernels untouched (1954716 and 4507133 here).
- Renamed (2026-12-19): SDMTrellisBlock_V12 is now SDMTrellisBlockSIMD
  (inc/SDMTrellisBlockSIMD.h, src/SDMTrellisBlockSIMD.cxx), its tests SDMTrellisBlockSIMDTest
  (test/SDMTrellisBlockSIMDTest.cxx, was SDMTrellisBlock_V2_Test). Tests and BENCH labels
  lost the V12_ prefix (V12_8Lane_Low -> 8Lane_Low), the kernels are
  sdmTrellisViterbiStep_4Lanes / _8Lanes / _4Lanes_Paths16 / _8Lanes_Paths16, Worker_V12
  is WorkerSIMD, and Viberti is spelt Viterbi throughout the code. The entries in this
  log keep the names of their time.

## Post-campaign — 8 lane kernels reworked (windows-tr-3970X, AVX2): kept, High x2.1, Low x2.1

2026-12-19. Not a campaign iteration. Same machine and build as the entry below (Zen 2,
MSVC 14.44 Release, target AVX2). Question: the 8 lane Low kernel was slower than the 4
lane Low kernel (4029337 against 4536232 t1) and the 8 lane High only +28%. Only the two
8 lane kernels and their helpers changed (SDMTrellisSIMD.cxx); the 4 lane kernels, the
filter template, the callers and the tests are untouched.

Cause 1, 30% of the Low step: an AVX to SSE state transition per step. MSVC compiles the
file without /arch:AVX2, so scalar float code and the xmm6..15 saves are legacy SSE. The
256 bit ReduceMin result (min cost) was reloaded as a ymm after the vzeroupper to take
the scalar, so the kernel returned with the upper halves in use: a transition at the
epilogue and again at the first ymm instruction of the next call. Fix: reductions end on
the 128 bit halves; helpers are HWY_INLINE, never lambdas or calls with vector arguments.
The rule and the disassembly check are in the comment above the 8 lane helpers.
Cause 2: lane crossing permutes (vpermd / vpermps / vpermq: 2 uops, about 2 cycles
throughput and 6..8 latency on Zen 2). CompressStore, the 256 bit reductions, the
network's distance 4 rows and a vector copy back all use them.

What changed, with t1 dsd/s after each step (High / Low; start 2.37M / 3.87M):
1. Reductions on halves (cause 1): 2.76M / 5.41M.
2. D + E1 without compaction: every slot gets a key (cost bits & ~63) | slot built in
   registers, pruned and invalid slots as +inf, so they sort last. No CompressStore, no
   costBuf / stateBuf / dest->cand. The walk reads the slot from the key, is branchless
   on the duplicate test and only selects; phase F moves the survivors as vectors.
   Phase A inlined (was 2 or 4 real calls with a vzeroupper each): 3.31M / 6.75M.
3. New networks: keys as columns across the registers, a column sort on whole register
   pairs, then bitonic merges in flip form and a transpose. 64 keys: 182 Min / Max
   against 288; 32 keys: 70 against 108: 3.83M / 7.04M.
4. C + D straight line over all groups with valid masks; the scan position carries the
   "latency bits zero" flag of its parent, so the output bit and the keep masks never
   leave the vector domain. The network's widest flip on 128 bit halves. CountTrue
   replaced by a vector sum (Highway's popcount is a 25 instruction bit trick under
   MSVC without /arch:AVX): 4.00M / 7.87M.
5. Survivor records: phase A writes what a survivor needs as 16 byte records (two per
   parent, one per child: 4 by 4 transposes inside the 128 bit blocks, 8 interleaves
   and 4 stores each) and not to dest->states; phase F reads 8 records per plane and
   transposes back. Replaces 48 (Low) / 192 (High) vpermps lookups: 4.93M / 7.80M.
6. The walk stores a record code per survivor (a 64 entry table: the offsets of the
   slot's records) and phase F addresses the records with scalar loads. Before, F
   loaded the walk's scalar stores as a vector and waited on the store buffer:
   5.18M / 8.26M.

Tests: no test changed. "V12_*" + "speed_*": 35 passed. The 14 MATCH lines of the 8 lane
gates are identical, character for character, to the capture taken before the work, at
every step: the 8 lane output did not change by a bit (not required; the gate is the
threshold). V12_8LaneSortNetwork and V12_8LaneSortNetwork32 pass on the new networks.

Speed (1 warm-up + 5 runs, best time; t1 / t4; 3 program runs, t1 range):
  Baseline                  482351 /  1663863  (1 run)
  V12 4 lane High          1954716 /  6648492  (t1 1948380..1954716)
  V12 8 lane High, before  2491086 /  8467763
  V12 8 lane High          5225870 / 16874729  (t1 5169019..5225870)
  V12 4 lane Low           4507133 / 14313567  (t1 4478555..4507133)
  V12 8 lane Low, before   4029337 / 13607030
  V12 8 lane Low           8310610 / 25726503  (t1 8150910..8310610)
8 lane over 4 lane, t1: High x2.67, Low x1.84. 8 lane over itself before: x2.10, x2.06.

Where the Low step's time is now (sampled; the kernel is 81% of engine.dll's samples):
calc + scan + sort 54%, walk 23%, copy back 18%, exit 5%. The other 19% is the per
sample double precision code of SDMTrellisBlock around the kernel, shared with the 4
lane path and not looked at.

Learned:
1. Under MSVC, look at the disassembly of any 256 bit kernel for SSE code reached with
   the upper halves in use. It cost more than everything else found here.
2. On Zen 2 prefer shuffles inside the 128 bit blocks plus vinsertf128 / vextractf128
   (one cheap uop each) to any lane crossing permute.
3. A vector load of values just stored one at a time stalls until the stores retire;
   scalar or byte loads of a vector store or of scalar stores forward fine.
4. The walk is bound by its instruction count (20 per key, 2 stores, one mispredicted
   exit per step). A vector dedup (all pairs of parent states) was costed at more
   operations than the walk and not built.
5. Profiling without admin rights: a throwaway sampler (SuspendThread + GetThreadContext
   on the test program, addresses mapped onto dumpbin /disasm of the object file) was
   enough to split the step by phase. Not in the tree.
Not verified: GCC / Clang have not compiled the new code; nothing was measured on an
Intel core (the records use only in-block shuffles, which are cheap there too). The
network generator and its model check were throwaway scripts; the two sort tests are
the check.

## Post-campaign — V12 8 lane kernel (windows-tr-3970X, AVX2): kept, +28%

Not a campaign iteration: no new version class, the stop rule does not apply. Machine:
AMD Threadripper 3970X (Zen 2, AVX2 + FMA, no AVX-512), MSVC 14.44 Release, Highway
target AVX2. On this machine the 4 lane V12 kernel dispatches to AVX2 but uses 128 bit
vectors only (FixedTag<.., 4>).

Idea: a second kernel, sdmTrellisVibertiStep_V12_8Lanes, on 256 bit vectors; the 4
lane kernel is untouched. Per phase: A calc on groups of 8 parents (4 calls, not 8);
B and D 8 slots per vector; C vectorised (running minimum per lane + scan position,
one reduction; the scalar scan's tie order is kept); E1 padding and key packing in one
vector pass; E2 the same bitonic network as 8 vectors of 8 lanes (24 vector pairs + 120
in-vector rows against 80 + 176; in-vector rows are shuffle, pminud / pmaxud and an
immediate blend); E3b walk unchanged (scalar). SDMTrellisBlock_V12::init picks the
kernel for the block and its workers: 8 lanes when is8LanesFloatSupported(), else 4;
setLanes(e_lanesAuto | e_lanes4 | e_lanes8) overrides it for the tests.

Tests: every V12 gate and speed test exists per width (V12_4Lane*, V12_8Lane*); the 8
lane ones GTEST_SKIP without 8 lane float SIMD, so an SSE4-only machine keeps the 4
lane coverage. New: V12LanesSelection (the choice on every Highway target the CPU
runs), V12_8LaneSortNetwork (the compiled network against std::sort, 200k trials),
V12_8Lane*MatchesV12_4Lane* (8 lane against 4 lane, threshold gate). Gate: 16/16 pass
in Release. Both widths give the same figures against the references: DSD64 and DSD128
bit-identical; DSD256 724727 differences @ -174.4 dB (worst -166.8) vs SDMTrellis,
10772 @ -160.0 dB (worst -133.4) vs SDMTrellisBlock. 8 lane vs 4 lane at DSD64:
bit-identical, 1 and 4 blocks (not required; the gate is the threshold).

Speed (1 warm-up + 5 runs, best time; t1/t4, best of the program runs):
  Baseline              487703 / 1705288  (1 run)
  V12 4 lane, AVX2     1976788 / 6635158  (4 runs, t1 1969078..1976788)
  V12 4 lane, SSE4     2103724 / 6956089  (1 run, target forced; reference only)
  V12 8 lane, AVX2     2531126 / 8519190  (4 runs, t1 2508704..2531126)
8 lane is +28.0% t1 over the 4 lane kernel on AVX2 and +20.3% over it on SSE4. Kept;
Auto selects it.

Learned:
1. The 4 lane kernel is 6% slower on the AVX2 target than on SSE4 here (the filter
   step alone: 3.20 s against 2.49 s in sinusoidalDSD256BlockFilter_TimingPerTarget).
   Likely the FMA chain: MulAdd accumulates through 8 dependent FMAs on AVX2, where
   SSE4 keeps the multiplies off the critical path. Not investigated further.
2. Network variant tried: the distance-4 rows as LowerHalf / UpperHalf + Min / Max +
   Combine instead of SwapAdjacentBlocks + ConcatUpperLower: tie (2515472 / 2541448
   against 2508704..2531126), dropped for the simpler form.
3. The walk (35% of the 4 lane step on the Linux split) is still scalar and is now the
   largest block; C is no longer scalar in the 8 lane kernel.
Not verified: GCC / Clang have not compiled the 8 lane kernel, and the Linux machine
(SSE4) cannot run it. The network generator was a throwaway script and is not in the
tree; V12_8LaneSortNetwork is the check.

## Iteration 14 — V15: inline phase-A filter computation (TIE, deleted — STOP)

Idea: objdump showed GCC at -O2 kept the shared sdmCalcTrellisFilterBlock template
out of line — phase A issued 8 real calls per step (~340 ticks, 13% of the step).
V15 called a verbatim HWY_INLINE copy instead (Highway's portable always-inline;
the shared template is untouched, so kept versions' codegen is unchanged); codegen
confirmed the calls gone, body inlined into the rolled phase-A loop. Gate: 6/6
first attempt, BIT-IDENTICAL to V12 (first difference unchanged: DSD64 none;
DSD128 1567716 @ -147.4 dB; DSD256 2755629 @ -167.6 dB worst). BENCH run 1:
V15 1400803/4331025 vs V12 1391644/4214461; run 2: V15 1392733/4207658 vs V12
1391689/4377060; Baseline t1 471351/468869 (noise 0.53%). Best-of-2: V15 +0.66%
t1 — under the 2% margin → TIE, keep V12. Streak 3 of 3 → STOP; campaign ends,
V12 stands as final best (1391689/4377060). Deleted completely; suite 29/29
PASSED; tree round-tripped clean. Learned: the 8 calls were nearly free under OOO
(~10 ticks/step) — with walk (922), E2 (612) and C (353) at their floors, no
codegen idea left beats the tie margin on this CPU.

## Iteration 13 — V14: manual unroll of the walk copy (TIE, deleted)

Idea: objdump of V12 showed GCC at -O2 keeping the walk's 8-state copy row loop
rolled: 40 uops per kept survivor for 16 memory ops. V14 wrote the eight copies
out explicitly — portable, no pragmas — and codegen confirmed the state copies
dropped to 16 uops with the cost subtraction folded into the store. Gate: 6/6
first attempt, BIT-IDENTICAL to V12 (same stores in the same order). Speed
(best-of-2, noise 0.96%): V14 1451474 / 4457767 (t4/t1 3.07) vs V12 1424563 /
4207138 (2.95) = +1.89% t1, under the 2% margin → TIE, keep V12; V14 led run 1
(+6.4%) but trailed run 2 (-1.8%), distributions overlap. V14's t4 was the
session's best, but ranking is by t1. Deleted completely; streak 2 of 3. Lesson:
the codegen win was real but below the tie margin — the unrolled copy can be
re-layered on a future base. Next codegen target: phase A issues 8 real calls per
step (the filter template is not inlined at -O2). Suite 29/29 PASSED after
deletion; tree round-tripped clean.

## Iteration 12 — V13: branchless two-phase walk (FAILED, deleted)

Idea: rdtsc re-profile of V12 put the E3b walk+copy at ≈922 ticks/step (35%), the
largest block; the walk branched on every duplicate survivor and the duplicate
pattern varies step to step, so the branch was suspected of mispredicting often.
V13 split it: pass 1 probes every survivor with no data-dependent branch — an
unconditional generation mark (the entry's low bits are never read; caller zeroes,
walk reads high bits only — verified in source), kept[] recording, branchless keep
count — and pass 2 copies in a pure streaming loop. Gate: 6/6 first attempt,
BIT-IDENTICAL to V12 (kept set provably unchanged). Speed (best-of-2, noise
2.45%): V13 1361921 / 4274870 vs V12 1419144 / 4302387 = −4.0% t1, behind in BOTH
t1 runs (distributions disjoint) — deleted completely; streak 1 of 3. Lesson: the
fused walk's OOO engine overlaps the probe's dependent loads with the copy's store
throughput, and splitting serialises that overlap; pass 1's extra per-entry work
(unconditional hash store + kept[] write on duplicates) outweighs the branch
savings. The duplicate branch was evidently predictable enough. Suite 29/29 PASSED
after deletion; tree round-tripped clean.

## Iteration 11 — V12: signed-view E2 intra comparators (Highway codegen)

Idea (found by disassembly): the V11 SSE4 kernel compiled each of E2's 176 intra rows
to pshufd + 3 pxor + pcmpgtd + pblendvb — Highway 1.4.0 lowers unsigned uint32 Lt to a
sign-flip trick (two extra pxors); the cross rows' dead `lt` was already DCE'd (their
Min/Max lower to optimal pminud/pmaxud). Every packed key is < 0x80000000 (cost bits of
non-negative floats, padding 0x7f800000), so a signed int32 BitCast view orders
identically: rows became pshufd + pxor + pcmpgtd + pblendvb, verified in a standalone
codegen check first. Earlier this iteration the odd-even merge-sort idea (543 vs 672
comparators) was built and verified, then killed by lane-closure analysis (cross
comparators are full-lane ops; OE's cross set needs unaligned lane pairs) — STATE, do
not revisit. Gate: 6/6 first attempt, figures BIT-IDENTICAL to V11's (DSD64 −300.0;
DSD128 −147.4/−105.5; DSD256 −167.6/−109.3). Codegen: pxor 531→179, movdqa 682→449,
function −26% smaller. Speed (same-session best-of-2, noise 1.98%): V12 1368894 /
4370228 vs V11 1330208 / 4014832 = +2.9% t1 / +8.9% t4 (t4/t1 ratio 3.19); V12 ahead
in BOTH t1 runs (distributions disjoint) — outside max(2%, 1.98%), KEPT, new best;
streak reset to 0 of 3. Four-version rule deleted V5 (1031797, slowest): kernels,
.h/.cxx, tests (shared sdmCalcTrellisFilterBlock stays). Suite 29/29 PASSED.

## Iteration 10 — V11: fuse copyStates into the walk (V9's idea, re-measured)

Idea (V9's, re-selected by mistake — V9's fusion is on the tried list; the selection
analysed vectorising copyStates, not fusing it, and did not check the list): the walk
already holds each kept survivor's slot, so copying its 8 state floats, cost - minCost
and path into src's compact position n right there removes the caller's ~600-tick
second pass; the glue drops copyStates. Gate: 6/6 first attempt, figures identical to
V10's (bit-identical, as V9 also found). Speed (same-session best-of-2, noise 0.69%):
V11 1284028 / 4132350 vs V10 1247175 / 3952024 = +3.0% t1 / +4.6% t4, V11 ahead in
BOTH runs (+4.4%, +3.0%) — outside max(2%, 0.69%), KEPT, new best; streak reset to 0
of 3. Four-version rule deleted V4 (943150, slowest): kernels, .h/.cxx, tests (the
shared sdmCalcTrellisBlockFilter_* stay — base and other tests use them). Disclosure:
V9 tried this fusion in iteration 8, tied at -1.5% in a 2.3%-noise session (its two
dedicated runs differed 5.5%). This session is clean and both runs agree, so the clean
measurement supersedes the noisy tie: fusing moves port-bound traffic into the
branch-bound walk and overlaps it. Kept on the measurement; the re-selection was a
process error, logged here.

## Iteration 9 — V10: generation-tagged hash table, B2 reset removed

Idea: the base step's first act (stepMinCostAndResetHash) resets every reachable hash
entry to -1 before reading it — B2, ≈190-250 ticks/step of random scalar stores. The
kernel's walk never reads a mark's VALUE, only whether the state is marked THIS step.
V10 tags each mark with a step generation: mark = (gen << 6) | slot (slots < 64 since
noCandidates ≤ 32 caps the walk), and the walk keeps a state iff mark >> 6 == gen.
findSplice never touches the table, and the base fallback resets every entry it reads
first, so the non-SSE4 path is safe; the glue zeroes the table at init, bumps gen per
step, and wraps at 2^24 steps (zeroing, then restarting gen). Semantically transparent:
kept set and order identical to V8, so the gate had to equal V8's — and it did, 6/6 on
the first attempt (DSD64 identical=1, worst -105.5 dB, every difference position equal).

Speed (same-session best-of-2, noise 1.1%): V10 1227971 / 3949856 vs V8 1172716 /
3716023 = +4.7% t1 / +6.3% t4 — outside max(2%, 1.1%), KEPT, new best; streak reset
to 0 of 3. Five kept → the four-version rule deleted V2 (456980, slowest): kernels,
.h/.cxx, tests, and the stepSpliceSplit diagnostic that instantiated it. Lesson:
removing work that was pure overhead (random stores whose values nobody reads) is
worth ~4.7% — the same class of win as V8's fixup removal.

## Iteration 8 — V9: fuse copyStates into the E3b walk

Idea: copyStates (≈630 ticks/step, 20%) re-reads the slots the walk had just written:
per kept survivor it loads src->cand[i], then copies 8 strided state floats, cost minus
minCost and the path from dest into src. V9 does that copy inside the walk, on the spot
— the copies are independent of the walk's hash chain, so they should overlap it — and
the caller skips copyStates. src->cand is write-only in the kernel flow (phase A reads
parents by position; findSplice and copyTrellisFrom never read it), verified first. The
final memory state is identical to V8's, so the gate had to match V8's bit-for-bit —
and it did, on the first attempt (6/6, DSD64 identical=1, worst -105.5 dB, every
difference position equal to V8's).

Speed: dedicated runs V9 t1 1241519 / 1176127. The full speed filter then ran twice for
this iteration's noise (Baseline 475737 vs 465035 = 2.3%): same-session best-of-2
V8 1233356 vs V9 1214759 = -1.5%; cross-session bests +0.66%. Every aggregation is
under max(2%, 2.3%) → TIE, keep the older version. Deleted. Lessons: the copy is
memory-port-bound (~21 memory ops per survivor) — moving it into the walk moves traffic
but removes none, and the walk's ILP slack did not absorb it; cross-session timings
drift up to ~5%, so the incumbent must be re-measured in the challenger's session.

## Iteration 7 — V8: drop the same-bucket fixup

Idea: V5's rdtsc split put E3a (the same-bucket insertion-sort fixup) at ~445 ticks/step.
Instrumenting it: runs/step ~62.1 (~ written ~ 62) and ins/step ~0.00 (maxRunIns 1) over
524288 steps — bucket runs of length >=2 are rare, so the fixup's 64-iteration branchy run
scan is pure overhead and its insertion sorts never fire. V8 = V5 without E3a: the walk
runs in ascending (bucket, slot) order; inside a bucket run the keys keep their ascending
slot order instead of being re-sorted by raw cost — a tie handling the spec allows (V4
precedent). Verified first by disabling E3a in place and running the gates.

Gate: 6/6 on the first attempt. DSD64 BIT-IDENTICAL (-300.0); worst -105.5 dB vs -90.0
(15.5 dB margin), divergence rare (first difference at sample 1.4M+).

Speed (two separate program runs, best time):
  run1: V8 t1=1144197 t4=3760101 | run2: V8 t1=1187282 t4=3731490. TARGET SSE4.
Best 1187282 / 3760101: +15.2% threads=1 / +14.8% threads=4 vs V5 — new best, streak
reset to 0 of 3. The four-version rule fired: V3 (slowest, 356155) deleted completely
(.h/.cxx, kernel, tests), reconfigured. Lessons: measure an overhead before assuming it
pays (the fixup's insertions never ran); a deleted 13% term beats a vectorised one.

## Iteration 6 — V7: vectorised phase-C min scan

Idea: the A-D rdtsc split showed phase C (the scalar min scan, ≈349 of ≈1150 ticks) is
the largest scalar term of the step. V7 replaces it with a vectorised pair minimum of
(cost bits, scan position) over all 64 slots in the integer domain — exact cost ties
break by scan position, matching the base's strict < bit-for-bit: 16 x 4-lane reduction
plus a two-round horizontal pair minimum. Verified by a standalone Highway test of the
exact code pattern (200k random trials vs the base scan, incl. heavy ties). Two bugs
caught pre-gate: a wrong parent-slot expression, and a wrong Per4LaneBlockShuffle
convention (empirically <a,b,c,d> = (v[d],v[c],v[b],v[a]), the reverse of the assumed
rotate). Gate: 6/6 BIT-IDENTICAL (-300.0 dB) on the second fix attempt.

Speed (two separate program runs, best time):
  run1: V7 t1=1028760 t4=3315177 | run2: V7 t1=1044042 t4=3325981. TARGET SSE4.
Best 1044042 / 3325981: +1.29% threads=1 / +1.53% threads=4 vs V5 — both inside the
max(2%, noise) = 2% tie margin → TIE, keep the older version. Deleted (files removed,
V5 restored). Streak: 2 of 3. Lessons: the scalar min scan over ≤64 slots is already
near-optimal here (~45 ticks saved); written > 32 in 98% of steps, killing any 32-key
fast path; verify Highway shuffle conventions empirically.

## Iteration 5 — V6: skip the fixup on a vectorised collision test

Idea: V5's fine rdtsc split showed the scalar same-bucket fixup (E3a) costs ≈445
ticks/step (13%) — its cost is the branchy 64-iteration run scan, since collisions
inside runs are the exception. V6 adds a vectorised test over all 63 adjacent pairs
(shifted-load bucket compare, fold into one mask, ~110 ops) and runs the scalar fixup
only when a collision is found; the skip is exact because a length-one run is what the
fixup leaves untouched. First gate attempt FAILED: the loop missed the adjacent pairs
inside the first vector (pairs 0-1, 1-2, 2-3), so a collision between the two cheapest
survivors skipped a needed fixup (4 of 6 gates showed diffs). Fixed by an explicit
vector-0 comparison (lane 0 masked, no predecessor); gate then 6/6 BIT-IDENTICAL,
one fix attempt used.

Speed (two separate program runs, best time):
  run1: V6 t1=1033535 t4=3270498 | run2: V6 t1=1011573 t4=3246134. TARGET SSE4.
Best 1033535 / 3270498: +0.3% threads=1 (inside 1.3% noise), -0.2% threads=4 vs V5.
FAILED to beat the best by >2%. Lesson: bucket collisions are common on real signals
(64-ULP quantisation), so the fixup usually runs anyway and the test's branch
mispredicts; the scalar scan's cost is bookkeeping the vector test cannot beat by
enough. Deleted (files removed, V5 restored). Streak: 1 of 3.

## Iteration 4 — V5: packed-key bitonic sort

Idea: rdtsc instrumentation of V4 showed the (cost, slot) network is 45% of the step and
spill-bound (32 live vectors vs 16 XMM registers; 925 xmm memory ops in the function).
V5 packs the slot into the six low mantissa bits of the cost (key = (costBits &
0xFFFFFFC0) | slot), so the network sorts 16 packed uint32 vectors: 16 live vectors,
3-op cross comparators (Lt+Min+Max), 4-op intra comparators, no payload vectors. A
costs-only experiment (no payloads, Or-fold sink) measured E2 1760 → ~800 ticks and the
whole step at 1234485 dsd/s, validating the direction. Quantisation can only reorder
costs inside one 64-ULP bucket; a stable insertion-sort fixup over the raw cost bits
restores exact (cost, slot) order inside every bucket run, and distinct keys mean no
tie collapse. Python simulation (20k trials vs a faithful baseline transcription):
set-identical in the distributed-cost regime; tie-mode diffs are cap-boundary artifacts
of the class V4 passed on. Standalone Highway test: 200k trials strictly ascending +
permutation. Gate: 6/6 V5 gates pass FIRST attempt and are BIT-IDENTICAL (-300.0 dB) —
better correctness than V4.

Speed (two separate program runs, best time):
  run1: V5 t1=1030751 t4=3256757 | run2: V5 t1=1021018 t4=3275828. TARGET SSE4.
Kept; NEW BEST: +15.8% vs V4 threads=1 (889966 → 1030751), +15.5% threads=4. Streak
reset to 0 of 3.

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
