# FIRvDSPConv LOG

## STATE

DONE.
- Machine: MacBookPro-M1Pro. Task: Apple vDSP inside the FFTW FIR overlap-add classes.
- Steps done: 0, 1, 2, 3, 4, 5. None next.
- Default library: vDSP on macOS, FFTW elsewhere; --fft=fftw forces FFTW.
- Step 0: gate A 91 passed, 0 failed; the 12 arm64 hashes printed match FIRFloatConv_LOG.md.
- Not run: MSVC, GCC, real Intel Mac. Check with
  --gtest_filter=FFTWBuild*:FIRConvolutionAddOverlap*:FFTvDSP*:-*speed_*

## Step 1 - the FFTvDSP wrapper (2026-12-27)

- New source/engine/inc/FFTvDSP.h + src/FFTvDSP.mm, all inside OMEGA_MACOSX:
  FFTvDSP<T> (tfloat64, tfloat32), pimpl, not copyable, extern template in the
  header, explicit instantiations in the .mm. A traits struct per type in the
  .mm hides the vDSP ...D names (plain names are single precision).
- vDSP DFT zrop interface only: init false for N < 8 or odd N, else vDSP decides;
  NULL Previous always; re-init releases the old setups. Forward X = 2 * DFT(in),
  N / 2 + 1 interleaved bins, fixup X[N] = X[1], X[N + 1] = 0, X[1] = 0.
  Inverse out = N * x, X unchanged. Scratch: static thread_local std::vector<T>,
  only grows (blocks run in parallel on one object).
- CMake: src/FFTvDSP.mm appended to ENGINE_SOURCE (macOS only); find_library
  ACCELERATE_FRAMEWORK_UNIT Accelerate in OmegaEnviroment.cmake, linked to engine
  PRIVATE; FFTvDSPTest.cxx listed in TEST_OBJECTIVE_SOURCE.
- New source/engine/test/FFTvDSPTest.cxx, suite FFTvDSP, both types:
  supportedSizes (true: 16, 1536, 4096, 65536, 131072, 4194304; false: 0, 7,
  3000; 4096 works after a false), matchesFFTW vs a DOUBLE FFTW r2c of the same
  values (N = 16, 1536, 4096, 131072; X[1] and X[N + 1] exactly 0), roundTrip
  (inverse(forward(x)) / (2N) = x, X unchanged), threaded (N = 8192, 64 inputs,
  one object, identical to one thread).
- Gates: A 91 passed 0 failed, the 12 arm64 hashes unchanged; C 4 passed;
  D (arch -x86_64) 66 passed.
- Build fixes: the traits specialisations cannot use T (they use tfloat64 /
  tfloat32); the double setup type is vDSP_DFT_SetupD; the tests qualify
  engine::FFTvDSP and cast the r2c output to fftw_complex *.
- Commit: "FIR vDSP step 1: FFTvDSP wrapper around Accelerate".

## Step 2 - choose FFTW or vDSP in the convolution classes (2026-12-27)

- FFTW.h: enum FFTLibrary + four ENGINE_EXPORT functions (all platforms); on FFTWT<T>
  setFFTLibrary / fftLibrary + m_chosenLibrary / m_libraryInUse / m_isInitialised,
  and under OMEGA_MACOSX FFTvDSP<T> *m_fftForward / *m_fftInverse. Comment updated.
- .cxx: one std::atomic behind the functions (e_fftLibraryFFTW, the one default).
  init: vDSP chosen -> both FFTvDSP objects under the planner mutex; either length
  unsupported -> FFTW for everything; vDSP in use -> no FFTW plans; m_H half of the
  FFTW one (scale a quarter: 0.25 / N, octave 0.5 / N), filter spectrum via a local
  FFTvDSP<tfloat64> of size N, FFTW path if that init fails. done() releases them.
  Build fix: octave needs this->m_libraryInUse (dependent base).
