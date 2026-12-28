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
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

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
static_assert(sizeof(SDMTrellisMetalStepParams) == 52, "SDMTrellisMetalStepParams must be the same in the shaders");
static_assert(sizeof(SDMTrellisMetalRunParams) == 80, "SDMTrellisMetalRunParams must be the same in the shaders");
static_assert(sizeof(SDMTrellisMetalSavedPath) == 48, "SDMTrellisMetalSavedPath must be the same in the shaders");

//-------------------------------------------------------------------------------------------
// The library and the pipelines, made once and never released.
//-------------------------------------------------------------------------------------------

// The versions of the trellis kernel, SDMTrellisMetal_V<n>.metal, and the best one for each number
// of paths: the one that runs.
constexpr int c_sdmTrellisMetalNoVersions = 1;
constexpr int c_sdmTrellisMetalBestLow = 1;
constexpr int c_sdmTrellisMetalBestHigh = 1;

struct SDMTrellisMetalContext
{
	bool isAvailable;
	id<MTLLibrary> library;
	id<MTLComputePipelineState> partialSums;
	id<MTLComputePipelineState> testFirstIntegrator;
	// [0] 16 paths, [1] 32 paths
	id<MTLComputePipelineState> run[2][c_sdmTrellisMetalNoVersions + 1];
	std::atomic<int> version[2];

	SDMTrellisMetalContext() : isAvailable(false), library(nil), partialSums(nil), testFirstIntegrator(nil)
	{
		version[0] = c_sdmTrellisMetalBestLow;
		version[1] = c_sdmTrellisMetalBestHigh;
	}
};

static inline int sdmTrellisMetalPathsIndex(SDMTrellisMetalPaths paths)
{
	return (paths == e_sdmMetalPathsLow) ? 0 : 1;
}

static SDMTrellisMetalContext g_sdmTrellisMetal;
static std::once_flag g_sdmTrellisMetalOnce;

// The SIMD-group width that the kernels are written for.
constexpr NSUInteger c_sdmTrellisMetalLanes = 32;

//-------------------------------------------------------------------------------------------
// A pipeline for the kernel, nil and a message on stderr if it cannot be made or if its
// SIMD-groups are not 32 wide. The kernels of the trellis step are made for a number of paths.
//-------------------------------------------------------------------------------------------

