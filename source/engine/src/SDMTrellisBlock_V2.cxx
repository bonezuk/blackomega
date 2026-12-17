#include "engine/inc/SDMTrellisBlock_V2.h"

 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
 //-------------------------------------------------------------------------------------------
// The V2 step, written once for the block object and its workers (the spec requires the
// block class and its worker to run the SAME step code). The trellis state is passed by
// pointer; the overrides below only forward to this function.
//
// The step is one fused Highway kernel call (sdmTrellisVibertiStep_V2, appended to
// SDMTrellisSIMD.cxx) covering calc (filter state and cost update), the path history
// step, the min cost / output bit selection and the prune and compaction of the
// survivors. Scalar glue around the kernel resets the inherited hash table for every
// next state this step can reach, then walks the compacted survivor list (slot order)
// and keeps the lowest cost candidate per state: first seen wins, so equal costs keep
// the lowest slot. The survivors end up in src->cand for the base copyStates.
//
// Returns the output bit, or -1 when the step must be redone by the base scalar
// implementation: the kernel found more survivors than maxNoPaths (the base handles that
// cap with its insertion sort; the kernel does not) or there is no 4 lane Highway target
// on this machine. The caller then runs SDMTrellis::calc and SDMTrellis::vibertiStep,
// which are idempotent over the state the kernel wrote.

namespace
{

struct SDMTrellisBlockV2StepResult
{
	int noCandidates; // Survivors written to src->cand.
	float minCost;    // Cost the base copyStates subtracts to keep the costs bounded.
};

int sdmTrellisBlockV2Step(SDMTrellisStates<float> *src, SDMTrellisStates<float> *dest,
	SDMTrellisBlockFilter<float> *filter, float sample, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
	SDMTrellisBlockV2StepResult *result)
{
	result->noCandidates = 0;
	result->minCost = 0.0f;

	int oBit = 0;
	float minCost = 0.0f;
	int written = 0;
	if(!sdmTrellisVibertiStep_V2(src, dest, filter, sample, noCandidates, pathMask, trellisMask,
		latencyMask, &oBit, &minCost, &written))
	{
		return -1;
	}

	// Reset the hash for every next state this step can reach (the two children of every
	// current candidate), exactly as the base stepMinCostAndResetHash does.
	for(int idx = 0; idx < noCandidates; idx++)
	{
		int d = idx >> 3;
		int r = idx & 0x7;
		int nIdxA = (d << 4) + r;
		stateHashTable[dest->path[nIdxA] & trellisMask] = -1;
		stateHashTable[dest->path[nIdxA + 8] & trellisMask] = -1;
	}

	// Keep the lowest cost candidate per next state, in a cost-ascending list of at most
	// maxNoPaths entries, exactly as the base selection loop does: a full list skips
	// candidates that cannot enter it, a duplicate state keeps its lower cost candidate
	// (ties keep the first seen), and an improving candidate replaces its state's keeper
	// by shifting the sorted list. The compacted list is scanned in slot order instead
	// of the base's parent order, so equal costs may keep a different candidate; the
	// spec allows different tie-breaking. The list order itself does not matter to the
	// next step (the kernel scans slots, copyStates reads the list elementwise).
	int listSize = 0;
	for(int i = 0; i < written; i++)
	{
		const int idx = dest->cand[i];
		const float cost = dest->cost[idx];

		if(listSize >= maxNoPaths && cost >= dest->cost[src->cand[listSize - 1]])
		{
			continue;
		}

		const int state = dest->path[idx] & trellisMask;
		const int hashSlot = stateHashTable[state];
		if(hashSlot >= 0 && cost >= dest->cost[hashSlot])
		{
			continue;
		}

		// Position in the cost-ascending list: the first entry with cost >= this one.
		int pos = 0;
		int hi = listSize;
		while(pos < hi)
		{
			const int mid = pos + ((hi - pos) >> 1);
			if(dest->cost[src->cand[mid]] < cost)
			{
				pos = mid + 1;
			}
			else
			{
				hi = mid;
			}
		}

		int val = idx;
		if(hashSlot >= 0)
		{
			// Replace the keeper: shift from pos, dropping the old entry and the
			// displaced tail (the list does not grow).
			for(int j = pos; j < listSize; j++)
			{
				const int tmp = static_cast<int>(src->cand[j]);
				src->cand[j] = static_cast<uint32_t>(val);
				val = tmp;
				if(tmp == hashSlot)
				{
					break;
				}
			}
		}
		else
		{
			// New state: shift from pos, growing the list unless it is full (then
			// the worst entry is displaced).
			if(listSize < maxNoPaths)
			{
				listSize++;
			}
			for(int j = pos; j < listSize; j++)
			{
				const int tmp = static_cast<int>(src->cand[j]);
				src->cand[j] = static_cast<uint32_t>(val);
				val = tmp;
			}
		}
		stateHashTable[state] = idx;
	}

	result->noCandidates = listSize;
	result->minCost = minCost;
	return oBit;
}

} // namespace

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V2::SDMTrellisBlock_V2() : SDMTrellisBlock<float>(),
	m_sample(0.0f)
{
}

 //-------------------------------------------------------------------------------------------

