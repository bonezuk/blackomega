# FIRFloatConv LOG

## STATE

DONE

- Machine: MacBookPro-M1Pro. Task: FIR float mode for FFTW/SIMD overlap-add convolution.
- Steps done: 0, 1, 2, 3, 4, 5. No next step.
- Highway targets and lanes: arm64 native NEON only (2 tfloat64 / 4 tfloat32); x86_64
  under Rosetta: auto SSE4, generated SSE4 + SSSE3 (4 tfloat32).
- Not run: MSVC, GCC, AVX2/AVX3. Check with --gtest_filter=FFTWBuild*:FIRConvolutionAddOverlap*:-*speed_*

## HASHES

Step 1, outputHash (FIRConvolutionAddOverlapDoubleMode), never changed afterwards.
arm64 (native) then x86_64 (Rosetta). Classes in table order; L = block length.

arm64:

	HASH FIRConvolutionAddOverlapFFTW L=2048 cdf5b51e15b34845
	HASH FIRConvolutionAddOverlapFFTWOctaveUpscale L=2048 b840853d990ebc95
	HASH FIRConvolutionAddOverlapSIMD L=2048 a44c27f09be11f10
	HASH FIRConvolutionAddOverlapSIMDOctaveUpscale L=2048 75b75d9f7c8501ce
	HASH FIRConvolutionAddOverlapFFTW L=8192 76ddf60f367171c2
	HASH FIRConvolutionAddOverlapFFTWOctaveUpscale L=8192 f046d934bfa57731
	HASH FIRConvolutionAddOverlapSIMD L=8192 f0ecec938368bea3
	HASH FIRConvolutionAddOverlapSIMDOctaveUpscale L=8192 d86c730338f7999f
	HASH FIRConvolutionAddOverlapFFTW L=65536 917b4f43b2b34f2f
	HASH FIRConvolutionAddOverlapFFTWOctaveUpscale L=65536 15250b6f5198a8a1
	HASH FIRConvolutionAddOverlapSIMD L=65536 9fab65d4f13e97b6
	HASH FIRConvolutionAddOverlapSIMDOctaveUpscale L=65536 fc0f1fd4243ae3fc

x86_64 (Rosetta):

	HASH FIRConvolutionAddOverlapFFTW L=2048 283827e263c0d289
	HASH FIRConvolutionAddOverlapFFTWOctaveUpscale L=2048 3fd14665cea0b635
	HASH FIRConvolutionAddOverlapSIMD L=2048 283827e263c0d289
	HASH FIRConvolutionAddOverlapSIMDOctaveUpscale L=2048 3fd14665cea0b635
	HASH FIRConvolutionAddOverlapFFTW L=8192 7d2fe3a1bd7d2c35
	HASH FIRConvolutionAddOverlapFFTWOctaveUpscale L=8192 47ad28c699b2c87c
	HASH FIRConvolutionAddOverlapSIMD L=8192 7d2fe3a1bd7d2c35
	HASH FIRConvolutionAddOverlapSIMDOctaveUpscale L=8192 47ad28c699b2c87c
	HASH FIRConvolutionAddOverlapFFTW L=65536 e507bde5990c80d1
	HASH FIRConvolutionAddOverlapFFTWOctaveUpscale L=65536 7d79290db8aa0eac
	HASH FIRConvolutionAddOverlapSIMD L=65536 e507bde5990c80d1
	HASH FIRConvolutionAddOverlapSIMDOctaveUpscale L=65536 7d79290db8aa0eac

Note: on x86_64 the SIMD classes hash identically to the FFTW classes (same arithmetic
bit for bit there); on arm64 they differ (the NEON kernels round differently). Both are
the recorded baseline.

## Step 1 - build fftw3f, record double output hashes

- source/engine/CMakeLists.txt: omega_fetch_fftwf() adds the fetched tree a second time
  (binary dir _deps/fftwf-build), ENABLE_FLOAT ON, ENABLE_THREADS OFF, x86 SSE/SSE2/AVX/
  AVX2 per the same processor test, nothing on arm64, no NEON. Alias FFTW::fftw3f,
  include dir, FFTW_DLL, output folder, install, engine links it PUBLIC next to fftw3.
  Top comment corrected. New tests: FFTWBuildFloatTest.cxx (version, roundTrip,
  simdCodelets), FIRConvolutionAddOverlapDoubleModeTest.cxx (outputHash, 4 classes x
  3 pairs, FNV-1a 64); both listed in source/test/CMakeLists.txt.
