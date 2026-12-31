//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISCUDA_H
#define __OMEGA_ENGINE_SDMTRELLISCUDA_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/OmegaCUDACommon.h"
#include "engine/inc/SDMTrellis.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisDataCUDA
{
    // row-major
    float states[2][2 * c_maxNoSDMTrellisPaths][8];
    float cost[2 * c_maxNoSDMTrellisPaths];
    // row-major
    float filterG[8][8];
    // row-major
    float filterA[8][8];
    uint32_t path[2 * c_maxNoSDMTrellisPaths];
    int noCandidates;
    int order;
    int rate;
    float gain;
} SDMTrellisDataCUDA;

//-------------------------------------------------------------------------------------------

constexpr int c_SDMTrellisMaxNoBlocks = 4096;

typedef struct s_SDMTrellisBlockCUDA
{
    /* The sample index position where the trellis starts, this includes the warmup. */
    int start;
    /* The sample index position in the trellis from which the output begins, after warmpup. */
    int from;
    /* The sample index position where the trellis block ends. */
    int to;
    /* The sample index position where this block will be spliced with the next block. [from, to]*/
    int splice;
    /* Minimum energy value at splice position */
    float minEnergy;
} SDMTrellisBlockCUDA;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisSpliceFilterCUDA
{
    float b0Matrix[4][4];
    float b1[4];
    float b2[4];
    float a1[4];
    float a2[4];
    float gramian[8][8];
} SDMTrellisSpliceFilterCUDA;

//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisBlockDataCUDA
{
    /* In the block algorithm the state, path and cost inside trellis is used to initialise
       the first trellis in the block. */
    SDMTrellisDataCUDA trellis;
    /* The state of the last trellis in a given block is written back into lastTrellis.
       via sdmCUDATrellisCarryOverLastTrellisToNextBlock. */
    SDMTrellisDataCUDA lastTrellis;
    /* The preferred number of samples per trellis block. */
    int prefBlockSamples;
    /* The number of overlapping samples in between each block. */
    int overlay;
    /* The number of samples to process before trellis is stable and create output. */
    int warmup;
    /* Array of block partition information */
    SDMTrellisBlockCUDA block[c_SDMTrellisMaxNoBlocks];
    /* Sum of the gained input over [block[i].start, block[i+1].start), filled in on the device
       by kSDMTrellisBlockPartialSums before each run. The first integrator of block b is then
       the sum of partialSum[0..b) rather than a walk over the input from sample 0. */
    double partialSum[c_SDMTrellisMaxNoBlocks];
    /* Number of blocks to be processed = blockDim.x of CUDA run */
    int noBlocks;
    /* Warmup period for the splice filter */
    int preroll;
    /* Splice filter used in splicing blocks togther */
    SDMTrellisSpliceFilterCUDA spliceFilter;
} SDMTrellisBlockDataCUDA;

//-------------------------------------------------------------------------------------------

/* The output is kept separate from the block data */
typedef struct s_SDMTrellisBlockOutputCUDA
{
    /* The number of allocated bytes in each uint8_t array. */
    int allocated;
    uint8_t *data[c_SDMTrellisMaxNoBlocks];
} SDMTrellisBlockOutputCUDA;

//-------------------------------------------------------------------------------------------
// Maximum trellis order supported by the CUDA kernels. (The V2 kernel no longer needs
// dynamic shared memory for the state bins: the V3 Viterbi step keeps the next state in the
// low 26 bits of its sort key, so the cap is a policy limit rather than a memory one.)
const int c_maxSDMTrellisCUDAOrder = 14;

//-------------------------------------------------------------------------------------------

ENGINE_EXPORT void sdmTrellisFreeStatesCUDA(SDMTrellisDataCUDA *states);
ENGINE_EXPORT SDMTrellisDataCUDA *sdmTrellisAllocateCUDA();
ENGINE_EXPORT bool sdmTrellisCopyDataCUDA(SDMTrellisDataCUDA *pSrc, SDMTrellisDataCUDA *pDest);
ENGINE_EXPORT bool initSDMTrellisCUDA(int dsdRate, int order, bool isClans, SDMTrellisDataCUDA *pData);
ENGINE_EXPORT bool initSDMTrellisSpliceFilterCUDA(int rate, int baseFrequency, SDMTrellisSpliceFilterCUDA *filter);
ENGINE_EXPORT bool initSDMTrellisBlockCUDA(int dsdRate, int order, bool isClans, SDMTrellisBlockDataCUDA *pData, int baseFrequency = 44100);

ENGINE_EXPORT bool sdmCUDATrellisRunSingle(SDMTrellisDataCUDA *pTrellis, const float *inSamples, uint8_t *out, int noSamples, bool isLSB, bool isLatencyOutput);

ENGINE_EXPORT bool sdmCUDATrellisRun(SDMTrellisDataCUDA *pTrellis, const float *inSamples, uint8_t *out, int noSamples, bool isLSB, int noTrellisStreams);

/* Blocks per channel for one full wave of the trellis kernel on this GPU (max resident
   blocks per SM x SM count / noChannels); -1 if no CUDA device. Use a multiple of this. */
