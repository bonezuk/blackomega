# Task spec: Low and High path settings for the SIMD trellis (SDMTrellisBlock_V12)

Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout. AGENTS.local.md describes the machine this task runs on; wherever this spec says
"this machine", it means that machine.
Branch: sdm_trellis_v3_cpu_work.

## Goal

SDMTrellisBlock_V12 keeps 32 paths per Viberti step, so every step evaluates 64 candidates
(each path has two children). This is the "High" setting. Add a "Low" setting that keeps 16
paths, so every step evaluates 32 candidates, with its own SIMD kernels for both kernel
widths (4 lane and 8 lane). Low runs fewer DSD samples per second of work, so a caller can
pick the setting that a given CPU can sustain in real time. The CUDA implementation already
has the same two sizes (its 32 lane and 64 lane kernels).

The four variations when this task is finished:

| Setting | Paths kept | Candidates | 4 lane kernel            | 8 lane kernel                   |
|---------|------------|------------|--------------------------|---------------------------------|
| High    | 32         | 64         | exists, do not change    | exists, do not change           |
| Low     | 16         | 32         | NEW (step 2)             | NEW (step 3)                    |

This task OVERRIDES one rule of SDMTrellisBlock_V2_SPEC.md: Low deliberately reduces the
number of candidates. Do not read SDMTrellisBlock_V2_SPEC.md; everything needed is here.

## How a session runs

The work is four steps. Each session does EXACTLY ONE step, commits, and stops. The next
session starts with no memory of this one: everything it needs is in this spec and the log,
source/engine/SDMTrellisBlock_SIMD_Paths_LOG.md. Read the log's STATE section and its last
entry only.

- If the log does not exist, the next step is step 1: create the log (format at the end).
- If STATE says DONE or starts with "STOP", do nothing and report it.
- Sessions run unattended. Never ask the user anything. If you are truly blocked, write
  "STOP: <the blocker>" as the first line of STATE, commit the log, and stop.
- Before you start, check that the branch is sdm_trellis_v3_cpu_work and the tree is clean
  (git status). If not, write STOP and stop.

## This machine and the 8 lane kernels

The 8 lane kernels need 256 bit vectors (AVX2 and up). If this machine has no 8 lane float
SIMD (the i7-2600K has none: SSE4 only), then:
- the 8 lane code is still COMPILED here, for Highway's AVX2 target, so a compile error in
  it is a real error and must be fixed;
- the 8 lane tests are skipped (GTEST_SKIP) and the 8 lane speed tests print nothing;
- the log records "8 lane Low: compiled, not run" and the filter an AVX2 machine must run
  to verify it (see step 3).
Never weaken or delete a test because it is skipped here.

## Existing code (names are exact; find them with grep -n, never read a whole file)

- source/engine/inc/SDMTrellisBlock_V12.h, source/engine/src/SDMTrellisBlock_V12.cxx
    The class. Read all of the .cxx (about 330 lines) and the class declaration at the end
    of the .h. Already has setLanes(e_lanesAuto | e_lanes4 | e_lanes8) and lanes(): copy
    their pattern for the new setting. The free function sdmTrellisBlockV12Step() runs one
    step for the block object and its workers; it returns -1 when the kernel did not run,
    and the caller then runs the base scalar step (SDMTrellis<float>::calc, vibertiStep).
- source/engine/src/SDMTrellisSIMD.cxx (about 1450 lines; NEVER read it whole):
    sdmTrellisVibertiStep_V12_Impl          the 4 lane High kernel (~lines 265-785).
                                            Its sorting network (phase E2) is inline,
                                            ~lines 402-733, one 300-character line per
                                            compare-exchange.
    sdmTrellisSortKeys64_8Lanes_Network      the 8 lane High network, its own function.
    sdmTrellisSortKeys64_8Lanes_Impl         the network wrapper used by a unit test.
    sdmTrellisVibertiStep_V12_8Lanes_Impl    the 8 lane High kernel.
    At the end of the file, after "#if HWY_ONCE": the HWY_EXPORT lines and the dispatch
    wrappers (sdmTrellisVibertiStep_V12, _V12_8Lanes, sdmTrellisSortKeys64_8Lanes).
- source/engine/inc/SDMTrellis.h
    is8LanesFloatSupported(), sdmTrellisSortKeys64_8Lanes(), sdmTrellisSetTarget(),
    sdmTrellisSupportedTargets(), sdmTrellisTargetName(). setMaxNoOfPaths(int) is public on
    SDMTrellis<T> and accepts 2..32; the default is 32 (c_maxNoSDMTrellisPaths, SDMSort.h).
- source/engine/inc/SDMTrellisBlock.h
    SDMTrellisBlock<float>::init() creates the workers (m_workers, protected) and does NOT
    pass a path limit to them.
