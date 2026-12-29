//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISMETAL_H
#define __OMEGA_ENGINE_SDMTRELLISMETAL_H
//-------------------------------------------------------------------------------------------
// The block Viterbi trellis sigma-delta modulator on the GPU with Metal: the V2 block
// trellis of SDMTrellisCUDA.h, for macOS. PCM at the DSD rate in, packed DSD bytes out.
//
// The order of calls is that of the CUDA version: initSDMTrellisBlockMetal,
// sdmTrellisMetalCalcBlockSize, runSDMTrellisMetal, sdmTrellisMetalFindSplices and
// sdmTrellisMetalPack. It differs in:
//   - Memory is shared by the CPU and the GPU. The pointer that
//     allocateSDMTrellisMetalBlockData returns can be read and written directly between
//     runs, so there are no functions to copy the block data.
//   - The input and the output of the trellis are opaque handles. The output holds 1 bit
//     per DSD sample rather than 1 byte.
//   - It needs an Apple GPU of family 7 (M1) or later. Without one
//     isSDMTrellisMetalAvailable() is false and every allocate function returns nullptr, so
//     that a caller can use the CPU.
//
// This header is also included by the shaders, which see only the structures.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_MACOSX)

#if !defined(__METAL_VERSION__)
#include <cstddef>
#include <cstdint>
#include <vector>

#include "engine/inc/EngineDLL.h"
#include "engine/inc/FIRConvolutionAddOverlapMetal.h"
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

#if defined(__METAL_VERSION__)
#define OMEGA_METAL_CONSTANT constant
#else
#define OMEGA_METAL_CONSTANT constexpr
#endif

OMEGA_METAL_CONSTANT int c_SDMTrellisMetalMaxNoPaths = 32;
OMEGA_METAL_CONSTANT int c_SDMTrellisMetalMaxNoBlocks = 4096;
OMEGA_METAL_CONSTANT int c_minSDMTrellisMetalOrder = 4;
// The trellis keeps a table of 2^order bytes per block in threadgroup memory (32 KB).
OMEGA_METAL_CONSTANT int c_maxSDMTrellisMetalOrder = 13;

//-------------------------------------------------------------------------------------------
// The number of paths kept per trellis: the two quality settings of the CUDA (32 and 64
// lanes) and SIMD (Paths) versions.

typedef enum
{
	e_sdmMetalPathsLow = 16,
	e_sdmMetalPathsHigh = 32
} SDMTrellisMetalPaths;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisDataMetal
{
	// The survivors of the last step: [path][loop filter state].
	float states[c_SDMTrellisMetalMaxNoPaths][8];
	float cost[c_SDMTrellisMetalMaxNoPaths];
	uint32_t path[c_SDMTrellisMetalMaxNoPaths];
	// The loop filter: the feed forward coefficients, and the resonators g[0], g[2], g[4], g[6].
	float filterA[8];
	float filterG[4];
	int noCandidates;
	int order;
	int rate;
	float gain;
} SDMTrellisDataMetal;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisBlockMetal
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
} SDMTrellisBlockMetal;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisSpliceFilterMetal
{
	/* 4 biquad sections in series, transposed direct form II. */
	float b0[4];
	float b1[4];
	float b2[4];
	float a1[4];
	float a2[4];
	float gramian[8][8];
} SDMTrellisSpliceFilterMetal;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisBlockDataMetal
{
	/* The trellis that block 0 continues from. */
	SDMTrellisDataMetal trellis;
	/* The trellis at the end of the last block. runSDMTrellisMetal copies it to trellis, so
	   that the next run continues from it. */
	SDMTrellisDataMetal lastTrellis;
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
	SDMTrellisBlockMetal block[c_SDMTrellisMetalMaxNoBlocks];
	/* Sum of the gained input over [block[i].start, block[i + 1].start), modulo 4, in fixed
	   point with 62 fraction bits. Filled in by the GPU at the start of each run. */
	int64_t partialSum[c_SDMTrellisMetalMaxNoBlocks];
	/* Splice filter used in splicing blocks together. */
	SDMTrellisSpliceFilterMetal spliceFilter;
} SDMTrellisBlockDataMetal;

//-------------------------------------------------------------------------------------------
#if !defined(__METAL_VERSION__)
//-------------------------------------------------------------------------------------------

