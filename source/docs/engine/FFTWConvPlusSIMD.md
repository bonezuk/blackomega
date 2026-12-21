# Task spec: FFTW 3.3.11 from source, FIR overlap-add on FFTW, and a Highway SIMD variant

Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout. AGENTS.local.md describes the machine this task runs on; wherever this spec says
"this machine", it means that machine.
Branch: fftw_conv_work.

## Goal

The CPU path of PCMToDSDTrellis upscales PCM to the DSD rate through a bank of 2x octave
upscale FIR filters (PCMToDSD::processFilterBankCPU, FIRConvolutionAddOverlapOctaveUpscale),
using Stuart's own radix-2 FFT. This campaign:

1. Builds FFTW 3.3.11 from source as part of the CMake build (FetchContent), as a shared
   library with SIMD and threads enabled. It is the only FFTW in the project: the old
   source/build/cmake/fftw.cmake (prebuilt and pkg-config FFTW) is deleted.
2. Adds FIRConvolutionAddOverlapFFTW (and an octave upscale variant) that does the same
   overlap-add convolution with FFTW, single threaded, with an API that lets a caller run
   the blocks of a batch in separate threads.
3. Adds FIRConvolutionAddOverlapSIMD (and an octave upscale variant), derived from the FFTW
   class, with Google Highway kernels for the per-sample work.
4. Benchmarks radix-2, FFTW and SIMD.

Stuart will later change PCMToDSDTrellis::processSDMTrellisCPU to run the filter bank blocks
of a batch (m_noBlocks of them, the same pattern as the CUDA path) in QtConcurrent threads.
That change is NOT part of this campaign. FFTW itself must therefore stay single threaded in
the engine: the parallelism comes from the caller, one block per thread.

## How the session runs

This is an interactive opencode session. Stuart is watching and can be asked.
- Run the steps in order, without stopping between them. At the end of EVERY step: build,
  run the step's filter, update the log, commit with the step's message, then go on.
- Ask Stuart only when blocked, or when a gate still fails after two fix attempts.
  Ask a short, specific question; do not wait in a loop.
- Before step 1, check that the branch is fftw_conv_work and the tree is clean
  (git status). If not, stop and tell Stuart.
- The log is source/engine/FFTWConvPlusSIMD_LOG.md (format at the end). If the session is
  resumed or compacted, read the log's STATE section and its last entry to find the next step.
- Stage files by name. Commit messages are given per step.

## This machine and SIMD

This campaign runs on the Linux i7-2600K (Sandy Bridge). It has AVX but not AVX2, so:
- FFTW's AVX codelets run here; its AVX2 codelets are compiled and skipped at run time
  by FFTW's own CPU detection.
- Highway's best target here is SSE4: 128 bit vectors, 2 doubles. The SIMD kernels are
  width agnostic, so the same code runs 4 doubles on AVX2 and 8 on AVX-512 on other
  machines. Those targets are compiled here but cannot run; their tests are skipped. Record
  "AVX2/AVX3: compiled, not run" in the log. Never weaken or delete a skipped test.
- The Windows (MSVC) build is not tested in this campaign, but nothing may be Linux
  specific (AGENTS.md, Portability). Stuart will verify Windows and AVX2 afterwards.

## Existing code (names are exact; find them with grep -n, never read a whole file)

- source/build/cmake/fftw.cmake: the OLD FFTW, to be DELETED in step 1 (prebuilt 3.3.10
  from BLACKOMEGA_UTILS on Windows/macOS, pkg-config fftw3 when TIGER_LINUX_DISTRO). Included only by
  source/test/integration/CMakeLists.txt (line 1), whose target_link_libraries lines link
  "fftw" (Windows), "fftw fftw_threads" (macOS) and "fftw3 fftw3_threads" (Linux).
- source/build/cmake/highway.cmake: the FetchContent pattern to copy. NOTE it sets
  BUILD_SHARED_LIBS OFF in the CACHE with FORCE, for the whole project.