- source/engine/test/SDMTrellisBlock_V2_Test.cxx
    All V12 tests, suite SDMTrellisBlock_V2_Test. Copy the pattern of: gateVsSDMTrellisV12,
    gateVsSDMTrellisBlockV12, SKIP_WITHOUT_8_LANES, V12LanesSelection, V12_8LaneSortNetwork,
    runSpeedBench and speed_V12_4Lane / speed_V12_8Lane.

## Do not modify

- The two High kernels, sdmTrellisVibertiStep_V12_Impl and
  sdmTrellisVibertiStep_V12_8Lanes_Impl, and sdmTrellisSortKeys64_8Lanes_Network: not one
  character. High must give exactly the output and speed it gives today.
- SDMTrellis.h except for adding the declarations named in this spec. SDMTrellis.cxx,
  SDMTrellisBlock.h, SDMSort.h, any CUDA file, PCMToDSDTrellis.*, CMakeLists.txt files.
- Existing tests: do not rename, change or delete them, and never change a threshold.

Allowed:
- SDMTrellisSIMD.cxx: APPEND new functions inside the HWY_NAMESPACE block (after
  sdmTrellisVibertiStep_V12_8Lanes_Impl) and new HWY_EXPORT lines and dispatch wrappers at
  the end of the "#if HWY_ONCE" block.
- SDMTrellisBlock_V12.h / .cxx, SDMTrellisBlock_V2_Test.cxx (add tests), the new log.

Code style: tabs in the class and test files, four spaces inside SDMTrellisSIMD.cxx (match
the surrounding code). Keep each file's line endings (most are CRLF). Do not reformat.

## The API (step 1)

In SDMTrellisBlock_V12, mirroring setLanes() / lanes():

    typedef enum
    {
        e_pathsLow = 16,  // 16 paths, 32 candidates per step.
        e_pathsHigh = 32  // 32 paths, 64 candidates per step (the default).
    } Paths;

    void setPaths(Paths paths);  // Takes effect at the next init(). Default e_pathsHigh.
    int paths() const;           // 16 or 32 as init() set it; 0 before the first init().

init(): after the base init and after every Worker_V12 has been created (the existing
code), call setMaxNoOfPaths(paths) on the block object itself and on every worker, and
give every worker the setting (a Worker_V12::setPaths(int), like Worker_V12::setLanes).
Default construction must behave exactly as today (High).

The step: sdmTrellisBlockV12Step() gets a paths argument next to lanes and picks one of
four kernels:

    lanes 4, paths 32: sdmTrellisVibertiStep_V12            (exists)
    lanes 8, paths 32: sdmTrellisVibertiStep_V12_8Lanes     (exists)
    lanes 4, paths 16: sdmTrellisVibertiStep_V12_Paths16           (step 2)
    lanes 8, paths 16: sdmTrellisVibertiStep_V12_8Lanes_Paths16    (step 3)

Until a Low kernel exists, its case returns -1, so the step runs the base scalar step with
16 paths. That is correct output, only slow, and it is what step 1's gates test.

## The Low kernels (steps 2 and 3)

Each Low kernel is a COPY of the High kernel of the same width, renamed, with only the
changes below. Arguments, results, state layout and the walk stay the same, and the hash
table entries keep the (gen << 6) | slot encoding.

Common changes:
1. First thing in the kernel: if maxNoPaths > 16 or noCandidates > 16, return false
   (the caller then runs the scalar step). So at most 16 parents and 32 candidate slots.
2. costBuf, stateBuf and keyBuf have 32 entries instead of 64.
3. E1 pads and packs 32 entries: the padding loop runs to 32 and the packing loop covers 32
   keys (8 vectors of 4, or 4 vectors of 8). Keep the 0xFFFFFFC0 mask and the slot in the
   low six bits, exactly as in High.
4. E2 sorts 32 keys with the network below; the store-back after it covers 32 keys.
5. Phase D's group loop covers only the groups of parents 0..15:
     4 lane: for(int m = 0; m < 8; m++)   (High: m < 16). Before group m at most 4 * m
             slots are written, so the 4 lane CompressStore stays inside 32 entries.
     8 lane: q runs over at most 2 groups, as noGroups already limits it.
   Everything else in phases A to D is unchanged (noGroups already follows noCandidates).

