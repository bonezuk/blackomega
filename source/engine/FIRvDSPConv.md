# Task spec: Apple vDSP inside the FFTW FIR overlap-add classes (macOS)

Read AGENTS.md and AGENTS.local.md first: their build, test, context and git rules apply
throughout. "This machine" is the one AGENTS.local.md describes.
Branch: macos_fft_smdtrellis_1. Log: source/engine/FIRvDSPConv_LOG.md (format at the end).
This task follows source/engine/FIRFloatConv.md, which must be DONE before it starts.

## Goal

On macOS, the convolution classes can do their FFTs with Apple's vDSP instead of FFTW. FFTW
stays in place, on every platform.
- vDSP is the default on macOS. FFTW is the default, and the only choice, on Windows and Linux.
- The choice is made per object, before init(), and there is an application-wide default.
- If vDSP does not support a size, the object uses FFTW instead, and reports that it does.
- It works in both modes: double (FIRConvolutionAddOverlapFFTW and its relatives) and float
  (FIRConvolutionAddOverlapFFTWFloat and its relatives). The SIMD classes inherit it.
- PCMToDSD is not edited. It uses these classes with the default, so on macOS it changes to
  vDSP by itself. That is intended.

Only the transforms change. The kernels, the batch API, the threading rules and the output
scaling stay as they are.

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
2. The build, or a test that existed before this task, is still broken after 5 fixes that are
   really different from each other.
3. A new test still fails after 5 different fixes AND a later step needs what it tests.
If a new test fails after 5 different fixes and no later step needs it: leave the test in and
failing, describe it in the log, and carry on.

Never, to get a pass: loosen a limit, delete, skip or edit an existing test, or change what a
new test checks. Never work around a blocked git command. To undo your own uncommitted edits
to a file use "git restore <file>", one named file at a time.

## Do not modify

- Any test file that exists before this task. The one exception is source/test/TestMain.cxx,
  and there only for the --fft option of step 2.
- PCMToDSD.*, PCMToDSDTrellis.*, PCMUpscale.*, FFTRadix2*, FIRConvolutionAddOverlapCUDA.*, all
  SDMTrellis* files, FIRConvolutionAddOverlap.h/.cxx (the base and radix-2), the FFTW build in
  source/engine/CMakeLists.txt, source/build/cmake/fftw-cmake-fixes.cmake.
- opencode.json, AGENTS.md, AGENTS.local.md, the specs, FIRFloatConv_LOG.md.
FIRConvolutionAddOverlapSIMD.h/.cxx should need no change: transforms are not made there. If
one seems needed, look for a better place in the FFTW classes first.

## Existing code (use grep -n, then read line ranges)

- source/engine/inc/FIRConvolutionAddOverlapFFTW.h, src/FIRConvolutionAddOverlapFFTW.cxx: the
  templates FIRConvolutionAddOverlapFFTWT<T> and ...OctaveUpscaleT<T>, FFTWTraits, the planner
  mutex, forwardTransform and inverseTransform (final), and the filter spectrum, computed in
  double. Transform sizes: forward forwardTransformSize() (N, or N / 2 in the octave class),
  inverse N.
- source/player/inc/CocoaInitializer.h, src/CocoaInitializer.mm: how this repository wraps
  Apple code. No Apple header or type in the .h; a private class behind a pointer; everything
  inside #if defined(OMEGA_MACOSX).
