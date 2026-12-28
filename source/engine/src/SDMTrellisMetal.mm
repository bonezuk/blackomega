//-------------------------------------------------------------------------------------------
// SDMTrellisMetal.mm: the block Viterbi trellis on the GPU, the host side of
// SDMTrellisMetal.metal. See SDMTrellisMetal.h. macOS only, compiled with ARC.
//
// All the work goes to the queue of OmegaMetalCommon.h in command buffers that are committed
// one after the other. Metal keeps them in order, so nothing waits before the end of a run.
//-------------------------------------------------------------------------------------------

#if defined(OMEGA_MACOSX)

#import <Metal/Metal.h>

#include <dispatch/dispatch.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include "engine/inc/OmegaMetalCommon.h"
#include "engine/inc/SDMTrellis.h"
#include "engine/inc/SDMTrellisMetal.h"
#include "engine/src/SDMTrellisMetalCommon.h"

//-------------------------------------------------------------------------------------------
// The embedded library, from SDMTrellisMetalLib.cxx (EmbedMetalLib.cmake).
//-------------------------------------------------------------------------------------------

extern const unsigned char g_sdmTrellisMetalLib[];
extern const unsigned long g_sdmTrellisMetalLibSize;

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------
// The CPU and the shaders use the same structures. Everything in them is 4 bytes wide apart
// from the 64 bit integers, which must sit on an 8 byte boundary in both.
//-------------------------------------------------------------------------------------------

static_assert(sizeof(SDMTrellisDataMetal) == 1344, "SDMTrellisDataMetal must be the same in the shaders");
static_assert(sizeof(SDMTrellisBlockMetal) == 20, "SDMTrellisBlockMetal must be the same in the shaders");
static_assert((offsetof(SDMTrellisBlockDataMetal, partialSum) % 8) == 0, "partialSum must be aligned");
static_assert(sizeof(SDMTrellisMetalSumParams) == 16, "SDMTrellisMetalSumParams must be the same in the shaders");

//-------------------------------------------------------------------------------------------
// The library and the pipelines, made once and never released.
//-------------------------------------------------------------------------------------------

struct SDMTrellisMetalContext
{
	bool isAvailable;
	id<MTLLibrary> library;
	id<MTLComputePipelineState> partialSums;
	id<MTLComputePipelineState> testFirstIntegrator;

	SDMTrellisMetalContext() : isAvailable(false), library(nil), partialSums(nil), testFirstIntegrator(nil) {}
};

static SDMTrellisMetalContext g_sdmTrellisMetal;
static std::once_flag g_sdmTrellisMetalOnce;

// The SIMD-group width that the kernels are written for.
constexpr NSUInteger c_sdmTrellisMetalLanes = 32;

//-------------------------------------------------------------------------------------------
// A pipeline for the kernel, nil and a message on stderr if it cannot be made or if its
// SIMD-groups are not 32 wide.
//-------------------------------------------------------------------------------------------

static id<MTLComputePipelineState> sdmTrellisMetalPipeline(const char *name)
{
	NSError *error = nil;
	id<MTLFunction> function = [g_sdmTrellisMetal.library newFunctionWithName:[NSString stringWithUTF8String:name]];
	id<MTLComputePipelineState> pipeline = nil;
	if(function != nil)
	{
		pipeline = [omegaMetalDevice() newComputePipelineStateWithFunction:function error:&error];
	}
	if(pipeline == nil)
	{
		fprintf(stderr, "SDMTrellisMetal: no pipeline for %s (%s)\n", name,
			(error != nil) ? [[error localizedDescription] UTF8String] : "not in the library");
		return nil;
	}
	if(pipeline.threadExecutionWidth != c_sdmTrellisMetalLanes)
	{
		fprintf(stderr, "SDMTrellisMetal: %s has SIMD-groups of %d\n", name, static_cast<int>(pipeline.threadExecutionWidth));
		return nil;
	}
	return pipeline;
}

