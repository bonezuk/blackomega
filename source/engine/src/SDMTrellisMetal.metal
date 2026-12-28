//-------------------------------------------------------------------------------------------
// SDMTrellisMetal.metal: the kernels of the block Viterbi trellis, the Metal versions of those
// of the V2 path in SDMTrellisCUDA.cu. Built and embedded in the engine by CMakeLists.txt.
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalCommon.h"

using namespace metal;
using namespace omega::engine;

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
