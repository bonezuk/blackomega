//-------------------------------------------------------------------------------------------
// The first integrator of a block after the first one, from the sum of the input before it:
//     J(start) = J0 + sum(x[0..start-1]) - start   (mod 2), in [-1, 1)
// See SDMTrellisBlock::calcFirstIntegrator. Call with all 32 lanes of a subgroup; they share the
// work and all return the result.
//-------------------------------------------------------------------------------------------

shared uint64_t s_sums[32];

float sdmFirstIntegrator(SDMSumParams params, int blk, uint lane)
{
	uint64_t sum = 0ul;
	for(int i = int(lane); i < blk; i += 32)
	{
		sum += data.partialSum[i];
	}
	s_sums[lane] = sum;
	sdmBarrier();
	sum = params.integrator;
	for(int i = 0; i < 32; i++)
	{
		sum += s_sums[i];
	}
	sum -= uint64_t(data.block[blk].start & 1) << 62;
	sdmBarrier();
	// Dropping the top bit leaves the value modulo 2; the next one is then the sign.
	return float(int(uint((sum << 1) >> 32))) * 4.6566128730773926e-10;	// 2^-31
}