//-------------------------------------------------------------------------------------------

static void sdmTrellisMetalBuildContext()
{
	@autoreleasepool
	{
		SDMTrellisMetalContext& ctx = g_sdmTrellisMetal;
		if(omegaMetalDevice() == nil || omegaMetalQueue() == nil)
		{
			return;
		}
		NSError *error = nil;
		dispatch_data_t data = dispatch_data_create(g_sdmTrellisMetalLib, g_sdmTrellisMetalLibSize, nil, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
		ctx.library = [omegaMetalDevice() newLibraryWithData:data error:&error];
		if(ctx.library == nil)
		{
			fprintf(stderr, "SDMTrellisMetal: library load failed (%s)\n",
				(error != nil) ? [[error localizedDescription] UTF8String] : "unknown");
			return;
		}
		ctx.partialSums = sdmTrellisMetalPipeline("kSDMTrellisBlockPartialSums");
		ctx.testFirstIntegrator = sdmTrellisMetalPipeline("kSDMTrellisTestFirstIntegrator");
		ctx.isAvailable = (ctx.partialSums != nil) && (ctx.testFirstIntegrator != nil);
	}
}

//-------------------------------------------------------------------------------------------

bool isSDMTrellisMetalAvailable()
{
	std::call_once(g_sdmTrellisMetalOnce, sdmTrellisMetalBuildContext);
	return g_sdmTrellisMetal.isAvailable;
}

//-------------------------------------------------------------------------------------------
// Set-up on the CPU
//-------------------------------------------------------------------------------------------

bool initSDMTrellisMetal(int dsdRate, int order, bool isClans, SDMTrellisDataMetal *pData)
{
	if(pData == nullptr || order < c_minSDMTrellisMetalOrder || order > c_maxSDMTrellisMetalOrder)
	{
		return false;
	}
	const SDMTrellisFilterBase *filter = getTrellisBaseFilter(dsdRate, isClans);
	if(filter == nullptr)
	{
		return false;
	}

	memset(pData, 0, sizeof(SDMTrellisDataMetal));
	for(int i = 0; i < 8; i++)
	{
		pData->filterA[i] = static_cast<float>(filter->a[i]);
	}
	for(int i = 0; i < 4; i++)
	{
		pData->filterG[i] = static_cast<float>(filter->g[2 * i]);
	}
	for(int i = 0; i < c_SDMTrellisMetalMaxNoPaths; i++)
	{
		pData->path[i] = 0x55555555;
	}
	pData->noCandidates = 1;
	pData->order = order;
	pData->rate = dsdRate;
	pData->gain = static_cast<float>(filter->gain);
	return true;
}

//-------------------------------------------------------------------------------------------
// b0Matrix is the response of each of the 4 biquad sections to the input of the sections
// before it, so that the sections can be stepped in parallel, as in the CUDA version:
// b0Matrix[i][j] = b0[i] * ... * b0[j] for i <= j.
//-------------------------------------------------------------------------------------------

bool initSDMTrellisSpliceFilterMetal(int rate, int baseFrequency, SDMTrellisSpliceFilterMetal *filter)
{
	if(filter == nullptr)
	{
		return false;
	}
	struct SDMTrellisSpliceFilter design;
	initSDMTrellisSpliceFilter(rate, baseFrequency, &design);

	memset(filter, 0, sizeof(SDMTrellisSpliceFilterMetal));
	for(int i = 0; i < 4; i++)
	{
		double product = 1.0;
		for(int j = i; j < 4; j++)
		{
			product *= design.lpB0[j];
			filter->b0Matrix[i][j] = static_cast<float>(product);
		}
		filter->b1[i] = static_cast<float>(design.lpB1[i]);
		filter->b2[i] = static_cast<float>(design.lpB2[i]);
		filter->a1[i] = static_cast<float>(design.lpA1[i]);
		filter->a2[i] = static_cast<float>(design.lpA2[i]);
	}
	for(int i = 0; i < 8; i++)
	{
		for(int j = 0; j < 8; j++)
		{
			filter->gramian[i][j] = static_cast<float>(design.gramian[i][j]);
		}
	}
	return true;
}

//-------------------------------------------------------------------------------------------

bool initSDMTrellisBlockMetal(int dsdRate, int order, bool isClans, SDMTrellisBlockDataMetal *pData, int baseFrequency)
{
	if(pData == nullptr || baseFrequency <= 0)
	{
		return false;
	}
	memset(pData, 0, sizeof(SDMTrellisBlockDataMetal));
	if(!initSDMTrellisMetal(dsdRate, order, isClans, &pData->trellis))
	{
		return false;
	}
	memcpy(&pData->lastTrellis, &pData->trellis, sizeof(SDMTrellisDataMetal));
	if(!initSDMTrellisSpliceFilterMetal(dsdRate, baseFrequency, &pData->spliceFilter))
	{
		return false;
	}
	pData->warmup = c_SDMTrellisBlockWarmUpPerRate * dsdRate;
	pData->overlay = c_SDMTrellisBlockOverlapPerRate * dsdRate;
	pData->preroll = c_SDMTrellisBlockPreRollPerRate * dsdRate;
	return true;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisMetalCalcBlockSize(SDMTrellisBlockDataMetal *pBlock, int noSamples)
{
	if(pBlock == nullptr || noSamples <= 0 || pBlock->prefBlockSamples <= 0)
	{
		return -1;
	}
	int noBlocks = noSamples / pBlock->prefBlockSamples;
	if((noSamples % pBlock->prefBlockSamples) != 0)
	{
		noBlocks++;
	}
	noBlocks = (std::min)(noBlocks, c_SDMTrellisMetalMaxNoBlocks);

	const int blockSize = noSamples / noBlocks;
	const int halfOverlay = pBlock->overlay >> 1;
	for(int i = 0; i < noBlocks; i++)
	{
		const int from = (blockSize * i) - halfOverlay;
		SDMTrellisBlockMetal& block = pBlock->block[i];
		block.start = (std::max)(from - pBlock->warmup, 0);
		block.from = (std::max)(from, 0);
		block.to = (i < (noBlocks - 1)) ? (std::min)((blockSize * (i + 1)) + halfOverlay, noSamples) : noSamples;
	}
	pBlock->noBlocks = noBlocks;
	return noBlocks;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisMetalBlockOutputSize(const SDMTrellisBlockDataMetal *pBlock, int idx)
{
	return pBlock->block[idx].to - pBlock->block[idx].from;
}

//-------------------------------------------------------------------------------------------

double sdmTrellisMetalIntegratorInvariant(const SDMTrellisDataMetal *pData)
{
	const double g0 = static_cast<double>(pData->filterG[0]);
	const double g2 = static_cast<double>(pData->filterG[1]);
	const double g4 = static_cast<double>(pData->filterG[2]);
	const float *s = pData->states[0];
	return static_cast<double>(s[0]) + (g0 * static_cast<double>(s[2])) +
		(g0 * g2 * static_cast<double>(s[4])) + (g0 * g2 * g4 * static_cast<double>(s[6]));
}

//-------------------------------------------------------------------------------------------
// Memory. The block data is a plain pointer for the caller, so the buffer that it is the
// contents of is looked up here.
//-------------------------------------------------------------------------------------------

static std::mutex g_sdmTrellisMetalBlockMutex;
static std::map<const void *, id<MTLBuffer> > g_sdmTrellisMetalBlockBuffers;

static id<MTLBuffer> sdmTrellisMetalBlockBuffer(const SDMTrellisBlockDataMetal *pBlock)
{
	std::lock_guard<std::mutex> lock(g_sdmTrellisMetalBlockMutex);
	std::map<const void *, id<MTLBuffer> >::const_iterator it = g_sdmTrellisMetalBlockBuffers.find(pBlock);
	return (it != g_sdmTrellisMetalBlockBuffers.end()) ? it->second : nil;
}

//-------------------------------------------------------------------------------------------

SDMTrellisBlockDataMetal *allocateSDMTrellisMetalBlockData()
{
	if(!isSDMTrellisMetalAvailable())
	{
		return nullptr;
	}
	id<MTLBuffer> buffer = [omegaMetalDevice() newBufferWithLength:sizeof(SDMTrellisBlockDataMetal) options:MTLResourceStorageModeShared];
	if(buffer == nil)
	{
		return nullptr;
	}
	memset(buffer.contents, 0, sizeof(SDMTrellisBlockDataMetal));
	std::lock_guard<std::mutex> lock(g_sdmTrellisMetalBlockMutex);
	g_sdmTrellisMetalBlockBuffers[buffer.contents] = buffer;
	return static_cast<SDMTrellisBlockDataMetal *>(buffer.contents);
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisMetalBlockData(SDMTrellisBlockDataMetal *pBlock)
{
	std::lock_guard<std::mutex> lock(g_sdmTrellisMetalBlockMutex);
	g_sdmTrellisMetalBlockBuffers.erase(pBlock);
}

//-------------------------------------------------------------------------------------------

struct s_SDMTrellisInputMetal
{
	id<MTLBuffer> buffer;
	size_t noSamples;
};

//-------------------------------------------------------------------------------------------

SDMTrellisInputMetal *allocateSDMTrellisMetalInput(size_t noSamples)
{
	if(!isSDMTrellisMetalAvailable() || noSamples < 1 || noSamples > (omegaMetalDevice().maxBufferLength / sizeof(float)))
	{
		return nullptr;
	}
	id<MTLBuffer> buffer = [omegaMetalDevice() newBufferWithLength:(noSamples * sizeof(float)) options:MTLResourceStorageModeShared];
	if(buffer == nil)
	{
		return nullptr;
	}
	SDMTrellisInputMetal *pInput = new SDMTrellisInputMetal();
	pInput->buffer = buffer;
	pInput->noSamples = noSamples;
	return pInput;
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisMetalInput(SDMTrellisInputMetal *pInput)
{
	delete pInput;
}

//-------------------------------------------------------------------------------------------

size_t sdmTrellisMetalInputSize(const SDMTrellisInputMetal *pInput)
{
	return (pInput != nullptr) ? pInput->noSamples : 0;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisMetalCopyToInput(SDMTrellisInputMetal *pInput, const float *in, size_t offset, size_t noSamples)
{
	if(pInput == nullptr || in == nullptr || offset > pInput->noSamples || noSamples > (pInput->noSamples - offset))
	{
		return false;
	}
	memcpy(static_cast<float *>(pInput->buffer.contents) + offset, in, noSamples * sizeof(float));
	return true;
}

//-------------------------------------------------------------------------------------------
// Running the kernels
//-------------------------------------------------------------------------------------------

// Commits the command buffer and waits for it. false, and a message, if it failed.
static bool sdmTrellisMetalFinish(id<MTLCommandBuffer> cb, const char *what)
{
	[cb commit];
	[cb waitUntilCompleted];
	if(cb.status != MTLCommandBufferStatusCompleted)
	{
		fprintf(stderr, "SDMTrellisMetal: %s failed (%s)\n", what,
			(cb.error != nil) ? [[cb.error localizedDescription] UTF8String] : "unknown");
		return false;
	}
	return true;
}

//-------------------------------------------------------------------------------------------
// true if the first noBlocks blocks are set up and lie within the input.

static bool sdmTrellisMetalCheckBlocks(const SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput, int noBlocks)
{
	if(pBlock == nullptr || pInput == nullptr || noBlocks < 1 || noBlocks > pBlock->noBlocks || noBlocks > c_SDMTrellisMetalMaxNoBlocks)
	{
		return false;
	}
	for(int i = 0; i < noBlocks; i++)
	{
		const SDMTrellisBlockMetal& block = pBlock->block[i];
		if(block.start < 0 || block.to <= block.start || static_cast<size_t>(block.to) > pInput->noSamples)
		{
			return false;
		}
		if(i > 0 && block.start < pBlock->block[i - 1].start)
		{
			return false;
		}
	}
	return true;
}

//-------------------------------------------------------------------------------------------

static SDMTrellisMetalSumParams sdmTrellisMetalSumParams(const SDMTrellisBlockDataMetal *pBlock, int noBlocks)
{
	SDMTrellisMetalSumParams params;
	const double invariant = fmod(sdmTrellisMetalIntegratorInvariant(&pBlock->trellis), 2.0);
	params.invariant = static_cast<int64_t>(llrint(ldexp(invariant, 61))) * 2;
	params.gain = pBlock->trellis.gain;
	params.noBlocks = noBlocks;
	return params;
}

//-------------------------------------------------------------------------------------------

static void sdmTrellisMetalEncodeSums(id<MTLComputeCommandEncoder> encoder, id<MTLBuffer> block,
	const SDMTrellisInputMetal *pInput, const SDMTrellisMetalSumParams& params)
{
	id<MTLComputePipelineState> pipeline = g_sdmTrellisMetal.partialSums;
	const NSUInteger noThreads = (std::min)(static_cast<NSUInteger>(256), pipeline.maxTotalThreadsPerThreadgroup);
	[encoder setComputePipelineState:pipeline];
	[encoder setBuffer:block offset:0 atIndex:0];
	[encoder setBuffer:pInput->buffer offset:0 atIndex:1];
	[encoder setBytes:&params length:sizeof(params) atIndex:2];
	[encoder dispatchThreadgroups:MTLSizeMake(params.noBlocks, 1, 1) threadsPerThreadgroup:MTLSizeMake(noThreads, 1, 1)];
}

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

static bool sdmTrellisMetalTestSums(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput, int noBlocks, float *integrator)
{
	id<MTLBuffer> block = sdmTrellisMetalBlockBuffer(pBlock);
	if(block == nil || !sdmTrellisMetalCheckBlocks(pBlock, pInput, noBlocks))
	{
		return false;
	}
	@autoreleasepool
	{
		const SDMTrellisMetalSumParams params = sdmTrellisMetalSumParams(pBlock, noBlocks);
		id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
		id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoder];
		sdmTrellisMetalEncodeSums(encoder, block, pInput, params);
		id<MTLBuffer> result = nil;
		if(integrator != nullptr)
		{
			result = [omegaMetalDevice() newBufferWithLength:(noBlocks * sizeof(float)) options:MTLResourceStorageModeShared];
			[encoder setComputePipelineState:g_sdmTrellisMetal.testFirstIntegrator];
			[encoder setBuffer:result offset:0 atIndex:1];
			[encoder dispatchThreadgroups:MTLSizeMake(noBlocks, 1, 1) threadsPerThreadgroup:MTLSizeMake(c_sdmTrellisMetalLanes, 1, 1)];
		}
		[encoder endEncoding];
		if(!sdmTrellisMetalFinish(cb, "the partial sums"))
		{
			return false;
		}
		if(integrator != nullptr)
		{
			memcpy(integrator, result.contents, noBlocks * sizeof(float));
		}
	}
	return true;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisMetalPartialSums(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput, int noBlocks)
{
	return sdmTrellisMetalTestSums(pBlock, pInput, noBlocks, nullptr);
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisMetalFirstIntegrator(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput, int noBlocks, float *integrator)
{
	return (integrator != nullptr) && sdmTrellisMetalTestSums(pBlock, pInput, noBlocks, integrator);
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