/* The input of the trellis: PCM samples at the DSD rate, in GPU memory. */
typedef struct s_SDMTrellisInputMetal SDMTrellisInputMetal;

/* The output of the trellis: the bits of every block, warmup and overlap included. */
typedef struct s_SDMTrellisBlockOutputMetal SDMTrellisBlockOutputMetal;

//-------------------------------------------------------------------------------------------

/* True on a machine with an Apple GPU that can run the kernels. */
ENGINE_EXPORT bool isSDMTrellisMetalAvailable();

/* false for an order outside 4 to 13 or a rate without a filter. */
ENGINE_EXPORT bool initSDMTrellisMetal(int dsdRate, int order, bool isClans, SDMTrellisDataMetal *pData);
ENGINE_EXPORT bool initSDMTrellisSpliceFilterMetal(int rate, int baseFrequency, SDMTrellisSpliceFilterMetal *filter);
ENGINE_EXPORT bool initSDMTrellisBlockMetal(int dsdRate, int order, bool isClans, SDMTrellisBlockDataMetal *pData, int baseFrequency = 44100);

/* Divide noSamples into blocks of about prefBlockSamples. Returns the number of blocks, -1 if
   there is nothing to divide. */
ENGINE_EXPORT int sdmTrellisMetalCalcBlockSize(SDMTrellisBlockDataMetal *pBlock, int noSamples);
ENGINE_EXPORT int sdmTrellisMetalBlockOutputSize(const SDMTrellisBlockDataMetal *pBlock, int idx);

/* The number of blocks per channel that fills the GPU: with more of them it does not get through
   noticeably more samples in the same time. -1 without a GPU or without channels. */
ENGINE_EXPORT int sdmTrellisMetalQueryBlockDimensions(int noChannels, SDMTrellisMetalPaths paths);

/* The memory in bytes that Metal recommends this program not to exceed on the GPU, 0 without one. */
ENGINE_EXPORT size_t sdmTrellisMetalRecommendedMemory();

/* See SDMTrellis::integratorInvariant. */
ENGINE_EXPORT double sdmTrellisMetalIntegratorInvariant(const SDMTrellisDataMetal *pData);

/* Block data in memory shared with the GPU, set to zero. The functions that run kernels take
   only block data from here. */
ENGINE_EXPORT SDMTrellisBlockDataMetal *allocateSDMTrellisMetalBlockData();
ENGINE_EXPORT void freeSDMTrellisMetalBlockData(SDMTrellisBlockDataMetal *pBlock);

ENGINE_EXPORT SDMTrellisInputMetal *allocateSDMTrellisMetalInput(size_t noSamples);
ENGINE_EXPORT void freeSDMTrellisMetalInput(SDMTrellisInputMetal *pInput);
ENGINE_EXPORT size_t sdmTrellisMetalInputSize(const SDMTrellisInputMetal *pInput);
/* Copy samples from host memory to position offset of the input. */
ENGINE_EXPORT bool sdmTrellisMetalCopyToInput(SDMTrellisInputMetal *pInput, const float *in, size_t offset, size_t noSamples);
/* Copy the first noSamples samples of the output of a Metal FIR filter. It does not wait for the
   filter; the next run into which the samples go fails if the filter did. The filter can be run
   again straight away. */
ENGINE_EXPORT bool sdmTrellisMetalCopyFIRToInput(SDMTrellisInputMetal *pInput, const FIRConvMetalBuffer *in, size_t offset, size_t noSamples);

/* Wait for what has been copied to the input. false if it is not good, because a copy or a FIR
   filter failed. runSDMTrellisMetal checks it too, but can only say that something failed: after
   this function said true, the same input can be used for another try. */
ENGINE_EXPORT bool sdmTrellisMetalWaitForInput(const SDMTrellisInputMetal *pInput);

/* Room for the output of every block of pBlock, which must have been divided into blocks. */
ENGINE_EXPORT SDMTrellisBlockOutputMetal *allocateSDMTrellisMetalBlockOutput(const SDMTrellisBlockDataMetal *pBlock);
ENGINE_EXPORT void freeSDMTrellisMetalBlockOutput(SDMTrellisBlockOutputMetal *pOutput);
/* Make the output larger if the blocks need more. What it holds is then lost. */
ENGINE_EXPORT bool reallocIfRequiredSDMTrellisMetalBlockOutput(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput);

