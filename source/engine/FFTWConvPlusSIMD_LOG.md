# FFTWConvPlusSIMD_LOG - campaign log (spec: source/engine/FFTWConvPlusSIMD.md)

## STATE
- linux-i7-2600K; Highway target SSE4 (128-bit vectors)
- Steps done: 2; next: step 3 (FIRConvolutionAddOverlapFFTW / ...FFTWOctaveUpscale)
- fftw: 3.3.11 (fftw-3.3.11-sse2-avx-avx2-avx2_128), shared FetchContent build;
  ldd libfftw3.so.3 / libfftw3_threads.so.3 => Build/Omega/bin (both test programs)
- Plan text SIMD: avx codelets seen (hc2cfdftv_16_avx, n2fv_64_avx)
- AVX2/AVX3: compiled, not run (this CPU has AVX but no AVX2)
- Step 2: FIRConvolutionAddOverlapBase (sizes, H, tail, overlap stage, kernels, transform
  hooks); radix-2 + octave classes on it, identical loops/order; tests 6/6 pass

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