# FIRvDSPConv LOG

## STATE

- Machine: MacBookPro-M1Pro. Task: Apple vDSP inside the FFTW FIR overlap-add classes.
- Steps done: 0, 1. Next: step 2 (choose FFTW or vDSP in the convolution classes).
- Default library: FFTW everywhere (vDSP becomes the macOS default in step 3).
- Step 0: gate A 91 passed, 0 failed; the 12 arm64 hashes printed match FIRFloatConv_LOG.md.
- Step 1: gate A 91 passed (hashes unchanged), gate C 4 FFTvDSP tests passed,
  gate D (x86_64) 66 passed.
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