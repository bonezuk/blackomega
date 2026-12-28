//-------------------------------------------------------------------------------------------
// SDMTrellisMetalTest.metal: kernels that run the functions of the trellis one at a time, for
// SDMTrellisMetalTest.cxx. They are not used to make sound.
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalCommon.h"

using namespace metal;
using namespace omega::engine;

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
