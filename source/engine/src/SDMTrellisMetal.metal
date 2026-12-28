//-------------------------------------------------------------------------------------------
// SDMTrellisMetal.metal: the kernels of the block Viterbi trellis, the Metal versions of those
// of the V2 path in SDMTrellisCUDA.cu. Built and embedded in the engine by CMakeLists.txt.
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalStep.h"

//-------------------------------------------------------------------------------------------
// The sum of the gained input from the start of each block to the start of the next one. One
// threadgroup of up to 256 threads per block.
//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisBlockPartialSums(device SDMTrellisBlockDataMetal *pBlock [[buffer(0)]],
	const device float *in [[buffer(1)]],
	constant SDMTrellisMetalSumParams &params [[buffer(2)]],
	uint blk [[threadgroup_position_in_grid]],
	uint thread_ [[thread_index_in_threadgroup]],
	uint noThreads [[threads_per_threadgroup]])
{
	threadgroup ulong sums[256];
	const int from = pBlock->block[blk].start;
	const int to = ((int)blk < (params.noBlocks - 1)) ? pBlock->block[blk + 1].start : from;

	ulong sum = 0;
	for(int i = from + (int)thread_; i < to; i += (int)noThreads)
	{
		sum += sdmTrellisFixedPoint(in[i], params.gain);
	}
	sums[thread_] = sum;
	threadgroup_barrier(mem_flags::mem_threadgroup);
	if(thread_ == 0)
	{
		for(uint i = 1; i < noThreads; i++)
		{
			sum += sums[i];
		}
		pBlock->partialSum[blk] = (long)sum;
	}
}

//-------------------------------------------------------------------------------------------
// All blocks, one segment of the steps. One SIMD-group per threadgroup, with one block (32 paths)
// or two (16 paths). Two blocks that share a SIMD-group can end at different steps: the first
// to end is saved and left without paths while the other goes on.

