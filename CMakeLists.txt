cmake_minimum_required(VERSION 3.10)

if (POLICY CMP0020)
	cmake_policy(SET CMP0020 NEW)
endif (POLICY CMP0020)

# Oldest macOS the app runs on: 14.4 is what Qt 6.12 needs. Must be set before project().
# Newer APIs, such as Metal 4 (macOS 26), need an availability check at run time. Keep
# LSMinimumSystemVersion the same in source/player/Info.plist and
# source/player/appstore/Info.plist. Other platforms ignore it. FORCE, because CMake puts an
# empty value in the cache; a value given by the user is kept.
if (NOT CMAKE_OSX_DEPLOYMENT_TARGET)
	set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4" CACHE STRING "Oldest macOS version the build runs on" FORCE)
endif (NOT CMAKE_OSX_DEPLOYMENT_TARGET)

set(OMEGA_USE_CUDA FALSE CACHE BOOL "Build in CUDA functionality")
if (OMEGA_USE_CUDA)
	project(BlackOmega LANGUAGES C CXX CUDA)
else (OMEGA_USE_CUDA)
	project(BlackOmega LANGUAGES C CXX)
endif (OMEGA_USE_CUDA)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CUDA_STANDARD 17)
set(CMAKE_CUDA_STANDARD_REQUIRED ON)

set(ROOT_PROJECT_PATH "${CMAKE_SOURCE_DIR}")
set(CMAKE_MODULE_PATH "${ROOT_PROJECT_PATH}/source/build/cmake")

include(OmegaEnviroment)

set(TIGER_ROOT_DIRECTORY "${PROJECT_SOURCE_DIR}/Build/Omega")

# macOS and Linux: each build type has its own directory (Debug, Release, RelWithDebInfo),
# so one build never overwrites the binaries of another. Multi-config generators (Xcode,
# Visual Studio) append the build type themselves. Windows Ninja and NMake builds stay in
# bin, which the release scripts and installers read.
get_property(OMEGA_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if (OMEGA_WIN32 AND ((${CMAKE_GENERATOR} MATCHES "NMake Makefiles") OR (${CMAKE_GENERATOR} MATCHES "Ninja")))
	set(BINARY_OUTPUT_DIRECTORY "bin")
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${TIGER_ROOT_DIRECTORY}/${BINARY_OUTPUT_DIRECTORY}")
elseif (OMEGA_WIN32 AND (${CMAKE_GENERATOR} MATCHES "Unix Makefiles"))
	set(BINARY_OUTPUT_DIRECTORY "lib")
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${TIGER_ROOT_DIRECTORY}/${BINARY_OUTPUT_DIRECTORY}")
elseif (OMEGA_WIN32 OR OMEGA_MULTI_CONFIG)
	set(BINARY_OUTPUT_DIRECTORY "${CMAKE_BUILD_TYPE}")
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${TIGER_ROOT_DIRECTORY}")
else ()
	set(BINARY_OUTPUT_DIRECTORY "${CMAKE_BUILD_TYPE}")
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${TIGER_ROOT_DIRECTORY}/${BINARY_OUTPUT_DIRECTORY}")
endif ()

set(EXECUTABLE_OUTPUT_PATH "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
set(LIBRARY_OUTPUT_PATH "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")

message(${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
message(${EXECUTABLE_OUTPUT_PATH})
message(${LIBRARY_OUTPUT_PATH})

include(Qt6)
include(libxml2)
include(wavpack)
include(highway)

if (OMEGA_WIN32)
	include(ThirdPartyWindows)
	include(winsdk)
elseif (OMEGA_MACOSX)
	include(ThirdPartyMacOSX)
elseif (OMEGA_LINUX)
	include(ThirdPartyLinux)
endif (OMEGA_WIN32)

add_subdirectory(source)
