# FFTWConvPlusSIMD_LOG - campaign log (spec: source/engine/FFTWConvPlusSIMD.md)

## STATE
- linux-i7-2600K; Highway target SSE4 (128-bit vectors)
- Steps done: 1; next: step 2 (FIRConvolutionAddOverlapBase refactor)
- fftw: 3.3.11 (fftw-3.3.11-sse2-avx-avx2-avx2_128), shared FetchContent build;
  ldd libfftw3.so.3 / libfftw3_threads.so.3 => Build/Omega/bin (both test programs)
- Plan text SIMD: avx codelets seen (hc2cfdftv_16_avx, n2fv_64_avx)
- AVX2/AVX3: compiled, not run (this CPU has AVX but no AVX2)
- 3 upstream FFTW CMake bugs patched via PATCH_COMMAND (step 1 entry); tests 6/6 pass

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
  yet (--as-needed; engine calls FFTW only from step 2 on).