The 32-key sorting network. Do NOT write a network generator: the 32-key network is the
High network cut down. This was checked against a scalar simulation (50000 trials): the
first 15 stages of the 64-key bitonic network (k = 2, 4, 8, 16, 32), applied only to keys
0..31, sort those 32 keys ascending, because every key below 32 has bit 5 clear and so is
sorted ascending by stage k=32. So:

    4 lane (from the inline E2 code of sdmTrellisVibertiStep_V12_Impl):
      - keep the vectors b0..b7 (keys 0..31); delete b8..b15 everywhere;
      - keep the stages from "Stage k=2 j=1" to "Stage k=32 j=1" inclusive; delete every
        "Stage k=64 ..." stage;
      - in every kept stage delete each line that names b8 .. b15;
      - keep the lane masks (mJ1A, mJ1D, mJ2A, mJ2D, mK2J1) and the signed (dS) view;
      - result: 15 stages, 72 intra-vector rows, 24 vector-pair rows.
    8 lane (from sdmTrellisSortKeys64_8Lanes_Network):
      - keep b0..b3, delete b4..b7 everywhere;
      - keep the stages up to and including "Stage k=32 j=1", delete "Stage k=64 ...";
      - in every kept stage delete each line that names b4 .. b7;
      - delete any lane mask that is no longer used;
      - result: 15 stages, 48 intra-vector rows, 6 vector-pair rows.
Count the rows after editing; if the counts differ, the cut is wrong.

Put each network in its own function, like the 8 lane High one, plus a test wrapper:

    HWY_INLINE void sdmTrellisSortKeys32_4Lanes_Network(uint32_t *keyBuf)  // 32 aligned keys
    bool sdmTrellisSortKeys32_4Lanes_Impl(uint32_t *keys)                // memcpy in/out, as
    HWY_INLINE void sdmTrellisSortKeys32_8Lanes_Network(uint32_t *keyBuf)  // the 64 one does
    bool sdmTrellisSortKeys32_8Lanes_Impl(uint32_t *keys)

guarded like their kernels (4 lane: #if HWY_MAX_BYTES >= 16; 8 lane: #if !HWY_HAVE_SCALABLE
&& HWY_MAX_BYTES >= 32; return false otherwise). Export them through dispatch wrappers
sdmTrellisSortKeys32_4Lanes(uint32_t *keys) and sdmTrellisSortKeys32_8Lanes(uint32_t *keys),
declared ENGINE_EXPORT in SDMTrellis.h directly after sdmTrellisSortKeys64_8Lanes (the
Windows build needs ENGINE_EXPORT for the test program to link). Declare the two Low step
kernels in SDMTrellisBlock_V12.h next to the High ones (engine internal, no ENGINE_EXPORT).

## Tests (all in SDMTrellisBlock_V2_Test.cxx, suite SDMTrellisBlock_V2_Test)

Reference for Low. SDMTrellis<float> with setMaxNoOfPaths(16) after init. For the block
gates, add in the test file's anonymous namespace

    class SDMTrellisBlockPaths16Ref final : public SDMTrellisBlock<float>
    {
        public:
            bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
                int warmUp = 0, int overlap = 0, int minBlockLength = 0) override
            // base init, then setMaxNoOfPaths(16) on itself and on every m_workers entry.
    };

because the base block does not pass the limit to its workers.

Tests to add (names exact; "*Match*" must select the gates and nothing else):

    step 1  V12PathsSelection
              paths() is 0 before init and 32 after a default init; setPaths(e_pathsLow)
              gives 16, setPaths(e_pathsHigh) gives 32; both with e_lanes4, and with
              e_lanes8 when is8LanesFloatSupported().
            V12_4LanePaths16MatchesSDMTrellisDSD64 / DSD128 / DSD256
            V12_4LanePaths16BlockMatchesSDMTrellisBlockDSD64 / DSD128 / DSD256
            V12_8LanePaths16MatchesSDMTrellisDSD64 / DSD128 / DSD256       (SKIP_WITHOUT_8_LANES)
            V12_8LanePaths16BlockMatchesSDMTrellisBlockDSD64 / DSD128 / DSD256 (SKIP_...)
              Same signal, order 8, latency 31, lengths and thread counts as the High gates;
              references as above; setLanes and setPaths(e_pathsLow) before init; assert
              lanes() and paths(). Pass = sdmTestDSDStreamsEquivalent with DEFAULT
              thresholds (use compareGate). Names in the MATCH line, e.g.
              "V12 4 lane Paths16 vs SDMTrellis DSD64".
            V12_PathsLowVsHighReport
              Informational, no EXPECT on the comparison: for DSD64, DSD128 and DSD256,
              run V12 4 lane High and V12 4 lane Low (1 thread) on the gate signal and print
              their comparison with the MATCH line format of compareGate, but WITHOUT the
              EXPECT_TRUE. It shows how far Low's output is from High's.
    step 2  V12_4LaneSortNetwork32
              Like V12_8LaneSortNetwork but 32 keys, sdmTrellisSortKeys32_4Lanes, no skip
              (packed mode: written = rng() % 33, padding 0x7f800000, slot = index).
    step 3  V12_8LaneSortNetwork32    the same for sdmTrellisSortKeys32_8Lanes, with
              SKIP_WITHOUT_8_LANES.
    step 4  speed_V12_4Lane_Paths16, speed_V12_8Lane_Paths16 (SKIP_WITHOUT_8_LANES)
              runSpeedBench with Low: give runSpeedBench a paths argument (default 32) and
              call setPaths for SDMTrellisBlock_V12. Version names "V12_4Lane_Paths16" and
              "V12_8Lane_Paths16". The existing speed tests stay as they are (High).