SDMTrellisBlock_V2::~SDMTrellisBlock_V2()
{
}

 //-------------------------------------------------------------------------------------------
// The base init creates workers of the base type; replace every one of them with a
// Worker_V2 so that all blocks run the V2 step.

bool SDMTrellisBlock_V2::init(int dsdRate, int trellisOrder, int latency, int noThreads, int warmUp, int overlap, int minBlockLength)
{
	if(!SDMTrellisBlock<float>::init(dsdRate, trellisOrder, latency, noThreads, warmUp, overlap, minBlockLength))
	{
		return false;
	}
	for(size_t i = 0; i < m_workers.size(); i++)
	{
		std::unique_ptr<SDMTrellisBlock<float>::Worker> worker(new Worker_V2());
		if(!worker->init(dsdRate, trellisOrder, latency))
		{
			return false;
		}
		m_workers[i] = std::move(worker);
	}
	return true;
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V2::calc(float sample)
{
	// The fused kernel takes the sample in vibertiStep; calc only parks it.
	m_sample = sample;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V2::vibertiStep()
{
	SDMTrellisBlockV2StepResult result;
	const int oBit = sdmTrellisBlockV2Step(m_states[0], m_states[1], m_filter, m_sample,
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

void SDMTrellisBlock_V2::resetTrellis()
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis();
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V2::resetTrellis(float firstIntegrator)
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis(firstIntegrator);
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V2::copyTrellisFrom(const SDMTrellis<float>& other)
{
	// m_sample is written before every read; only the inherited state carries over.
	SDMTrellis<float>::copyTrellisFrom(other);
}

 //-------------------------------------------------------------------------------------------
// The worker runs the same step code as the block object.

void SDMTrellisBlock_V2::Worker_V2::calc(float sample)
{
	m_sample = sample;
}

 //-------------------------------------------------------------------------------------------

int SDMTrellisBlock_V2::Worker_V2::vibertiStep()
{
	SDMTrellisBlockV2StepResult result;
	const int oBit = sdmTrellisBlockV2Step(m_states[0], m_states[1], m_filter, m_sample,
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

void SDMTrellisBlock_V2::Worker_V2::resetTrellis()
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis();
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V2::Worker_V2::resetTrellis(float firstIntegrator)
{
	m_sample = 0.0f;
	SDMTrellis<float>::resetTrellis(firstIntegrator);
}

 //-------------------------------------------------------------------------------------------

void SDMTrellisBlock_V2::Worker_V2::copyTrellisFrom(const SDMTrellis<float>& other)
{
	SDMTrellis<float>::copyTrellisFrom(other);
}

 //-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
 //-------------------------------------------------------------------------------------------