/* The bits of one block: sample k counted from block[blk].start is bit (k & 31) of word (k >> 5).
   nullptr for a block that there is no room for. */
ENGINE_EXPORT uint32_t *sdmTrellisMetalOutputWords(SDMTrellisBlockOutputMetal *pOutput, int blk);
ENGINE_EXPORT int sdmTrellisMetalOutputBit(SDMTrellisBlockOutputMetal *pOutput, int blk, int k);

/* Run the trellis over the first noBlocks blocks, and wait for it. Block 0 continues from
   pBlock->trellis, which holds the state at the end of the last block afterwards.
   If pIsRunning is given and another thread sets it to false, the run ends early (within about
   0.1 seconds) and returns false, with pBlock->trellis as it was. */
ENGINE_EXPORT bool runSDMTrellisMetal(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput,
	SDMTrellisBlockOutputMetal *pOutput, int noBlocks, SDMTrellisMetalPaths paths, const volatile bool *pIsRunning = nullptr);

/* Find where to go from each block to the next one: block[i].splice and block[i].minEnergy of all
   blocks but the last. */
ENGINE_EXPORT bool sdmTrellisMetalFindSplices(SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput, int noBlocks);

/* Join the pBlock->noBlocks blocks at their splices and write noOutBytes bytes of 8 samples each,
   the first sample in bit 0 (isLSB) or in bit 7. Bits after the last sample are 0. */
ENGINE_EXPORT bool sdmTrellisMetalPack(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput,
	uint8_t *out, int noOutBytes, bool isLSB);

/* As sdmTrellisMetalPack, into consecutive blocks of blkSize bytes, the last of which may be short,
   and into cpuOutput as a whole if that is not nullptr. */
ENGINE_EXPORT bool sdmTrellisMetalPackByBlock(const SDMTrellisBlockDataMetal *pBlock, SDMTrellisBlockOutputMetal *pOutput,
	int noDSDBytes, bool isLSB, const std::vector<uint8_t *>& outBlocks, int blkSize, uint8_t *cpuOutput);

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

/* The number of steps per command buffer. 0, the default, picks it from the number of blocks. */
ENGINE_EXPORT void testSDMTrellisMetalSetSegmentSteps(int noSteps);

/* The seconds the GPU spent in the trellis kernel in the last run into this output. */
ENGINE_EXPORT double testSDMTrellisMetalRunTime(const SDMTrellisBlockOutputMetal *pOutput);
/* The seconds it spent in the last partial sums, splice search and packing together. */
ENGINE_EXPORT double testSDMTrellisMetalOtherTime(const SDMTrellisBlockOutputMetal *pOutput);

/* The functions of the trellis step one at a time, see SDMTrellisMetalCommon.h. */
typedef enum
{
	e_sdmMetalTestStateAndCost = 0,
	e_sdmMetalTestLowestCost,
	e_sdmMetalTestDuplicates,
	e_sdmMetalTestRank,
	e_sdmMetalTestViterbiStep,
	e_sdmMetalTestNoFunctions
} SDMTrellisMetalTestFunction;

struct s_SDMTrellisMetalTestCase;
struct s_SDMTrellisMetalTestResult;

ENGINE_EXPORT bool testSDMTrellisMetalStep(SDMTrellisMetalTestFunction function, SDMTrellisMetalPaths paths,
	const SDMTrellisDataMetal *pTrellis, const struct s_SDMTrellisMetalTestCase *cases,
	struct s_SDMTrellisMetalTestResult *results, int noCases);

/* Fills in pBlock->partialSum for the first noBlocks blocks. */
ENGINE_EXPORT bool testSDMTrellisMetalPartialSums(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput, int noBlocks);
/* The first integrator of every block as its trellis would start with it. Entry 0 is that of
   trellis, which block 0 continues from. */
ENGINE_EXPORT bool testSDMTrellisMetalFirstIntegrator(SDMTrellisBlockDataMetal *pBlock, const SDMTrellisInputMetal *pInput, int noBlocks, float *integrator);

/* The splice filter over noSignals signals of noSamples samples, one after the other in x: the state
   after the last sample (8 values per signal) and the energy after every sample. */
ENGINE_EXPORT bool testSDMTrellisMetalSpliceFilter(const SDMTrellisSpliceFilterMetal *filter, const float *x, int noSignals,
	int noSamples, float *z, float *energy);

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
