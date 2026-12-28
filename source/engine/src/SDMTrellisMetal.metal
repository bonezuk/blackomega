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
