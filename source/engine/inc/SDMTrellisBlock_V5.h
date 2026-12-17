	 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISBLOCK_V5_H
#define __OMEGA_ENGINE_SDMTRELLISBLOCK_V5_H
	 //-------------------------------------------------------------------------------------------

#include "engine/inc/EngineDLL.h"
#include "engine/inc/SDMTrellisBlock.h"

	 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
	 //-------------------------------------------------------------------------------------------
// V5 Viberti step kernel (source/engine/src/SDMTrellisSIMD.cxx): the V4 kernel with the
// sorting network run on packed keys. E1 packs each survivor's cost bits and its slot
// into one uint32 (the six stolen mantissa bits carry the slot), so the bitonic network
// (21 stages, 672 compare-exchanges) sorts 16 uint32 vectors with no payload vectors:
// 16 live vectors instead of 32 and three-op comparators. A stable insertion-sort
// fixup restores the exact order inside every 64-ULP quantisation bucket, then one
// walk in ascending (cost, slot) order keeps the first candidate per state until
// maxNoPaths survivors are found. src / dest are the current and next trellis states,
// noCandidates the number of current candidates (1 to c_maxNoSDMTrellisPaths). The
// winning output bit, its cost and the number of final candidates are written to the
// out parameters. Returns false when this target has no 128 bit vectors; the caller
// then runs the base scalar step instead.
//
// Engine internal: defined in SDMTrellisSIMD.cxx (Highway dynamic dispatch), called from
// SDMTrellisBlock_V5.cxx. Not exported, both live in the engine library.

bool sdmTrellisVibertiStep_V5(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

	 //-------------------------------------------------------------------------------------------
// Version 5 of the parallel block trellis modulator (SDMTrellisBlock_V2_SPEC.md).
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
// V4 replaced the selection with a bitonic sorting network over the 64 (cost bits, slot)
// keys - 21 stages, 672 compare-exchanges, the slot riding along as the payload - and
// won by 97% over V2. Rdtsc instrumentation of V4 showed the network is 45% of the step
// and spill-bound: the (cost, payload) form keeps 32 vectors live against 16 XMM
// registers, so the compiler streams the network through the stack.
//
// V5 removes the payload: the slot moves into the six low mantissa bits of the cost, so
// the network sorts 16 packed uint32 keys (16 live vectors, three-op cross comparators)
// and the walk reads the slot from the key. Quantisation can only reorder costs inside
// one 64-ULP bucket; a stable insertion-sort fixup over the raw cost bits restores the
// exact (cost, slot) order, so the selection set is the base's set and only the order
// inside equal-cost runs differs (descending slot in the base, ascending here), which
// the spec allows. Everything else is the V4 kernel unchanged.
//
// If the target has no 128 bit vectors, the step falls back to the base scalar
// implementation, which is idempotent over the state the kernel wrote.
//
// The trellis state stays in the inherited SDMTrellis members. The only added member is
// m_sample, the input sample of the current step: calc() and vibertiStep() are called
// separately by processBits, and the sample is the only thing the fused kernel needs from
// calc(). It is scratch: it is written before every read and is reset with the trellis.
	 //-------------------------------------------------------------------------------------------

class ENGINE_EXPORT SDMTrellisBlock_V5 final : public SDMTrellisBlock<float>
{
	public:
		SDMTrellisBlock_V5();
		virtual ~SDMTrellisBlock_V5();

		// Same arguments and meanings as SDMTrellisBlock<float>::init. Calls the base init
		// first and then replaces every worker with a Worker_V5.
		bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
			int warmUp = 0, int overlap = 0, int minBlockLength = 0) override;

	protected:
		// Worker trellis for the blocks after the first, running the same step code as the
		// block object itself.
		class Worker_V5 final : public SDMTrellisBlock<float>::Worker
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
