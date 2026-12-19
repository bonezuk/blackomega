	 //-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_SDMTRELLISBLOCKSIMD_H
#define __OMEGA_ENGINE_SDMTRELLISBLOCKSIMD_H
	 //-------------------------------------------------------------------------------------------

#include "engine/inc/EngineDLL.h"
#include "engine/inc/SDMTrellisBlock.h"

	 //-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
	 //-------------------------------------------------------------------------------------------
// 4 lane Viterbi step kernel (source/engine/src/SDMTrellisSIMD.cxx): the V5 kernel without
// the same-bucket fixup. E1 packs each survivor's cost bits and its slot into one
// uint32 (the six stolen mantissa bits carry the slot), so the bitonic network
// (21 stages, 672 compare-exchanges) sorts 16 uint32 vectors with no payload vectors:
// 16 live vectors instead of 32 and three-op comparators. One walk in ascending
// (bucket, slot) order keeps the first candidate per state until maxNoPaths survivors
// are found; inside a bucket run the keys keep their ascending slot order instead of
// being re-sorted by their raw costs, a tie handling the spec allows. V10 tags every hash
// mark with the step's generation (gen): an entry belongs to this step when its high bits
// equal gen, so the kernel runs no hash reset (V8's B2) and the walk gains one compare
// per candidate. src / dest are the current and next trellis states,
// noCandidates the number of current candidates (1 to c_maxNoSDMTrellisPaths). The
// winning output bit, its cost and the number of final candidates are written to the
// out parameters. Returns false when this target has no 128 bit vectors; the caller
// then runs the base scalar step instead.
//
// V11 fuses the base's copyStates into the walk: each kept survivor's eight state
// vectors, cost and path move from dest's slot to src's compact position as the
// walk keeps it, so the caller runs no second pass over the survivor data (the
// glue drops its copyStates call). The values and positions are exactly what
// copyStates writes: the output is bit-identical. Everything else is the V10
// kernel.
//
// V12 changes only how the network's 176 intra-vector comparators compare: through a
// signed BitCast view of the packed keys. Every key is below 0x80000000 (the cost bits
// of non-negative floats, the padding 0x7f800000), so signed and unsigned orderings
// agree and the sorted output is bit-identical, while Highway lowers a signed
// less-than to a bare pcmpgtd: unsigned Lt costs a sign-flip trick, two extra pxors
// per row, 352 wasted ops per step. Everything else is the V11 kernel unchanged.
//
// Engine internal: defined in SDMTrellisSIMD.cxx (Highway dynamic dispatch), called from
// SDMTrellisBlockSIMD.cxx. Not exported, both live in the engine library.

