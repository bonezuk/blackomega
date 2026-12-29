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
#include <IOKit/IOKitLib.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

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
static_assert(sizeof(SDMTrellisMetalPackParams) == 12, "SDMTrellisMetalPackParams must be the same in the shaders");
static_assert(sizeof(SDMTrellisMetalSavedPath) == 48, "SDMTrellisMetalSavedPath must be the same in the shaders");

//-------------------------------------------------------------------------------------------
// The library and the pipelines, made once and never released.
//-------------------------------------------------------------------------------------------

struct SDMTrellisMetalContext
{
	bool isAvailable;
	id<MTLLibrary> library;
	id<MTLComputePipelineState> partialSums;
	id<MTLComputePipelineState> findSplices;
	id<MTLComputePipelineState> pack;
	id<MTLComputePipelineState> testFirstIntegrator;
	id<MTLComputePipelineState> testSpliceFilter;
	// [0] 16 paths, [1] 32 paths
	id<MTLComputePipelineState> run[2];

	SDMTrellisMetalContext() : isAvailable(false), library(nil), partialSums(nil), findSplices(nil), pack(nil),
		testFirstIntegrator(nil), testSpliceFilter(nil)
	{
		run[0] = nil;
		run[1] = nil;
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
		ctx.findSplices = sdmTrellisMetalPipeline("kSDMTrellisFindSplices");
		ctx.pack = sdmTrellisMetalPipeline("kSDMTrellisPack");
		ctx.testSpliceFilter = sdmTrellisMetalPipeline("kSDMTrellisTestSpliceFilter");
		ctx.run[0] = sdmTrellisMetalPipeline("kSDMTrellisRun", e_sdmMetalPathsLow);
		ctx.run[1] = sdmTrellisMetalPipeline("kSDMTrellisRun", e_sdmMetalPathsHigh);
		ctx.isAvailable = (ctx.partialSums != nil) && (ctx.findSplices != nil) && (ctx.pack != nil) &&
			(ctx.testFirstIntegrator != nil) && (ctx.testSpliceFilter != nil) && (ctx.run[0] != nil) && (ctx.run[1] != nil);
	}
}

//-------------------------------------------------------------------------------------------

bool isSDMTrellisMetalAvailable()
{
	std::call_once(g_sdmTrellisMetalOnce, sdmTrellisMetalBuildContext);
	return g_sdmTrellisMetal.isAvailable;
}

//-------------------------------------------------------------------------------------------
// The number of cores of the GPU. Metal does not tell, but the driver does. If it does not, the
// number that a small one has.
//-------------------------------------------------------------------------------------------

static int sdmTrellisMetalNoCores()
{
	int noCores = 0;
	const io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault, IORegistryEntryIDMatching(omegaMetalDevice().registryID));
	if(service != IO_OBJECT_NULL)
	{
		CFTypeRef value = IORegistryEntrySearchCFProperty(service, kIOServicePlane, CFSTR("gpu-core-count"), kCFAllocatorDefault,
			kIORegistryIterateRecursively | kIORegistryIterateParents);
		if(value != nullptr)
		{
			if(CFGetTypeID(value) != CFNumberGetTypeID() || !CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberIntType, &noCores))
			{
				noCores = 0;
			}
			CFRelease(value);
		}
		IOObjectRelease(service);
	}
	return (noCores > 0) ? noCores : 8;
}

//-------------------------------------------------------------------------------------------
// Measured on an M1 Pro with 16 cores: with 24 SIMD-groups per core the speed is within 1% of the
// highest, for 32 paths (384 blocks) as for 16 (768 blocks, two in a SIMD-group). A core has room
// for 32, but that is no faster.
//-------------------------------------------------------------------------------------------

int sdmTrellisMetalQueryBlockDimensions(int noChannels, SDMTrellisMetalPaths paths)
{
	constexpr int c_groupsPerCore = 24;
	if(noChannels <= 0 || (paths != e_sdmMetalPathsLow && paths != e_sdmMetalPathsHigh) || !isSDMTrellisMetalAvailable())
	{
		return -1;
	}
	const int blocksPerGroup = 32 / static_cast<int>(paths);
	return (std::max)((sdmTrellisMetalNoCores() * c_groupsPerCore * blocksPerGroup) / noChannels, 1);
}

//-------------------------------------------------------------------------------------------

