# Script-mode CMake file, run by FetchContent's PATCH_COMMAND for Vulkan-Headers (see
# source/build/cmake/omegaVulkan.cmake): the working directory is the Vulkan-Headers source dir.
# Safe to run again.
#
# CMake's FindVulkan module, called by Qt's FindWrapVulkanHeaders when Qt6 Gui is found, creates
# an imported target named Vulkan::Headers when the system has Vulkan headers (libvulkan-dev on
# Linux). The Vulkan-Headers project then cannot create an alias of the same name, and configure
# fails. Guard the alias: the engine links the real Vulkan-Headers target either way.
set(FILE_NAME CMakeLists.txt)
file(READ ${FILE_NAME} TEXT)
set(OLD "add_library(Vulkan-Headers INTERFACE)\nadd_library(Vulkan::Headers ALIAS Vulkan-Headers)")
set(NEW "add_library(Vulkan-Headers INTERFACE)\nif(NOT TARGET Vulkan::Headers)\n    add_library(Vulkan::Headers ALIAS Vulkan-Headers)\nendif()")
string(REPLACE "\r\n" "\n" TEXT "${TEXT}")
string(FIND "${TEXT}" "${NEW}" DONE)
if(DONE EQUAL -1)
	string(FIND "${TEXT}" "${OLD}" FOUND)
	if(FOUND EQUAL -1)
		message(FATAL_ERROR "vulkanheaders-fixes: the alias is not where it was in Vulkan-Headers vulkan-sdk-1.4.370.0")
	endif()
	string(REPLACE "${OLD}" "${NEW}" TEXT "${TEXT}")
	file(WRITE ${FILE_NAME} "${TEXT}")
	message(STATUS "vulkanheaders-fixes: the Vulkan::Headers alias is now guarded against a target of the same name")
endif()