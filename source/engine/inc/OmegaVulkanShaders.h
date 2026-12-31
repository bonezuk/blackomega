//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_OMEGAVULKANSHADERS_H
#define __OMEGA_ENGINE_OMEGAVULKANSHADERS_H
//-------------------------------------------------------------------------------------------
/* The compiled Vulkan shaders are kept on disk, in the folder "vulkan" of
   SBService::applicationDataDirectory(), so that they are compiled once only. For the
   programs: call omegaVulkanPrepareShaders() at startup and omegaVulkanFinishShaders() before
   the end. Both are there on every platform, and do nothing in a build without Vulkan. */
//-------------------------------------------------------------------------------------------

#include <cstddef>

#include "engine/inc/EngineDLL.h"

namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

/* Checks that the compiled shaders are there and belong to this GPU, this graphics driver and
   this version of the player, makes those that are not, and saves them. That includes the FFTs of
   the filter banks for the usual input frequencies and DSD rates. Works on a thread of
   its own and returns at once. That thread does nothing if the player would use CUDA or Metal
   here, or if there is no suitable GPU. isForced: also with CUDA or Metal, for tests. */
ENGINE_EXPORT void omegaVulkanPrepareShaders(bool isForced = false);

/* Lets that thread finish the shader it is at, saves what there is, and ends the thread. */
ENGINE_EXPORT void omegaVulkanFinishShaders();

/* The bytes of GPU memory this program has now, all of it, as the driver counts them. 0 if it
   does not tell. For the tests that look for leaks. */
ENGINE_EXPORT size_t omegaVulkanMemoryUsed();

/* For tests: what omegaVulkanPrepareShaders(true) does, all of it and on this thread, and how many
   shaders this program has compiled because they were not kept. The first returns that number too. */
ENGINE_EXPORT int testOmegaVulkanPrepareAll();
ENGINE_EXPORT int testOmegaVulkanShadersMade();

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