ENGINE_EXPORT int sdmTrellisCUDAQueryBlockDimensions(int noChannels, bool is32Lane);
ENGINE_EXPORT int sdmTrellisCUDAQueryBlockDimensions_V2(int noChannels, bool is32Lane);

ENGINE_EXPORT int sdmTrellisCUDACalcBlockSize(SDMTrellisBlockDataCUDA *pBTrellis, int noSamples);
ENGINE_EXPORT int sdmTrellisCUDABlockOutputSize(SDMTrellisBlockDataCUDA *pBTrellis, int idx);
ENGINE_EXPORT int sdmTrellisCUDABlockOuputSize(SDMTrellisBlockDataCUDA *pBTrellis);

ENGINE_EXPORT void freeSDMTrellisCUDABlockOutput(SDMTrellisBlockOutputCUDA *pOutput);
ENGINE_EXPORT SDMTrellisBlockOutputCUDA *allocateSDMTrellisCUDABlockOuput(SDMTrellisBlockDataCUDA *pBTrellis, bool isDevice);
ENGINE_EXPORT bool copySDMTrellisCUDABlockOutput(SDMTrellisBlockOutputCUDA *src, SDMTrellisBlockOutputCUDA *dest, int noBlocks);
ENGINE_EXPORT bool reallocIfRequiredSDMTrellisCUDABlockOuput(SDMTrellisBlockDataCUDA *pBTrellis, SDMTrellisBlockOutputCUDA *pOutput);

ENGINE_EXPORT void freeSDMTrellisCUDABlockData(SDMTrellisBlockDataCUDA *pBTrellis);
ENGINE_EXPORT SDMTrellisBlockDataCUDA *allocateSDMTrellisCUDABlockData();
ENGINE_EXPORT void copySDMTrellisCUDABlockData(const SDMTrellisBlockDataCUDA *src, SDMTrellisBlockDataCUDA *dest);

ENGINE_EXPORT bool sdmTrellisCUDAFindSplices(SDMTrellisBlockDataCUDA *pBlock, SDMTrellisBlockOutputCUDA *pOutput, int noBlocks);

ENGINE_EXPORT bool sdmTrellisCUDAPack(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pOutput,
    uint8_t *out, int noOutSamples, bool isLSB);

ENGINE_EXPORT bool sdmTrellisCUDAPackByBlock(const SDMTrellisBlockDataCUDA *pBlock, const SDMTrellisBlockOutputCUDA *pOutput,
    uint8_t *outGPU, const int noDSDBytes, bool isLSB,
    std::vector<uint8_t *>& outBlocks, const int blkSize, uint8_t *cpuOutput);

ENGINE_EXPORT bool runSDMTrellis(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput, int noBlocks, bool is32Lane);
ENGINE_EXPORT bool runSDMTrellis_V2(SDMTrellisBlockDataCUDA *pBlock,  const float *in, SDMTrellisBlockOutputCUDA *pOutput, int noBlocks, bool is32Lane);

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

ENGINE_EXPORT void testSDMTrellisCalcStateAndCostCUDATF32(SDMTrellisDataCUDA *pTrellis, float xSample);
ENGINE_EXPORT void testSDMTrellisCalcStateAndCostCUDAFP32(SDMTrellisDataCUDA *pTrellis, float xSample, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisRankSortCosts(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisRankSortCostsWithBlanks(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisRankSortPath(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisMinIndex(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisPruneStatePairs(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisFindNoCandidates(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisViterbiStep(SDMTrellisDataCUDA *pTrellis, bool is32Lane);
ENGINE_EXPORT void testSDMTrellisIntegratorInvariant(SDMTrellisDataCUDA *pTrellis);
ENGINE_EXPORT double *testSDMTrellisFirstIntegrator(SDMTrellisBlockDataCUDA *pTrellis, const float *pcm, int noSamples, int noBlocks, bool is32Lane);
ENGINE_EXPORT bool testSDMTrellisSpliceFilterCUDA(const SDMTrellisSpliceFilterCUDA *filterCPU, const float **pcmCPU, 
    int noSamples, float *zCPU);
ENGINE_EXPORT bool testSDMTrellisSpliceEnergyCUDA(const SDMTrellisSpliceFilterCUDA *filterCPU, const float **pcmCPU,
	int noSamples, float *eCPU);
ENGINE_EXPORT bool testSMDTrellisRankSortCosts_V2_32Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *indices);
ENGINE_EXPORT bool testSDMTrellisPruneStatePairs_V2(SDMTrellisDataCUDA *pTrellis, int order);
ENGINE_EXPORT bool testSDMTrellisViterbiStep_V2(SDMTrellisDataCUDA *pTrellis, int order);
ENGINE_EXPORT bool testSDMTrellisViterbiStep_V3(SDMTrellisDataCUDA *pTrellis, uint32_t *indices);
// 64-thread V3 step; indices, when not null, receives all 64 entries of the sorted index list.
ENGINE_EXPORT bool testSDMTrellisViterbiStep_V3_64Lane(SDMTrellisDataCUDA *pTrellis, uint32_t *indices);
// Sorts noSets independent sets of 32 (is32Lane) or 64 keys in place, one set per CUDA block.
ENGINE_EXPORT bool testSDMTrellisBitonicSort(uint64_t *keys, int noSets, bool is32Lane);

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
