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
// Returns the output bit, or -1 when there is no 4 lane Highway target on this machine
// (the kernel did not run). The caller then runs SDMTrellis::calc and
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
	SDMTrellisBlockV12StepResult *result)
{
	result->noCandidates = 0;
	result->minCost = 0.0f;

	int oBit = 0;
	float minCost = 0.0f;
	int noCandidatesOut = 0;
	if(!sdmTrellisVibertiStep_V12(src, dest, filter, sample, noCandidates, maxNoPaths, pathMask,
		trellisMask, latencyMask, stateHashTable, gen, &oBit, &minCost, &noCandidatesOut))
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
	m_sample(0.0f), m_hashGen(1)
{
}

SDMTrellisBlock_V12::Worker_V12::Worker_V12() : m_hashGen(1)
{
}

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V12::~SDMTrellisBlock_V12()
{
}

 //-------------------------------------------------------------------------------------------
// The base init creates workers of the base type; replace every one of them with a
// Worker_V12 so that all blocks run the V11 step.

bool SDMTrellisBlock_V12::init(int dsdRate, int trellisOrder, int latency, int noThreads, int warmUp, int overlap, int minBlockLength)
{
	if(!SDMTrellisBlock<float>::init(dsdRate, trellisOrder, latency, noThreads, warmUp, overlap, minBlockLength))
	{
		return false;
	}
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
		m_stateHashTable, m_hashGen, &result);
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
		m_stateHashTable, m_hashGen, &result);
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
