# FFTWConvPlusSIMD_LOG - campaign log (spec: source/engine/FFTWConvPlusSIMD.md)

## STATE
- linux-i7-2600K; Highway target SSE4 (128-bit vectors, 2 double lanes)
- Steps done: 4; next: step 5 (benchmark radix-2, FFTW and SIMD)
- fftw: 3.3.11 (fftw-3.3.11-sse2-avx-avx2-avx2_128), shared FetchContent build;
  ldd libfftw3.so.3 / libfftw3_threads.so.3 => Build/Omega/bin (both test programs)
- Plan text SIMD: avx codelets seen (hc2cfdftv_16_avx, n2fv_64_avx)
- AVX2/AVX3: compiled, not run. Verify on an AVX2 machine with
  --gtest_filter=FIRConvolutionAddOverlapSIMD.*
- Step 4: FIRConvolutionAddOverlapSIMD + SIMDOctaveUpscale : the FFTW classes; shared
  dispatched Highway kernels, octave expansion fused into the multiply, fallback bit
  identical; targets ran: SSE4 (auto), SSE4, SSSE3, SSE2, all 2 lanes; tests 30/30 pass

## Step 1 - FFTW 3.3.11 from source (FetchContent tarball); old fftw.cmake deleted
- Removed source/build/cmake/fftw.cmake + include(fftw); integration test links FFTW::fftw3/_threads.
- engine/CMakeLists.txt: omega_fetch_fftw(): BUILD_SHARED_LIBS ON + CMP0077 NEW +
  POLICY_VERSION_MINIMUM 3.5; SSE2/AVX/AVX2 on x86 only; aliases FFTW::fftw3/_threads,
  BUILD_INTERFACE api include + Win FFTW_DLL; libs in Build/Omega/bin; install (linux);
  engine links FFTW::fftw3 PUBLIC. New FFTWBuildTest.cxx added to TEST_SOURCE.
- Filter FFTWBuild.*:FIRConvolutionAddOverlap.*: 6 passed / 0 failed / 0 skipped.
- Fix attempts: 3 upstream CMake bugs in the pinned tarball, patched via PATCH_COMMAND
  (source/build/cmake/fftw-cmake-fixes.cmake, idempotent): avx2 codelets lost -mavx2
  (build error); stale FFTW_VERSION 3.3.10 (configure.ac says 3.3.11); SOVERSION/VERSION
  swapped (soname was libfftw3.so.3.6.9).
- Learned: PATCH_COMMAND runs with cwd = FFTW source dir. libengine.so shows no fftw NEEDED
  yet (--as-needed; engine calls FFTW only from step 3 on).

## Step 2 - FIRConvolutionAddOverlapBase; radix-2 on the base
- Base (abstract): m_M/m_L/m_N/m_Nout, m_H, m_tail; kernels copyInputKernel/multiplyKernel/
  overlapStageKernel (explicit pointers); pure virtual forward/inverseTransform hooks;
  padFilter/filterSpectrum/convolution helpers; done().
- FIRConvolutionAddOverlap: m_FFT/m_iFFT/m_in/m_X/m_y; init/process via base. Octave:
  forwardTransform = upscale DFT, copyInputKernel L/2 -> N/2, filterSpectrum override uses
  plain m_FFT.DFT (filter is not zero stuffed), out *= 2.0 kept after convolution.
- Same loops, same order, same scalar ops -> identical arithmetic; PCMToDSD/PCMUpscale
  compile unchanged (public API untouched).
- Filter FIRConvolutionAddOverlap.*:FFTWBuild.*: 6 passed / 0 failed.

## Step 3 - FIRConvolutionAddOverlapFFTW + OctaveUpscale: batch/two phase API
- New inc/src FIRConvolutionAddOverlapFFTW.{h,cxx} + test FIRConvolutionAddOverlapFFTWTest.cxx
  (TEST_SOURCE). API: init(fir,M,L,maxBlocks) + init(fir,M,L) (=1), maxBlocks, inputBlockSize
  (L; octave L/2), transformBlock (thread safe per block), overlapAdd (serial), processBatch, process.
- FFTW only in final transform overrides + init; MEASURE plans on block 0 buffers, execute_dft_r2c/c2r;
  planner mutex wraps every plan/destroy; per block fftw_alloc buffers; c2r unscaled => 1/N folded
  into H at init; octave H = 2/N DFT_N(padded fir) via temp plan (replaces out *= 2.0); octave
  expansion X[k]=conj(X[N/2-k]) (N/4<k<=N/2); N>=16, octave even.
- Tests (11): 4 WAV mirrors of radix-2 tests (same names/data/tolerance); matchesRadix2(+Octave) 64 blocks
  vs radix-2 1e-9; batch/threaded vs sequential EXPECT_EQ bit-identical (wisdom shared in process);
  concurrentInit 8 instances; filterBankQtConcurrent 3 stage DSD bank 16 blocks (3 rules commented
  for Stuart); nonPowerOfTwo N=1536 vs direct convolution.
- Filter FIRConvolutionAddOverlapFFTW.*:FIRConvolutionAddOverlap.*: 15 passed / 0 failed.

## Step 4 - FIRConvolutionAddOverlapSIMD (Highway, width agnostic)
- New inc/src FIRConvolutionAddOverlapSIMD.{h,cxx} + test FIRConvolutionAddOverlapSIMDTest.cxx
  (TEST_SOURCE). Both classes inherit everything but the protected virtual kernels from the
  FFTW classes; no transform overrides; the FFT work stays with FFTW.
- Shared dispatched _Impl kernels (copyInput / multiply / overlapStage; octave = fused
  expand+multiply, scalar mirror upper half first, shared vector multiply lower half);
  foreach_target + HWY_EXPORT/HWY_DYNAMIC_DISPATCH, ScalableTag<double>; LoadU/StoreU
  (caller buffers carry no alignment guarantee); fallback = FFTW base kernels (HWY_SCALAR/
  EMU128 dispatched target, or setSIMDEnabled(false) - bit identical, EXPECT_EQ verified).
- Highway is linked static => the SetSupportedTargetsForTest mock is per-DSO state: the
  perTarget test forces targets through engine exports (simdSupportedTargets/simdSetTarget,
  same pattern as sdmTrellisSetTarget).
- Bring-up bugs fixed: overlap tail source off-by-one (fftLen + 1 - tailLen -> fftLen -
  tailLen; read y[m_N] one past the buffer, misaligned movapd #GP); aligned Load/Store ->
  LoadU/StoreU.
- Filter FIRConvolutionAddOverlapSIMD.*:FIRConvolutionAddOverlapFFTW.*:FIRConvolutionAddOverlap.*:
  30 passed / 0 failed. perTarget ran SSE4 (auto), SSE4, SSSE3, SSE2 - all 2 lanes.