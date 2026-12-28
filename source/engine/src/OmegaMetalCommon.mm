//-------------------------------------------------------------------------------------------
// OmegaMetalCommon.mm: see OmegaMetalCommon.h. macOS only, compiled with ARC.
//-------------------------------------------------------------------------------------------

#if defined(OMEGA_MACOSX)

#import <Metal/Metal.h>

#include <cstdio>
#include <mutex>

#include "engine/inc/OmegaMetalCommon.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------
// Made once and never released: they live as long as the process.
//-------------------------------------------------------------------------------------------

static id<MTLDevice> g_omegaMetalDevice = nil;
static id<MTLCommandQueue> g_omegaMetalQueue = nil;
static std::once_flag g_omegaMetalOnce;

//-------------------------------------------------------------------------------------------

static void omegaMetalBuild()
{
	id<MTLDevice> device = MTLCreateSystemDefaultDevice();
	if(device == nil)
	{
		fprintf(stderr, "OmegaMetal: no Metal device\n");
		return;
	}
	if(![device supportsFamily:MTLGPUFamilyApple7])
	{
		fprintf(stderr, "OmegaMetal: the GPU is not an Apple family 7 GPU\n");
		return;
	}
	id<MTLCommandQueue> queue = [device newCommandQueue];
	if(queue == nil)
	{
		fprintf(stderr, "OmegaMetal: no command queue\n");
		return;
	}
	g_omegaMetalDevice = device;
	g_omegaMetalQueue = queue;
}

//-------------------------------------------------------------------------------------------

id<MTLDevice> omegaMetalDevice()
{
	std::call_once(g_omegaMetalOnce, omegaMetalBuild);
	return g_omegaMetalDevice;
}

//-------------------------------------------------------------------------------------------

id<MTLCommandQueue> omegaMetalQueue()
{
	std::call_once(g_omegaMetalOnce, omegaMetalBuild);
	return g_omegaMetalQueue;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