size_t sdmTrellisMetalRecommendedMemory()
{
	return isSDMTrellisMetalAvailable() ? static_cast<size_t>(omegaMetalDevice().recommendedMaxWorkingSetSize) : 0;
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
		filter->b0[i] = static_cast<float>(design.lpB0[i]);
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
	// The copies from FIR filters since the last run, and the runs of those filters.
	mutable std::vector<id<MTLCommandBuffer> > copies;
	mutable std::vector<std::shared_ptr<const void> > runs;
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
	if(!pInput->copies.empty())
	{
		// The GPU may still be writing.
		[pInput->copies.back() waitUntilCompleted];
	}
	memcpy(static_cast<float *>(pInput->buffer.contents) + offset, in, noSamples * sizeof(float));
	return true;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisMetalCopyFIRToInput(SDMTrellisInputMetal *pInput, const FIRConvMetalBuffer *in, size_t offset, size_t noSamples)
{
	OmegaMetalFIROutput output;
	if(pInput == nullptr || !omegaMetalFIROutput(in, &output) || noSamples > output.noSamples)
	{
		return false;
	}
	if(noSamples < 1 || offset > pInput->noSamples || noSamples > (pInput->noSamples - offset))
	{
		return false;
	}
	@autoreleasepool
	{
		id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
		id<MTLBlitCommandEncoder> encoder = [cb blitCommandEncoder];
		[encoder copyFromBuffer:output.buffer sourceOffset:0 toBuffer:pInput->buffer destinationOffset:(offset * sizeof(float))
			size:(noSamples * sizeof(float))];
		[encoder endEncoding];
		[cb commit];
		pInput->copies.push_back(cb);
		pInput->runs.push_back(output.run);
	}
	return true;
}

//-------------------------------------------------------------------------------------------
// After a run that used the input: true if all that was copied to it since the run before is good.

static bool sdmTrellisMetalInputCompleted(const SDMTrellisInputMetal *pInput)
{
	bool res = true;
	for(id<MTLCommandBuffer> cb : pInput->copies)
	{
		res = res && (cb.status == MTLCommandBufferStatusCompleted);
	}
	for(const std::shared_ptr<const void>& run : pInput->runs)
	{
		res = res && omegaMetalFIRCompleted(run);
	}
	pInput->copies.clear();
	pInput->runs.clear();
	if(!res)
	{
		fprintf(stderr, "SDMTrellisMetal: the input failed\n");
	}
	return res;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisMetalWaitForInput(const SDMTrellisInputMetal *pInput)
{
	if(pInput == nullptr)
	{
		return false;
	}
	if(!pInput->copies.empty())
	{
		// The queue runs them in order.
		[pInput->copies.back() waitUntilCompleted];
	}
	return sdmTrellisMetalInputCompleted(pInput);
}

//-------------------------------------------------------------------------------------------

struct s_SDMTrellisBlockOutputMetal
{
	id<MTLBuffer> bits;
	// The paths of every block between two segments of a run.
	id<MTLBuffer> saved;
	// The packed bytes, before they are copied to the caller.
	id<MTLBuffer> packed;
	int noBlocks;
	int wordsPerBlock;
	double runTime;
	double spliceTime;
	double packTime;
	double sumTime;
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
	// Well below the speeds measured on an M1 Pro (437 and 266 million), to leave room for slower
	// GPUs and for shader validation: macOS stops a command buffer that takes too long. Segments of
	// twice this length were no faster.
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
	SDMTrellisBlockOutputMetal *pOutput, int noBlocks, SDMTrellisMetalPaths paths, const volatile bool *pIsRunning)
{
	// With pIsRunning, the segments given to the GPU that have not finished yet.
	const NSUInteger c_maxSegmentsAhead = 2;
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
	const int blocksPerGroup = 32 / static_cast<int>(paths);
	id<MTLComputePipelineState> pipeline = g_sdmTrellisMetal.run[sdmTrellisMetalPathsIndex(paths)];

	bool res = true;
	bool isStopped = false;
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
			if(pIsRunning != nullptr)
			{
				if(segments.count >= c_maxSegmentsAhead)
				{
					[segments[segments.count - c_maxSegmentsAhead] waitUntilCompleted];
				}
				if(!*pIsRunning)
				{
					isStopped = true;
					break;
				}
			}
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
		[sums waitUntilCompleted];
		[segments.lastObject waitUntilCompleted];

		res = sdmTrellisMetalInputCompleted(pInput) && (sums.status == MTLCommandBufferStatusCompleted);
		pOutput->sumTime = sums.GPUEndTime - sums.GPUStartTime;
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
	res = res && !isStopped;
	if(res)
	{
		memcpy(&pBlock->trellis, &pBlock->lastTrellis, sizeof(SDMTrellisDataMetal));
	}
	return res;
}

//-------------------------------------------------------------------------------------------
// true if the blocks have room in the output and lie as the splices need them.

static bool sdmTrellisMetalCheckOutput(const SDMTrellisBlockDataMetal *pBlock, const SDMTrellisBlockOutputMetal *pOutput, int noBlocks)
{
	if(pOutput == nullptr || noBlocks < 1 || noBlocks > pBlock->noBlocks || pBlock->noBlocks > c_SDMTrellisMetalMaxNoBlocks)
	{
		return false;
	}
	for(int i = 0; i < noBlocks; i++)
	{
		if(pBlock->block[i].start < 0 || pBlock->block[i].to <= pBlock->block[i].start)
		{
			return false;
		}
	}
	return sdmTrellisMetalHasRoom(pBlock, pOutput);
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisMetalFindSplices(SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput, int noBlocks)
{
	id<MTLBuffer> block = sdmTrellisMetalBlockBuffer(pBlock);
	if(block == nil || !sdmTrellisMetalCheckOutput(pBlock, pOutput, noBlocks))
	{
		return false;
	}
	if(noBlocks < 2)
	{
		return true;
	}
	for(int i = 1; i < noBlocks; i++)
	{
		// Both blocks must hold the whole overlap.
		const int from = pBlock->block[i - 1].to - pBlock->overlay;
		if(pBlock->overlay < 1 || from < pBlock->block[i - 1].start || from < pBlock->block[i].start || pBlock->block[i].to < pBlock->block[i - 1].to)
		{
			return false;
		}
	}
	bool res = false;
	@autoreleasepool
	{
		id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
		id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoder];
		[encoder setComputePipelineState:g_sdmTrellisMetal.findSplices];
		[encoder setBuffer:block offset:0 atIndex:0];
		[encoder setBuffer:pOutput->bits offset:0 atIndex:1];
		[encoder setBytes:&pOutput->wordsPerBlock length:sizeof(int) atIndex:2];
		[encoder dispatchThreads:MTLSizeMake(noBlocks - 1, 1, 1) threadsPerThreadgroup:MTLSizeMake(c_sdmTrellisMetalLanes, 1, 1)];
		[encoder endEncoding];
		res = sdmTrellisMetalFinish(cb, "the splice search");
		pOutput->spliceTime = cb.GPUEndTime - cb.GPUStartTime;
	}
	return res;
}

//-------------------------------------------------------------------------------------------
// Packs into pOutput->packed.

static bool sdmTrellisMetalRunPack(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput, int noOutBytes, bool isLSB)
{
	id<MTLBuffer> block = sdmTrellisMetalBlockBuffer(pBlock);
	if(block == nil || noOutBytes < 1 || noOutBytes > ((std::numeric_limits<int>::max)() >> 3) - 4 ||
		!sdmTrellisMetalCheckOutput(pBlock, pOutput, pBlock->noBlocks))
	{
		return false;
	}
	for(int i = 1; i < pBlock->noBlocks; i++)
	{
		// The splice must lie in both blocks, and after the splice before it.
		const int splice = pBlock->block[i - 1].splice;
		const int before = (i > 1) ? pBlock->block[i - 2].splice : 0;
		if(splice < before || splice < pBlock->block[i].start || splice > pBlock->block[i - 1].to || splice > pBlock->block[i].to)
		{
			return false;
		}
	}
	if(pBlock->block[0].start != 0)
	{
		return false;
	}
	bool res = false;
	@autoreleasepool
	{
		const NSUInteger noWords = static_cast<NSUInteger>((noOutBytes + 3) >> 2);
		if(pOutput->packed == nil || pOutput->packed.length < (noWords * sizeof(uint32_t)))
		{
			pOutput->packed = [omegaMetalDevice() newBufferWithLength:(noWords * sizeof(uint32_t)) options:MTLResourceStorageModeShared];
			if(pOutput->packed == nil)
			{
				return false;
			}
		}
		SDMTrellisMetalPackParams params;
		params.noBlocks = pBlock->noBlocks;
		params.wordsPerBlock = pOutput->wordsPerBlock;
		params.isLSB = (isLSB) ? 1 : 0;
		id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
		id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoder];
		[encoder setComputePipelineState:g_sdmTrellisMetal.pack];
		[encoder setBuffer:block offset:0 atIndex:0];
		[encoder setBuffer:pOutput->bits offset:0 atIndex:1];
		[encoder setBuffer:pOutput->packed offset:0 atIndex:2];
		[encoder setBytes:&params length:sizeof(params) atIndex:3];
		[encoder dispatchThreads:MTLSizeMake(noWords, 1, 1) threadsPerThreadgroup:MTLSizeMake(256, 1, 1)];
		[encoder endEncoding];
		res = sdmTrellisMetalFinish(cb, "the packing");
		pOutput->packTime = cb.GPUEndTime - cb.GPUStartTime;
	}
	return res;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisMetalPack(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput, uint8_t *out, int noOutBytes, bool isLSB)
{
	if(out == nullptr || !sdmTrellisMetalRunPack(pBlock, pOutput, noOutBytes, isLSB))
	{
		return false;
	}
	memcpy(out, pOutput->packed.contents, noOutBytes);
	return true;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisMetalPackByBlock(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput, int noDSDBytes, bool isLSB,
	const std::vector<uint8_t *>& outBlocks, int blkSize, uint8_t *cpuOutput)
{
	if(blkSize < 1 || !sdmTrellisMetalRunPack(pBlock, pOutput, noDSDBytes, isLSB))
	{
		return false;
	}
	const uint8_t *packed = static_cast<const uint8_t *>(pOutput->packed.contents);
	if(cpuOutput != nullptr)
	{
		memcpy(cpuOutput, packed, noDSDBytes);
	}
	int64_t pos = 0;
	for(size_t idx = 0; idx < outBlocks.size() && pos < noDSDBytes; idx++, pos += blkSize)
	{
		memcpy(outBlocks[idx], packed + pos, static_cast<size_t>((std::min)(static_cast<int64_t>(blkSize), noDSDBytes - pos)));
	}
	return true;
}

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

void testSDMTrellisMetalSetSegmentSteps(int noSteps)
{
	g_sdmTrellisMetalSegmentSteps = noSteps;
}

//-------------------------------------------------------------------------------------------

double testSDMTrellisMetalRunTime(const SDMTrellisBlockOutputMetal *pOutput)
{
	return (pOutput != nullptr) ? pOutput->runTime : 0.0;
}

//-------------------------------------------------------------------------------------------

double testSDMTrellisMetalOtherTime(const SDMTrellisBlockOutputMetal *pOutput)
{
	return (pOutput != nullptr) ? (pOutput->sumTime + pOutput->spliceTime + pOutput->packTime) : 0.0;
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
		id<MTLComputePipelineState> pipeline = sdmTrellisMetalPipeline(c_names[function], paths);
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
		res = sdmTrellisMetalFinish(cb, c_names[function]);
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

bool testSDMTrellisMetalSpliceFilter(const SDMTrellisSpliceFilterMetal *filter, const float *x, int noSignals, int noSamples, float *z, float *energy)
{
	if(!isSDMTrellisMetalAvailable())
	{
		return false;
	}
	bool res = false;
	@autoreleasepool
	{
		const size_t length = static_cast<size_t>(noSignals) * noSamples * sizeof(float);
		id<MTLBuffer> in = [omegaMetalDevice() newBufferWithBytes:x length:length options:MTLResourceStorageModeShared];
		id<MTLBuffer> states = [omegaMetalDevice() newBufferWithLength:(noSignals * 8 * sizeof(float)) options:MTLResourceStorageModeShared];
		id<MTLBuffer> out = [omegaMetalDevice() newBufferWithLength:length options:MTLResourceStorageModeShared];
		id<MTLCommandBuffer> cb = [omegaMetalQueue() commandBuffer];
		id<MTLComputeCommandEncoder> encoder = [cb computeCommandEncoder];
		[encoder setComputePipelineState:g_sdmTrellisMetal.testSpliceFilter];
		[encoder setBytes:filter length:sizeof(SDMTrellisSpliceFilterMetal) atIndex:0];
		[encoder setBuffer:in offset:0 atIndex:1];
		[encoder setBuffer:states offset:0 atIndex:2];
		[encoder setBuffer:out offset:0 atIndex:3];
		[encoder setBytes:&noSamples length:sizeof(noSamples) atIndex:4];
		[encoder dispatchThreads:MTLSizeMake(noSignals, 1, 1) threadsPerThreadgroup:MTLSizeMake(c_sdmTrellisMetalLanes, 1, 1)];
		[encoder endEncoding];
		res = sdmTrellisMetalFinish(cb, "the splice filter");
		if(res)
		{
			memcpy(z, states.contents, noSignals * 8 * sizeof(float));
			memcpy(energy, out.contents, length);
		}
	}
	return res;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
