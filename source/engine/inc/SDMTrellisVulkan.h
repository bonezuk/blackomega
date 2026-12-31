//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISVULKAN_H
#define __OMEGA_ENGINE_SDMTRELLISVULKAN_H
//-------------------------------------------------------------------------------------------
// The block Viterbi trellis sigma-delta modulator on the GPU with Vulkan: the V2 block trellis of
// SDMTrellisCUDA.h, for GPUs without CUDA. PCM at the DSD rate in, packed DSD bytes out.
//
// The functions are those of SDMTrellisMetal.h. The order of calls is that of the CUDA version:
// initSDMTrellisBlockVulkan, sdmTrellisVulkanCalcBlockSize, runSDMTrellisVulkan,
// sdmTrellisVulkanFindSplices and sdmTrellisVulkanPack. It differs from CUDA in:
//   - The pointer that allocateSDMTrellisVulkanBlockData returns is ordinary memory, which can be
//     read and written between runs. The functions copy it to the GPU and back.
//   - The input and the output of the trellis are opaque handles. The output holds 1 bit
//     per DSD sample rather than 1 byte.
//   - It needs what the Vulkan FIR filters need, and 8 and 16 bit integers. Without a suitable
//     GPU isSDMTrellisVulkanAvailable() is false and every allocate function returns nullptr, so
//     that a caller can use the CPU.
//
// The structures of the block data are repeated in resource/vulkan/sdmCommon.glsl: a change here
// needs the same change there.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include <cstddef>
#include <cstdint>
#include <vector>

#include "engine/inc/EngineDLL.h"
#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

constexpr int c_SDMTrellisVulkanMaxNoPaths = 32;
constexpr int c_SDMTrellisVulkanMaxNoBlocks = 4096;
constexpr int c_minSDMTrellisVulkanOrder = 4;
// The trellis keeps a table of 2^order bytes per block in shared memory.
constexpr int c_maxSDMTrellisVulkanOrder = 13;

//-------------------------------------------------------------------------------------------
// The number of paths kept per trellis: the two quality settings of the CUDA (32 and 64
// lanes) and SIMD (Paths) versions.

typedef enum
{
	e_sdmVulkanPathsLow = 16,
	e_sdmVulkanPathsHigh = 32
} SDMTrellisVulkanPaths;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisDataVulkan
{
	// The survivors of the last step: [path][loop filter state].
	float states[c_SDMTrellisVulkanMaxNoPaths][8];
	float cost[c_SDMTrellisVulkanMaxNoPaths];
	uint32_t path[c_SDMTrellisVulkanMaxNoPaths];
	// The loop filter: the feed forward coefficients, and the resonators g[0], g[2], g[4], g[6].
	float filterA[8];
	float filterG[4];
	int noCandidates;
	int order;
	int rate;
	float gain;
} SDMTrellisDataVulkan;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisBlockVulkan
{
	/* The sample index position where the trellis starts, this includes the warmup. */
	int start;
	/* The sample index position in the trellis from which the output begins, after warmup. */
	int from;
	/* The sample index position where the trellis block ends. */
	int to;
	/* The sample index position where this block is spliced with the next block. [from, to) */
	int splice;
	/* Minimum energy value at the splice position. */
	float minEnergy;
} SDMTrellisBlockVulkan;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisSpliceFilterVulkan
{
	/* 4 biquad sections in series, transposed direct form II. */
	float b0[4];
	float b1[4];
	float b2[4];
	float a1[4];
	float a2[4];
	float gramian[8][8];
} SDMTrellisSpliceFilterVulkan;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisBlockDataVulkan
{
	/* The trellis that block 0 continues from. */
	SDMTrellisDataVulkan trellis;
	/* The trellis at the end of the last block. runSDMTrellisVulkan copies it to trellis, so
	   that the next run continues from it. */
	SDMTrellisDataVulkan lastTrellis;
	/* The preferred number of samples per trellis block. */
	int prefBlockSamples;
	/* The number of overlapping samples in between each block. */
	int overlay;
	/* The number of samples to process before the trellis is stable and creates output. */
	int warmup;
	/* Warmup period for the splice filter. */
	int preroll;
	/* Number of blocks in use. */
	int noBlocks;
	/* Block partition. */
	SDMTrellisBlockVulkan block[c_SDMTrellisVulkanMaxNoBlocks];
	/* Sum of the gained input over [block[i].start, block[i + 1].start), modulo 4, in fixed
	   point with 62 fraction bits. Filled in by the GPU at the start of each run. */
	int64_t partialSum[c_SDMTrellisVulkanMaxNoBlocks];
	/* Splice filter used in splicing blocks together. */
	SDMTrellisSpliceFilterVulkan spliceFilter;
} SDMTrellisBlockDataVulkan;