- source/engine/CMakeLists.txt: engine is a SHARED library; sources are globbed
  (file(GLOB ENGINE_SOURCE src/*.cxx)), so re-run the configure command after adding a file.
  It already links hwy. install(TARGETS engine DESTINATION lib) is the install pattern.
- source/test/CMakeLists.txt: unit test sources are LISTED BY NAME (not globbed), e.g.
  ../engine/test/FIRConvolutionAddOverlapTest.cxx. New test files must be added there.
  OmegaUnitTests and engine already link Qt Concurrent: no CMake change for QtConcurrent.
- source/engine/inc/SDMTrellisBlock.h: the QtConcurrent::blockingMap pattern this
  repository uses for block parallel work (grep -n blockingMap).
- source/engine/test/integration/FFTRadix2RCTest.cxx and PCM2DSDRevA.cxx: the only FFTW
  users. They call fftw_init_threads and fftw_plan_with_nthreads (need fftw3_threads).
- source/engine/inc/FIRConvolutionAddOverlap.h, src/FIRConvolutionAddOverlap.cxx: the
  radix-2 classes FIRConvolutionAddOverlap and FIRConvolutionAddOverlapOctaveUpscale.
  init(fir, firSize M, outputSize L), N = L + M - 1 (must be a power of 2 for radix-2),
  Nout = N/2 + 1 interleaved complex bins. process(): copy in, zero pad, DFT, convolution().
  convolution(): X *= H per bin, iDFT (divides by N), add the M-1 overlap tail, copy L
  samples out, keep y[L .. N) as the next tail. Octave upscale: L/2 samples in, L out,
  output multiplied by 2.0; FFTRadix2_R2C_OctaveUpscale exploits the zero-stuffed input.
- source/engine/inc/FIRConvolutionAddOverlapCUDA.h: the CUDA batch design to mirror: up to
  maxBatch contiguous blocks per call; block b takes its overlap from block b-1 of the same
  batch; only the last tail is carried to the next call. Its Xh buffer is the N/2-point
  spectrum used for the octave upscale.
- source/engine/src/SDMTrellisSIMD.cxx: the Highway pattern used in this repository
  (HWY_TARGET_INCLUDE, hwy/foreach_target.h, HWY_EXPORT, HWY_DYNAMIC_DISPATCH).
- source/engine/test/FIRConvolutionAddOverlapTest.cxx: suite FIRConvolutionAddOverlap,
  4 tests (halfLowPassFFTSameFrequency, halfLowPassFFTDoubleFrequency,
  halfLowPassFFTQuadripleFrequency, halfLowPassFFTDoubleFrequencyOctaveUpscale),
  c_TOLERANCE = 1e-8, filters init(lpCoeff, c_blockSize + 1, c_blockSize).

## Do not modify

- source/engine/test/FIRConvolutionAddOverlapTest.cxx (its 4 tests must pass unchanged).
- PCMToDSDTrellis.*, PCMToDSD.*, PCMUpscale.* (they must still compile unchanged: the
  radix-2 class names and public API stay as they are).
- FFTRadix2*.h/.cxx/.cu, FIRConvolutionAddOverlapCUDA.*, all SDMTrellis* files.
- The PCMToDSDTrellis tests, including runCodecOnTrellis_DSD64_CPU / DSD128_CPU (untested,
  out of scope: do not run or fix them).

## Step 1 - FFTW 3.3.11 by FetchContent

The ONLY FFTW in the project is the one this step builds. No prebuilt FFTW, no pkg-config,
no system libfftw3, on any platform.
- Delete source/build/cmake/fftw.cmake (git rm) and the include(fftw) line in
  source/test/integration/CMakeLists.txt. grep -rn -i fftw over every CMakeLists.txt and
  *.cmake afterwards: nothing may refer to the old file, BLACKOMEGA_UTILS fftw, PkgConfig
  FFTW, or the bare library names fftw, fftw_threads, fftw3, fftw3_threads.
- Declare and build FFTW in source/engine/CMakeLists.txt, near the top and OUTSIDE the
  OMEGA_USE_CUDA block (cutlass's FetchContent there is the pattern). source/CMakeLists.txt
  adds engine before test, so the targets exist when the integration test links them.
- FetchContent_Declare(fftw URL https://www.fftw.org/fftw-3.3.11.tar.gz
  URL_HASH SHA256=5630c24cdeb33b131612f7eb4b1a9934234754f9f388ff8617458d0be6f239a1).
  Use the release TARBALL, never the GitHub repository: the repository has no generated
  codelets. If the hash does not match, STOP and ask Stuart; never change the hash yourself.
  The same on every platform, TIGER_LINUX_DISTRO builds included (this machine is one).
- Double precision (fftw3, not fftw3f). Shared library. ENABLE_THREADS ON (separate
  fftw3_threads library, not combined). BUILD_TESTS OFF. Fortran off.
- SIMD: run grep -n "option" on the fetched CMakeLists.txt (in the build's _deps/fftw-src)
  and turn ON every x86 SIMD option that applies to double precision (at least ENABLE_SSE2,
  ENABLE_AVX, ENABLE_AVX2; ENABLE_SSE is single precision only). Only when the target
  processor is x86/x86_64 (CMAKE_SYSTEM_PROCESSOR); on arm64 (macOS) leave them off.
  FFTW checks the CPU at run time, so enabling AVX2 on an AVX-only CPU is safe.
- Shared despite highway.cmake: BUILD_SHARED_LIBS is a FORCEd cache OFF. Set a normal
  variable BUILD_SHARED_LIBS ON (and CMAKE_POLICY_DEFAULT_CMP0077 NEW, so FFTW's option()
  honours it) around FetchContent_MakeAvailable(fftw), inside a function or block so it does
  not leak, and check the result is libfftw3.so, not .a. highway.cmake may be included
  before or after engine's CMakeLists.txt runs; make it work either way.
- If FFTW's old cmake_minimum_required fails with this CMake, set
  CMAKE_POLICY_VERSION_MINIMUM 3.5 before FetchContent_MakeAvailable.
- Targets: add the aliases FFTW::fftw3 and FFTW::fftw3_threads for FFTW's two targets, and
  link ONLY through the aliases. A name with :: must be a CMake target, so a typo or a
  missing target is a configure error instead of a silent -lfftw3 that picks up a system
  library. Give fftw3 an INTERFACE include directory for fftw3.h (FFTW's CMake does not),
  and on Windows the INTERFACE definition FFTW_DLL (dllimport for data symbols such as
  fftw_version). Put the shared libraries in the same output folder as engine, so the test
  programs find them. Add install(TARGETS fftw3 fftw3_threads DESTINATION lib) like engine.
- On this machine a system libfftw3.so.3 may also be installed. After the build, run ldd on
  OmegaUnitTests and OmegaIntegrationTest and check that libfftw3.so.3 (and, for the
  integration test, libfftw3_threads.so.3) resolve to the build tree. Log the lines.
Wire it in:
- engine links FFTW::fftw3 only (NOT the threads library; the engine never calls
  fftw_init_threads).
- OmegaIntegrationTest: in each of its three target_link_libraries lines (Windows, macOS,
  Linux), replace "fftw" / "fftw fftw_threads" / "fftw3 fftw3_threads" with
  FFTW::fftw3 FFTW::fftw3_threads. Both are libraries of this one CMake-built FFTW: its
  tests call fftw_init_threads and fftw_plan_with_nthreads, which live in fftw3_threads.
- New test file source/engine/test/FFTWBuildTest.cxx (add to source/test/CMakeLists.txt),
  suite FFTWBuild:
  - version: fftw_version contains "3.3.11".
  - simdCodelets: plan an r2c of N = 1024 with FFTW_MEASURE, fftw_sprint_plan it, print
    "TARGET fftw plan: <first 200 chars>", and on x86 EXPECT the text contains "sse2" or
    "avx" (codelet names carry the SIMD suffix). Free the string with free().
Build OmegaUnitTests and OmegaIntegrationTest (the integration test must link; do not run it).
Filter: "FFTWBuild.*:FIRConvolutionAddOverlap.*"
Commit: "FFTW conv step 1: build fftw 3.3.11 from source with SIMD and threads"

## Step 2 - Common base class (refactor, radix-2 behaviour unchanged)

Add FIRConvolutionAddOverlapBase (abstract) in FIRConvolutionAddOverlap.h/.cxx:
- Holds M, L, N, Nout, the filter spectrum H, the overlap tail, and the overlap stage
  logic, written ONCE here. The overlap stage for one block (a protected virtual kernel,
  taking explicit pointers, not members, so it can be called per block):
      y[i] += tail[i] for i < M-1;  out[0..L) = y[0..L);  tail = y[L .. N)
  (this also handles M-1 > L, exactly as the current code does).
- Protected virtual kernels with explicit pointer arguments (the SIMD class overrides them
  in step 4): complex multiply X[k] *= H[k] over Nout interleaved bins; the input copy with
  zero padding; the overlap stage above.
- Forward and inverse transforms are pure virtual hooks.
- FIRConvolutionAddOverlap and FIRConvolutionAddOverlapOctaveUpscale keep their names,
  public API and arithmetic order (the radix-2 iDFT keeps dividing by N), now built on the
  base. PCMToDSD / PCMUpscale must compile unchanged.
Filter: "FIRConvolutionAddOverlap.*:FFTWBuild.*" (all 4 radix-2 tests must pass).
Commit: "FFTW conv step 2: FIRConvolutionAddOverlapBase, radix-2 on the base"

## Step 3 - FIRConvolutionAddOverlapFFTW and FIRConvolutionAddOverlapFFTWOctaveUpscale

New files source/engine/inc/FIRConvolutionAddOverlapFFTW.h and src/FIRConvolutionAddOverlapFFTW.cxx.
Public API (both classes):

    bool init(const tfloat64 *fir, int firSize, int outputSize, int maxBlocks);
    bool init(const tfloat64 *fir, int firSize, int outputSize);   // maxBlocks = 1
    int  maxBlocks() const;
    int  inputBlockSize() const;   // L, or L / 2 for the octave upscale
    // Thread safe for DISTINCT blockIdx in [0, maxBlocks): forward FFT, X *= H, inverse
    // FFT into block blockIdx's own buffers. No shared state is written.
    void transformBlock(int blockIdx, const tfloat64 *in);
    // Serial: the overlap stage for blocks 0 .. noBlocks-1 in order, block b taking its
    // tail from block b-1, the tail of the last block kept for the next call. out holds
    // noBlocks * L samples.
    void overlapAdd(tfloat64 *out, int noBlocks);
    // transformBlock for each block, then overlapAdd, in the calling thread.
    // in holds noBlocks * inputBlockSize() samples.
    void processBatch(const tfloat64 *in, tfloat64 *out, int noBlocks);
    void process(const tfloat64 *in, tfloat64 *out);   // processBatch(in, out, 1)

Rules:
- FFTW single threaded: never call fftw_init_threads or fftw_plan_with_nthreads.
- Keep the FFT calls and the arithmetic apart: every FFTW call sits in the FFTW class's
  forward / inverse transform overrides (and init), and those overrides are marked final,
  so the step 4 SIMD classes cannot replace them. All per-sample arithmetic (multiply,
  spectrum expansion, overlap stage, input copy) goes through the protected virtual kernels.
- Plans: FFTW_MEASURE, created once in init on block 0's buffers, executed with the
  new-array functions fftw_execute_dft_r2c / fftw_execute_dft_c2r (thread safe). The FFTW
  planner is NOT thread safe: one static std::mutex in the .cxx wraps every fftw_plan_* and
  fftw_destroy_plan call. Instances may be created from several threads at once.
- Every buffer of every block is its own fftw_alloc_real / fftw_alloc_complex allocation,
  so all blocks have the alignment the plans were made with. Free with fftw_free.
- c2r destroys its input (FFTW default); X is recomputed for every block, so that is fine.
- Scaling: FFTW's inverse is unscaled. Fold 1/N into H at init (2/N for the octave
  upscale, which replaces the output * 2.0). No scaling pass at run time.
- N need not be a power of 2 for FFTW: accept N >= 16, and N even for the octave upscale.
- Octave upscale: the N-point DFT of the zero-stuffed input equals the N/2-point DFT
  repeated: X[k] = Xh[k mod N/2]. Do an r2c of size N/2 on the L/2 input samples padded
  with zeros to N/2, giving Xh[0 .. N/4]; for N/4 < k <= N/2 use Xh[k] = conj(Xh[N/2 - k]);
  X[N/2] = Xh[0]. Put this spectrum expansion in a protected virtual kernel (step 4 may
  fuse it with the multiply).
Tests: new file source/engine/test/FIRConvolutionAddOverlapFFTWTest.cxx (add to
source/test/CMakeLists.txt), suite FIRConvolutionAddOverlapFFTW:
- The 4 radix-2 tests mirrored with the same names, data, sizes and c_TOLERANCE, using
  FIRConvolutionAddOverlapFFTW / FIRConvolutionAddOverlapFFTWOctaveUpscale.
- matchesRadix2 and matchesRadix2OctaveUpscale: random input, 64 blocks, FFTW vs radix-2
  sample by sample within 1e-9.
- batchMatchesSequential (both classes): processBatch with maxBlocks = 8 over several calls
  vs a maxBlocks = 1 instance called with process() block by block. EXPECT_EQ: identical.
- threadedMatchesSequential (both classes): QtConcurrent::blockingMap over the block
  indices 0..7 (one transformBlock each), then overlapAdd; vs sequential. EXPECT_EQ.
- concurrentInit: QtConcurrent::blockingMap over 8 instances, each init then destroyed in
  its own task (exercises the planner mutex).
- filterBankQtConcurrent: the WORKED EXAMPLE of the block API, written for Stuart to copy
  into PCMToDSDTrellis::processSDMTrellisCPU later, so keep it short, readable and
  commented. Use QtConcurrent::blockingMap, as SDMTrellisBlock.h does (grep -n blockingMap).
  - A chain of 3 FIRConvolutionAddOverlapFFTWOctaveUpscale stages (8x upscale, like the
    filter bank), each with init(..., maxBlocks = 16). Stage s+1's input block size is
    stage s's output block size L.
  - Several calls of 16 blocks each. For every stage of a call:
      1. QtConcurrent::blockingMap over the block indices 0..15: each task calls
         transformBlock(b, stageIn + b * inputBlockSize()). The blocks run in parallel.
      2. overlapAdd(stageOut, 16) in the calling thread, AFTER blockingMap returns: block
         b needs block b-1's tail, so this pass is serial (and cheap).
      3. stageOut is the next stage's stageIn: a stage can only start when the previous
         stage's overlapAdd has finished.
    A comment at the top of the test explains these three rules.
  - Compare the final output with the same 3-stage chain run with process() block by
    block in one thread: EXPECT_EQ, identical.
- nonPowerOfTwo: N = 3 * 512 (e.g. M = 513, L = 1024) vs a direct time-domain convolution
  within 1e-9.
If the identical tests fail by tiny amounts, check buffer alignment first, then ask Stuart.
Filter: "FIRConvolutionAddOverlapFFTW.*:FIRConvolutionAddOverlap.*"
Commit: "FFTW conv step 3: FIRConvolutionAddOverlapFFTW with batch and two phase API"

## Step 4 - FIRConvolutionAddOverlapSIMD and FIRConvolutionAddOverlapSIMDOctaveUpscale

New files source/engine/inc/FIRConvolutionAddOverlapSIMD.h and src/FIRConvolutionAddOverlapSIMD.cxx.
- FIRConvolutionAddOverlapSIMD : FIRConvolutionAddOverlapFFTW, and
  FIRConvolutionAddOverlapSIMDOctaveUpscale : FIRConvolutionAddOverlapFFTWOctaveUpscale
  (share the kernels; do not duplicate them).
- The FFTs stay with FFTW. The SIMD classes do NOT implement, override or wrap any
  transform: the forward and inverse FFTs, the plans, the buffers, init and the
  transformBlock / overlapAdd / processBatch / process sequence are all inherited from the
  FFTW classes and call FFTW exactly as in step 3. The SIMD classes ONLY replace the
  arithmetic done between and around the FFTW calls, i.e. the kernels listed below. No
  Highway code touches FFT work.
- Highway, dynamic dispatch, width agnostic (ScalableTag<double>), following the
  SDMTrellisSIMD.cxx pattern. Kernels, overriding the protected virtual kernels:
  - complex multiply over Nout interleaved bins (LoadInterleaved2 / StoreInterleaved2,
    MulAdd / NegMulAdd), scalar tail for the remainder;
  - the octave upscale spectrum expansion fused with the multiply;
  - the overlap stage (tail add, copy out, new tail);
  - the input copy with zero padding.
- Fallback: if the dispatched target is HWY_SCALAR or HWY_EMU128 (no SIMD), the class
  calls the FFTW base kernels. Add setSIMDEnabled(bool) / isSIMDEnabled() so tests can
  force the base path, and a static simdTargetName() / simdLanes() (lanes of double).
- Same thread-safety contract as the FFTW class: kernels touch only their arguments.
Tests: source/engine/test/FIRConvolutionAddOverlapSIMDTest.cxx (add to
source/test/CMakeLists.txt), suite FIRConvolutionAddOverlapSIMD:
- The 4 radix-2 tests mirrored (same names, data, tolerance) with the SIMD classes.
- matchesFFTW / matchesFFTWOctaveUpscale: random input, 64 blocks, SIMD vs FFTW within
  1e-12; print "TARGET <simdTargetName> lanes=<simdLanes>".
- perTarget: for every target in hwy::SupportedAndGeneratedTargets(), force it with
  hwy::SetSupportedTargetsForTest, rerun matchesFFTW, print "TARGET <name> lanes=<n> ok";
  restore with SetSupportedTargetsForTest(0). Targets the CPU lacks are not listed, so log
  which ran (here: SSE4 2 lanes, plus EMU128 if generated).
- fallbackMatchesFFTW: setSIMDEnabled(false), identical (EXPECT_EQ) to FFTW.
- batchMatchesSequential, threadedMatchesSequential and filterBankQtConcurrent as in
  step 3, for the SIMD classes (QtConcurrent the same way).
Filter: "FIRConvolutionAddOverlapSIMD.*:FIRConvolutionAddOverlapFFTW.*:FIRConvolutionAddOverlap.*"
In STATE write: "AVX2/AVX3: compiled, not run. Verify on an AVX2 machine with
--gtest_filter=FIRConvolutionAddOverlapSIMD.*"
Commit: "FFTW conv step 4: FIRConvolutionAddOverlapSIMD (Highway, width agnostic)"

## Step 5 - Benchmark and report

Run the optimised-build check in AGENTS.local.md first. If it fails, stop and tell Stuart.
Add speed tests to FIRConvolutionAddOverlapSIMDTest.cxx, named speed_*, octave upscale
classes only (that is what the filter bank uses):
- Sizes: the (firSize, outputSize) pairs the PCMToDSD filter bank really uses (find them
  with grep -n in PCMToDSD.cxx / FIRFilterDB; at least the first and last stage of DSD64
  from 44.1 kHz). For each size, each of radix-2, FFTW, SIMD: process at least 2 seconds
  of blocks in one thread and print
      BENCH class=<radix2|fftw|simd> M=<M> L=<L> threads=1 blocks_per_sec=<n>
- FFTW and SIMD also with the two phase API driven by QtConcurrent, the same way as
  filterBankQtConcurrent: batches of maxBlocks = 64, QtConcurrent::blockingMap over the
  block indices calling transformBlock, then overlapAdd in the calling thread. Use the
  global QThreadPool unchanged (as the codec will) and print its thread count T:
      BENCH class=<fftw|simd> M=<M> L=<L> threads=<T> blocks_per_sec=<n>
- One more speed test, speed_filterBankQtConcurrent: the whole filterBankQtConcurrent
  chain (FFTW and SIMD) timed the same way, against the radix-2 chain run with process():
      BENCH class=<radix2|fftw|simd> chain=3 threads=<1|T> blocks_per_sec=<n>
- Time with std::chrono::steady_clock; warm up (one batch) before timing.
Run "FIRConvolutionAddOverlapSIMD.speed_*" in TWO separate program runs, filtering the
output for BENCH|TARGET|FAILED|PASSED, and use the better figure of each. Log a table:
size (and the chain), class, threads=1, threads=T, and the speed-ups fftw/radix2,
simd/fftw and threads=T / threads=1. Note the Highway target and T.
Write DONE as the first line of STATE.
Commit: "FFTW conv step 5: benchmark radix-2, FFTW and SIMD (<simd t1>/<radix2 t1> at <M>,<L>)"

## Log format (source/engine/FFTWConvPlusSIMD_LOG.md)

STATE section first, REWRITTEN every step, at most 12 lines:
  - DONE, or the reason it stopped (only when it applies)
  - machine name (from AGENTS.local.md) and Highway target
  - steps done, and the next step number
  - fftw: version, shared library path from ldd, SIMD seen in the plan text
  - AVX2/AVX3 status
Then one entry per step APPENDED below, at most 12 lines: what was built, the filter run and
its result (pass / skip counts), any fix attempts, and at most two lines of what was learned.
