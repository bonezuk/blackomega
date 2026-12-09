add_definitions(-DOMEGA_ENGINE_DLL)

file(GLOB ENGINE_HEADER inc/*.h)
file(GLOB ENGINE_SOURCE src/*.cxx)

qt_add_resources(ENGINE_UI_RESOURCES engine.qrc)

# ====================== CUDA SUPPORT ======================
if (OMEGA_USE_CUDA)
    find_package(CUDAToolkit REQUIRED)

    option(OMEGA_CUDA_LINEINFO "Compile CUDA kernels with -lineinfo for Nsight Compute source correlation" OFF)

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

    if (OMEGA_WIN32)
        set_target_properties(engine PROPERTIES
            CUDA_SEPARABLE_COMPILATION ON
            CUDA_ARCHITECTURES "75;86;87;89;120"
        )
    else ()
        set_target_properties(engine PROPERTIES
            CUDA_SEPARABLE_COMPILATION ON
            CUDA_ARCHITECTURES "75;86;87;89;120"
        )
    endif ()

    # CCCL (CUDA 13+) requires MSVC's standard conforming preprocessor
    if (MSVC)
        target_compile_options(engine PRIVATE
            $<$<COMPILE_LANGUAGE:CUDA>:-Xcompiler=/Zc:preprocessor>
        )
    endif()

    # Device code is optimised in every configuration: nvcc runs cicc/ptxas at -O3 unless
    # -G is given, and -G kernels are far too slow for real-time debugging of the player.
    # The host side of the .cu files still follows the configuration (-Od /RTC1 in Debug).
    # Turn OMEGA_CUDA_DEVICE_DEBUG on only when stepping through kernels in Nsight.
    option(OMEGA_CUDA_DEVICE_DEBUG "Compile CUDA kernels with -G (unoptimised device code, very slow)" OFF)
    if (OMEGA_CUDA_DEVICE_DEBUG)
        target_compile_options(engine PRIVATE
            $<$<COMPILE_LANGUAGE:CUDA>:-G>
        )
    elseif (OMEGA_CUDA_LINEINFO)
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