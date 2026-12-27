# Task spec: float mode for the FFTW and SIMD FIR overlap-add convolution

Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout. "This machine" is the one AGENTS.local.md describes.
Branch: macos_fft_smdtrellis_1. Log: source/engine/FIRFloatConv_LOG.md (format at the end).

## Goal

The FFTW and SIMD convolution classes get two modes. A class has ONE mode, fixed by its type:

| Mode           | Input PCM       | FFT and all internal arithmetic | Output |
|----------------|-----------------|---------------------------------|--------|
| double (as now)| double or float | double (fftw3)                  | double |
| float (new)    | double or float | float (fftw3f)                  | float  |

One set of class templates holds the logic, once. The class names are typedefs:

| Template (T = tfloat64 or tfloat32)      | double name (unchanged)                   | float name (new)                               |
|------------------------------------------|-------------------------------------------|------------------------------------------------|
| FIRConvolutionAddOverlapFFTWT              | FIRConvolutionAddOverlapFFTW              | FIRConvolutionAddOverlapFFTWFloat              |
| FIRConvolutionAddOverlapFFTWOctaveUpscaleT | FIRConvolutionAddOverlapFFTWOctaveUpscale | FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat |
| FIRConvolutionAddOverlapSIMDT              | FIRConvolutionAddOverlapSIMD              | FIRConvolutionAddOverlapSIMDFloat              |
| FIRConvolutionAddOverlapSIMDOctaveUpscaleT | FIRConvolutionAddOverlapSIMDOctaveUpscale | FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat |

The common base becomes FIRConvolutionAddOverlapBaseT<T>, with FIRConvolutionAddOverlapBase as
the typedef for tfloat64. PCMToDSD keeps using the double classes and is NOT changed here;
connecting the float mode to the player is a later task.

## How the session runs

One interactive opencode session does the whole task, overnight. Stuart looks in now and then,
but nobody is there to answer: do not ask questions, do not end the turn between steps.
- Do steps 0 to 5 in order. At the end of every step: build, run the gate, update the log,
  commit with the step's message, go straight on to the next step.
- After a compaction, or if the session is resumed: read the log's STATE section, run
  "git log --oneline -8" and "git status --short", and carry on from there.
- Work in small edits and build often. Fix the FIRST compiler error, then build again.

STOP the task only for one of these. Write the reason in STATE, then end the turn:
1. Step 0 fails.
2. The FFTW download does not match its checksum. Never change the checksum.
3. The build, or a test that existed before this task, is still broken after 5 fixes that are
   really different from each other.
4. A new float test still fails after 5 different fixes AND a later step needs what it tests.
If a new test fails after 5 different fixes and no later step needs it: leave the test in and
failing, describe it in the log, and carry on.

Never, to get a pass: loosen a limit, delete, skip or edit an existing test, or change what a
new test checks. Never work around a blocked git command. To undo your own uncommitted edits
to a file use "git restore <file>", one named file at a time.

## Do not modify

- Existing test files: FIRConvolutionAddOverlapTest.cxx, FIRConvolutionAddOverlapFFTWTest.cxx,
  FIRConvolutionAddOverlapSIMDTest.cxx, FIRConvolutionAddOverlapCUDATest.cxx, FFTWBuildTest.cxx.
- PCMToDSD.*, PCMToDSDTrellis.*, PCMUpscale.*, FFTRadix2*, FIRConvolutionAddOverlapCUDA.*, all
  SDMTrellis* files, source/build/cmake/fftw-cmake-fixes.cmake.
- opencode.json, AGENTS.md, AGENTS.local.md, this spec.
The radix-2 classes (FIRConvolutionAddOverlap, FIRConvolutionAddOverlapOctaveUpscale) stay
double only, with the same API and arithmetic. They sit on the base, so they may be touched
in step 2, only as far as needed to compile.

## Existing code (use grep -n, then read line ranges)

- source/engine/inc/FIRConvolutionAddOverlap.h, src/FIRConvolutionAddOverlap.cxx: the base
  (sizes M, L, N = L + M - 1, Nout = N / 2 + 1, m_H, m_tail, the scalar kernels) and radix-2.
