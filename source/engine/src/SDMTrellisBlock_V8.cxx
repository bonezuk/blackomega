#include "engine/inc/SDMTrellisBlock_V8.h"

 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
 //-------------------------------------------------------------------------------------------
// The V8 step, written once for the block object and its workers (the spec requires the
// block class and its worker to run the SAME step code). The trellis state is passed by
// pointer; the overrides below only forward to this function.
//
// The step is one fused Highway kernel call (sdmTrellisVibertiStep_V8, appended to
// SDMTrellisSIMD.cxx) covering calc (filter state and cost update), the path history
// step, the hash reset for the states this step can reach, the min cost / output bit
// selection, the prune and compaction of the survivors and the selection of the final
// list: a generated bitonic sorting network sorts the 64 packed (cost bits, slot)
// keys - one uint32 per slot, the slot in the six low mantissa bits - and one
// walk in ascending (bucket, slot) order keeps the first candidate per state until
// maxNoPaths survivors are found. V5's same-bucket insertion-sort fixup is gone:
// its run scan is pure overhead on real signals, so inside a bucket run the keys
// keep their ascending slot order (a tie handling the spec allows). The survivors end up in src->cand for the base
// copyStates; there is no scalar selection loop.
//
// Returns the output bit, or -1 when there is no 4 lane Highway target on this machine
// (the kernel did not run). The caller then runs SDMTrellis::calc and
// SDMTrellis::vibertiStep, which are idempotent over the state a kernel run wrote.

namespace
{

struct SDMTrellisBlockV8StepResult
{
	int noCandidates; // Final candidates, written to src->cand by the kernel.
	float minCost;    // Cost the base copyStates subtracts to keep the costs bounded.
};

int sdmTrellisBlockV8Step(SDMTrellisStates<float> *src, SDMTrellisStates<float> *dest,
	SDMTrellisBlockFilter<float> *filter, float sample, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
	SDMTrellisBlockV8StepResult *result)
{
	result->noCandidates = 0;
	result->minCost = 0.0f;

	int oBit = 0;
	float minCost = 0.0f;
	int noCandidatesOut = 0;
	if(!sdmTrellisVibertiStep_V8(src, dest, filter, sample, noCandidates, maxNoPaths, pathMask,
		trellisMask, latencyMask, stateHashTable, &oBit, &minCost, &noCandidatesOut))
	{
		return -1;
	}

	result->noCandidates = noCandidatesOut;
	result->minCost = minCost;
	return oBit;
}

} // namespace

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V8::SDMTrellisBlock_V8() : SDMTrellisBlock<float>(),
	m_sample(0.0f)
{
}

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V8::~SDMTrellisBlock_V8()
{
}

 //-------------------------------------------------------------------------------------------
// The base init creates workers of the base type; replace every one of them with a
// Worker_V8 so that all blocks run the V8 step.

bool SDMTrellisBlock_V8::init(int dsdRate, int trellisOrder, int latency, int noThreads, int warmUp, int overlap, int minBlockLength)
{
	if(!SDMTrellisBlock<float>::init(dsdRate, trellisOrder, latency, noThreads, warmUp, overlap, minBlockLength))
	{
		return false;
	}
	for(size_t i = 0; i < m_workers.size(); i++)
	{
		std::unique_ptr<SDMTrellisBlock<float>::Worker> worker(new Worker_V8());
		if(!worker->init(dsdRate, trellisOrder, latency))
		{
			return false;
		}
		m_workers[i] = std::move(worker);
	}
	return true;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::calc(float sample)
{
	// The fused kernel takes the sample in vibertiStep; calc only parks it.
	m_sample = sample;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V8::vibertiStep()
{
	SDMTrellisBlockV8StepResult result;
	const int oBit = sdmTrellisBlockV8Step(m_states[0], m_states[1], m_filter, m_sample,
		m_noCandidates, m_maxNoSDMTrellisPaths, m_pathMask, m_trellisMask, m_latencyMask,
		m_stateHashTable, &result);
	if(oBit < 0)
	{
		// Fall back to the base scalar step. calc is idempotent over the state the kernel
		// wrote, so running it again is safe (and required when the kernel did not run).
		SDMTrellis<float>::calc(m_sample);
		return SDMTrellis<float>::vibertiStep();
	}
	m_noCandidates = result.noCandidates;
	SDMTrellis<float>::copyStates(result.minCost);
	return oBit;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::resetTrellis()
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis();
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::resetTrellis(float firstIntegrator)
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis(firstIntegrator);
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::copyTrellisFrom(const SDMTrellis<float>& other)
{
	// m_sample is written before every read; only the inherited state carries over.
	SDMTrellis<float>::copyTrellisFrom(other);
}

 //-------------------------------------------------------------------------------------------
// The worker runs the same step code as the block object.

void SDMTrellisBlock_V8::Worker_V8::calc(float sample)
{
	m_sample = sample;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V8::Worker_V8::vibertiStep()
{
	SDMTrellisBlockV8StepResult result;
	const int oBit = sdmTrellisBlockV8Step(m_states[0], m_states[1], m_filter, m_sample,
		m_noCandidates, m_maxNoSDMTrellisPaths, m_pathMask, m_trellisMask, m_latencyMask,
		m_stateHashTable, &result);
	if(oBit < 0)
	{
		SDMTrellis<float>::calc(m_sample);
		return SDMTrellis<float>::vibertiStep();
	}
	m_noCandidates = result.noCandidates;
	SDMTrellis<float>::copyStates(result.minCost);
	return oBit;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::Worker_V8::resetTrellis()
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis();
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::Worker_V8::resetTrellis(float firstIntegrator)
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis(firstIntegrator);
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V8::Worker_V8::copyTrellisFrom(const SDMTrellis<float>& other)
{
	// m_sample is written before every read; only the inherited state carries over.
	SDMTrellis<float>::copyTrellisFrom(other);
}

 //-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
 //-------------------------------------------------------------------------------------------