- Gate A: 56 passed, 0 failed. Gate B: 4 passed (3 FFTWBuildFloat + 1 outputHash).
  Gate C (x86_64, FIRConvolutionAddOverlap* of A and B): 31 passed, 0 failed.
- outputHash run in arm64 and x86_64; all 24 hashes above. lipo -archs: x86_64 arm64
  for libfftw3f.
- Learned: FFTW's threads target follows if(Threads_FOUND), which the project-wide
  find_package(Threads REQUIRED) in OmegaEnviroment.cmake makes true for both builds,
  so fftw3f_threads is built too. Harmless; left alone.

## Step 2 - templates, double behaviour unchanged

- Base, FFTW and SIMD classes are class templates on T (…BaseT, …FFTWT, …FFTWOctaveUpscaleT,
  …SIMDT, …SIMDOctaveUpscaleT); old names are typedefs of the tfloat64 instantiations.
  Members in the .cxx, explicit instantiation `template class ENGINE_EXPORT …<tfloat64>`
  at the end, extern template block after each class per the spec's exact form.
- FFTW calls through FFWTraits<T> in FIRConvolutionAddOverlapFFTW.h (tfloat64 specialisation;
  plan/complex types + the eight static functions). Planner mutex and FFTW_ESTIMATE unchanged;
  forwardTransform / inverseTransform still final. Radix-2 classes untouched apart from the
  base typedef.
- Highway: each kernel once as a template on T with hn::ScalableTag<T> in HWY_NAMESPACE plus
  a _F64 wrapper exported by HWY_EXPORT; HWY_ONCE has the dispatch helpers overloaded on the
  pointer type (firConvCopyInput / firConvMultiply / firConvOverlapStage / firConvOctaveMultiply /
  firConvLanes); the class templates call those. Scalar/EMU128 fallback and setSIMDEnabled
  semantics unchanged.
- Gate A: 56 passed. Gate B: 4 passed. Gate C (x86_64): 31 passed. outputHash printed
  exactly the 24 hashes above, arm64 and x86_64.
- Note: the traits name is FFWTraits (spec spelling); an earlier draft mixed FFTWTraits in.

## Step 3 - FFTW float classes, double or float input in both modes

- FFWTraits<tfloat32> added. Both FFTW classes get double and float overloads of
  transformBlock / processBatch / process; one private member template transformBlockImpl<InT>
  holds the pipeline, copyInputKernel is the only conversion point (T(in[i]), then zero pad;
  octave overrides both overloads with m_L/2 copy, m_N/2 pad). overlapAdd stays T*.
- Filter spectrum unified: both classes compute it in a temporary double plan (padFilterDouble
  into temp double buffers, FFWTraits<tfloat64> under s_plannerMutex), scale in double, and
  cast to T only in scaleCopySpectrum. All 24 double hashes printed unchanged, both arches;
  no revert of the double path needed.
- New test FIRConvolutionAddOverlapFFTWFloatTest.cxx: the 11 FFTW tests again on the Float
  classes plus inputTypesMatch (double and float overload bit identical on float-representable
  input); listed in source/test/CMakeLists.txt. DoubleMode test gains floatInputFFTW (same on
  the double classes). Float-vs-double comparisons use 2e-6 * max(1, P), P pre-scanned from the
  expected WAV with a temporary Codec; float-vs-float stays EXPECT_EQ.
- Gates: A 56 passed. B 17 passed (3 FFTWBuildFloat + 2 DoubleMode + 12 FFTWFloat).
  C 71 passed (x86_64, minus FFTWBuild.*). outputHash printed exactly the 24 hashes above.

## Step 4 - SIMD float classes

