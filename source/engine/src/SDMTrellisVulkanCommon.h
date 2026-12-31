//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISVULKANCOMMON_H
#define __OMEGA_ENGINE_SDMTRELLISVULKANCOMMON_H
//-------------------------------------------------------------------------------------------
// The constants of the trellis shaders, and the input and output of the one for unit tests. For
// SDMTrellisVulkan.cxx and SDMTrellisVulkanTest.cxx. Each is repeated in the shader that uses it.
//-------------------------------------------------------------------------------------------

#include "engine/inc/SDMTrellisVulkan.h"

#if defined(OMEGA_VULKAN)

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

// SDMSumParams in sdmCommon.glsl
typedef struct s_SDMTrellisVulkanSumParams
{
	/* integratorInvariant of the trellis that block 0 continues from, modulo 4, in fixed point
	   with 62 fraction bits. */
	int64_t integrator;
	float gain;
	int noBlocks;
} SDMTrellisVulkanSumParams;

// SDMStepParams in sdmCommon.glsl: the loop filter as the trellis step uses it
typedef struct s_SDMTrellisVulkanStepParams
{
	float a[8];
	float g[4];
} SDMTrellisVulkanStepParams;

// sdmRun.comp
typedef struct s_SDMTrellisVulkanRunParams
{
	SDMTrellisVulkanSumParams sum;
	SDMTrellisVulkanStepParams step;
	/* The steps of this segment, counted from the start of each block. */
	int segmentStart;
	int segmentSteps;
	/* The distance between the output of one block and the next, in 32 bit words. */
	int wordsPerBlock;
	int unused;
} SDMTrellisVulkanRunParams;

// The size of SDMSavedPath in sdmRun.comp: one path of a trellis between two segments
constexpr size_t c_sdmTrellisVulkanSavedPathSize = 48;

// sdmPack.comp
typedef struct s_SDMTrellisVulkanPackParams
{
	int noBlocks;
	int wordsPerBlock;
	int isLSB;
	int noWords;
} SDMTrellisVulkanPackParams;

//-------------------------------------------------------------------------------------------
// sdmTestStep.comp. Candidate 2 * i + b is path i followed by bit b.
//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisVulkanTestParams
{
	SDMTrellisVulkanStepParams step;
	int noCases;
} SDMTrellisVulkanTestParams;

typedef struct s_SDMTrellisVulkanTestCase
{
	int noCandidates;
	float x;
	uint32_t path[32];
	float cost[64];
	float states[32][8];
	/* For the ranking: the candidates that take part. */
	uint32_t isLive[64];
} SDMTrellisVulkanTestCase;

typedef struct s_SDMTrellisVulkanTestResult
{
	int noCandidates;
	uint32_t outputBit;
	float lowest;
	uint32_t path[32];
	float cost[64];
	float states[32][8];
	/* Duplicate or not, or the rank, of each candidate. */
	uint32_t value[64];
} SDMTrellisVulkanTestResult;

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
