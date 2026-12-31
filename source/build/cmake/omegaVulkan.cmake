# Vulkan for the engine. Included by source/engine/CMakeLists.txt if OMEGA_USE_VULKAN is ON.
#
# volk loads the Vulkan library when the program runs, so the player also starts on a computer
# without Vulkan, and no Vulkan SDK is needed to build it. VkFFT makes its shaders at run time
# and compiles them with glslang, which is therefore part of the engine.
include(FetchContent)

function(omega_fetch_vulkan)
    set(OMEGA_VULKAN_TAG vulkan-sdk-1.4.370.0)	# the headers, volk and glslang belong together

    # Normal variables, not cache: they apply to these projects only.
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    # Hidden: volk has variables with the names of the functions of the Vulkan library, and a
    # graphics driver may have a glslang of its own. Exported from the engine they would clash.
    set(CMAKE_C_VISIBILITY_PRESET hidden)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

    set(VULKAN_HEADERS_ENABLE_TESTS   OFF)
    set(VULKAN_HEADERS_ENABLE_INSTALL OFF)
    set(VULKAN_HEADERS_ENABLE_MODULE  OFF)
    set(ENABLE_OPT                 OFF)	# no SPIRV-Tools
    set(ENABLE_HLSL                OFF)
    set(ENABLE_GLSLANG_BINARIES    OFF)
    set(GLSLANG_TESTS              OFF)
    set(GLSLANG_ENABLE_INSTALL     OFF)
    set(VOLK_INSTALL               OFF)
    set(VOLK_HEADERS_ONLY          OFF)

    FetchContent_Declare(vulkan_headers
        GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git
        GIT_TAG ${OMEGA_VULKAN_TAG} GIT_SHALLOW TRUE
        PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/vulkanheaders-fixes.cmake)
    FetchContent_Declare(volk
        GIT_REPOSITORY https://github.com/zeux/volk.git
        GIT_TAG ${OMEGA_VULKAN_TAG} GIT_SHALLOW TRUE)
    FetchContent_Declare(glslang
        GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
        GIT_TAG ${OMEGA_VULKAN_TAG} GIT_SHALLOW TRUE)
    FetchContent_Declare(vkfft
        GIT_REPOSITORY https://github.com/DTolm/VkFFT.git
        GIT_TAG v1.3.4 GIT_SHALLOW TRUE
        PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/vkfft-fixes.cmake
        # Headers only: its own CMakeLists.txt builds a test program with another glslang.
        SOURCE_SUBDIR _headers_only_)
    FetchContent_MakeAvailable(vulkan_headers volk glslang vkfft)

    # Everything that a Vulkan file of the engine needs, as one target.
    add_library(omega_vulkan INTERFACE)
    target_compile_definitions(omega_vulkan INTERFACE VK_NO_PROTOTYPES)
    target_include_directories(omega_vulkan SYSTEM INTERFACE
        ${vkfft_SOURCE_DIR}/vkFFT
        ${glslang_SOURCE_DIR}
        ${glslang_SOURCE_DIR}/glslang/Include)	# VkFFT includes "glslang_c_interface.h"
    target_link_libraries(omega_vulkan INTERFACE volk Vulkan-Headers glslang glslang-default-resource-limits)
endfunction()
omega_fetch_vulkan()