- Both SIMD classes templated on T (already were); float overloads of transformBlock /
  processBatch / process + transformBlockImpl<InT>, same shape as step 3's FFTW classes.
  copyInputKernel gets tfloat32/tfloat64 conversion overloads dispatched through one
  firConvCopyInputConvert (same-type pairs forward; mixed pairs DemoteTo/PromoteTo via
  Rebind<float, double tag>, LoadU/StoreU, scalar tail, zero pad). All kernels T-typed
  already; _F32 wrappers + HWY_EXPORT/HWY_DYNAMIC_DISPATCH per kernel. Typedefs
  FIRConvolutionAddOverlapSIMDFloat / SIMDOctaveUpscaleFloat, explicit instantiation,
  extern-template blocks off Win32. setSIMDEnabled(false) falls back to the FFTW class
  kernels of the same T (verified bit exact, fallbackMatchesFFTW).
- New test FIRConvolutionAddOverlapSIMDFloatTest.cxx: 15 non-speed SIMD tests again on
  the Float classes + inputTypesMatch (now over every simdSupportedTargets() target,
  mock restored to 0) + matchesFFTW / matchesFFTWOctaveUpscale (float limit vs FFTW
  float output) + perTarget + fallbackMatchesFFTW + chainAccuracy (6-stage DSD chain,
  float vs double, printed TARGET chain=6 error_dB=-132.69, limit -115). Listed in
  source/test/CMakeLists.txt; DoubleMode gains floatInputSIMD.
- Gates: A 56 passed. B 35 passed (3 FFTWBuildFloat + 3 DoubleMode + 12 FFTWFloat +
  17 SIMDFloat). C 89 passed (x86_64, minus FFTWBuild.*). All 24 hashes unchanged.

## Step 5 - Benchmark, final checks, report

- Speed tests added to FIRConvolutionAddOverlapSIMDFloatTest.cxx (speed_filterBankStages,
  speed_filterBankChain): class=fftw|simd x mode=double|float, threads=1 with process()
  and threads=10 with the two phase API; each mode fed input of its own type. Optimised-
  build check OPTIMISED; pmset -g batt: AC Power, battery 100% charged, lowpowermode 0;
  QThreadPool=10 threads; each test run twice as separate program runs, better figure per
  line (table below). Float/double ratios 1.08-1.96, within the expected 1.1-1.9. Sur-
  prising: the SIMD classes are well behind FFTW threaded (M=4097 threads=10: 53538 vs
  131809 double, 87820 vs 156963 float); reported as measured, nothing improved.
- Final builds: Release, Debug, RelWithDebInfo, one after another, all clean. Gates:
  A 56, B 35, C 89 passed in Release, the 24 hashes exact; A 32 and B 35 passed in Debug
  (minus PCMToDSD.*/PCMUpscale.*; Debug prints different hashes - FFTW is compiled per
  build type and -O0 changes its plans and contraction; the engine code is unchanged).
- git diff --stat d6016c3 over every Do not modify file: only opencode.json and the spec.

### Step 5 speed table (blocks_per_sec, better of two runs)

M = stage firSize-1, class fftw|simd, chain = the 3 stage chain (chain=3). t1 / t10:
threads=1 and threads=10; f/d = float / double.

	M       class  t1-d    t1-f    f/d     t10-d    t10-f    f/d
	4097    fftw   32469   36839   1.13    131809   156963  1.19
	4097    simd   32858   35720   1.09    53538    87820   1.64
	8193    fftw   13807   16533   1.20    57342    83200   1.45
	8193    simd   13367   16517   1.24    31938    44778   1.40
	16385   fftw   3612    7087    1.96    19762    37646   1.91
	16385   simd   3611    7015    1.94    14039    22430   1.60
	32769   fftw   1468    1843    1.26    8738     11904   1.36
	32769   simd   1468    1829    1.25    7385     9796    1.33
	65537   fftw   541     583     1.08    3459     4029    1.16
	65537   simd   541     589     1.09    3242     3773    1.16
	131073  fftw   274     364     1.33    1686     2434    1.44
	131073  simd   275     365     1.33    1646     2326    1.41
	chain3  fftw   8619    10082   1.17    31988    43799   1.37
	chain3  simd   8410    10000   1.19    15925    27847   1.75
