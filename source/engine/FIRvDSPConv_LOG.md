# FIRvDSPConv LOG

## STATE

- Machine: MacBookPro-M1Pro. Task: Apple vDSP inside the FFTW FIR overlap-add classes.
- Steps done: 0, 1, 2. Next: step 3 (vDSP the macOS default, tests against FFTW).
- Default library: FFTW everywhere (vDSP becomes the macOS default in step 3).
- Step 0: gate A 91 passed, 0 failed; the 12 arm64 hashes printed match FIRFloatConv_LOG.md.
- Step 1: gate A 91 passed (hashes unchanged), gate C 4 FFTvDSP tests passed,
  gate D (x86_64) 66 passed.
- Step 2: gates A (fftw) and A (vdsp) 91 passed each; all 24 hashes unchanged with
  FFTW; C 4 passed; D (x86_64) 66 passed, also with --fft=vdsp.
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