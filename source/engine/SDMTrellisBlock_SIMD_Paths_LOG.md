## STATE

- Machine linux-i7-2600K, Highway target SSE4 (4 lanes; no 8 lane float SIMD).
- Steps done: 1 (API, references, gates), 2 (4 lane Low kernel), 3 (8 lane Low kernel).
  Next: step 4 (benchmark and report).
- 8 lane Low: compiled, not run. Verify on an AVX2 machine with --gtest_filter=SDMTrellisBlock_V2_Test.V12_8Lane*
- Step 3: builds clean, exports present for every Highway target; step 3 filter 7 skipped here;
  4 lane Paths16 gates (7) and the High regression (identical=1) still pass. No fix attempts.
- Tree: .gitignore gains .qtcreator/* and run.sh a mode-only change (+x), both pre-existing
  and unrelated; leave both alone; stage files by name; never commit them.
- Styles: test file and SDMTrellis.h separators are "//" + 91 dashes, no leading space;
  SDMTrellisBlock_V12.h uses tab + " //" + 91 dashes; SDMTrellisSIMD.cxx export section
  uses "  //" + 91 dashes.

## Step 1 - API, references and gates (Low on the scalar step)

- Built: Paths enum (e_pathsLow=16 / e_pathsHigh=32), setPaths() / paths(), Worker_V12::setPaths(int),
  init() applies setMaxNoOfPaths(paths) to the block object and every worker, a paths argument in
  sdmTrellisBlockV12Step() (16 returns -1 until steps 2 and 3 add the kernels),
  SDMTrellisBlockPaths16Ref, and the tests V12PathsSelection, 12 Paths16 gates,
  V12_PathsLowVsHighReport.
- Filter "SDMTrellisBlock_V2_Test.V12PathsSelection:SDMTrellisBlock_V2_Test.*Paths16*Match*:SDMTrellisBlock_V2_Test.V12_PathsLowVsHighReport":
  8 passed, 6 skipped (8 lane). All six 4 lane gates identical=1 noDifferences=0 at DSD64/128/256
  against both references; slowest gate 7.7 s, report 12.9 s, all under 60 s. No fix attempts.
- High regression filter (V12_4LaneMatchesSDMTrellisDSD64, V12_4LaneBlockMatchesSDMTrellisBlockDSD64):
  both pass identical=1 - High unchanged.
- Learned: Low on the scalar step is bit identical to the references, so step 1's gates are
  identical=1; steps 2/3 only need the threshold (tie order may differ from the scalar step).

## Step 2 - 4 lane Low kernel

- Built: sdmTrellisSortKeys32_4Lanes_Network / _Impl — the High inline E2 network cut down
  (b0..b7, stages k=2..k=32, signed dS view kept; 15 stages, 72 intra + 24 pair rows, verified
  byte identical to the cut) — and sdmTrellisVibertiStep_V12_Paths16_Impl, a High kernel copy
  with only the >16 guard, 32 entry buffers, E1 to 32 keys and the m < 8 loop changed; plus
  exports, wrappers, routing, V12_4LaneSortNetwork32, three separator style fixes.
- Filter "SDMTrellisBlock_V2_Test.V12_4LaneSortNetwork32:SDMTrellisBlock_V2_Test.V12_4LanePaths16*":
  7 passed. Network: 200000 trials, 93 ms. Gates: DSD64 identical=1 both references; DSD128
  identical=1 vs SDMTrellis / snrDB=106.8 vs SDMTrellisBlock; DSD256 snrDB=155.5 / 146.2.
  Slowest gate 5.5 s, all under 60 s.
- High regression filter: both pass identical=1 - High unchanged.
- Fix attempt 1: the sort test copied the 8 lane test's random mode verbatim, but the signed
  view sorts only top-bit-clear keys; the Low kernel keeps the view (spec, SSE4 pcmpgtd win),
  so mode 1 was masked to 31 bits, after which all 200000 trials pass.

## Step 3 - 8 lane Low kernel

- Built: sdmTrellisSortKeys32_8Lanes_Network / _Impl — the 64 key High E2 network cut to keys
  0..31 (b0..b3, stages k=2..k=32, all three min-lane masks, unsigned Min/Max; 15 stages, 48
  intra + 6 vector-pair rows, every retained row verified byte identical to the 64 key source)
  — and sdmTrellisVibertiStep_V12_8Lanes_Paths16_Impl, a High kernel copy with only the >16
  guard, 32 entry buffers, E1 packing 32 keys (m < 4) and the E2 network call changed; plus
  exports, wrappers, routing (lanes 8 paths 16 now calls the kernel), V12_8LaneSortNetwork32.
- Filter "SDMTrellisBlock_V2_Test.V12_8LaneSortNetwork32:SDMTrellisBlock_V2_Test.V12_8LanePaths16*":
  7 skipped here (no 8 lane float SIMD). Mode 1 of the new test uses the full rng() range, as
  the 8 lane network compares unsigned.
- 4 lane filter (V12_4LaneSortNetwork32 + the six Paths16 gates): 7 passed. High regression
  filter: both pass identical=1 - High unchanged.
- Learned: stages up to k=32 never compare keys 32 or more apart, so the cut sorts keys 0..31
  for any input; the k=64 stage and b4..b7 only served keys above 31.