Every gate must stay under 60 seconds on this machine.

## Steps

Each step: implement, build (AGENTS.local.md), run the step's filter, fix, update the log,
commit with the message given, stop. Every step also runs the High regression filter

    SDMTrellisBlock_V2_Test.V12_4LaneMatchesSDMTrellisDSD64:SDMTrellisBlock_V2_Test.V12_4LaneBlockMatchesSDMTrellisBlockDSD64

which must still pass with "identical=1" in its MATCH lines (High must not change).
A gate that still fails after two fix attempts: write STOP with the reason, commit, stop.

Step 1 - API, references and gates (Low on the scalar step).
  Add setPaths / paths, the worker plumbing, the paths argument of sdmTrellisBlockV12Step
  (Low returns -1 for now), SDMTrellisBlockPaths16Ref and the step 1 tests.
  Filter: "SDMTrellisBlock_V2_Test.V12PathsSelection:SDMTrellisBlock_V2_Test.*Paths16*Match*:SDMTrellisBlock_V2_Test.V12_PathsLowVsHighReport"
  Expect the 4 lane Paths16 gates to pass identical=1 (V12 runs the reference's own scalar
  step). Commit: "SIMD paths step 1: Low/High API, gates on the scalar step".

Step 2 - 4 lane Low kernel.
  Add sdmTrellisSortKeys32_4Lanes_Network / _Impl, sdmTrellisVibertiStep_V12_Paths16_Impl,
  their exports and wrappers, route lanes 4 paths 16 to the kernel, add
  V12_4LaneSortNetwork32.
  Filter: "SDMTrellisBlock_V2_Test.V12_4LaneSortNetwork32:SDMTrellisBlock_V2_Test.V12_4LanePaths16*"
  The gates must pass the threshold; they need not be identical (tie order may differ from
  the scalar step). Log the MATCH figures.
  Commit: "SIMD paths step 2: 4 lane Low kernel".

Step 3 - 8 lane Low kernel.
  Add sdmTrellisSortKeys32_8Lanes_Network / _Impl, sdmTrellisVibertiStep_V12_8Lanes_Paths16_Impl,
  exports and wrappers, route lanes 8 paths 16 to the kernel, add V12_8LaneSortNetwork32.
  Filter: "SDMTrellisBlock_V2_Test.V12_8LaneSortNetwork32:SDMTrellisBlock_V2_Test.V12_8LanePaths16*"
  Without 8 lane SIMD here these are all SKIPPED: the step is done when it builds and the
  4 lane Paths16 gates and the High regression filter still pass. Write in STATE:
  "8 lane Low: compiled, not run. Verify on an AVX2 machine with
   --gtest_filter=SDMTrellisBlock_V2_Test.V12_8Lane*"
  Commit: "SIMD paths step 3: 8 lane Low kernel (not run here)".

Step 4 - Benchmark and report.
  Add the step 4 speed tests. Run the optimised-build check in AGENTS.local.md first; if it
  fails, write STOP and stop. Then run the filter
      "SDMTrellisBlock_V2_Test.speed_*"
  in TWO separate program runs, filtering the output with | grep -E 'BENCH|TARGET|FAILED|PASSED'.
  For each variation use the better of its two figures. Also run
  V12_PathsLowVsHighReport once and log its three MATCH lines.
  Log a table: setting, lanes, threads=1 and threads=4 dsd_per_sec, and Low / High ratio
  per kernel width; the Baseline figures of both runs (their difference is the noise).
  Write DONE as the first line of STATE.
  Commit: "SIMD paths step 4: benchmark Low and High (<Low 4 lane t1> / <High 4 lane t1>)".

## Log format (source/engine/SDMTrellisBlock_SIMD_Paths_LOG.md)

STATE section first, REWRITTEN every step, at most 15 lines:
  - DONE or "STOP: <reason>" (only when it applies)
  - machine name (from AGENTS.local.md) and Highway target
  - steps done, and the next step number
  - 8 lane status: "not started", "compiled, not run" or "run: <result>"
  - the latest MATCH / BENCH figures that matter for the next step

Then one entry per step APPENDED below, at most 15 lines: what was built, the filter run
and its result (pass / skip counts), the MATCH figures (first difference, dB), any fix
attempts, and at most two lines of what was learned.