//-------------------------------------------------------------------------------------------

/* The input of the trellis: PCM samples at the DSD rate, in GPU memory. */
typedef struct s_SDMTrellisInputVulkan SDMTrellisInputVulkan;

/* The output of the trellis: the bits of every block, warmup and overlap included. */
typedef struct s_SDMTrellisBlockOutputVulkan SDMTrellisBlockOutputVulkan;

//-------------------------------------------------------------------------------------------

/* True on a machine with a GPU that can run the shaders. */
ENGINE_EXPORT bool isSDMTrellisVulkanAvailable();

/* false for an order outside 4 to 13 or a rate without a filter. */
ENGINE_EXPORT bool initSDMTrellisVulkan(int dsdRate, int order, bool isClans, SDMTrellisDataVulkan *pData);
ENGINE_EXPORT bool initSDMTrellisSpliceFilterVulkan(int rate, int baseFrequency, SDMTrellisSpliceFilterVulkan *filter);
ENGINE_EXPORT bool initSDMTrellisBlockVulkan(int dsdRate, int order, bool isClans, SDMTrellisBlockDataVulkan *pData, int baseFrequency = 44100);

/* Divide noSamples into blocks of about prefBlockSamples. Returns the number of blocks, -1 if
   there is nothing to divide. */
ENGINE_EXPORT int sdmTrellisVulkanCalcBlockSize(SDMTrellisBlockDataVulkan *pBlock, int noSamples);
ENGINE_EXPORT int sdmTrellisVulkanBlockOutputSize(const SDMTrellisBlockDataVulkan *pBlock, int idx);

/* The number of blocks per channel that fills the GPU: with more of them it does not get through
   noticeably more samples in the same time. -1 without a GPU or without channels. */
ENGINE_EXPORT int sdmTrellisVulkanQueryBlockDimensions(int noChannels, SDMTrellisVulkanPaths paths);

/* The memory in bytes of the GPU that is free for this program, 0 without one. */
ENGINE_EXPORT size_t sdmTrellisVulkanRecommendedMemory();

/* See SDMTrellis::integratorInvariant. */
ENGINE_EXPORT double sdmTrellisVulkanIntegratorInvariant(const SDMTrellisDataVulkan *pData);

/* Block data, set to zero. The functions that run shaders take only block data from here. */
ENGINE_EXPORT SDMTrellisBlockDataVulkan *allocateSDMTrellisVulkanBlockData();
ENGINE_EXPORT void freeSDMTrellisVulkanBlockData(SDMTrellisBlockDataVulkan *pBlock);

ENGINE_EXPORT SDMTrellisInputVulkan *allocateSDMTrellisVulkanInput(size_t noSamples);
ENGINE_EXPORT void freeSDMTrellisVulkanInput(SDMTrellisInputVulkan *pInput);
ENGINE_EXPORT size_t sdmTrellisVulkanInputSize(const SDMTrellisInputVulkan *pInput);
/* Copy samples from host memory to position offset of the input. */
ENGINE_EXPORT bool sdmTrellisVulkanCopyToInput(SDMTrellisInputVulkan *pInput, const float *in, size_t offset, size_t noSamples);
/* Copy the first noSamples samples of the output of a Vulkan FIR filter. It does not wait for the
   filter; the next run into which the samples go fails if the filter did. The filter can be run
   again straight away. */
ENGINE_EXPORT bool sdmTrellisVulkanCopyFIRToInput(SDMTrellisInputVulkan *pInput, const FIRConvVulkanBuffer *in, size_t offset, size_t noSamples);

/* Wait for what has been copied to the input. false if it is not good, because a copy or a FIR
   filter failed. runSDMTrellisVulkan checks it too, but can only say that something failed: after
   this function said true, the same input can be used for another try. */
ENGINE_EXPORT bool sdmTrellisVulkanWaitForInput(const SDMTrellisInputVulkan *pInput);

/* Room for the output of every block of pBlock, which must have been divided into blocks. */
ENGINE_EXPORT SDMTrellisBlockOutputVulkan *allocateSDMTrellisVulkanBlockOutput(const SDMTrellisBlockDataVulkan *pBlock);
ENGINE_EXPORT void freeSDMTrellisVulkanBlockOutput(SDMTrellisBlockOutputVulkan *pOutput);
/* Make the output larger if the blocks need more. What it holds is then lost. */
ENGINE_EXPORT bool reallocIfRequiredSDMTrellisVulkanBlockOutput(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput);