- TestMain.cxx: --fft=fftw / --fft=vdsp after InitGoogleMock (unknown or
  unavailable: message, return -1); prints "TARGET fft=<name>" once.
- Gates: A (fftw) and A --fft=vdsp 91 each; C 4; D (x86_64) and D --fft=vdsp 66
  each. All 24 hashes with FFTW match FIRFloatConv_LOG.md.
- Commit: "FIR vDSP step 2: choose FFTW or vDSP in the convolution classes".

## Step 3 - vDSP is the macOS default, tests against FFTW (2026-12-27)

- Default flip in .cxx: s_defaultFFTLibrary e_fftLibraryVDSP under OMEGA_MACOSX,
  e_fftLibraryFFTW otherwise, with a comment (the one place).
- New source/engine/test/FIRConvolutionAddOverlapVDSPTest.cxx (OMEGA_MACOSX only,
  suite FIRConvolutionAddOverlapVDSP, 13 tests, in TEST_OBJECTIVE_SOURCE):
  defaultIsVDSP (eight classes vs defaultFFTLibrary()), selection, matchesFFTW
  Double / Float (+Octave) vs same / double class with FFTW (1e-12 / 2e-6),
  inputTypesMatch, batch / threaded (EXPECT_EQ), nonPowerOfTwo (M=513, vDSP),
  fallbackToFFTW (M=1001 -> FFTW; re-init -> vDSP), concurrentInit, chainAccuracy.
- Measured: double maxErr 1.3-2.0e-15, float ~6e-7; chain -296.25 / -132.13 dB
  (limits -250 / -115). Gates: A 91 (vDSP, hashes differ, expected); B (fftw) 91,
  12 arm64 hashes unchanged; C 17; C (fftw) 17; D (x86_64) 79; D (fftw) 79,
  12 x86_64 hashes unchanged; otool: Accelerate + libfftw3 + libfftw3f.
- Commit: "FIR vDSP step 3: vDSP is the default on macOS, tests against FFTW".

## Step 4 - benchmark vDSP against FFTW (2026-12-27)

- Optimised-build check: OPTIMISED. Added to FIRConvolutionAddOverlapVDSPTest.cxx:
  speed_filterBankStages (6 stages, fft x mode x threads=1/10), speed_largeStages
  (L=524288, 2097152, threads=1, 8 blocks), speed_filterBankChain (3 stages,
  chain=3), SIMD octave classes only, library set per object, BENCH lines as the
  spec asks; the helpers check fftLibrary() after init.
- pmset: AC Power, battery 100% charged, lowpowermode 0. Each test run twice as
  separate program runs; better figure per line in the table below. QThreadPool=10.
- threads=1 double vdsp/fftw: 1.13, 1.30, 1.85, 1.85, 2.26, 2.03 at L=4096..131072,
  matching the pre-measured ~1.1, 1.25, 1.8, 1.8, 2.3, 2.0. Large stages: 1.45 and
  1.67 double, 2.45 and 2.59 float. Nothing much lower; no optimising, as asked.
- Gates: A 91 passed, C 17 passed.
- Learned: vDSP wins most at L >= 16384 and in float; at threads=10 the double
  margin narrows (1.01-1.75), the two phase API serialises on overlapAdd and memory.
- Table: see "Step 4 benchmark table" below.
- Commit: "FIR vDSP step 4: benchmark vDSP against FFTW".

## Step 4 benchmark table (2026-12-27)

Better figure per line of two separate runs. AC Power, lowpowermode 0, QThreadPool=10.
FFTW here is built without NEON (scalar). Last column: the float vDSP figure over
the double FFTW figure of the same size and threads.

