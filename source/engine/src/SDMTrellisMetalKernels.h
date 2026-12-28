//-------------------------------------------------------------------------------------------
// SDMTrellisMetalKernels.h: the kernel that runs the trellis and the kernels that test its step
// one function at a time, for one version of the step. Included at the end of a
// SDMTrellisMetal_V<n>.metal, which defines the functions and SDM_KERNEL. SDM_SELECTS: the version
// has sdmSelect instead of sdmRank. SDM_INPUT_IN_THREADGROUP: the samples go to the lanes
// through threadgroup memory instead of simd_shuffle, so many at a time.
// SDM_SUMS_IN_COSTS: the memory for the costs also serves for the sums at the start.
// SDM_WORD_PER_READ: no read crosses the end of an output word, so the words are written after
// the steps of a read. Needs SDM_INPUT_IN_THREADGROUP. SDM_READ_IN_PARTS: a sample for every lane
// at a time, although they do not all fit into the threadgroup memory for samples.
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

	SDM_DECLARE_MEMORY(mem, table, sub, params.step.order);

	float s[8] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	float cost = 0.0f;
	uint path = 0x55555555;
	bool ok = false;
	device SDMTrellisMetalSavedPath &store = saved[(group * 32) + lane];
	if(pos == 0)
	{
#if defined(SDM_SUMS_IN_COSTS)
		threadgroup ulong *sums = (threadgroup ulong *)mem.costs;
#else
		threadgroup ulong sums[32];
#endif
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
	// Where sdmSelect starts to search in the first step.
	uint threshold = 0x40400000;
	if(active && l == 0 && (pos & 31) != 0)
	{
		word = words[pos >> 5] & ((1u << (pos & 31)) - 1);
	}

#if defined(SDM_INPUT_IN_THREADGROUP)
	threadgroup float samples[SDM_INPUT_IN_THREADGROUP];
	[[maybe_unused]] const int samplesPerRead = SDM_INPUT_IN_THREADGROUP / perGroup;
#else
	const int samplesPerRead = NP;
#endif

	for(int phase = 0; phase < 2; phase++)
	{
		const int phaseEnd = (phase == 0) ? firstEnd : lastEnd;
#if defined(SDM_READ_IN_PARTS)
		while(pos < phaseEnd)
		{
			// Each lane of a trellis reads one sample; they go to threadgroup memory in parts.
			const int partSize = SDM_INPUT_IN_THREADGROUP / perGroup;
			const int count = min(NP - (pos & (NP - 1)), phaseEnd - pos);
			const float chunk = (active && (int)l < count) ? (x[pos + (int)l] * params.sum.gain) : 0.0f;
			uint bits = 0;
			for(int part = 0; part < count; part += partSize)
			{
				if(((int)l & ~(partSize - 1)) == part)
				{
					samples[(sub * partSize) + ((int)l & (partSize - 1))] = chunk;
				}
				simdgroup_barrier(mem_flags::mem_threadgroup);
				float xNext = samples[sub * partSize];
				const int partEnd = min(partSize, count - part);
				for(int k = 0; k < partEnd; k++)
				{
					float xStep;
					if(NP == 16)
					{
						xStep = xNext;
						xNext = samples[(sub * partSize) + ((k + 1) & (partSize - 1))];
					}
					else
					{
						xStep = samples[(sub * partSize) + k];
					}
					float d[8];
					const float2 c = sdmStateAndCost(s, d, cost, xStep, params.step);
					bits |= sdmViterbiStep(d, c, s, cost, path, ok, params.step.order, lane, mem, threshold) << (part + k);
				}
				simdgroup_barrier(mem_flags::mem_threadgroup);
			}
			word |= bits << (pos & 31);
			pos += count;
			if((pos & 31) == 0)
			{
				if(l == 0 && active)
				{
					words[(pos >> 5) - 1] = word;
				}
				word = 0;
			}
		}
#else
		while(pos < phaseEnd)
		{
			// Each of the first lanes reads one sample, for as many steps.
#if defined(SDM_WORD_PER_READ)
			const int count = min(samplesPerRead - (pos & (samplesPerRead - 1)), phaseEnd - pos);
#else
			const int count = min(samplesPerRead, phaseEnd - pos);
#endif
			const float chunk = (active && (int)l < count) ? (x[pos + (int)l] * params.sum.gain) : 0.0f;
#if defined(SDM_INPUT_IN_THREADGROUP)
			if((int)l < samplesPerRead)
			{
				samples[(sub * samplesPerRead) + (int)l] = chunk;
			}
			simdgroup_barrier(mem_flags::mem_threadgroup);
#endif
#if defined(SDM_WORD_PER_READ)
			uint bits = 0;
			float xNext = samples[sub * samplesPerRead];
			for(int k = 0; k < count; k++)
			{
				float xStep;
				if(NP == 16)
				{
					xStep = xNext;
					xNext = samples[(sub * samplesPerRead) + ((k + 1) & (samplesPerRead - 1))];
				}
				else
				{
					xStep = samples[(sub * samplesPerRead) + k];
				}
				float d[8];
				const float2 c = sdmStateAndCost(s, d, cost, xStep, params.step);
				bits |= sdmViterbiStep(d, c, s, cost, path, ok, params.step.order, lane, mem, threshold) << k;
			}
			word |= bits << (pos & 31);
			pos += count;
			if((pos & 31) == 0)
			{
				if(l == 0 && active)
				{
					words[(pos >> 5) - 1] = word;
				}
				word = 0;
			}
#else
			for(int k = 0; k < count; k++)
			{
#if defined(SDM_INPUT_IN_THREADGROUP)
				const float xStep = samples[(sub * samplesPerRead) + k];
#else
				const float xStep = simd_shuffle(chunk, (ushort)(sdmBase(lane) + k));
#endif
				float d[8];
				const float2 c = sdmStateAndCost(s, d, cost, xStep, params.step);
				const uint bit = sdmViterbiStep(d, c, s, cost, path, ok, params.step.order, lane, mem, threshold);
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
#endif
#if defined(SDM_INPUT_IN_THREADGROUP)
			simdgroup_barrier(mem_flags::mem_threadgroup);
#endif
		}
#endif
		if(active && pos == end)
		{
			if(l == 0 && (pos & 31) != 0)
			{
				words[pos >> 5] = word;
			}
			const uint inUse = sdmBallot(ok) & sdmLanes(lane);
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
				// The paths in use first, whatever lanes they are in, and then the others.
				const uint below = (1u << lane) - 1;
				const uint slot = ok ? popcount(inUse & below) : (popcount(inUse) + popcount(~inUse & sdmLanes(lane) & below));
				for(int i = 0; i < 8; i++)
				{
					last.states[slot][i] = ok ? s[i] : 0.0f;
				}
				last.cost[slot] = ok ? cost : 0.0f;
				last.path[slot] = ok ? path : 0;
				if(l == 0)
				{
					last.noCandidates = (int)popcount(inUse);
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

static inline ushort2 sdmTestRank(float2 c, bool2 live, uint lane, SDMMemory mem, thread uint &threshold)
{
#if defined(SDM_SELECTS)
	(void)mem;
	ushort2 rank = 0;
	for(int wanted = 1; wanted < 2 * NP; wanted++)
	{
		const uint2 chosen = sdmSelect(c, live, wanted, lane, threshold);
		rank += ushort2((chosen >> lane) & 1) ^ 1;
	}
	return rank;
#else
	(void)threshold;
	return sdmRank(c, live, lane, mem);
#endif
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

// With sdmSelect the rank of a candidate is the number of selections, of 1 candidate, of 2, and so
// on, that leave it out.

kernel void SDM_KERNEL(kSDMTrellisTestRank)(SDM_TEST_ARGUMENTS)
{
	SDM_TEST_FOR_EACH_CASE(
		const bool2 live = ok && bool2(test.isLive[2 * l] != 0, test.isLive[(2 * l) + 1] != 0);
		const ushort2 rank = sdmTestRank(c, live, lane, mem, threshold);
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
