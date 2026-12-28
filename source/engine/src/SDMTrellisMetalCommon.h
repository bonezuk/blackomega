//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISMETALCOMMON_H
#define __OMEGA_ENGINE_SDMTRELLISMETALCOMMON_H
//-------------------------------------------------------------------------------------------
// Shared by SDMTrellisMetal.mm and the .metal files: the parameters of the kernels, and for
// the .metal files the functions that more than one kernel uses. The pipeline kernels are in
// SDMTrellisMetal.metal. SDMTrellisMetalTest.metal runs the functions one at a time for the
// unit tests.
//-------------------------------------------------------------------------------------------

#if defined(__METAL_VERSION__)
#include <metal_stdlib>
#endif

#include "engine/inc/SDMTrellisMetal.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisMetalSumParams
{
	/* integratorInvariant of the trellis that block 0 continues from, modulo 4, in fixed point
	   with 62 fraction bits. */
	int64_t invariant;
	float gain;
	int noBlocks;
} SDMTrellisMetalSumParams;

/* The loop filter as the trellis step uses it. */
typedef struct s_SDMTrellisMetalStepParams
{
	float a[8];
	float g[4];
	int order;
} SDMTrellisMetalStepParams;

typedef struct s_SDMTrellisMetalRunParams
{
	SDMTrellisMetalSumParams sum;
	SDMTrellisMetalStepParams step;
	/* The steps of this segment, counted from the start of each block. */
	int segmentStart;
	int segmentSteps;
	/* The distance between the output of one block and the next, in 32 bit words. */
	int wordsPerBlock;
} SDMTrellisMetalRunParams;

/* One path of a trellis between two segments. */
typedef struct s_SDMTrellisMetalSavedPath
{
	float states[8];
	float cost;
	uint32_t path;
	uint32_t isUsed;
	uint32_t unused;
} SDMTrellisMetalSavedPath;

typedef struct s_SDMTrellisMetalPackParams
{
	int noBlocks;
	int wordsPerBlock;
	int isLSB;
} SDMTrellisMetalPackParams;

//-------------------------------------------------------------------------------------------
// The input and the output of the test kernels. Candidate 2 * i + b is path i followed by bit b.
//-------------------------------------------------------------------------------------------

typedef struct s_SDMTrellisMetalTestCase
{
	int noCandidates;
	float x;
	uint32_t path[32];
	float cost[64];
	float states[32][8];
	/* For the ranking: the candidates that take part. */
	uint32_t isLive[64];
} SDMTrellisMetalTestCase;

typedef struct s_SDMTrellisMetalTestResult
{
	int noCandidates;
	uint32_t outputBit;
	float lowest;
	uint32_t path[32];
	float cost[64];
	float states[32][8];
	/* Duplicate or not, or the rank, of each candidate. */
	uint32_t value[64];
} SDMTrellisMetalTestResult;

//-------------------------------------------------------------------------------------------
#if defined(__METAL_VERSION__)
//-------------------------------------------------------------------------------------------
// x * gain in fixed point with 62 fraction bits, modulo 4. The product of two floats has at
// most 48 significant bits, so it is exact but for what lies below 2^-62. Sums of these wrap
// on purpose: the first integrator is only needed modulo 2.
//-------------------------------------------------------------------------------------------

static inline ulong sdmTrellisFixedPoint(float x, float gain)
{
	const uint a = as_type<uint>(x);
	const uint b = as_type<uint>(gain);
	const int expA = (int)((a >> 23) & 0xff);
	const int expB = (int)((b >> 23) & 0xff);
	if(expA == 0 || expB == 0)
	{
		// Zero, or too small to matter.
		return 0;
	}
	const ulong mantissa = (ulong)((a & 0x7fffff) | 0x800000) * (ulong)((b & 0x7fffff) | 0x800000);
	// value = mantissa * 2^(expA - 150) * 2^(expB - 150)
	const int shift = expA + expB - 300 + 62;
	ulong v = 0;
	if(shift >= 0)
	{
		v = (shift < 64) ? (mantissa << shift) : 0;
	}
	else if(shift > -64)
	{
		v = mantissa >> (-shift);
	}
	return ((a ^ b) >> 31) ? (0ul - v) : v;
}

//-------------------------------------------------------------------------------------------
// The first integrator of a block after the first one, from the sum of the input before it:
//     J(start) = J0 + sum(x[0..start-1]) - start   (mod 2), in [-1, 1)
// See SDMTrellisBlock::calcFirstIntegrator. Call with all 32 lanes of a SIMD-group; they
// share the work and all return the result.
//-------------------------------------------------------------------------------------------

static inline float sdmTrellisFirstIntegrator(const device SDMTrellisBlockDataMetal *pBlock,
	constant SDMTrellisMetalSumParams &params, int blk, uint lane, threadgroup ulong *sums)
{
	ulong sum = 0;
	for(int i = (int)lane; i < blk; i += 32)
	{
		sum += (ulong)pBlock->partialSum[i];
	}
	sums[lane] = sum;
	metal::simdgroup_barrier(metal::mem_flags::mem_threadgroup);
	sum = (ulong)params.invariant;
	for(int i = 0; i < 32; i++)
	{
		sum += sums[i];
	}
	sum -= (ulong)(pBlock->block[blk].start & 1) << 62;
	metal::simdgroup_barrier(metal::mem_flags::mem_threadgroup);
	// Dropping the top bit leaves the value modulo 2; the next one is then the sign.
	return (float)as_type<int>((uint)((sum << 1) >> 32)) * 0x1p-31f;
}

//-------------------------------------------------------------------------------------------
// One sample through the splice filter, as stepSDMTrellisSpliceFilter.
//-------------------------------------------------------------------------------------------

static inline void sdmTrellisSpliceFilterStep(thread const SDMTrellisSpliceFilterMetal &filter, thread float *z, float x)
{
	float in = x;
	for(int k = 0; k < 4; k++)
	{
		const float y = (filter.b0[k] * in) + z[2 * k];
		z[2 * k] = (filter.b1[k] * in) - (filter.a1[k] * y) + z[(2 * k) + 1];
		z[(2 * k) + 1] = (filter.b2[k] * in) - (filter.a2[k] * y);
		in = y;
	}
}

//-------------------------------------------------------------------------------------------
// The energy of what is left in the audio band when the filter is in state z, as
// spliceSDMTrellisEnergy: z' G z. G is symmetrical.
//-------------------------------------------------------------------------------------------

static inline float sdmTrellisSpliceEnergy(thread const SDMTrellisSpliceFilterMetal &filter, thread const float *z)
{
	float e = 0.0f;
	for(int i = 0; i < 8; i++)
	{
		float t = 0.5f * filter.gramian[i][i] * z[i];
		for(int j = i + 1; j < 8; j++)
		{
			t += filter.gramian[i][j] * z[j];
		}
		e += z[i] * t;
	}
	return 2.0f * e;
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
