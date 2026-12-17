 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISBLOCK_V4_H
#define __OMEGA_ENGINE_SDMTRELLISBLOCK_V4_H
 //-------------------------------------------------------------------------------------------

#include "engine/inc/EngineDLL.h"
#include "engine/inc/SDMTrellisBlock.h"

 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
 //-------------------------------------------------------------------------------------------
// V4 Viberti step kernel (source/engine/src/SDMTrellisSIMD.cxx): the V3 fused kernel with
// the selection phase replaced by a bitonic sorting network. The kernel covers calc, the
// path history step, the hash reset for the states this step can reach, the min cost /
// output bit selection, the prune and compaction of the survivors, and the selection of
// the final list: a generated bitonic network (21 stages, 672 compare-exchanges, every
// stage a set of independent comparators) sorts the 64 (cost bits, slot) keys, and one
// walk in ascending cost order keeps the first candidate per state until maxNoPaths
// survivors are found. src / dest are the current and next trellis states, noCandidates
// the number of current candidates (1 to c_maxNoSDMTrellisPaths). The winning output bit,
// its cost and the number of final candidates are written to the out parameters. Returns
// false when this target has no 128 bit vectors; the caller then runs the base scalar
// step instead.
//
// Engine internal: defined in SDMTrellisSIMD.cxx (Highway dynamic dispatch), called from
// SDMTrellisBlock_V4.cxx. Not exported, both live in the engine library.

bool sdmTrellisVibertiStep_V4(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

 //-------------------------------------------------------------------------------------------
// Version 4 of the parallel block trellis modulator (SDMTrellisBlock_V2_SPEC.md).
//
// V2 settled the survivor question with one fused Highway kernel per step, but left the
// duplicate pruning and the cap to a scalar loop around the kernel: a binary search plus
// a shift insertion per survivor into a cost ordered list. Measured on this machine that
// loop is 76% of the step (the whole kernel is 13%): it is bound by the dependent load
// chain of the binary search and the unpredictable branches of the insertion, not by work.
//
// V3 replaced that loop with counting ranks, and lost to V2 by 21%: a thousand broadcast
// compare terms per step, each a dependent accumulator addition, are more work than the
// scalar loop they replaced (the counter instrumentation showed the binary search and the
// insertion shift together at 4600 of the 6077 select ticks per step).
//
// V4 replaces the selection with the other classical option, a bitonic sorting network
// over the 64 (cost bits, slot) keys: 21 stages of 672 compare-exchanges in total, every
// stage a set of independent comparators the CPU can pipeline, the slot riding along with
// its cost as the payload. One walk in ascending cost order then keeps the first
// candidate per next state (the inherited hash table) until maxNoPaths survivors are
// found - the same set the base's insertion sort produces; exact cost ties never occur
// on the measured signal, and the spec allows a different tie handling than the base.
// Everything else (calc, path history, hash reset, min cost / output bit, prune and
// compaction) is the V3 kernel unchanged.
//
// If the target has no 128 bit vectors, the step falls back to the base scalar
// implementation, which is idempotent over the state the kernel wrote.
//
// The trellis state stays in the inherited SDMTrellis members. The only added member is
// m_sample, the input sample of the current step: calc() and vibertiStep() are called
// separately by processBits, and the sample is the only thing the fused kernel needs from
// calc(). It is scratch: it is written before every read and is reset with the trellis.
 //-------------------------------------------------------------------------------------------

class ENGINE_EXPORT SDMTrellisBlock_V4 final : public SDMTrellisBlock<float>
{
	public:
		SDMTrellisBlock_V4();
		virtual ~SDMTrellisBlock_V4();

		// Same arguments and meanings as SDMTrellisBlock<float>::init. Calls the base init
		// first and then replaces every worker with a Worker_V4.
		bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
			int warmUp = 0, int overlap = 0, int minBlockLength = 0) override;

	protected:
		// Worker trellis for the blocks after the first, running the same step code as the
		// block object itself.
		class Worker_V4 final : public SDMTrellisBlock<float>::Worker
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
