 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISBLOCK_V3_H
#define __OMEGA_ENGINE_SDMTRELLISBLOCK_V3_H
 //-------------------------------------------------------------------------------------------

#include "engine/inc/EngineDLL.h"
#include "engine/inc/SDMTrellisBlock.h"

 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
 //-------------------------------------------------------------------------------------------
// V3 Viberti step kernel (source/engine/src/SDMTrellisSIMD.cxx): the V2 fused kernel plus
// a batch selection phase that replaces the caller's binary-search insertion sort. The
// kernel covers calc, the path history step, the hash reset for the states this step can
// reach, the min cost / output bit selection, the prune and compaction of the survivors,
// and the selection of the final list: every survivor counts how many other survivors
// rank below it (branch free, no dependency chain), one scatter inverts the ranks and one
// walk in ascending cost order keeps the first candidate per state until maxNoPaths
// survivors are found. src / dest are the current and next trellis states, noCandidates
// the number of current candidates (1 to c_maxNoSDMTrellisPaths). The winning output bit,
// its cost and the number of final candidates are written to the out parameters. Returns
// false when this target has no 128 bit vectors; the caller then runs the base scalar
// step instead.
//
// Engine internal: defined in SDMTrellisSIMD.cxx (Highway dynamic dispatch), called from
// SDMTrellisBlock_V3.cxx. Not exported, both live in the engine library.

bool sdmTrellisVibertiStep_V3(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

 //-------------------------------------------------------------------------------------------
// Version 3 of the parallel block trellis modulator (SDMTrellisBlock_V2_SPEC.md).
//
// V2 settled the survivor question with one fused Highway kernel per step, but left the
// duplicate pruning and the cap to a scalar loop around the kernel: a binary search plus
// a shift insertion per survivor into a cost ordered list. Measured on this machine that
// loop is 76% of the step (the whole kernel is 13%): it is bound by the dependent load
// chain of the binary search and the unpredictable branches of the insertion, not by work.
//
// V3 replaces that loop with the sub-algorithm the spec lists under "Selection of the
// survivors" and the CUDA implementation uses for the same purpose ("each survivor finds
// its rank by COUNTING the keys below it - no sort, no dependency chain"), translated to
// 4 lane Highway:
//
//   - the kernel (sdmTrellisVibertiStep_V3) keeps the V2 phases (calc, path history, min
//     cost / output bit, prune and compaction) and adds the selection: every survivor
//     counts in parallel how many other survivors rank below it, rank[i] = the number of
//     j with cost_j < cost_i plus the number of j < i with cost_j == cost_i. The second
//     term breaks exact cost ties by index, the order the base scans in, so the ranks are
//     a permutation of 0..63 even if exact ties ever occur (they never occur on the
//     measured signal);
//   - one scatter inverts the ranks; one walk in ascending cost order keeps the first
//     candidate per next state (the inherited hash table) until maxNoPaths survivors are
//     found. That is the same set and the same order the base's insertion sort produces:
//     the lowest cost paths with distinct next states that agree with the cheapest
//     candidate on the output bit;
//   - the hash reset for the states this step can reach moved into the kernel, so one
//     kernel call covers the whole step and the scalar glue is only the fallback and
//     copyStates.
//
// If the target has no 128 bit vectors, the step falls back to the base scalar
// implementation, which is idempotent over the state the kernel wrote.
//
// The trellis state stays in the inherited SDMTrellis members. The only added member is
// m_sample, the input sample of the current step: calc() and vibertiStep() are called
// separately by processBits, and the sample is the only thing the fused kernel needs from
// calc(). It is scratch: it is written before every read and is reset with the trellis.
 //-------------------------------------------------------------------------------------------

class ENGINE_EXPORT SDMTrellisBlock_V3 final : public SDMTrellisBlock<float>
{
	public:
		SDMTrellisBlock_V3();
		virtual ~SDMTrellisBlock_V3();

		// Same arguments and meanings as SDMTrellisBlock<float>::init. Calls the base init
		// first and then replaces every worker with a Worker_V3.
		bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
			int warmUp = 0, int overlap = 0, int minBlockLength = 0) override;

	protected:
		// Worker trellis for the blocks after the first, running the same step code as the
		// block object itself.
		class Worker_V3 final : public SDMTrellisBlock<float>::Worker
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
