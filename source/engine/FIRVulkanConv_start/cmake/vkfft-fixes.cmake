# Script-mode CMake file, run by FetchContent's PATCH_COMMAND for VkFFT (see
# source/engine/CMakeLists.txt): the working directory is the VkFFT source dir. Safe to run again.
#
# VkFFT 1.3.4 separates its passes with a barrier that covers reads of what was written before,
# but not writes: two passes that write the same buffer are a write-after-write hazard, and the
# Khronos validation layer reports it. Let the barrier cover both.
set(FILE_NAME vkFFT/vkFFT/vkFFT_AppManagement/vkFFT_RunApp.h)
file(READ ${FILE_NAME} TEXT)
set(OLD "VK_ACCESS_SHADER_WRITE_BIT,\n            VK_ACCESS_SHADER_READ_BIT,")
set(NEW "VK_ACCESS_SHADER_WRITE_BIT,\n            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,")
string(REPLACE "\r\n" "\n" TEXT "${TEXT}")
string(FIND "${TEXT}" "${NEW}" DONE)
if(DONE EQUAL -1)
	string(FIND "${TEXT}" "${OLD}" FOUND)
	if(FOUND EQUAL -1)
		message(FATAL_ERROR "vkfft-fixes: the barrier is not where it was in VkFFT 1.3.4")
	endif()
	string(REPLACE "${OLD}" "${NEW}" TEXT "${TEXT}")
	file(WRITE ${FILE_NAME} "${TEXT}")
	message(STATUS "vkfft-fixes: barrier between passes now covers writes")
endif()