/* Run the trellis over the first noBlocks blocks, and wait for it. Block 0 continues from
   pBlock->trellis, which holds the state at the end of the last block afterwards.
   If pIsRunning is given and another thread sets it to false, the run ends early (within about
   0.1 seconds) and returns false, with pBlock->trellis as it was. */
ENGINE_EXPORT bool runSDMTrellisVulkan(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput,
	SDMTrellisBlockOutputVulkan *pOutput, int noBlocks, SDMTrellisVulkanPaths paths, const volatile bool *pIsRunning = nullptr);

/* Find where to go from each block to the next one: block[i].splice and block[i].minEnergy of all
   blocks but the last. */
ENGINE_EXPORT bool sdmTrellisVulkanFindSplices(SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput, int noBlocks);

/* Join the pBlock->noBlocks blocks at their splices and write noOutBytes bytes of 8 samples each,
   the first sample in bit 0 (isLSB) or in bit 7. Bits after the last sample are 0. */
ENGINE_EXPORT bool sdmTrellisVulkanPack(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput,
	uint8_t *out, int noOutBytes, bool isLSB);

/* As sdmTrellisVulkanPack, into consecutive blocks of blkSize bytes, the last of which may be short,
   and into cpuOutput as a whole if that is not nullptr. */
ENGINE_EXPORT bool sdmTrellisVulkanPackByBlock(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput,
	int noDSDBytes, bool isLSB, const std::vector<uint8_t *>& outBlocks, int blkSize, uint8_t *cpuOutput);

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

/* The bits of all blocks, copied from the GPU: *pWordsPerBlock words for each block one after the
   other. Sample k counted from block[blk].start is bit (k & 31) of word (k >> 5) of the block. */
ENGINE_EXPORT std::vector<uint32_t> testSDMTrellisVulkanOutputWords(const SDMTrellisBlockOutputVulkan *pOutput, int *pWordsPerBlock);
/* And back: words must have the size that the function above returns. */
ENGINE_EXPORT bool testSDMTrellisVulkanSetOutputWords(SDMTrellisBlockOutputVulkan *pOutput, const std::vector<uint32_t>& words);

/* The number of steps per command buffer. 0, the default, picks it from the number of blocks. */
ENGINE_EXPORT void testSDMTrellisVulkanSetSegmentSteps(int noSteps);

/* The seconds that the GPU spent in the last run into this output, 0 if it cannot tell. */
typedef struct s_SDMTrellisVulkanTimes
{
	double sums;
	double trellis;
	double splices;
	double pack;
} SDMTrellisVulkanTimes;

ENGINE_EXPORT SDMTrellisVulkanTimes testSDMTrellisVulkanTimes(const SDMTrellisBlockOutputVulkan *pOutput);

/* The functions of the trellis step one at a time, see SDMTrellisVulkanCommon.h. */
typedef enum
{
	e_sdmVulkanTestStateAndCost = 0,
	e_sdmVulkanTestLowestCost,
	e_sdmVulkanTestDuplicates,
	e_sdmVulkanTestRank,
	e_sdmVulkanTestViterbiStep,
	e_sdmVulkanTestNoFunctions
} SDMTrellisVulkanTestFunction;

struct s_SDMTrellisVulkanTestCase;
struct s_SDMTrellisVulkanTestResult;

ENGINE_EXPORT bool testSDMTrellisVulkanStep(SDMTrellisVulkanTestFunction function, SDMTrellisVulkanPaths paths,
	const SDMTrellisDataVulkan *pTrellis, const struct s_SDMTrellisVulkanTestCase *cases,
	struct s_SDMTrellisVulkanTestResult *results, int noCases);

/* Fills in pBlock->partialSum for the first noBlocks blocks. */
ENGINE_EXPORT bool testSDMTrellisVulkanPartialSums(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput, int noBlocks);
/* The first integrator of every block as its trellis would start with it. Entry 0 is that of
   trellis, which block 0 continues from. */
ENGINE_EXPORT bool testSDMTrellisVulkanFirstIntegrator(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput, int noBlocks, float *integrator);

/* The splice filter over noSignals signals of noSamples samples, one after the other in x: the state
   after the last sample (8 values per signal) and the energy after every sample. */
ENGINE_EXPORT bool testSDMTrellisVulkanSpliceFilter(const SDMTrellisSpliceFilterVulkan *filter, const float *x, int noSignals,
	int noSamples, float *z, float *energy);

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