bool sdmTrellisViterbiStep_4Lanes(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

	 //-------------------------------------------------------------------------------------------
// 8 lane Viterbi step kernel (source/engine/src/SDMTrellisSIMD.cxx): the kernel above
// widened to 256 bit vectors. Same arguments and results, and it reads and writes the
// trellis state in the same layout, so one trellis can be stepped by either kernel.
// The filter, the path history, the prune / compact and the key packing handle 8 slots
// per vector, the min cost scan is vectorised (same tie handling as the scalar scan),
// the sorting network is laid out for 8 vectors of 8 lanes, and the walk is unchanged.
// Returns false, having done nothing, when the Highway target in use has no 256 bit
// vectors; is8LanesFloatSupported() (SDMTrellis.h) says whether it will run.
//
// Engine internal, as the 4 lane kernel.

bool sdmTrellisViterbiStep_8Lanes(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

	 //-------------------------------------------------------------------------------------------
// Low (16 path) 4 lane Viterbi step kernel (source/engine/src/SDMTrellisSIMD.cxx): the
// 4 lane kernel above with 16 paths kept, so every step evaluates 32 candidates instead of
// 64. Same arguments and results and the same state layout; the buffers and the sorting
// network hold 32 keys instead of 64. Returns false, having done nothing, when maxNoPaths
// or noCandidates is above 16 (the caller then runs the base scalar step with the 16 paths
// init() set) or when the Highway target in use has no 128 bit vectors.
//
// Engine internal, as the kernels above.

bool sdmTrellisViterbiStep_4Lanes_Paths16(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

	 //-------------------------------------------------------------------------------------------
// Low (16 path) 8 lane Viterbi step kernel (source/engine/src/SDMTrellisSIMD.cxx): the
// 8 lane kernel above with 16 paths kept, so every step evaluates 32 candidates instead of
// 64. Same arguments and results and the same state layout; the buffers and the sorting
// network hold 32 keys instead of 64. Returns false, having done nothing, when maxNoPaths
// or noCandidates is above 16 (the caller then runs the base scalar step with the 16 paths
// init() set) or when the Highway target in use has no 256 bit vectors.
//
// Engine internal, as the kernels above.

bool sdmTrellisViterbiStep_8Lanes_Paths16(SDMTrellisStates_Float *src, SDMTrellisStates_Float *dest,
	const SDMTrellisBlockFilter_Float *filter, float x, int noCandidates, int maxNoPaths,
	uint32_t pathMask, uint32_t trellisMask, uint32_t latencyMask, int *stateHashTable, int gen,
	int *oBitOut, float *minCostOut, int *noCandidatesOut);

	 //-------------------------------------------------------------------------------------------
// The SIMD parallel block trellis modulator. It was SDMTrellisBlock_V12, the last
// iteration of the campaign in SDMTrellisBlock_V2_SPEC.md; the V numbers in this file
// are that campaign's iterations (SDMTrellisBlock_V2_LOG.md has their records).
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
// and the walk reads the slot from the key. V5 re-sorted every equal-bucket run with a
// stable insertion sort; rdtsc measurements showed that scan is pure overhead on real
// signals (bucket runs of length > 1 are rare), so V8 drops it: the walk runs in
// ascending (bucket, slot) order and inside a bucket run the keys keep their ascending
// slot order, which the spec allows. Everything else is the V5 kernel unchanged.
//
// V10 removes the hash reset (B2, ~2 * noCandidates random stores per step): every mark
// is tagged with the step's generation, (gen << 6) | slot, and the walk treats an entry
// as a mark of this step only when its high bits equal gen. Marks from earlier steps are
// stale without a reset. The caller keeps gen per trellis object, zeroes the table at
// init (the kernel reads it without a reset loop, so garbage must not be able to match a
// generation) and when gen wraps, and the base scalar fallback is safe because the base
// step resets every entry it reads before reading it. Everything else is the V8 kernel
// unchanged.
//
// V11 fuses the base's copyStates into the kernel's walk: the walk moves each kept
// survivor's states, cost and path into src at its compact position as it keeps it,
// so the block's viterbiStep runs no copyStates pass after the kernel. The values
// and positions are exactly what copyStates writes: the output is bit-identical.
// Everything else is the V10 class unchanged.
//
// V12 compares the network's intra-vector keys through a signed BitCast view: every
// key is below 0x80000000 (the cost bits of non-negative floats, the padding
// 0x7f800000), so the ordering is unchanged and the output is bit-identical, but
// Highway lowers the signed less-than to a bare pcmpgtd instead of unsigned Lt's two
// extra pxors per row. Everything else is the V11 class unchanged.
//
// If the target has no 128 bit vectors, the step falls back to the base scalar
// implementation, which is idempotent over the state the kernel wrote.
//
// The step kernel exists in two widths. The 4 lane kernel (128 bit vectors) is the
// kernel described above. The 8 lane kernel (256 bit vectors, AVX2 and up) is the same
// step widened; see sdmTrellisViterbiStep_8Lanes. init() picks the kernel for the
// block object and all its workers: by default the 8 lane kernel when the CPU has 8
// lane float SIMD (is8LanesFloatSupported()) and the 4 lane kernel otherwise.
// setLanes() overrides the choice, for the tests that cover both kernels; lanes() says
// which kernel init() picked.
//
// The trellis state stays in the inherited SDMTrellis members. The added members are
// m_sample, the input sample of the current step (calc() and viterbiStep() are called
// separately by processBits, and the sample is the only thing the fused kernel needs from
// calc(); it is scratch: it is written before every read and is reset with the trellis),
// and m_hashGen, the generation the hash marks carry (it advances with every kernel step
// and wraps by zeroing the table).
	 //-------------------------------------------------------------------------------------------

class ENGINE_EXPORT SDMTrellisBlockSIMD final : public SDMTrellisBlock<float>
{
	public:
		// Width of the step kernel.
		typedef enum
		{
			e_lanesAuto = 0, // 8 lanes when the CPU supports it, otherwise 4 lanes.
			e_lanes4 = 4,    // The 4 lane kernel (128 bit vectors).
			e_lanes8 = 8     // The 8 lane kernel (256 bit vectors).
		} Lanes;

		// Number of trellis paths kept per step. High keeps 32 paths, so every step
		// evaluates 64 candidates (each path has two children). Low keeps 16 paths and
		// evaluates 32 candidates: fewer DSD samples per second of work, for a caller
		// whose CPU cannot sustain High in real time.
		typedef enum
		{
			e_pathsLow = 16,  // 16 paths, 32 candidates per step.
			e_pathsHigh = 32  // 32 paths, 64 candidates per step (the default).
		} Paths;

	public:
		SDMTrellisBlockSIMD();
		virtual ~SDMTrellisBlockSIMD();

		// Chooses the step kernel. Takes effect at the next init(); the default is
		// e_lanesAuto. With e_lanes8 on a CPU without 8 lane float SIMD init() fails.
		void setLanes(Lanes lanes);

		// The kernel width init() picked: 4 or 8. Before the first successful init() it
		// is 0.
		int lanes() const;

		// The number of paths kept per step. Takes effect at the next init(); the default
		// is e_pathsHigh.
		void setPaths(Paths paths);

		// The number of paths init() set: 16 or 32. Before the first successful init() it
		// is 0.
		int paths() const;

		// Same arguments and meanings as SDMTrellisBlock<float>::init. Calls the base init
		// first and then replaces every worker with a WorkerSIMD.
		bool init(int dsdRate, int trellisOrder, int latency, int noThreads = 0,
			int warmUp = 0, int overlap = 0, int minBlockLength = 0) override;

	protected:
		// Worker trellis for the blocks after the first, running the same step code as the
		// block object itself.
		class WorkerSIMD final : public SDMTrellisBlock<float>::Worker
		{
			public:
				WorkerSIMD();

				// Zero the hash table right after init: the SIMD kernels read the table
				// without a reset loop, so garbage must not be able to match a
				// generation. Call after init and before the first step.
				void zeroHashTable();

				// The kernel width of the block object: 4 or 8. Call after init and
				// before the first step.
				void setLanes(int lanes);

				// The number of paths of the block object: 16 or 32. Call after init and
				// before the first step.
				void setPaths(int paths);

			protected:
				void calc(float sample) override;
				int viterbiStep() override;

				void resetTrellis() override;
				void resetTrellis(float firstIntegrator) override;
				void copyTrellisFrom(const SDMTrellis<float>& other) override;

				float m_sample;
				int m_hashGen;
				int m_lanes;
				int m_paths;
		};

		void calc(float sample) override;
		int viterbiStep() override;

		void resetTrellis() override;
		void resetTrellis(float firstIntegrator) override;
		void copyTrellisFrom(const SDMTrellis<float>& other) override;

		float m_sample;
		int m_hashGen;
		Lanes m_lanesRequest;
		int m_lanes;
		Paths m_pathsRequest;
		int m_paths;
};

	 //-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
	 //-------------------------------------------------------------------------------------------
#endif
	 //-------------------------------------------------------------------------------------------
