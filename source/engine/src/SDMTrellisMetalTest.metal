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