- source/engine/inc/FIRConvolutionAddOverlapFFTW.h, src/...FFTW.cxx: the FFTW classes. Read
  the header comments: the batch API, the planner mutex and FFTW_ESTIMATE stay as they are.
- source/engine/inc/FIRConvolutionAddOverlapSIMD.h, src/...SIMD.cxx: the Highway kernels.
- source/engine/CMakeLists.txt: omega_fetch_fftw() builds fftw3. The file starts with a byte
  order mark: edit it in place, never rewrite the whole file.
- source/test/CMakeLists.txt: test files are LISTED BY NAME (about line 100).
- src/*.cxx and inc/*.h of the engine are globbed. No new engine source file is needed.
- Filter taps come from getFIRFilterFromDB and are double.

## The gate (every step)

Build everything in Release (the build command in AGENTS.local.md, without a target name), then:

A) the tests that existed before this task, arm64:

	./build/Omega/Release/OmegaUnitTests --gtest_filter='FIRConvolutionAddOverlap.*:FIRConvolutionAddOverlapFFTW.*:FIRConvolutionAddOverlapSIMD.*:FFTWBuild.*:PCMToDSD.*:PCMUpscale.*:-*speed_*' 2>&1 | grep -E 'FAILED|PASSED|HASH' | head -40

   Before this task: 56 passed, 0 failed, in about 30 seconds.

B) the new suites that exist so far, arm64:

	... --gtest_filter='FFTWBuildFloat.*:FIRConvolutionAddOverlapDoubleMode.*:FIRConvolutionAddOverlapFFTWFloat.*:FIRConvolutionAddOverlapSIMDFloat.*:-*speed_*'

C) the Intel half, through Rosetta (correctness only, never timings). Put arch -x86_64 before
   the program and run the FIRConvolutionAddOverlap* suites of A and B. Do NOT run FFTWBuild.*
   there: its SIMD check fails on the Intel half here, because FFTW is built without SIMD
   on macOS. That is expected and is not a bug to fix.

## Step 0 - Check the start

"git branch --show-current" prints macos_fft_smdtrellis_1 and "git status --short" prints
nothing. Build Release and run gate A. If any of this is not so: STOP.
Create the log. No commit; it goes in with step 1.

## Step 1 - Build fftw3f, and record what double produces now

FFTW builds one precision per build, so its source tree is added twice, from ONE download.
This was tried on this machine with these settings and works for both CPUs.
In source/engine/CMakeLists.txt:
- Leave the double build as it is. After FetchContent_MakeAvailable(fftw), add a second function
  that sets the same normal variables as omega_fetch_fftw(), except ENABLE_FLOAT ON and
  ENABLE_THREADS OFF, and then calls
      add_subdirectory(${fftw_SOURCE_DIR} ${CMAKE_BINARY_DIR}/_deps/fftwf-build)
  Everything must be set inside the function, so that nothing leaks.
- On x86 processors set ENABLE_SSE, ENABLE_SSE2, ENABLE_AVX and ENABLE_AVX2 ON, by the same
  processor test as the double build. On arm64 none. Do NOT add NEON.
- The target is fftw3f. Do for it what is done for fftw3: alias FFTW::fftw3f, INTERFACE include
  directory (the same fftw3.h declares both precisions), FFTW_DLL on Windows, the same output
  folder, install for TIGER_LINUX_DISTRO. engine links it PUBLIC next to FFTW::fftw3.
- Correct the comment at the top that says "double precision (fftw3, not fftw3f)".
New test files (add both to source/test/CMakeLists.txt):
- source/engine/test/FFTWBuildFloatTest.cxx, suite FFTWBuildFloat:
  - version: fftwf_version contains "3.3.11".
  - roundTrip: r2c then c2r, N = 1024, random input in [-1, 1]; output / N equals the input
    within 1e-6.
  - simdCodelets: like FFTWBuild.simdCodelets, with FFTW_MEASURE. Expect "sse2" or "avx" in the
    plan text only on x86 AND not on Apple (#if !defined(__APPLE__)).
- source/engine/test/FIRConvolutionAddOverlapDoubleModeTest.cxx, suite
  FIRConvolutionAddOverlapDoubleMode. For now one test, outputHash: for each of the four double
  classes and each filter / block pair (e_lpHalf_DSD1, 2048), (e_lpQuarter_DSD4, 8192) and
  (e_lpQuarter_DSD32, 65536): init with maxBlocks = 1, 8 blocks of std::mt19937(4242) uniform
  [-1, 1] input through process(), then a 64 bit FNV-1a hash over all the output bytes.
  Print "HASH <class> L=<L> <hash in hex>". It expects nothing about the value, because values
  differ between compilers; it only has to print 12 lines and check that init succeeded.
Run outputHash in arm64 AND in x86_64, and write all 24 hashes in the log: step 2 needs them.
Check that libfftw3f is in build/Omega/Release and that lipo -archs shows both CPUs.
Commit: "FIR float step 1: build fftw3f, record double output hashes"

## Step 2 - Templates, double behaviour unchanged

No new feature. Turn the base, the FFTW classes and the SIMD classes into the templates in the
table above, instantiate for tfloat64 only, and make the existing names typedefs. All
arithmetic keeps its order and form.

This structure was tried on this machine on a small example. Follow it:
- Class templates are declared in the headers. The members are defined in the .cxx files, with
  explicit instantiation definitions at the end of the .cxx:
      template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWT<tfloat64>;
- Each header declares them after the class. This exact form is needed: MSVC does not accept
  extern together with dllexport. Do not use the ENGINE_TEMPLATE macro here: it is for
  templates whose members are defined in the header.
      #if !defined(OMEGA_WIN32)
      extern template class FIRConvolutionAddOverlapFFTWT<tfloat64>;
      #elif !defined(OMEGA_ENGINE_DLL)
      extern template class ENGINE_EXPORT FIRConvolutionAddOverlapFFTWT<tfloat64>;
      #endif
  Do not put ENGINE_EXPORT on the class template itself.
- FFTW calls go through a traits struct, because fftw_ and fftwf_ are different names:
      template<typename T> struct FFTWTraits;
      template<> struct FFTWTraits<tfloat64> { ... };
  with the plan and complex types and inline static functions: allocReal, allocComplex, free,
  planR2C, planC2R, destroyPlan, executeR2C, executeC2R. Put it in FIRConvolutionAddOverlapFFTW.h.
  Do NOT write explicit specialisations of class members, such as
  "template<> void FIRConvolutionAddOverlapFFTWT<double>::forwardTransform": with the extern
  declarations above that is the error "explicit specialization after instantiation".
- In a class template, members of a template base need this-> or a using declaration:
      using FIRConvolutionAddOverlapBaseT<T>::m_L;
- Highway: HWY_EXPORT cannot take a template. Inside HWY_NAMESPACE write each kernel once as a
  template on T with hn::ScalableTag<T>, plus a plain wrapper per type (..._F64) that is
  exported. In the HWY_ONCE part add static functions with one name, overloaded on the pointer
  type, that call HWY_DYNAMIC_DISPATCH of the right wrapper. The class template calls those.
- forwardTransform and inverseTransform stay final. The mutex and planner flags stay as they are.
- Update the header comments to match. Tabs; no reformatting of code you do not change.
Gate: A, B, C, and outputHash prints exactly the 24 hashes of step 1. If a hash differs, the
arithmetic changed: find out where. Never accept a different hash.
Commit: "FIR float step 2: convolution classes on shared templates, double output unchanged"

## Step 3 - Float FFTW classes, and both input types in both modes

- FFTWTraits<tfloat32> on the fftwf_ functions; instantiate the base and the FFTW templates for
  tfloat32; add the typedefs ...FFTWFloat and ...FFTWOctaveUpscaleFloat.
- Input: transformBlock, processBatch and process each have two overloads, for const tfloat64 *
  and const tfloat32 * input. Output, and overlapAdd, are always T *. Share the body through one
  private member template, so that the pipeline exists once.
- The conversion happens in copyInputKernel, and only there. FIRConvolutionAddOverlapFFTWT has two
  protected virtual overloads: (const tfloat64 *in, T *dst) and (const tfloat32 *in, T *dst). One
  overrides the base's; the other is new. Classes that override one override both, or the other
  is hidden. No temporary buffer for the conversion.
- The filter: init takes const tfloat64 * taps in both modes. Compute the spectrum in DOUBLE in
  both modes (double FFTW, a temporary plan and buffers of size N), scale in double, and cast to
  T only when storing into m_H. This is measurably more accurate, and only init pays for it. If
  using this one path for the double classes too would change a hash, keep their path as it is.
- All other float arithmetic is really float: no double literals or temporaries in the kernels
  (0.0 becomes T(0)).
- Free every temporary, on error paths too. Every plan call holds the mutex, fftwf_ ones as well.
The float limit for the tests in steps 3 and 4, used wherever a float result is compared
with a double one:
      |float - expected| <= 2e-6 * max(1, P), P = the largest |expected| of that test
P matters: in nonPowerOfTwo the random filter has gain, so the output is far above 1. The
largest error measured beforehand was 7e-7 for one stage and 1.1e-6 for two. An error far above
the limit is a bug, not rounding.
Tests, new file source/engine/test/FIRConvolutionAddOverlapFFTWFloatTest.cxx (list it in CMake),
suite FIRConvolutionAddOverlapFFTWFloat:
- Float versions of all 11 tests of FIRConvolutionAddOverlapFFTWTest.cxx, same names, data and
  sizes. Copy that file in parts and adapt it. Signal buffers are tfloat32; the samples from the
  codec stay double and go in through the double overload. Comparisons with the WAV files or
  with radix-2 use the float limit. Comparisons of float with float (batch, threaded,
  filterBank) stay EXPECT_EQ. nonPowerOfTwo: compute the direct convolution in double.
- inputTypesMatch (both classes): 16 random blocks as double, and the same values cast to float
  beforehand: identical output (EXPECT_EQ).
Add to suite FIRConvolutionAddOverlapDoubleMode:
- floatInputFFTW (both double FFTW classes): 16 random blocks of float values. Fed as float,
  and fed as the same values widened to double: identical output (EXPECT_EQ).
Gate: A, B, C and the 24 hashes.
Commit: "FIR float step 3: FFTW float classes, double or float input in both modes"

## Step 4 - Float SIMD classes

- _F32 wrappers for the kernels; instantiate the SIMD templates for tfloat32; add the typedefs
  ...SIMDFloat and ...SIMDOctaveUpscaleFloat. ScalableTag<float> has twice the lanes of double:
  4 on NEON and SSE4.
- simdLanes() returns the lanes of the class's own T.
- Input conversion kernels, width agnostic, scalar loop for the rest, then the zero padding:
      const hn::ScalableTag<double> dd;
      const hn::Rebind<float, decltype(dd)> df;     // as many lanes as dd
      double to float: hn::StoreU(hn::DemoteTo(df, hn::LoadU(dd, in + i)), df, dst + i);
      float to double: hn::StoreU(hn::PromoteTo(dd, hn::LoadU(df, in + i)), dd, dst + i);
  This gives exactly the same values as a C++ cast.
- LoadU / StoreU everywhere. The scalar upper half loop of the octave kernel uses T.
- setSIMDEnabled(false) and the HWY_SCALAR / HWY_EMU128 fallback use the FFTW class kernels of
  the same T, for both input types.
Tests, new file source/engine/test/FIRConvolutionAddOverlapSIMDFloatTest.cxx (list it in CMake),
suite FIRConvolutionAddOverlapSIMDFloat:
- Float versions of the 15 tests of FIRConvolutionAddOverlapSIMDTest.cxx that are not speed_*,
  same names. SIMD float against FFTW float (matchesFFTW, matchesFFTWOctaveUpscale, perTarget)
  uses the float limit. fallbackMatchesFFTW stays EXPECT_EQ.
- inputTypesMatch, as in step 3, for both SIMD float classes, on every target of
  simdSupportedTargets(), restoring target 0 at the end.
- chainAccuracy: the 6 stages of speed_filterBankStages in FIRConvolutionAddOverlapSIMDTest.cxx
  (DSD64 from 44.1 kHz), a double chain and a float chain of the SIMD octave classes, fed with
  the same 1 kHz sine of amplitude 0.5 at 44.1 kHz, block by block: 8 blocks of 2048 input
  samples, ignoring the output of the first 3. Print
      TARGET chain=6 error_dB=<10*log10(sum((float-double)^2) / sum(double^2))>
  and expect it below -115. About -122 was measured beforehand.
Add to suite FIRConvolutionAddOverlapDoubleMode:
- floatInputSIMD (both double SIMD classes), as floatInputFFTW, on every supported target.
Gate: A, B, C and the 24 hashes. Log the targets that ran, with their lanes.
Commit: "FIR float step 4: SIMD float classes"

## Step 5 - Benchmark, final checks, report

1. Run the optimised-build check in AGENTS.local.md. If it fails, do a Release build and run it
   again. If it still fails, skip the timings, say so in the log, and go on to point 4.
2. Add to FIRConvolutionAddOverlapSIMDFloatTest.cxx, using the pattern of the two speed_* tests
   in FIRConvolutionAddOverlapSIMDTest.cxx (octave classes only, no radix-2):
   - speed_filterBankStages: the same 6 stages, for each of class = fftw, simd and
     mode = double, float, with threads=1 (process) and threads=T (blocks of 64 through
     QtConcurrent::blockingMap, then overlapAdd):
         BENCH class=<fftw|simd> mode=<double|float> M=<M> L=<L> threads=<n> blocks_per_sec=<n>
   - speed_filterBankChain: the 3 stage chain of speed_filterBankQtConcurrent, the same way:
         BENCH class=<...> mode=<...> chain=3 threads=<n> blocks_per_sec=<n>
   Each mode is fed input of its own type, so that only its own work is timed.
3. Log the output of "pmset -g batt" (mains or battery). Run the two tests TWICE, as separate
   program runs with nothing else running, and take the better figure per line. Log a table:
   size, class, double and float at threads=1 and threads=T, and float / double.
   Expect modest gains on this machine, about 1.1 to 1.9, because FFTW has no NEON here. Report
   what you measure; do not try to improve it. FFTW is not to be changed for NEON.
4. Final checks: build everything in Release, Debug and RelWithDebInfo, one after the other. Run
   gates A, B and C in Release, and A and B in Debug, there without PCMToDSD.* and PCMUpscale.*,
   which are too slow at -O0 (timeout 600000 for the Debug runs). Then
   "git diff --stat d6016c3 -- <each file under Do not modify that exists there>" must show no
   changes, except opencode.json and this spec.
5. Write DONE as the first line of STATE.
Commit: "FIR float step 5: benchmark float against double"
Then end the turn with a summary for Stuart of at most 15 lines: test counts, the speed table,
the chain error, and anything that is unfinished or surprising.

## Not tested here

Windows (MSVC), Linux and AVX2 / AVX-512: Stuart checks these afterwards. Write portable code
(AGENTS.md, Portability). Put this line in STATE: "Not run: MSVC, GCC, AVX2/AVX3. Check with
--gtest_filter=FFTWBuild*:FIRConvolutionAddOverlap*:-*speed_*"

## Log format (source/engine/FIRFloatConv_LOG.md)

A STATE section first, REWRITTEN every step, at most 12 lines: DONE or the reason for stopping
(only when it applies); machine name; steps done and the next step; Highway targets and lanes;
the "Not run" line. Then the 24 hashes of step 1 in a section HASHES, never changed afterwards.
Then one entry per step, APPENDED, at most 15 lines: what was built, the gate results with
pass and fail counts, the fixes tried, and at most two lines of what was learned.