kernel void kSDMTrellisRun(device SDMTrellisBlockDataMetal *pBlock [[buffer(0)]],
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
		threadgroup ulong *sums = (threadgroup ulong *)mem.costs;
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

	threadgroup float samples[c_sdmSamplesPerRead];
	const int samplesPerRead = c_sdmSamplesPerRead / perGroup;

	for(int phase = 0; phase < 2; phase++)
	{
		const int phaseEnd = (phase == 0) ? firstEnd : lastEnd;
		while(pos < phaseEnd)
		{
			// Each of the first lanes reads one sample, for as many steps. No read crosses the end of an
			// output word, so that the steps need not look out for it.
			const int count = min(samplesPerRead - (pos & (samplesPerRead - 1)), phaseEnd - pos);
			const float chunk = (active && (int)l < count) ? (x[pos + (int)l] * params.sum.gain) : 0.0f;
			if((int)l < samplesPerRead)
			{
				samples[(sub * samplesPerRead) + (int)l] = chunk;
			}
			simdgroup_barrier(mem_flags::mem_threadgroup);
			uint bits = 0;
			float xNext = samples[sub * samplesPerRead];
			for(int k = 0; k < count; k++)
			{
				float xStep;
				if(NP == 16)
				{
					// The sample of the next step comes while this one is worked on. No gain with 32.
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
			simdgroup_barrier(mem_flags::mem_threadgroup);
		}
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
// Where to go from block i to block i + 1: the position in the overlap of the two at which the
// difference of their outputs leaves the least in the audio band. See SDMTrellisBlock::findSplice.
// One thread per splice.
//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisFindSplices(device SDMTrellisBlockDataMetal *pBlock [[buffer(0)]],
	const device uint *out [[buffer(1)]],
	constant int &wordsPerBlock [[buffer(2)]],
	uint blk [[thread_position_in_grid]])
{
	const int startA = pBlock->block[blk].start;
	const int startB = pBlock->block[blk + 1].start;
	const int to = pBlock->block[blk].to;
	const int from = to - pBlock->overlay;
	const int start = max(from - pBlock->preroll, max(startA, startB));
	const device uint *wordsA = out + ((ulong)blk * (ulong)wordsPerBlock);
	const device uint *wordsB = wordsA + wordsPerBlock;
	const SDMTrellisSpliceFilterMetal filter = pBlock->spliceFilter;

	float z[8] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	float minEnergy = INFINITY;
	int best = (from + to) >> 1;
	uint bitsA = (start < to) ? (wordsA[(start - startA) >> 5] >> ((start - startA) & 31)) : 0;
	uint bitsB = (start < to) ? (wordsB[(start - startB) >> 5] >> ((start - startB) & 31)) : 0;
	for(int n = start; n < to; n++)
	{
		const int a = n - startA;
		const int b = n - startB;
		if((a & 31) == 0)
		{
			bitsA = wordsA[a >> 5];
		}
		if((b & 31) == 0)
		{
			bitsB = wordsB[b >> 5];
		}
		if(n >= from)
		{
			const float e = sdmTrellisSpliceEnergy(filter, z);
			if(e < minEnergy)
			{
				minEnergy = e;
				best = n;
			}
		}
		sdmTrellisSpliceFilterStep(filter, z, 2.0f * (float)((int)(bitsB & 1) - (int)(bitsA & 1)));
		bitsA >>= 1;
		bitsB >>= 1;
	}
	pBlock->block[blk].splice = best;
	pBlock->block[blk].minEnergy = minEnergy;
}

//-------------------------------------------------------------------------------------------
// The position after the last sample that block blk supplies.
//-------------------------------------------------------------------------------------------

static inline int sdmTrellisSupplyEnd(const device SDMTrellisBlockDataMetal *pBlock, int blk, int noBlocks)
{
	return (blk < (noBlocks - 1)) ? pBlock->block[blk].splice : pBlock->block[blk].to;
}

//-------------------------------------------------------------------------------------------
// Join the blocks at the splices. One thread per 32 samples, which it writes as 4 bytes. The
// ends of the blocks must be in ascending order.
//-------------------------------------------------------------------------------------------

kernel void kSDMTrellisPack(const device SDMTrellisBlockDataMetal *pBlock [[buffer(0)]],
	const device uint *in [[buffer(1)]],
	device uint *out [[buffer(2)]],
	constant SDMTrellisMetalPackParams &params [[buffer(3)]],
	uint idx [[thread_position_in_grid]])
{
	const int from = (int)idx * 32;

	// The first block that ends after this position.
	int blk = 0;
	int high = params.noBlocks;
	while(blk < high)
	{
		const int middle = (blk + high) >> 1;
		if(sdmTrellisSupplyEnd(pBlock, middle, params.noBlocks) > from)
		{
			high = middle;
		}
		else
		{
			blk = middle + 1;
		}
	}

	uint val = 0;
	int filled = 0;
	while(filled < 32 && blk < params.noBlocks)
	{
		const int pos = from + filled;
		const int count = min(32 - filled, sdmTrellisSupplyEnd(pBlock, blk, params.noBlocks) - pos);
		if(count > 0)
		{
			// count bits from position k of the block, which can lie in two words.
			const device uint *words = in + ((ulong)blk * (ulong)params.wordsPerBlock);
			const int k = pos - pBlock->block[blk].start;
			const int shift = k & 31;
			uint bits = words[k >> 5] >> shift;
			if(shift + count > 32)
			{
				bits |= words[(k >> 5) + 1] << (32 - shift);
			}
			if(count < 32)
			{
				bits &= (1u << count) - 1;
			}
			val |= bits << filled;
			filled += count;
		}
		blk++;
	}

	if(params.isLSB == 0)
	{
		// The other way round within each byte.
		val = reverse_bits(val);
		val = (val >> 24) | ((val >> 8) & 0xff00) | ((val << 8) & 0xff0000) | (val << 24);
	}
	out[idx] = val;
}

//-------------------------------------------------------------------------------------------
