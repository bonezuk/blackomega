# Script-mode CMake file, run by FetchContent's PATCH_COMMAND for fftw (see
# source/engine/CMakeLists.txt): the working directory is the FFTW source dir,
# so relative paths below are the fetched fftw-3.3.11.tar.gz tree.
#
# Three upstream bugs in the fftw-3.3.11.tar.gz CMake build (the autotools
# build in the same tarball is correct in all three cases). Each fix is a
# literal substring swap, idempotent: a second run finds nothing and changes
# nothing. If a pattern is missing (tarball changed upstream), the script
# leaves the file alone and says so.
#
# 1) avx2/avx2-128 codelets lose -mavx2: when the compiler supports both
#    -mavx2 and -mfma (GCC, Clang), the HAVE_FMA block overwrites the
#    COMPILE_FLAGS of those sources with just "${FMA_FLAG}". They then fail
#    with: simd-avx2-128.h #error "compiling simd-avx2-128.h without avx2
#    support". Fix: keep the AVX2 flag and append the FMA flag (if AVX2_FLAG
#    is empty the result is the old behaviour, a no-op there).
# 2) Stale version: CMakeLists.txt says set (FFTW_VERSION 3.3.10) although
#    this tarball is 3.3.11 (configure.ac: FFTW_MAJOR_VERSION 3.3,
#    FFTW_MINOR_VERSION 11). api/version.c builds fftw_version from it, so
#    the CMake build would report fftw-3.3.10. Fix: 3.3.11.
# 3) Swapped library version properties: "SOVERSION 3.6.9 VERSION 3" gives
#    soname libfftw3.so.3.6.9 and a real file libfftw3.so.3, backwards from
#    the convention (and from the autotools build). Fix: SOVERSION 3,
#    VERSION 3.6.9, so soname is libfftw3.so.3 as expected.

set(fixed 0)

# --- fix 1: avx2/avx2-128 COMPILE_FLAGS ---
set(old [==[PROPERTIES COMPILE_FLAGS "${FMA_FLAG}"]==])
set(new [==[PROPERTIES COMPILE_FLAGS "${AVX2_FLAG} ${FMA_FLAG}"]==])
file(READ CMakeLists.txt fftw_cmake)
string(FIND "${fftw_cmake}" "${old}" pos)
if (pos EQUAL -1)
	message(STATUS "fftw-cmake-fixes 1/3: avx2/fma pattern not found; skipped")
else ()
	string(REPLACE "${old}" "${new}" fftw_cmake "${fftw_cmake}")
	set(fixed 1)
	message(STATUS "fftw-cmake-fixes 1/3: avx2/avx2-128 codelets now get AVX2_FLAG + FMA_FLAG")
endif ()

# --- fix 2: stale FFTW_VERSION ---
if ("${fftw_cmake}" MATCHES "set \\(FFTW_VERSION 3\\.3\\.10\\)")
	string(REPLACE "set (FFTW_VERSION 3.3.10)" "set (FFTW_VERSION 3.3.11)" fftw_cmake "${fftw_cmake}")
	set(fixed 1)
	message(STATUS "fftw-cmake-fixes 2/3: FFTW_VERSION 3.3.10 -> 3.3.11 (matches configure.ac)")
else ()
	message(STATUS "fftw-cmake-fixes 2/3: FFTW_VERSION pattern not found; skipped")
endif ()

# --- fix 3: swapped SOVERSION/VERSION ---
if ("${fftw_cmake}" MATCHES "PROPERTIES SOVERSION 3\\.6\\.9 VERSION 3\\)")
	string(REPLACE "PROPERTIES SOVERSION 3.6.9 VERSION 3)" "PROPERTIES SOVERSION 3 VERSION 3.6.9)" fftw_cmake "${fftw_cmake}")
	set(fixed 1)
	message(STATUS "fftw-cmake-fixes 3/3: SOVERSION 3, VERSION 3.6.9 (soname libfftw3.so.3)")
else ()
	message(STATUS "fftw-cmake-fixes 3/3: SOVERSION/VERSION pattern not found; skipped")
endif ()

if (fixed)
	file(WRITE CMakeLists.txt "${fftw_cmake}")
endif ()