- source/engine/CMakeLists.txt globs src/*.cxx, so a .mm file must be added by name. The file
  starts with a byte order mark: edit it in place, never rewrite the whole file.
- source/test/CMakeLists.txt: TEST_OBJECTIVE_SOURCE, inside if (OMEGA_MACOSX), is the list of
  test files that are built only on macOS.

## The gate (every step)

Build everything in Release (the build command in AGENTS.local.md, without a target name), then:

A) all tests from before this task, arm64:

	./build/Omega/Release/OmegaUnitTests --gtest_filter='FFTWBuild*:FIRConvolutionAddOverlap*:PCMToDSD.*:PCMUpscale.*:-*speed_*:*VDSP*' 2>&1 | grep -E 'FAILED|PASSED|HASH|TARGET fft' | head -40

   Step 0 records how many pass; that number must not fall.
B) from step 2 on: the same command again with --fft=fftw added.
C) the new suites that exist so far, arm64: --gtest_filter='FFTvDSP.*:FIRConvolutionAddOverlapVDSP.*:-*speed_*'
D) the Intel half, through Rosetta (correctness only, never timings): arch -x86_64 before the
   program, with --gtest_filter='FIRConvolutionAddOverlap*:FFTvDSP.*:-*speed_*'. Do NOT run
   FFTWBuild.simdCodelets there: it fails on the Intel half here, as it did before.

NEVER run two copies of OmegaUnitTests at the same time: they share a temporary folder, and
tests then fail with "exist(sourceFileName) Actual: false". If you see that error, run again,
alone, before you look for a bug.

The limits, used wherever a result is compared with another library or with double:
      double: |a - b| <= 1e-12 * max(1, P)      float: |a - b| <= 2e-6 * max(1, P)
with P = the largest |expected| in that test. Measured beforehand with vDSP: about 1.2e-15 in
double and 6e-7 in float. An error far above the limit is a bug, not rounding.

## Step 0 - Check the start

- "git branch --show-current" prints macos_fft_smdtrellis_1; "git status --short" prints nothing.
- FIRFloatConv_LOG.md has DONE as the first line of STATE, and a HASHES section of 24 hashes
  (12 for arm64, 12 for x86_64).
- grep finds the typedefs FIRConvolutionAddOverlapFFTWFloat and
  FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat.
- Build Release. Gate A passes without failures, except tests that FIRFloatConv_LOG.md already
  records as failing. FIRConvolutionAddOverlapDoubleMode.outputHash prints the logged hashes.
If any of this is not so: STOP. Create the log, with the number of tests that passed. No
commit; it goes in with step 1.

## Step 1 - The wrapper: FFTvDSP.h and FFTvDSP.mm

New files source/engine/inc/FFTvDSP.h and source/engine/src/FFTvDSP.mm, both entirely inside
#if defined(OMEGA_MACOSX). All vDSP calls of the project are in FFTvDSP.mm. vDSP is a C API, so
the .mm needs no Objective-C objects and no autorelease pool.

The design below was built in a copy of this repository on this machine, in double, and passed
all existing convolution and PCMToDSD tests. Follow it.

Header (no Apple types, no Apple includes):
      template<typename T> class FFTvDSP            // T = tfloat64 or tfloat32
      {
      	public:
      		FFTvDSP();
      		~FFTvDSP();
      		// false if vDSP does not support the length N (real samples)
      		bool init(int N);
      		void done();
      		// X: N / 2 + 1 interleaved complex bins (N + 2 values), equal to 2 * DFT(in)
      		void forward(const T *in, T *X) const;
      		// out: N samples, unscaled like FFTW: out = N * x when X = DFT(x). X is not changed
      		void inverse(const T *X, T *out) const;
      	private:
      		class Private;
      		Private *d;                              // not copyable
      };
followed by "extern template class" for both types. The definitions and
"template class FFTvDSP<...>;" for both types are in the .mm. A traits struct per type in the
.mm hides the ...D names. Do not write explicit specialisations of FFTvDSP members: with the
extern declarations that is a compile error.

The .mm:
- #import <Accelerate/Accelerate.h>.
- Use the DFT interface, and no other: vDSP_DFT_zrop_CreateSetup(NULL, N, direction),
  vDSP_DFT_Execute, vDSP_DFT_DestroySetup, and the ...D versions. It takes N = f * 2^n with
  f = 1, 3, 5 or 15. The older vDSP_fft_zrip cannot do 1536, which an existing test needs;
  vDSP_DFT_Interleaved cannot do the large sizes.
- init: return false for N < 8 or odd N before calling vDSP (it accepts 0). Then one forward and
  one inverse setup; if either is NULL, clean up and return false. Always pass NULL as "Previous": setups that share memory are not safe to create
  while another one runs.
- vDSP works on split data: vDSP_ctoz(in, 2, &z, 1, N / 2) makes it, vDSP_ztoc(&z, 1, out, 2,
  N / 2) undoes it. Execute in place (output pointers equal to the input pointers).
- forward: ctoz, execute, ztoc. vDSP puts the real bin N / 2 in the imaginary part of bin 0, so
  then: X[N] = X[1]; X[N + 1] = 0; X[1] = 0.
- inverse: ctoz of X, then z.imagp[0] = X[N], execute, ztoc.
- The split data needs a scratch buffer of N values. It must not be a member, because blocks run
  in parallel on one object. Use a static thread_local std::vector<T> that only grows.
- A setup is only read during execution, so many threads may use one object at once.

CMake, only if (OMEGA_MACOSX): add src/FFTvDSP.mm to ENGINE_SOURCE; find_library
ACCELERATE_FRAMEWORK_UNIT Accelerate next to the other frameworks in OmegaEnviroment.cmake; link
it to engine PRIVATE.

Tests, new file source/engine/test/FFTvDSPTest.cxx, inside #if defined(OMEGA_MACOSX), listed in
TEST_OBJECTIVE_SOURCE, suite FFTvDSP, each for both types:
- supportedSizes: init is true for 16, 1536, 4096, 65536, 131072 and 4194304; false for 0, 7
  and 3000. After a false, init with 4096 works.
- matchesFFTW: N = 16, 1536, 4096, 131072; random input in [-1, 1]; forward / 2 against a DOUBLE
  FFTW r2c of the same values, all N + 2 values, with the limits above. X[1] and X[N + 1] are
  exactly 0.
- roundTrip: the same sizes; inverse(forward(x)) / (2 * N) equals x within the limits, and
  inverse left X unchanged (EXPECT_EQ).
- threaded: one object, N = 8192, 64 different inputs through QtConcurrent::blockingMap,
  identical (EXPECT_EQ) to the same work in one thread.
Gate: A, C, D. The hashes are still those of FIRFloatConv_LOG.md: nothing uses the wrapper yet.
Commit: "FIR vDSP step 1: FFTvDSP wrapper around Accelerate"

## Step 2 - Use it in the FFTW classes, FFTW still the default everywhere

In FIRConvolutionAddOverlapFFTW.h / .cxx, on ALL platforms:
      enum FFTLibrary { e_fftLibraryFFTW = 0, e_fftLibraryVDSP };
      ENGINE_EXPORT bool isFFTLibraryAvailable(FFTLibrary library);  // vDSP: only on macOS
      ENGINE_EXPORT FFTLibrary defaultFFTLibrary();
      ENGINE_EXPORT bool setDefaultFFTLibrary(FFTLibrary library);   // false: not available
      ENGINE_EXPORT const char *fftLibraryName(FFTLibrary library);  // "fftw", "vdsp"
Plain functions with one std::atomic behind them in the .cxx. Not static members of the class
templates: there would then be one default for double and another for float.
On FIRConvolutionAddOverlapFFTWT<T>, inherited by all eight classes:
      bool setFFTLibrary(FFTLibrary library);   // before init(); false if not available, or
                                                // if the object is already initialised
      FFTLibrary fftLibrary() const;            // before init: the choice; after init: the
                                                // library really in use
- The constructor takes the choice from defaultFFTLibrary(). Changing the default later does not
  touch objects that exist.
- init, if the choice is vDSP: set up one FFTvDSP<T> for forwardTransformSize() and one for N. If
  EITHER length is not supported, release both and use FFTW for everything. Never mix the two
  libraries in one object. With vDSP in use, make no FFTW plans. The buffers stay
  fftw_alloc / fftwf_alloc allocations either way.
- done() releases the vDSP objects, and the next init tries the original choice again.
- The FFTvDSP members and every use of them are inside #if defined(OMEGA_MACOSX).
- forwardTransform and inverseTransform (still final) call the library in use.
- Scaling: vDSP's forward result is 2 * DFT. Put that factor in the filter: with vDSP in use, m_H
  is half of what it is with FFTW. No scaling pass at run time. This works because the spectrum
  expansion and the multiply are linear in X.
- The filter spectrum stays in double in both modes. With vDSP in use, compute it with
  FFTvDSP<tfloat64> of size N (its forward gives 2 * DFT here too). If that init fails, use the
  FFTW path for the filter spectrum only.
- Creating and destroying vDSP setups also goes through the planner mutex.
In source/test/TestMain.cxx, after InitGoogleMock: an option --fft=fftw or --fft=vdsp that calls
setDefaultFFTLibrary. An unknown or unavailable library prints a message and returns -1. With or
without the option, print "TARGET fft=<name>" once, before RUN_ALL_TESTS.
Update the header comments.
Gate: A (now FFTW), then A again with --fft=vdsp in place of gate B, C, D, and D again with
--fft=vdsp. The hashes must be the logged 24 with FFTW. With vDSP they differ: that is expected.
All other results: no failures with either library.
Commit: "FIR vDSP step 2: choose FFTW or vDSP in the convolution classes"

## Step 3 - vDSP as the macOS default, and tests of one library against the other

- The initial value of the default becomes e_fftLibraryVDSP if OMEGA_MACOSX is defined, and stays
  e_fftLibraryFFTW otherwise. In one place, with a comment.
- New file source/engine/test/FIRConvolutionAddOverlapVDSPTest.cxx, inside
  #if defined(OMEGA_MACOSX), listed in TEST_OBJECTIVE_SOURCE, suite FIRConvolutionAddOverlapVDSP.
  Each test sets the library per object with setFFTLibrary, and first checks with fftLibrary()
  after init that the object really uses it. Write helpers as templates on the class, so that
  each comparison exists once. Filters: as in FIRConvolutionAddOverlapFFTWTest.cxx.
  - defaultIsVDSP: with the default library as the program started: a new object of each of the
    eight classes uses vDSP after init. If the program was started with --fft=fftw, it expects
    FFTW: compare with defaultFFTLibrary().
  - selection: setFFTLibrary works before init, returns false after it; setDefaultFFTLibrary
    affects new objects only. Restore the default at the end, on every path.
  - matchesFFTWDouble and matchesFFTWDoubleOctaveUpscale: FFTW and SIMD class, 64 random blocks,
    vDSP object against FFTW object, sizes (4097, 4096) and (65537, 65536), double limit.
  - matchesFFTWFloat and matchesFFTWFloatOctaveUpscale: the same for the float classes, against
    the DOUBLE class with FFTW, float limit.
  - inputTypesMatch: both modes with vDSP: the same float values given as float and as double give
    identical output (EXPECT_EQ).
  - batchMatchesSequential and threadedMatchesSequential: vDSP, both modes, octave classes,
    identical (EXPECT_EQ), like the tests of those names in FIRConvolutionAddOverlapFFTWTest.cxx.
  - nonPowerOfTwo: M = 513, L = 1024 (N = 1536) really uses vDSP, and matches FFTW.
  - fallbackToFFTW: M = 1001, L = 2000 (N = 3000) with vDSP chosen: init succeeds, fftLibrary()
    says FFTW, and the output is identical (EXPECT_EQ) to an object with FFTW chosen. Then done()
    and init again with (4097, 4096): it uses vDSP. done() is protected, so call it through a
    small class in the test file that derives from the double class.
  - concurrentInit: like the existing test of that name, with vDSP.
  - chainAccuracy: the 6 stage chain of FIRConvolutionAddOverlapSIMDFloat.chainAccuracy, same
    input. Against the double chain with FFTW: double with vDSP below -250 dB, float with vDSP
    below -115 dB. About -296 and -122 were measured beforehand. Print both as
    TARGET chain=6 mode=<double|float> fft=vdsp error_dB=<n>
Gate: A (now vDSP), B (--fft=fftw, with the logged 24 hashes), C, C with --fft=fftw, D, and D
with --fft=fftw. Check with otool -L that libengine links Accelerate and still links libfftw3
and libfftw3f.
Commit: "FIR vDSP step 3: vDSP is the default on macOS, tests against FFTW"

## Step 4 - Benchmark

1. Run the optimised-build check in AGENTS.local.md. If it fails, do a Release build and run it
   again. If it still fails, skip the timings, say so in the log, and go on to step 5.
2. Add to FIRConvolutionAddOverlapVDSPTest.cxx, using the pattern of the speed_* tests in
   FIRConvolutionAddOverlapSIMDFloatTest.cxx, SIMD octave classes only:
   - speed_filterBankStages: the 6 stages, for fft = fftw, vdsp and mode = double, float, with
     threads=1 and threads=T:
         BENCH fft=<fftw|vdsp> mode=<double|float> M=<M> L=<L> threads=<n> blocks_per_sec=<n>
   - speed_largeStages: the same for L = 524288 and L = 2097152 (filters e_lpQuarter_DSD256 and
     e_lpQuarter_DSD1024), threads=1 only, 8 blocks per run, to keep memory and time small.
   - speed_filterBankChain: the 3 stage chain, the same way, with chain=3 in place of M and L.
3. Log the output of "pmset -g batt" (mains or battery). Run the three tests TWICE, as separate
   program runs with nothing else running, and take the better figure per line. Log a table:
   size, mode, threads, fftw, vdsp, vdsp / fftw, and float with vDSP / double with FFTW.
   Measured beforehand at threads=1 for double, vdsp / fftw: about 1.1 at L=4096, 1.25 at 8192,
   1.8 at 16384 and 32768, 2.3 at 65536, 2.0 at 131072. If a figure is much lower, check that
   the build is Release and that the objects really use vDSP. Do not start optimising.
Gate: A, C.
Commit: "FIR vDSP step 4: benchmark vDSP against FFTW"

## Step 5 - Final checks and report

1. Build everything in Release, Debug and RelWithDebInfo, one after the other. Run gates A, B, C
   and D in Release; and A, B and C in Debug, there without PCMToDSD.* and PCMUpscale.*, which are
   too slow at -O0 (timeout 600000 for the Debug runs).
2. The two new test files and FFTvDSP.* compile only on macOS: check that each of the four is
   wrapped in #if defined(OMEGA_MACOSX) and named in CMake only under if (OMEGA_MACOSX). Check
   that FIRConvolutionAddOverlapFFTW.h / .cxx and TestMain.cxx mention FFTvDSP only inside that
   #if, and use nothing else that is macOS only.
3. "git diff --stat <last commit before step 1> -- <the files under Do not modify>" shows no
   changes, except TestMain.cxx.
4. Write DONE as the first line of STATE.
Commit: "FIR vDSP step 5: final checks"
Then end the turn with a summary for Stuart of at most 15 lines: test counts with each library,
the speed table, the chain errors, and anything that is unfinished or surprising.

## Not tested here

Windows (MSVC), Linux and a real Intel Mac: Stuart checks these afterwards. Put this line in
STATE: "Not run: MSVC, GCC, real Intel Mac. Check with
--gtest_filter=FFTWBuild*:FIRConvolutionAddOverlap*:FFTvDSP*:-*speed_*"

## Log format (source/engine/FIRvDSPConv_LOG.md)

A STATE section first, REWRITTEN every step, at most 12 lines: DONE or the reason for stopping
(only when it applies); machine name; steps done and the next step; the default library; the
number of tests that passed in step 0; the "Not run" line.
Then one entry per step, APPENDED, at most 15 lines: what was built, the gate results with
pass and fail counts per library, the fixes tried, and at most two lines of what was learned.