```
     size | mode   | threads |  fftw |  vdsp | vdsp/fftw | floatVDSP/doubleFFTW
  chain=3 | double |       1 |  8382 | 10189 |      1.22 |                 2.32
  chain=3 | double |      10 | 16054 | 16999 |      1.06 |                 1.91
  chain=3 | float  |       1 | 10024 | 19486 |      1.94 |                 2.32
  chain=3 | float  |      10 | 27126 | 30598 |      1.13 |                 1.91
   L=4096 | double |       1 | 32964 | 37102 |      1.13 |                 2.17
   L=4096 | double |      10 | 57678 | 57988 |      1.01 |                 1.72
   L=4096 | float  |       1 | 36987 | 71405 |      1.93 |                 2.17
   L=4096 | float  |      10 | 89260 | 99212 |      1.11 |                 1.72
   L=8192 | double |       1 | 13205 | 17175 |      1.30 |                 2.55
   L=8192 | double |      10 | 29420 | 32418 |      1.10 |                 1.69
   L=8192 | float  |       1 | 16509 | 33619 |      2.04 |                 2.55
   L=8192 | float  |      10 | 44853 | 49667 |      1.11 |                 1.69
  L=16384 | double |       1 |  3637 |  6725 |      1.85 |                 4.22
  L=16384 | double |      10 | 14287 | 20585 |      1.44 |                 1.89
  L=16384 | float  |       1 |  7015 | 15346 |      2.19 |                 4.22
  L=16384 | float  |      10 | 23072 | 27067 |      1.17 |                 1.89
  L=32768 | double |       1 |  1481 |  2734 |      1.85 |                 5.42
  L=32768 | double |      10 |  8016 | 12611 |      1.57 |                 2.31
  L=32768 | float  |       1 |  1834 |  8024 |      4.38 |                 5.42
  L=32768 | float  |      10 | 10376 | 18495 |      1.78 |                 2.31
  L=65536 | double |       1 |   543 |  1227 |      2.26 |                 7.32
  L=65536 | double |      10 |  3290 |  5745 |      1.75 |                 3.28
  L=65536 | float  |       1 |   591 |  3975 |      6.73 |                 7.32
  L=65536 | float  |      10 |  3791 | 10806 |      2.85 |                 3.28
 L=131072 | double |       1 |   275 |   559 |      2.03 |                 6.52
 L=131072 | double |      10 |  1611 |  2668 |      1.66 |                 2.98
 L=131072 | float  |       1 |   366 |  1794 |      4.90 |                 6.52
 L=131072 | float  |      10 |  2305 |  4796 |      2.08 |                 2.98
 L=524288 | double |       1 |    82 |   119 |      1.45 |                 3.55
 L=524288 | float  |       1 |   119 |   291 |      2.45 |                 3.55
L=2097152 | double |       1 |    15 |    25 |      1.67 |                 3.80
L=2097152 | float  |       1 |    22 |    57 |      2.59 |                 3.80
```
## Step 5 - final checks (2026-12-28)

- Built everything in Release, Debug and RelWithDebInfo, all clean; gates re-run
  after the CMake fix below, all three rebuilt.
- Release: A 91; B (fftw) 91, the 12 arm64 hashes match FIRFloatConv_LOG.md;
  C 17; D (x86_64, Rosetta) 79, all passed.
- Debug (no PCMToDSD.*/PCMUpscale.*): A 67, B (fftw) 67, C 17, all passed. Debug
  hashes not compared: the -O0 FFTW figures are a known per-build-type artifact
  from the FFTWFloat task; the code is unchanged since.
- Fix: FIRConvolutionAddOverlapVDSPTest.cxx was in the unconditional TEST_SOURCE
  list (step 3); moved to TEST_OBJECTIVE_SOURCE under if (OMEGA_MACOSX). The
  other three macOS files were already placed correctly.
- FIRConvolutionAddOverlapFFTW.h/.cxx and TestMain.cxx: every FFTvDSP use is
  inside #if defined(OMEGA_MACOSX); outside it only the portable enum and names.
- git diff 0b372d0..HEAD: no do-not-modify file changed except TestMain.cxx (the
  --fft option); the CMake changes are only the four allowed additions.
- Commit: "FIR vDSP step 5: final checks".
