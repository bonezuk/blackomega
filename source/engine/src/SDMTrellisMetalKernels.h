//-------------------------------------------------------------------------------------------
// SDMTrellisMetalKernels.h: the kernel that runs the trellis and the kernels that test its step
// one function at a time, for one version of the step. Included at the end of a
// SDMTrellisMetal_V<n>.metal, which defines the functions and SDM_KERNEL.
//-------------------------------------------------------------------------------------------

// All blocks, one segment of the steps. One SIMD-group per threadgroup, with one block (32 paths)
// or two (16 paths). Two blocks that share a SIMD-group can end at different steps: the first
// to end is saved and left without paths while the other goes on.

kernel void SDM_KERNEL(kSDMTrellisRun)(device SDMTrellisBlockDataMetal *pBlock [[buffer(0)]],
	const device float *in [[buffer(1)]],
	device uint *out [[buffer(2)]],
	device SDMTrellisMetalSavedPath *saved [[buffer(3)]],
	constant SDMTrellisMetalRunParams &params [[buffer(4)]],
	threadgroup uchar *table [[threadgroup(0)]],
	uint group [[threadgroup_position_in_grid]],
	uint lane [[thread_index_in_simdgroup]])
{
	const int perGroup = 32 / NP;
	const int sub = (int)lane / NP;
	const uint l = lane & (NP - 1);
	const int firstBlk = (int)group * perGroup;
	const int blk = firstBlk + sub;
	const int noBlocks = params.sum.noBlocks;

	// Where the steps of this segment end for each block of the group.
	int ends[2] = { params.segmentStart, params.segmentStart };
	int start = 0;
	int length = 0;
	for(int i = 0; i < perGroup; i++)
	{
		if(firstBlk + i < noBlocks)
		{
			const int blockStart = pBlock->block[firstBlk + i].start;
			const int blockLength = pBlock->block[firstBlk + i].to - blockStart;
			ends[i] = clamp(blockLength, params.segmentStart, params.segmentStart + params.segmentSteps);
			if(i == sub)
			{
				start = blockStart;
				length = blockLength;
			}
		}
	}
	const int end = ends[sub];
	const int firstEnd = (perGroup == 2) ? min(ends[0], ends[1]) : ends[0];
	const int lastEnd = (perGroup == 2) ? max(ends[0], ends[1]) : ends[0];
	int pos = params.segmentStart;
	if(lastEnd == pos)
	{
		return;
	}
	bool active = (end > pos);

	float s[8] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	float cost = 0.0f;
	uint path = 0x55555555;
	bool ok = false;
	device SDMTrellisMetalSavedPath &store = saved[(group * 32) + lane];
	if(pos == 0)
	{
		threadgroup ulong sums[32];
		for(int i = 0; i < perGroup; i++)
		{
			if((firstBlk + i) > 0 && (firstBlk + i) < noBlocks)
			{
				const float integrator = sdmTrellisFirstIntegrator(pBlock, params.sum, firstBlk + i, lane, sums);
				if(i == sub && l == 0)
				{
					s[0] = integrator;
				}
			}
		}
		if(blk == 0)
		{
			const device SDMTrellisDataMetal &trellis = pBlock->trellis;
			for(int i = 0; i < 8; i++)
			{
				s[i] = trellis.states[l][i];
			}
			cost = trellis.cost[l];
			path = trellis.path[l];
			ok = ((int)l < trellis.noCandidates);
		}
		else
		{
			ok = (l == 0) && active;
		}
	}
	else if(active)
	{
		for(int i = 0; i < 8; i++)
		{
			s[i] = store.states[i];
		}
		cost = store.cost;
		path = store.path;
		ok = (store.isUsed != 0);
	}

	const device float *x = in + start;
	device uint *words = out + ((ulong)blk * (ulong)params.wordsPerBlock);
	uint word = 0;
	if(active && l == 0 && (pos & 31) != 0)
	{
		word = words[pos >> 5] & ((1u << (pos & 31)) - 1);
	}

	SDM_DECLARE_MEMORY(mem, table, sub, params.step.order);

	for(int phase = 0; phase < 2; phase++)
	{
		const int phaseEnd = (phase == 0) ? firstEnd : lastEnd;
		while(pos < phaseEnd)
		{
			// Each lane reads one sample, for the next NP steps.
			const int count = min(NP, phaseEnd - pos);
			const float chunk = (active && (int)l < count) ? (x[pos + (int)l] * params.sum.gain) : 0.0f;
			for(int k = 0; k < count; k++)
			{
				const float xStep = simd_shuffle(chunk, (ushort)(sdmBase(lane) + k));
				float d[8];
				const float2 c = sdmStateAndCost(s, d, cost, xStep, params.step);
				const uint bit = sdmViterbiStep(d, c, s, cost, path, ok, params.step.order, lane, mem);
				word |= bit << (pos & 31);
				if((pos & 31) == 31)
				{
					if(l == 0 && active)
					{
						words[pos >> 5] = word;
					}
					word = 0;
				}
				pos++;
			}
		}
		if(active && pos == end)
		{
			if(l == 0 && (pos & 31) != 0)
			{
				words[pos >> 5] = word;
			}
			const uint noCandidates = popcount(sdmBallot(ok) & sdmLanes(lane));
			for(int i = 0; i < 8; i++)
			{
				store.states[i] = s[i];
			}
			store.cost = cost;
			store.path = path;
			store.isUsed = ok ? 1 : 0;
			if(blk == noBlocks - 1 && end == length)
			{
				device SDMTrellisDataMetal &last = pBlock->lastTrellis;
				for(int i = 0; i < 8; i++)
				{
					last.states[l][i] = ok ? s[i] : 0.0f;
				}
				last.cost[l] = ok ? cost : 0.0f;
				last.path[l] = ok ? path : 0;
				if(l == 0)
				{
					last.noCandidates = (int)noCandidates;
				}
			}
			active = false;
			ok = false;
		}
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

// Runs body for every pair of cases (one case with 32 paths). A missing second case runs as a
// case without paths.
#define SDM_TEST_FOR_EACH_CASE(body) \
	const int perGroup = 32 / NP; \
	const int sub = (int)lane / NP; \
	const uint l = lane & (NP - 1); \
	SDM_DECLARE_MEMORY(mem, table, sub, step.order); \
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

kernel void SDM_KERNEL(kSDMTrellisTestStateAndCost)(SDM_TEST_ARGUMENTS)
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

kernel void SDM_KERNEL(kSDMTrellisTestLowestCost)(SDM_TEST_ARGUMENTS)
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

kernel void SDM_KERNEL(kSDMTrellisTestDuplicates)(SDM_TEST_ARGUMENTS)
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

kernel void SDM_KERNEL(kSDMTrellisTestRank)(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		const bool2 live = ok && bool2(test.isLive[2 * l] != 0, test.isLive[(2 * l) + 1] != 0);
		const ushort2 rank = sdmRank(c, live, lane, mem);
		if(ok)
		{
			result.value[2 * l] = live.x ? rank.x : ~0u;
			result.value[(2 * l) + 1] = live.y ? rank.y : ~0u;
		}
	)
}

//-------------------------------------------------------------------------------------------

kernel void SDM_KERNEL(kSDMTrellisTestViterbiStep)(SDM_TEST_ARGUMENTS)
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
		const uint bit = sdmViterbiStep(d, c, s, cost, path, ok, step.order, lane, mem);
		const uint n = popcount(sdmBallot(ok) & sdmLanes(lane));
		if(ok)
		{
			for(int i = 0; i < 8; i++)
			{
				result.states[l][i] = s[i];
			}
			result.cost[l] = cost;
			result.path[l] = path;
		}
		if(isCase && l == 0)
		{
			result.noCandidates = (int)n;
			result.outputBit = bit;
		}
	)
}

//-------------------------------------------------------------------------------------------
