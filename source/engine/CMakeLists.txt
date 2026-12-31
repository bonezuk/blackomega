add_definitions(-DOMEGA_ENGINE_DLL)

file(GLOB ENGINE_HEADER inc/*.h)
file(GLOB ENGINE_SOURCE src/*.cxx)

if (OMEGA_MACOSX)
    # FFTvDSP.mm wraps Apple's vDSP DFT (Accelerate framework): macOS only, and
    # added by name because the glob above picks up .cxx files only.
    list(APPEND ENGINE_SOURCE src/FFTvDSP.mm)

    # FIRConvolutionAddOverlapMetal.mm is the Metal FIR overlap-add: MPSGraph does
    # the transforms, the embedded library below the kernels. OmegaMetalCommon.mm
    # holds the device and the queue. The Metal files, and only they, are compiled
    # with ARC, so C++ structs may hold Objective-C objects as members.
    set(ENGINE_METAL_SOURCE src/OmegaMetalCommon.mm src/FIRConvolutionAddOverlapMetal.mm src/SDMTrellisMetal.mm)
    list(APPEND ENGINE_SOURCE ${ENGINE_METAL_SOURCE})
    set_source_files_properties(${ENGINE_METAL_SOURCE} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

    # The Metal FIR kernels are compiled here, at build time, and embedded in the
    # engine library: no shader is ever compiled from source at run time. MSL 3.1
    # is the version of macOS 14, the oldest the app runs on.
    find_program(XCRUN_EXECUTABLE xcrun)
    execute_process(COMMAND ${XCRUN_EXECUTABLE} -sdk macosx metal --version
                    RESULT_VARIABLE FIR_METAL_TOOLCHAIN_RESULT
                    OUTPUT_QUIET ERROR_QUIET)
    if (NOT FIR_METAL_TOOLCHAIN_RESULT EQUAL 0)
        message(FATAL_ERROR
            "The Metal toolchain is missing or broken. Run: xcodebuild -downloadComponent MetalToolchain")
    endif()
    set(FIR_METAL_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/src/FIRConvolutionAddOverlapMetal.metal)
    set(FIR_METAL_AIR ${CMAKE_CURRENT_BINARY_DIR}/FIRConvolutionAddOverlapMetal.air)
    set(FIR_METAL_LIB ${CMAKE_CURRENT_BINARY_DIR}/FIRConvolutionAddOverlapMetal.metallib)
    set(FIR_METAL_EMBEDDED ${CMAKE_CURRENT_BINARY_DIR}/FIRConvolutionAddOverlapMetalLib.cxx)
    add_custom_command(
        OUTPUT ${FIR_METAL_EMBEDDED}
        COMMAND ${XCRUN_EXECUTABLE} -sdk macosx metal -std=metal3.1
                -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET} -Wall -Werror
                -c ${FIR_METAL_SOURCE} -o ${FIR_METAL_AIR}
        COMMAND ${XCRUN_EXECUTABLE} -sdk macosx metallib ${FIR_METAL_AIR} -o ${FIR_METAL_LIB}
        COMMAND ${CMAKE_COMMAND} -DIN=${FIR_METAL_LIB} -DOUT=${FIR_METAL_EMBEDDED}
                -DNAME=g_firConvMetalLib
                -P ${ROOT_PROJECT_PATH}/source/build/cmake/EmbedMetalLib.cmake
        DEPENDS ${FIR_METAL_SOURCE} ${ROOT_PROJECT_PATH}/source/build/cmake/EmbedMetalLib.cmake
        VERBATIM
    )
    list(APPEND ENGINE_SOURCE ${FIR_METAL_EMBEDDED})

    # The kernels of the block trellis (SDMTrellisMetal.mm), likewise: all their
    # files go into one library. They share the headers with the C++ code.
    set(SDM_METAL_NAMES SDMTrellisMetal SDMTrellisMetalTest)
    set(SDM_METAL_HEADERS
        ${CMAKE_CURRENT_SOURCE_DIR}/src/SDMTrellisMetalCommon.h
        ${CMAKE_CURRENT_SOURCE_DIR}/src/SDMTrellisMetalStep.h
        ${CMAKE_CURRENT_SOURCE_DIR}/inc/SDMTrellisMetal.h)
    set(SDM_METAL_AIRS)
    foreach(SDM_METAL_NAME ${SDM_METAL_NAMES})
        set(SDM_METAL_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/src/${SDM_METAL_NAME}.metal)
        set(SDM_METAL_AIR ${CMAKE_CURRENT_BINARY_DIR}/${SDM_METAL_NAME}.air)
        add_custom_command(
            OUTPUT ${SDM_METAL_AIR}
            COMMAND ${XCRUN_EXECUTABLE} -sdk macosx metal -std=metal3.1
                    -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET} -Wall -Werror
                    -DOMEGA_MACOSX -I${ROOT_PROJECT_PATH}/source
                    -c ${SDM_METAL_SOURCE} -o ${SDM_METAL_AIR}
            DEPENDS ${SDM_METAL_SOURCE} ${SDM_METAL_HEADERS}
            VERBATIM
        )
        list(APPEND SDM_METAL_AIRS ${SDM_METAL_AIR})
    endforeach()
    set(SDM_METAL_LIB ${CMAKE_CURRENT_BINARY_DIR}/SDMTrellisMetal.metallib)
    set(SDM_METAL_EMBEDDED ${CMAKE_CURRENT_BINARY_DIR}/SDMTrellisMetalLib.cxx)
    add_custom_command(
        OUTPUT ${SDM_METAL_EMBEDDED}
        COMMAND ${XCRUN_EXECUTABLE} -sdk macosx metallib ${SDM_METAL_AIRS} -o ${SDM_METAL_LIB}
        COMMAND ${CMAKE_COMMAND} -DIN=${SDM_METAL_LIB} -DOUT=${SDM_METAL_EMBEDDED}
                -DNAME=g_sdmTrellisMetalLib
                -P ${ROOT_PROJECT_PATH}/source/build/cmake/EmbedMetalLib.cmake
        DEPENDS ${SDM_METAL_AIRS} ${ROOT_PROJECT_PATH}/source/build/cmake/EmbedMetalLib.cmake
        VERBATIM
    )
    list(APPEND ENGINE_SOURCE ${SDM_METAL_EMBEDDED})
endif()

qt_add_resources(ENGINE_UI_RESOURCES engine.qrc)

# ====================== FFTW (FetchContent) ======================
# FFTW 3.3.11 is the ONLY FFTW in the project: built here from the release
# TARBALL (the GitHub repository has no generated codelets), ONE source tree
# built TWICE from that one download - double precision (fftw3) and single
# precision (fftw3f) - shared, pthreads in a separate fftw3_threads library
# (WITH_COMBINED_THREADS off), Fortran off, FFTW's own tests off. The engine
# itself stays single threaded (the caller runs one filter-bank block per
# thread); fftw3_threads is only needed by the integration tests, which call
# fftw_init_threads.
#
# Windows exception: the threads code is built INTO fftw3.dll (Win32 threads,
# WITH_COMBINED_THREADS on), as in FFTW's official Windows DLLs. A separate
# fftw3_threads.dll cannot link with MSVC: it calls FFTW internals (fftw_imax,
# fftw_mksolver, ...) that fftw3.dll does not export. FFTW::fftw3_threads is
# then an alias of fftw3, so consumers link it the same way on every platform.
#
# highway.cmake (root CMakeLists.txt, before this file) forces BUILD_SHARED_LIBS
# OFF in the cache project wide, and FFTW's CMakeLists asks for CMake 3.0, which
# CMake 4 rejects: the fetch runs inside a function whose NORMAL variables
# shadow the cache and apply to the FFTW subproject only, so nothing leaks.
include(FetchContent)

function(omega_fetch_fftw)
    # Normal variables, not cache: CMP0077 NEW makes FFTW's option() honour
    # BUILD_SHARED_LIBS ON instead of highway.cmake's FORCED cache OFF, and
    # CMAKE_POLICY_VERSION_MINIMUM lets CMake 4 accept FFTW's cmake_minimum_required(3.0).
    set(BUILD_SHARED_LIBS ON)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

    FetchContent_Declare(
        fftw
        URL         https://www.fftw.org/fftw-3.3.11.tar.gz
        URL_HASH    SHA256=5630c24cdeb33b131612f7eb4b1a9934234754f9f388ff8617458d0be6f239a1
        # Three upstream CMake bugs in the pinned tarball (avx2 codelet
        # flags, stale FFTW_VERSION, swapped SOVERSION/VERSION); see the
        # script for details. It runs with the FFTW source dir as cwd and
        # only touches the exact broken lines, idempotently.
        PATCH_COMMAND ${CMAKE_COMMAND}
                      -P ${CMAKE_CURRENT_LIST_DIR}/../build/cmake/fftw-cmake-fixes.cmake
    )

    set(ENABLE_FLOAT          OFF)   # double precision only: fftw3, not fftw3f
    set(ENABLE_LONG_DOUBLE    OFF)
    set(ENABLE_QUAD_PRECISION OFF)
    set(ENABLE_THREADS        ON)
    if(OMEGA_WIN32)
        set(WITH_COMBINED_THREADS ON)    # threads inside fftw3.dll (see above)
    else()
        set(WITH_COMBINED_THREADS OFF)   # separate fftw3_threads library
    endif()
    set(BUILD_TESTS           OFF)
    set(DISABLE_FORTRAN       ON)
    # x86 double precision SIMD codelets (ENABLE_SSE is single precision only).
    # FFTW detects the CPU at run time, so enabling AVX2 on an AVX-only CPU is
    # safe: its AVX2 codelets are compiled and skipped at run time. arm64
    # (macOS) gets none of these.
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i.86|x86)$")
        set(ENABLE_SSE2 ON)
        set(ENABLE_AVX  ON)
        set(ENABLE_AVX2 ON)
    endif()

    FetchContent_MakeAvailable(fftw)
endfunction()
omega_fetch_fftw()

# Single precision (fftw3f): FFTW builds one precision per build, so the SAME
# fetched source tree is added a second time with its own binary dir. Everything
# is set inside the function, so nothing leaks into the rest of the build.
function(omega_fetch_fftwf)
    set(BUILD_SHARED_LIBS ON)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

    set(ENABLE_FLOAT          ON)    # single precision: fftw3f
    set(ENABLE_LONG_DOUBLE    OFF)
    set(ENABLE_QUAD_PRECISION OFF)
    set(ENABLE_THREADS        OFF)   # the engine never calls fftwf_init_threads
    # FFTW builds its threads library whenever Threads_FOUND is set, whatever
    # ENABLE_THREADS says, and OmegaEnviroment.cmake finds Threads project wide.
    # Shadow it here, or fftw3f_threads is built (and fails to link with MSVC).
    set(Threads_FOUND         FALSE)
    set(BUILD_TESTS           OFF)
    set(DISABLE_FORTRAN       ON)
    # x86 single precision SIMD codelets (ENABLE_SSE is the single precision
    # one, hence set here but not in the double build above). FFTW detects the
    # CPU at run time, so enabling AVX2 on an AVX-only CPU is safe. arm64
    # (macOS) gets none of these. No NEON: FFTW 3.3.11 has no NEON codelets.
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i.86|x86)$")
        set(ENABLE_SSE ON)
        set(ENABLE_SSE2 ON)
        set(ENABLE_AVX  ON)
        set(ENABLE_AVX2 ON)
    endif()

    add_subdirectory(${fftw_SOURCE_DIR} ${CMAKE_BINARY_DIR}/_deps/fftwf-build)
endfunction()
omega_fetch_fftwf()

# Aliases. A name with :: must be a CMake target, so a typo or a missing target
# is a configure error instead of a silent -lfftw3 that picks up a system
# library. Link through the aliases only.
add_library(FFTW::fftw3 ALIAS fftw3)
add_library(FFTW::fftw3f ALIAS fftw3f)
if(OMEGA_WIN32)
    add_library(FFTW::fftw3_threads ALIAS fftw3)
    set(OMEGA_FFTW_TARGETS fftw3)
else()
    add_library(FFTW::fftw3_threads ALIAS fftw3_threads)
    set(OMEGA_FFTW_TARGETS fftw3 fftw3_threads)
endif()

# FFTW's CMake does not expose api/fftw3.h to consumers. BUILD_INTERFACE:
# fftw3 is in FFTW's own install(EXPORT) set, which rejects build-tree paths.
# The same fftw3.h declares both precisions, so fftw3f gets the same include
# directory and the same Windows definition.
target_include_directories(fftw3 INTERFACE $<BUILD_INTERFACE:${fftw_SOURCE_DIR}/api>)
target_include_directories(fftw3f INTERFACE $<BUILD_INTERFACE:${fftw_SOURCE_DIR}/api>)
# Windows: dllimport for data symbols such as fftw_version (fftw3_threads
# inherits this through its link to fftw3).
target_compile_definitions(fftw3 INTERFACE $<$<BOOL:${OMEGA_WIN32}>:FFTW_DLL>)
target_compile_definitions(fftw3f INTERFACE $<$<BOOL:${OMEGA_WIN32}>:FFTW_DLL>)

# Same output folder as engine, so the test programs find the shared libraries.
set_target_properties(${OMEGA_FFTW_TARGETS} fftw3f PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}"
    RUNTIME_OUTPUT_DIRECTORY "${LIBRARY_OUTPUT_PATH}")

if (${TIGER_LINUX_DISTRO})
    install(TARGETS ${OMEGA_FFTW_TARGETS} fftw3f DESTINATION lib)
endif()
# ========================================================

# ====================== CUDA SUPPORT ======================
if (OMEGA_USE_CUDA)
    find_package(CUDAToolkit REQUIRED)

    include(FetchContent)
 
    FetchContent_Declare(
        cutlass
        GIT_REPOSITORY https://github.com/NVIDIA/cutlass.git
        GIT_TAG        v4.8.0
        GIT_SHALLOW    TRUE
        GIT_PROGRESS   TRUE
        # CuTe is header-only, so we only want the sources. Pointing SOURCE_SUBDIR
        # at a directory that has no CMakeLists.txt stops FetchContent_MakeAvailable
        # from running CUTLASS's own (large) build of tests, examples and profiler.
        SOURCE_SUBDIR  _headers_only_
    )
    FetchContent_MakeAvailable(cutlass)
    
    # Interface target carrying the include paths and required flags
    add_library(cute INTERFACE)
    add_library(cute::cute ALIAS cute)
 
	file(GLOB ENGINE_CUDA_SOURCE "src/*.cu")
    add_library(engine SHARED ${ENGINE_HEADER} ${ENGINE_SOURCE} ${ENGINE_CUDA_SOURCE} ${ENGINE_UI_RESOURCES})

    target_include_directories(engine SYSTEM PUBLIC
        ${cutlass_SOURCE_DIR}/include             # cute/ and cutlass/ headers (CuTe needs both)
        ${cutlass_SOURCE_DIR}/tools/util/include  # optional: cutlass/util helpers used by many examples
    )

    set_target_properties(engine PROPERTIES CUDA_SEPARABLE_COMPILATION ON)

    if (CUDAToolkit_VERSION VERSION_LESS 13.0)
        set_target_properties(engine PROPERTIES CUDA_ARCHITECTURES "75;86;87;89")
    else ()
        set_target_properties(engine PROPERTIES CUDA_ARCHITECTURES "75;86;87;89;120")
    # CCCL (CUDA 13+) requires MSVC's standard conforming preprocessor
        if (MSVC)
            target_compile_options(engine PRIVATE
                $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/Zc:preprocessor>
            )
        endif()
    endif ()

    if(TIGER_DEBUG_BUILD)
        option(OMEGA_CUDA_DEVICE_DEBUG "Compile CUDA kernels with -G (unoptimised device code, very slow)" OFF)
        if (OMEGA_CUDA_DEVICE_DEBUG)
            target_compile_options(engine PRIVATE
                $<$<COMPILE_LANGUAGE:CUDA>:-G -O0>
            )
        endif()
    endif()

    option(OMEGA_CUDA_LINEINFO "Compile CUDA kernels with -lineinfo for Nsight Compute source correlation" OFF)
    if (OMEGA_CUDA_LINEINFO)
        # Source line correlation for Nsight Compute. -G already carries full
        # debug line info (nvcc ignores -lineinfo with it), so only add it here.
        target_compile_options(engine PRIVATE
            $<$<COMPILE_LANGUAGE:CUDA>:-lineinfo>
        )
    endif()
else()
	add_library(engine SHARED ${ENGINE_HEADER} ${ENGINE_SOURCE} ${ENGINE_UI_RESOURCES})
endif()
# ========================================================

# MSVC-specific options (fixed)
if(OMEGA_MSVC16)
    target_compile_options(engine PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:/MP>
    )
endif()

# Fixed linking - all keywords, one call
target_link_libraries(engine PRIVATE
    common
    xml2
    ${QTVER}::Core
    ${QTVER}::Gui
    ${QTVER}::Xml
    ${QTVER}::Concurrent
    $<$<BOOL:${OMEGA_WIN32}>:winmm>
    hwy
)

# FFTvDSP.mm calls the vDSP DFT routines of the Accelerate framework. Only the
# engine does: the header declares no Apple types, so PRIVATE is enough.
# FIRConvolutionAddOverlapMetal.mm calls Metal and MPSGraph, likewise PRIVATE.
# SDMTrellisMetal.mm asks IOKit for the number of GPU cores.
if (OMEGA_MACOSX)
    target_link_libraries(engine PRIVATE ${ACCELERATE_FRAMEWORK_UNIT}
        ${METAL_FRAMEWORK_UNIT} ${METALPERFORMANCESHADERS_FRAMEWORK_UNIT} ${METALPERFORMANCESHADERSGRAPH_FRAMEWORK_UNIT}
        ${IOKIT_FRAMEWORK_UNIT})
endif()

# FIRConvolutionAddOverlapFFTW.h is a public engine header and includes
# <fftw3.h>, which declares both precisions, so consumers need the FFTW
# include path and the FFTW_DLL definition: link both precisions PUBLIC. The
# engine never calls fftw_init_threads or fftwf_init_threads, so it does NOT
# link fftw3_threads.
target_link_libraries(engine PUBLIC FFTW::fftw3 FFTW::fftw3f)

# PRIVATE: no public header of the engine includes a Vulkan header.
if (OMEGA_USE_VULKAN)
    include(omegaVulkan)
    target_link_libraries(engine PRIVATE omega_vulkan)
    # glslang and volk are compiled with hidden visibility, yet GCC lets one weak
    # template symbol of glslang's ShaderLang.cpp stay exported: --exclude-libs
    # hides every symbol that comes from these archives. NOT ALL: libhwy.a is
    # linked by the same rule and its symbols must stay. One option per archive:
    # a comma list excludes only the first name. GNU ld only; MSVC exports
    # nothing of a static library by default, macOS ld has no such option.
    if (OMEGA_LINUX)
        target_link_options(engine PRIVATE
            "LINKER:--exclude-libs,libvolk.a"
            "LINKER:--exclude-libs,libglslang.a"
            "LINKER:--exclude-libs,libglslang-default-resource-limits.a")
    endif ()
endif ()

# engine's public headers include <cuda_runtime.h>, so anything that includes
# them (audioio, player, tests...) needs the CUDA include path: link it PUBLIC.
if (OMEGA_USE_CUDA)
    target_link_libraries(engine PUBLIC CUDA::cudart)
    # The CUDA FFTs (FFTRadix2Cuda, FIRConvolutionAddOverlapCUDA) are computed by cuFFT.
    target_link_libraries(engine PRIVATE CUDA::cufft)
endif()

if (${TIGER_LINUX_DISTRO})
    install(TARGETS engine DESTINATION lib)
endif()