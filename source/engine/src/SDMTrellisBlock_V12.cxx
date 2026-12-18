#include "engine/inc/SDMTrellisBlock_V12.h"

 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
 //-------------------------------------------------------------------------------------------
// The V12 step, written once for the block object and its workers (the spec requires the
// block class and its worker to run the SAME step code). The trellis state is passed by
// pointer; the overrides below only forward to this function.
//
// The step is one fused Highway kernel call (sdmTrellisVibertiStep_V12, appended to
// SDMTrellisSIMD.cxx) covering calc (filter state and cost update), the path history
// step, the min cost / output bit selection, the prune and compaction of the
// survivors and the selection of the final list: a generated bitonic sorting network
// sorts the 64 packed (cost bits, slot) keys - one uint32 per slot, the slot in the
// six low mantissa bits - and one walk in ascending (bucket, slot) order keeps the
// first candidate per state until maxNoPaths survivors are found. V5's same-bucket
// insertion-sort fixup is gone: its run scan is pure overhead on real signals, so
// inside a bucket run the keys keep their ascending slot order (a tie handling the
// spec allows). V11 fuses the base's copyStates into that walk: each kept survivor's
// states, cost and path move into src at its compact position as the walk keeps it,
// so the caller runs no second pass over the survivor data and there is no scalar
// selection loop.
//
// The kernel exists in two widths with the same arguments, results and state layout:
// lanes selects the 4 lane kernel (sdmTrellisVibertiStep_V12) or the 8 lane kernel
// (sdmTrellisVibertiStep_V12_8Lanes). init() picks the width once per block object.
// paths selects the number of paths kept: 32 (High) runs the kernels above, 16 (Low)
// runs the 16 path kernels: sdmTrellisVibertiStep_V12_Paths16 for 4 lanes, and the base
// scalar step for 8 lanes until step 3 of SDMTrellisBlock_SIMD_Paths.md adds
// sdmTrellisVibertiStep_V12_8Lanes_Paths16.
//
// Returns the output bit, or -1 when the Highway target in use cannot run the selected
// kernel (the kernel did not run). The caller then runs SDMTrellis::calc and
// SDMTrellis::vibertiStep, which are idempotent over the state a kernel run wrote.

namespace
{

struct SDMTrellisBlockV12StepResult
{
	int noCandidates; // Final candidates, written to src->cand by the kernel.
	float minCost;    // Cost the kernel's fused copy subtracts to keep the costs bounded.
};

// The hash generation wraps by zeroing the table and restarting at 1. The kernel packs
// the generation into the high bits of every mark ((gen << 6) | slot), so gen must stay
// below 2^24 for gen << 6 to remain a positive int. 2^24 steps is far beyond any single
// run; the guard keeps arbitrarily long runs correct.
const int c_hashGenWrap = 1 << 24;

int sdmTrellisBlockV12Step(SDMTrellisStates<float> *src, SDMTrellisStates<float> *dest,
	SDMTrellisBlockFilter<float> *filter, float sample, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
	int lanes, int paths, SDMTrellisBlockV12StepResult *result)
{
	result->noCandidates = 0;
	result->minCost = 0.0f;

	int oBit = 0;
	float minCost = 0.0f;
	int noCandidatesOut = 0;
	bool ran;
	if(paths == 16)
	{
		if(lanes == 8)
		{
			// The 8 lane Low kernel (sdmTrellisVibertiStep_V12_8Lanes_Paths16) arrives
			// with step 3 of SDMTrellisBlock_SIMD_Paths.md. Until then report that the
			// kernel did not run: the caller then runs the base scalar step with the 16
			// paths init() set. That is correct output, only slow.
			return -1;
		}
		ran = sdmTrellisVibertiStep_V12_Paths16(src, dest, filter, sample, noCandidates, maxNoPaths, pathMask,
			trellisMask, latencyMask, stateHashTable, gen, &oBit, &minCost, &noCandidatesOut);
	}
	else if(lanes == 8)
	{
		ran = sdmTrellisVibertiStep_V12_8Lanes(src, dest, filter, sample, noCandidates, maxNoPaths, pathMask,
			trellisMask, latencyMask, stateHashTable, gen, &oBit, &minCost, &noCandidatesOut);
	}
	else
	{
		ran = sdmTrellisVibertiStep_V12(src, dest, filter, sample, noCandidates, maxNoPaths, pathMask,
			trellisMask, latencyMask, stateHashTable, gen, &oBit, &minCost, &noCandidatesOut);
	}
	if(!ran)
	{
		return -1;
	}

	result->noCandidates = noCandidatesOut;
	result->minCost = minCost;
	return oBit;
}

} // namespace

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V12::SDMTrellisBlock_V12() : SDMTrellisBlock<float>(),
	m_sample(0.0f), m_hashGen(1), m_lanesRequest(e_lanesAuto), m_lanes(0),
	m_pathsRequest(e_pathsHigh), m_paths(0)
{
}