static id<MTLComputePipelineState> sdmTrellisMetalPipeline(const char *name, int noPaths = 0)
{
	NSError *error = nil;
	id<MTLFunction> function = nil;
	if(noPaths == 0)
	{
		function = [g_sdmTrellisMetal.library newFunctionWithName:[NSString stringWithUTF8String:name]];
	}
	else
	{
		MTLFunctionConstantValues *constants = [MTLFunctionConstantValues new];
		[constants setConstantValue:&noPaths type:MTLDataTypeInt atIndex:0];
		function = [g_sdmTrellisMetal.library newFunctionWithName:[NSString stringWithUTF8String:name] constantValues:constants error:&error];
	}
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
		bool isComplete = (ctx.partialSums != nil) && (ctx.testFirstIntegrator != nil);
		for(int version = 1; version <= c_sdmTrellisMetalNoVersions; version++)
		{
			const std::string name = "kSDMTrellisRun_V" + std::to_string(version);
			ctx.run[0][version] = sdmTrellisMetalPipeline(name.c_str(), e_sdmMetalPathsLow);
			ctx.run[1][version] = sdmTrellisMetalPipeline(name.c_str(), e_sdmMetalPathsHigh);
			isComplete = isComplete && (ctx.run[0][version] != nil) && (ctx.run[1][version] != nil);
		}
		ctx.isAvailable = isComplete;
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

struct s_SDMTrellisBlockOutputMetal
{
	id<MTLBuffer> bits;
	// The paths of every block between two segments of a run.
	id<MTLBuffer> saved;
	int noBlocks;
	int wordsPerBlock;
	double runTime;
};

//-------------------------------------------------------------------------------------------
// The room that the blocks need, in 32 bit words each.

static int sdmTrellisMetalWordsPerBlock(const SDMTrellisBlockDataMetal *pBlock)
{
	int noSamples = 0;
	for(int blk = 0; blk < pBlock->noBlocks; blk++)
	{
		noSamples = (std::max)(noSamples, pBlock->block[blk].to - pBlock->block[blk].start);
	}
	return (noSamples + 31) >> 5;
}

//-------------------------------------------------------------------------------------------

static bool sdmTrellisMetalAllocateOutput(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput)
{
	if(pBlock == nullptr || pBlock->noBlocks < 1 || pBlock->noBlocks > c_SDMTrellisMetalMaxNoBlocks)
	{
		return false;
	}
	const int noBlocks = pBlock->noBlocks;
	const int wordsPerBlock = sdmTrellisMetalWordsPerBlock(pBlock);
	if(wordsPerBlock < 1)
	{
		return false;
	}
	id<MTLBuffer> bits = [omegaMetalDevice() newBufferWithLength:(static_cast<size_t>(noBlocks) * wordsPerBlock * sizeof(uint32_t))
		options:MTLResourceStorageModeShared];
	// 32 paths for each block, whatever the quality setting.
	id<MTLBuffer> saved = [omegaMetalDevice() newBufferWithLength:(static_cast<size_t>(noBlocks) * 32 * sizeof(SDMTrellisMetalSavedPath))
		options:MTLResourceStorageModePrivate];
	if(bits == nil || saved == nil)
	{
		return false;
	}
	pOutput->bits = bits;
	pOutput->saved = saved;
	pOutput->noBlocks = noBlocks;
	pOutput->wordsPerBlock = wordsPerBlock;
	pOutput->runTime = 0.0;
	return true;
}

//-------------------------------------------------------------------------------------------

SDMTrellisBlockOutputMetal *allocateSDMTrellisMetalBlockOutput(const SDMTrellisBlockDataMetal *pBlock)
{
	if(!isSDMTrellisMetalAvailable())
	{
		return nullptr;
	}
	SDMTrellisBlockOutputMetal *pOutput = new SDMTrellisBlockOutputMetal();
	if(!sdmTrellisMetalAllocateOutput(pBlock, pOutput))
	{
		delete pOutput;
		return nullptr;
	}
	return pOutput;
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisMetalBlockOutput(SDMTrellisBlockOutputMetal *pOutput)
{
	delete pOutput;
}

//-------------------------------------------------------------------------------------------

static bool sdmTrellisMetalHasRoom(const SDMTrellisBlockDataMetal *pBlock, const SDMTrellisBlockOutputMetal *pOutput)
{
	return pBlock->noBlocks <= pOutput->noBlocks && sdmTrellisMetalWordsPerBlock(pBlock) <= pOutput->wordsPerBlock;
}

//-------------------------------------------------------------------------------------------

bool reallocIfRequiredSDMTrellisMetalBlockOutput(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput)
{
	if(pBlock == nullptr || pOutput == nullptr)
	{
		return false;
	}
	return sdmTrellisMetalHasRoom(pBlock, pOutput) || sdmTrellisMetalAllocateOutput(pBlock, pOutput);
}

//-------------------------------------------------------------------------------------------

uint32_t *sdmTrellisMetalOutputWords(SDMTrellisBlockOutputMetal *pOutput, int blk)
{
	if(pOutput == nullptr || blk < 0 || blk >= pOutput->noBlocks)
	{
		return nullptr;
	}
	return static_cast<uint32_t *>(pOutput->bits.contents) + (static_cast<size_t>(blk) * pOutput->wordsPerBlock);
}

//-------------------------------------------------------------------------------------------

int sdmTrellisMetalOutputBit(SDMTrellisBlockOutputMetal *pOutput, int blk, int k)
{
	return static_cast<int>((sdmTrellisMetalOutputWords(pOutput, blk)[k >> 5] >> (k & 31)) & 1);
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
// The trellis. A command buffer that keeps the GPU busy for long stalls the display and is in the
// end stopped by the system, so the steps are divided into segments of about 30ms each. The
// speed of the GPU used for that is that of an M1 Pro: about 1us per step when there are few
// blocks, and 250 (16 paths) or 100 (32 paths) million steps per second when there are many.
//-------------------------------------------------------------------------------------------

static std::atomic<int> g_sdmTrellisMetalSegmentSteps(0);

static int sdmTrellisMetalSegmentSteps(int noBlocks, SDMTrellisMetalPaths paths)
{
	const int noSteps = g_sdmTrellisMetalSegmentSteps;
	if(noSteps > 0)
	{
		return noSteps;
	}
	const double c_segmentTime = 0.030;
	const double stepTime = (std::max)(1.0e-6, static_cast<double>(noBlocks) / ((paths == e_sdmMetalPathsLow) ? 250.0e6 : 100.0e6));
	return (std::max)(static_cast<int>(c_segmentTime / stepTime) & ~31, 32);
}

//-------------------------------------------------------------------------------------------

static SDMTrellisMetalStepParams sdmTrellisMetalStepParams(const SDMTrellisDataMetal *pTrellis)
{
	SDMTrellisMetalStepParams params;
	memcpy(params.a, pTrellis->filterA, sizeof(params.a));
	memcpy(params.g, pTrellis->filterG, sizeof(params.g));
	params.order = pTrellis->order;
	return params;
}

//-------------------------------------------------------------------------------------------
// The memory for the table of trellis states of one SIMD-group: 2^order bytes per trellis.

static NSUInteger sdmTrellisMetalTableSize(int order, SDMTrellisMetalPaths paths)
{
	return (static_cast<NSUInteger>(1) << order) * ((paths == e_sdmMetalPathsLow) ? 2 : 1);
}

//-------------------------------------------------------------------------------------------

bool runSDMTrellisMetal(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput,
	SDMTrellisBlockOutputMetal *pOutput, int noBlocks, SDMTrellisMetalPaths paths)
{
	id<MTLBuffer> block = sdmTrellisMetalBlockBuffer(pBlock);
	if(block == nil || pOutput == nullptr || (paths != e_sdmMetalPathsLow && paths != e_sdmMetalPathsHigh))
	{
		return false;
	}
	if(!sdmTrellisMetalCheckBlocks(pBlock, pInput, noBlocks) || !sdmTrellisMetalHasRoom(pBlock, pOutput))
	{
		return false;
	}
	const int order = pBlock->trellis.order;
	if(order < c_minSDMTrellisMetalOrder || order > c_maxSDMTrellisMetalOrder || pBlock->trellis.noCandidates < 1)
	{
		return false;
	}

	int maxSteps = 0;
	for(int i = 0; i < noBlocks; i++)
	{
		maxSteps = (std::max)(maxSteps, pBlock->block[i].to - pBlock->block[i].start);
	}
	const int pathsIndex = sdmTrellisMetalPathsIndex(paths);
	const int blocksPerGroup = 32 / static_cast<int>(paths);
	id<MTLComputePipelineState> pipeline = g_sdmTrellisMetal.run[pathsIndex][g_sdmTrellisMetal.version[pathsIndex]];

	bool res = true;
	@autoreleasepool
	{
		SDMTrellisMetalRunParams params;
		params.sum = sdmTrellisMetalSumParams(pBlock, noBlocks);
		params.step = sdmTrellisMetalStepParams(&pBlock->trellis);
		params.segmentSteps = sdmTrellisMetalSegmentSteps(noBlocks, paths);
		params.wordsPerBlock = pOutput->wordsPerBlock;

		NSMutableArray<id<MTLCommandBuffer> > *segments = [NSMutableArray array];
		id<MTLCommandBuffer> sums = [omegaMetalQueue() commandBuffer];
		id<MTLComputeCommandEncoder> encoder = [sums computeCommandEncoder];
		sdmTrellisMetalEncodeSums(encoder, block, pInput, params.sum);
		[encoder endEncoding];
		[sums commit];

		for(int64_t start = 0; start < maxSteps; start += params.segmentSteps)
		{
			params.segmentStart = static_cast<int>(start);
			id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
			encoder = [cb computeCommandEncoder];
			[encoder setComputePipelineState:pipeline];
			[encoder setBuffer:block offset:0 atIndex:0];
			[encoder setBuffer:pInput->buffer offset:0 atIndex:1];
			[encoder setBuffer:pOutput->bits offset:0 atIndex:2];
			[encoder setBuffer:pOutput->saved offset:0 atIndex:3];
			[encoder setBytes:&params length:sizeof(params) atIndex:4];
			[encoder setThreadgroupMemoryLength:sdmTrellisMetalTableSize(order, paths) atIndex:0];
			[encoder dispatchThreadgroups:MTLSizeMake((noBlocks + blocksPerGroup - 1) / blocksPerGroup, 1, 1)
				threadsPerThreadgroup:MTLSizeMake(c_sdmTrellisMetalLanes, 1, 1)];
			[encoder endEncoding];
			[cb commit];
			[segments addObject:cb];
		}
		[segments.lastObject waitUntilCompleted];

		res = (sums.status == MTLCommandBufferStatusCompleted);
		pOutput->runTime = 0.0;
		for(id<MTLCommandBuffer> cb in segments)
		{
			if(cb.status != MTLCommandBufferStatusCompleted)
			{
				if(res)
				{
					fprintf(stderr, "SDMTrellisMetal: the trellis failed (%s)\n",
						(cb.error != nil) ? [[cb.error localizedDescription] UTF8String] : "unknown");
				}
				res = false;
			}
			pOutput->runTime += cb.GPUEndTime - cb.GPUStartTime;
		}
	}
	if(res)
	{
		memcpy(&pBlock->trellis, &pBlock->lastTrellis, sizeof(SDMTrellisDataMetal));
	}
	return res;
}

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

void testSDMTrellisMetalSetSegmentSteps(int noSteps)
{
	g_sdmTrellisMetalSegmentSteps = noSteps;
}

//-------------------------------------------------------------------------------------------

int testSDMTrellisMetalNoVersions()
{
	return c_sdmTrellisMetalNoVersions;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisMetalSetVersion(SDMTrellisMetalPaths paths, int version)
{
	if(version < 1 || version > c_sdmTrellisMetalNoVersions)
	{
		return false;
	}
	g_sdmTrellisMetal.version[sdmTrellisMetalPathsIndex(paths)] = version;
	return true;
}

//-------------------------------------------------------------------------------------------

int testSDMTrellisMetalVersion(SDMTrellisMetalPaths paths)
{
	return g_sdmTrellisMetal.version[sdmTrellisMetalPathsIndex(paths)];
}

//-------------------------------------------------------------------------------------------

double testSDMTrellisMetalRunTime(const SDMTrellisBlockOutputMetal *pOutput)
{
	return (pOutput != nullptr) ? pOutput->runTime : 0.0;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisMetalStep(SDMTrellisMetalTestFunction function, SDMTrellisMetalPaths paths,
	const SDMTrellisDataMetal *pTrellis, const SDMTrellisMetalTestCase *cases, SDMTrellisMetalTestResult *results, int noCases)
{
	const char *c_names[e_sdmMetalTestNoFunctions] = { "kSDMTrellisTestStateAndCost", "kSDMTrellisTestLowestCost",
		"kSDMTrellisTestDuplicates", "kSDMTrellisTestRank", "kSDMTrellisTestViterbiStep" };
	if(!isSDMTrellisMetalAvailable() || noCases < 1)
	{
		return false;
	}
	bool res = false;
	@autoreleasepool
	{
		const std::string name = std::string(c_names[function]) + "_V" + std::to_string(testSDMTrellisMetalVersion(paths));
		id<MTLComputePipelineState> pipeline = sdmTrellisMetalPipeline(name.c_str(), paths);
		if(pipeline == nil)
		{
			return false;
		}
		id<MTLBuffer> in = [omegaMetalDevice() newBufferWithBytes:cases length:(noCases * sizeof(SDMTrellisMetalTestCase)) options:MTLResourceStorageModeShared];
		id<MTLBuffer> out = [omegaMetalDevice() newBufferWithLength:(noCases * sizeof(SDMTrellisMetalTestResult)) options:MTLResourceStorageModeShared];
		memset(out.contents, 0, out.length);
		const SDMTrellisMetalStepParams params = sdmTrellisMetalStepParams(pTrellis);
		id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
		id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoder];
		[encoder setComputePipelineState:pipeline];
		[encoder setBuffer:in offset:0 atIndex:0];
		[encoder setBuffer:out offset:0 atIndex:1];
		[encoder setBytes:&params length:sizeof(params) atIndex:2];
		[encoder setBytes:&noCases length:sizeof(noCases) atIndex:3];
		[encoder setThreadgroupMemoryLength:sdmTrellisMetalTableSize(params.order, paths) atIndex:0];
		[encoder dispatchThreadgroups:MTLSizeMake((std::min)(noCases, 16), 1, 1) threadsPerThreadgroup:MTLSizeMake(c_sdmTrellisMetalLanes, 1, 1)];
		[encoder endEncoding];
		res = sdmTrellisMetalFinish(cb, name.c_str());
		if(res)
		{
			memcpy(results, out.contents, noCases * sizeof(SDMTrellisMetalTestResult));
		}
	}
	return res;
}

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
