## STATE

- Machine linux-i7-2600K, Highway target SSE4 (4 lanes; no 8 lane float SIMD).
- Steps done: 1 (API, references, gates). Next: step 2 (4 lane Low kernel).
- 8 lane Low: not started. The 8 lane tests skip here; step 3 must be verified on an AVX2 machine.
- Step 1: all 4 lane Paths16 gates identical=1 (Low runs the reference's own scalar step);
  6 8 lane gates skipped; the High regression filter passes identical=1. No fix attempts.
- Report (Low vs High, 4 lane, 1 thread): DSD64 firstDifference=1351 differenceDB=-104.5;
  DSD128 517 / -148.9; DSD256 884 / -170.1. Divergence after the first difference is expected.
- Tree: run.sh carries a pre-existing mode-only change (+x, task setup); .qtcreator/ is untracked.
  Leave both alone; stage files by name; never commit them.
- Styles: test file separators are "//" + 91 dashes (93 chars, no leading space);
  SDMTrellisBlock_V12.cxx separators are " //" + 91 dashes (94 chars, one leading space).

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