SDMTrellisBlock_V12::Worker_V12::Worker_V12() : m_hashGen(1), m_lanes(4), m_paths(32)
{
}

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V12::~SDMTrellisBlock_V12()
{
}

 //-------------------------------------------------------------------------------------------
// The base init creates workers of the base type; replace every one of them with a
// Worker_V12 so that all blocks run the V11 step.

void SDMTrellisBlock_V12::setLanes(Lanes lanes)
{
	m_lanesRequest = lanes;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V12::lanes() const
{
	return m_lanes;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::setPaths(Paths paths)
{
	m_pathsRequest = paths;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V12::paths() const
{
	return m_paths;
}

 //-------------------------------------------------------------------------------------------

bool SDMTrellisBlock_V12::init(int dsdRate, int trellisOrder, int latency, int noThreads, int warmUp, int overlap, int minBlockLength)
{
	// Pick the kernel width for the block object and its workers. The 8 lane kernel
	// needs 8 lane float SIMD on this CPU; asking for it without is an error. The 4 lane
	// kernel is always accepted: without 128 bit vectors the step falls back to the
	// base scalar step.
	int lanes;
	if(m_lanesRequest == e_lanes8)
	{
		if(!is8LanesFloatSupported())
		{
			return false;
		}
		lanes = 8;
	}
	else if(m_lanesRequest == e_lanes4)
	{
		lanes = 4;
	}
	else
	{
		lanes = is8LanesFloatSupported() ? 8 : 4;
	}

	// The number of paths to keep. Low (16) needs no CPU feature check: it only changes
	// how many candidates a step evaluates. Anything that is not the explicit Low request
	// is High, the default.
	const int paths = (m_pathsRequest == e_pathsLow) ? e_pathsLow : e_pathsHigh;

	if(!SDMTrellisBlock<float>::init(dsdRate, trellisOrder, latency, noThreads, warmUp, overlap, minBlockLength))
	{
		return false;
	}
	m_lanes = lanes;
	m_paths = paths;
	// The step's path limit: the base scalar step (and the Low kernels of steps 2 and 3)
	// run with this many paths. setMaxNoOfPaths accepts 16 and 32.
	setMaxNoOfPaths(paths);
	// The V12 kernel reads the hash table without a reset loop: zero the tables so no
	// garbage entry can match a generation.
	{
		const int noEntries = 1 << m_order;
		for(int i = 0; i < noEntries; i++)
		{
			m_stateHashTable[i] = 0;
		}
	}
	for(size_t i = 0; i < m_workers.size(); i++)
	{
		std::unique_ptr<Worker_V12> worker(new Worker_V12());
		if(!worker->init(dsdRate, trellisOrder, latency))
		{
			return false;
		}
		worker->zeroHashTable();
		worker->setLanes(lanes);
		worker->setMaxNoOfPaths(paths);
		worker->setPaths(paths);
		m_workers[i] = std::move(worker);
	}
	return true;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::calc(float sample)
{
	// The fused kernel takes the sample in vibertiStep; calc only parks it.
	m_sample = sample;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V12::vibertiStep()
{
	// Generation wrap: zero the table and restart the generation before gen << 6 can
	// collide with a stale mark. See c_hashGenWrap.
	if(m_hashGen >= c_hashGenWrap)
	{
		const int noEntries = 1 << m_order;
		for(int i = 0; i < noEntries; i++)
		{
			m_stateHashTable[i] = 0;
		}
		m_hashGen = 1;
	}
	SDMTrellisBlockV12StepResult result;
	const int oBit = sdmTrellisBlockV12Step(m_states[0], m_states[1], m_filter, m_sample,
		m_noCandidates, m_maxNoSDMTrellisPaths, m_pathMask, m_trellisMask, m_latencyMask,
		m_stateHashTable, m_hashGen, m_lanes, m_paths, &result);
	if(oBit < 0)
	{
		// Fall back to the base scalar step. calc is idempotent over the state the kernel
		// wrote, so running it again is safe (and required when the kernel did not run).
		// The base step resets every hash entry it reads before reading it
		// (stepMinCostAndResetHash runs first), so generation-tagged marks cannot
		// confuse it.
		SDMTrellis<float>::calc(m_sample);
		return SDMTrellis<float>::vibertiStep();
	}
	m_hashGen++;
	m_noCandidates = result.noCandidates;
	// V11: the kernel's walk already copied every survivor into src (states, cost and
	// path at the compact position), so the base copyStates pass is gone.
	return oBit;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::resetTrellis()
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis();
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::resetTrellis(float firstIntegrator)
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis(firstIntegrator);
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::copyTrellisFrom(const SDMTrellis<float>& other)
{
	// m_sample is written before every read; only the inherited state carries over.
	SDMTrellis<float>::copyTrellisFrom(other);
}

 //-------------------------------------------------------------------------------------------
// The worker runs the same step code as the block object.

void SDMTrellisBlock_V12::Worker_V12::zeroHashTable()
{
	// The kernel reads the hash table without a reset loop: zero it so no garbage entry
	// can match a generation. (1 << m_order) ints, once per init.
	const int noEntries = 1 << m_order;
	for(int i = 0; i < noEntries; i++)
	{
		m_stateHashTable[i] = 0;
	}
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::Worker_V12::setLanes(int lanes)
{
	m_lanes = lanes;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::Worker_V12::setPaths(int paths)
{
	m_paths = paths;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::Worker_V12::calc(float sample)
{
	m_sample = sample;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V12::Worker_V12::vibertiStep()
{
	// Generation wrap, as in the block object's vibertiStep.
	if(m_hashGen >= c_hashGenWrap)
	{
		const int noEntries = 1 << m_order;
		for(int i = 0; i < noEntries; i++)
		{
			m_stateHashTable[i] = 0;
		}
		m_hashGen = 1;
	}
	SDMTrellisBlockV12StepResult result;
	const int oBit = sdmTrellisBlockV12Step(m_states[0], m_states[1], m_filter, m_sample,
		m_noCandidates, m_maxNoSDMTrellisPaths, m_pathMask, m_trellisMask, m_latencyMask,
		m_stateHashTable, m_hashGen, m_lanes, m_paths, &result);
	if(oBit < 0)
	{
		SDMTrellis<float>::calc(m_sample);
		return SDMTrellis<float>::vibertiStep();
	}
	m_hashGen++;
	m_noCandidates = result.noCandidates;
	// V11: the kernel's walk already copied every survivor into src (states, cost and
	// path at the compact position), so the base copyStates pass is gone.
	return oBit;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::Worker_V12::resetTrellis()
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis();
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::Worker_V12::resetTrellis(float firstIntegrator)
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis(firstIntegrator);
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V12::Worker_V12::copyTrellisFrom(const SDMTrellis<float>& other)
{
	// m_sample is written before every read; only the inherited state carries over.
	SDMTrellis<float>::copyTrellisFrom(other);
}

 //-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
 //-------------------------------------------------------------------------------------------
