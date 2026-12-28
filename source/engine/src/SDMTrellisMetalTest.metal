//-------------------------------------------------------------------------------------------
// SDMTrellisMetalTest.metal: kernels that run the functions of the trellis one at a time, for
// SDMTrellisMetalTest.cxx. They are not used to make sound.
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalStep.h"

//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisTestFirstIntegrator(const device SDMTrellisBlockDataMetal *pBlock [[buffer(0)]],
	device float *integrator [[buffer(1)]],
	constant SDMTrellisMetalSumParams &params [[buffer(2)]],
	uint blk [[threadgroup_position_in_grid]],
	uint lane [[thread_index_in_simdgroup]])
{
	threadgroup ulong sums[32];
	const float v = sdmTrellisFirstIntegrator(pBlock, params, (int)blk, lane, sums);
	if(lane == 0)
	{
		integrator[blk] = v;
	}
}

//-------------------------------------------------------------------------------------------
// One thread per signal.

kernel void kSDMTrellisTestSpliceFilter(constant SDMTrellisSpliceFilterMetal &coefficients [[buffer(0)]],
	const device float *x [[buffer(1)]],
	device float *states [[buffer(2)]],
	device float *energy [[buffer(3)]],
	constant int &noSamples [[buffer(4)]],
	uint idx [[thread_position_in_grid]])
{
	const SDMTrellisSpliceFilterMetal filter = coefficients;
	float z[8] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	for(int i = 0; i < noSamples; i++)
	{
		const int pos = ((int)idx * noSamples) + i;
		sdmTrellisSpliceFilterStep(filter, z, x[pos]);
		energy[pos] = sdmTrellisSpliceEnergy(filter, z);
	}
	for(int i = 0; i < 8; i++)
	{
		states[(8 * idx) + i] = z[i];
	}
}

//-------------------------------------------------------------------------------------------
// The test kernels. Each threadgroup runs several cases one after the other on the same
// memory, as the trellis does, so that what one step leaves behind can upset the next. With 16
// paths a SIMD-group runs two different cases side by side.
//-------------------------------------------------------------------------------------------

#define SDM_TEST_ARGUMENTS const device SDMTrellisMetalTestCase *cases [[buffer(0)]], \
	device SDMTrellisMetalTestResult *results [[buffer(1)]], \
	constant SDMTrellisMetalStepParams &step [[buffer(2)]], \
	constant int &noCases [[buffer(3)]], \
	threadgroup uchar *table [[threadgroup(0)]], \
	uint group [[threadgroup_position_in_grid]], \
	uint noGroups [[threadgroups_per_grid]], \
	uint lane [[thread_index_in_simdgroup]]

static inline ushort2 sdmTestRank(float2 c, bool2 live, uint lane, thread uint &threshold)
{
	ushort2 rank = 0;
	for(int wanted = 1; wanted < 2 * NP; wanted++)
	{
		const uint2 chosen = sdmSelect(c, live, wanted, lane, threshold);
		rank += ushort2((chosen >> lane) & 1) ^ 1;
	}
	return rank;
}

// Runs body for every pair of cases (one case with 32 paths). A missing second case runs as a
// case without paths.
#define SDM_TEST_FOR_EACH_CASE(body) \
	const int perGroup = 32 / NP; \
	const int sub = (int)lane / NP; \
	const uint l = lane & (NP - 1); \
	SDM_DECLARE_MEMORY(mem, table, sub, step.order); \
	uint threshold = 0x40400000; \
	(void)threshold; \
	for(int first = (int)group * perGroup; first < noCases; first += (int)noGroups * perGroup) \
	{ \
		const bool isCase = (first + sub) < noCases; \
		const int idx = isCase ? (first + sub) : first; \
		const device SDMTrellisMetalTestCase &test = cases[idx]; \
		device SDMTrellisMetalTestResult &result = results[idx]; \
		uint path = test.path[l]; \
		bool ok = isCase && ((int)l < test.noCandidates); \
		float2 c = float2(test.cost[2 * l], test.cost[(2 * l) + 1]); \
		(void)path; \
		body \
		simdgroup_barrier(mem_flags::mem_threadgroup); \
	}

//-------------------------------------------------------------------------------------------
// Here cost[2 * i] of the case is the cost of path i.

kernel void kSDMTrellisTestStateAndCost(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		float s[8];
		float d[8];
		for(int i = 0; i < 8; i++)
		{
			s[i] = test.states[l][i];
		}
		const float2 cost = sdmStateAndCost(s, d, c.x, test.x, step);
		if(ok)
		{
			for(int i = 0; i < 8; i++)
			{
				result.states[l][i] = d[i];
			}
			result.cost[2 * l] = cost.x;
			result.cost[(2 * l) + 1] = cost.y;
			result.path[l] = path;
		}
	)
	(void)mem;
}

//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisTestLowestCost(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		uint bit;
		const float lowest = sdmLowestCost(c, path, ok, lane, bit);
		if(isCase && l == 0)
		{
			result.lowest = lowest;
			result.outputBit = bit;
		}
	)
	(void)mem;
}

//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisTestDuplicates(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		const bool2 dup = sdmDuplicates(c, path, ok, step.order, lane, mem);
		if(ok)
		{
			result.value[2 * l] = dup.x ? 1 : 0;
			result.value[(2 * l) + 1] = dup.y ? 1 : 0;
		}
	)
}

//-------------------------------------------------------------------------------------------
// sdmSelect does not tell ranks. The rank of a candidate is the number of selections, of 1
// candidate, of 2, and so on, that leave it out.

kernel void kSDMTrellisTestRank(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		const bool2 live = ok && bool2(test.isLive[2 * l] != 0, test.isLive[(2 * l) + 1] != 0);
		const ushort2 rank = sdmTestRank(c, live, lane, threshold);
		if(ok)
		{
			result.value[2 * l] = live.x ? rank.x : ~0u;
			result.value[(2 * l) + 1] = live.y ? rank.y : ~0u;
		}
	)
	(void)mem;
}

//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisTestViterbiStep(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		float s[8];
		float d[8];
		float cost = 0.0f;
		for(int i = 0; i < 8; i++)
		{
			d[i] = test.states[l][i];
			s[i] = 0.0f;
		}
		const uint bit = sdmViterbiStep(d, c, s, cost, path, ok, step.order, lane, mem, threshold);
		const uint n = popcount(sdmBallot(ok) & sdmLanes(lane));
		// The survivors are reported in the order of the keys of their candidates, whatever lanes
		// they are in. The path tells which candidate it was.
		uint key = ~0u;
		for(int i = 0; i < test.noCandidates && ok; i++)
		{
			if((test.path[i] << 1) == (path & ~1u))
			{
				const uint j = path & 1;
				key = (as_type<uint>(test.cost[(2 * i) + j]) & ~63u) | ((j * 32) + (uint)i);
			}
		}
		uint slot = 0;
		for(int i = 0; i < NP; i++)
		{
			slot += (simd_shuffle(key, (ushort)(sdmBase(lane) + i)) < key) ? 1 : 0;
		}
		if(ok && key != ~0u)
		{
			for(int i = 0; i < 8; i++)
			{
				result.states[slot][i] = s[i];
			}
			result.cost[slot] = cost;
			result.path[slot] = path;
		}
		if(isCase && l == 0)
		{
			result.noCandidates = (int)n;
			result.outputBit = bit;
		}
	)
}

//-------------------------------------------------------------------------------------------
