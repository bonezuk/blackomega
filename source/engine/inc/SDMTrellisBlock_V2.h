 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISBLOCK_V2_H
#define __OMEGA_ENGINE_SDMTRELLISBLOCK_V2_H
 //-------------------------------------------------------------------------------------------

#include "engine/inc/EngineDLL.h"
#include "engine/inc/SDMTrellisBlock.h"

 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
 //-------------------------------------------------------------------------------------------
// V2 Viberti step kernel (source/engine/src/SDMTrellisSIMD.cxx): the whole step in one
// fused 4 lane Highway call - calc (filter state and cost update), the path history step,
// the min cost / output bit selection and the prune and compaction of the survivors.
// src / dest are the current and next trellis states, noCandidates the number of current
// candidates (1 to c_maxNoSDMTrellisPaths). The winning output bit, its cost and the number
// of compacted survivors are written to the out parameters. Returns false when this target
// has no 128 bit vectors; the caller then runs the base scalar step instead.
//
// Engine internal: defined in SDMTrellisSIMD.cxx (Highway dynamic dispatch), called from
// SDMTrellisBlock_V2.cxx. Not exported, both live in the engine library.

bool sdmTrellisVibertiStep_V2(const SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, uint32_t pathMask,
	uint32_t trellisMask, uint32_t latencyMask, int *oBitOut, float *minCostOut, int *writtenOut);

 //-------------------------------------------------------------------------------------------
// Version 2 of the parallel block trellis modulator (SDMTrellisBlock_V2_SPEC.md).
//
// V2 replaces the sub-algorithms of the Viberti step. The base step prunes with a hash
// table over the next states and keeps the survivors with a binary-search insertion sort
// into a cost ordered list. V2 settles the same question (the lowest cost paths with
// distinct next states that agree with the cheapest candidate on the output bit) with one
// fused 4 lane Highway kernel per step (sdmTrellisVibertiStep_V2, above):
//
//   - the filter state update of calc() is called from the same kernel, so one kernel
//     call covers calc + path step + select + prune of the step,
//   - the winning output bit is the bit of the cheapest child, selected over the valid
//     slots in the base scan order, so ties break as in the base scalar step,
//   - duplicate states are pruned in two levels: the kernel keeps only the slots whose
//     output bit matches and compacts them into the candidate list with hn::CompressStore
//     in slot order, and scalar glue around the kernel removes the remaining duplicate
//     next states with the inherited hash table, keeping the lowest cost candidate per
//     state (first seen wins, so equal costs keep the lowest slot),
//   - a different candidate order and tie breaking are allowed by the spec; the DSD output
//     is equivalent, not bit identical, to the base.
//
// If the kernel finds more survivors than the trellis allows (the base handles that cap
// with its insertion sort) or the target has no 128 bit vectors, the step falls back to
// the base scalar implementation, which is idempotent over the state the kernel wrote.
//
// The trellis state stays in the inherited SDMTrellis members. The only added member is
// m_sample, the input sample of the current step: calc() and vibertiStep() are called
// separately by processBits, and the sample is the only thing the fused kernel needs from
// calc(). It is scratch: it is written before every read and is reset with the trellis.
 //-------------------------------------------------------------------------------------------

class ENGINE_EXPORT SDMTrellisBlock_V2 final : public SDMTrellisBlock<float>
{
	public:
		SDMTrellisBlock_V2();
		virtual ~SDMTrellisBlock_V2();

		// Same arguments and meanings as SDMTrellisBlock<float>::init. Calls the base init
		// first and then replaces every worker with a Worker_V2.
		bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
			int warmUp = 0, int overlap = 0, int minBlockLength = 0) override;

	protected:
		// Worker trellis for the blocks after the first, running the same step code as the
		// block object itself.
		class Worker_V2 final : public SDMTrellisBlock<float>::Worker
		{
			protected:
				void calc(float sample) override;
				int vibertiStep() override;

				void resetTrellis() override;
				void resetTrellis(float firstIntegrator) override;
				void copyTrellisFrom(const SDMTrellis<float>& other) override;

				float m_sample;
		};

		void calc(float sample) override;
		int vibertiStep() override;

		void resetTrellis() override;
		void resetTrellis(float firstIntegrator) override;
		void copyTrellisFrom(const SDMTrellis<float>& other) override;

		float m_sample;
};

 //-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
 //-------------------------------------------------------------------------------------------
#endif
 //-------------------------------------------------------------------------------------------
