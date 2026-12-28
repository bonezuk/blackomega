//-------------------------------------------------------------------------------------------
// SDMTrellisMetalStep.h: one step of the trellis on the GPU, for a SIMD-group of 32 lanes. Used by
// the kernel that runs the trellis, SDMTrellisMetal.metal, and by those that test its functions,
// SDMTrellisMetalTest.metal.
//
// One lane per surviving path, and each lane makes both candidates of its path. How it is done
// comes from measurements on an Apple7 GPU (SDMTrellisMetal_LOG.md):
// - The trellis needs to know which candidates are the cheapest, but not their order. The cost
//   that separates the survivors from the others is searched for, by counting with ballots how
//   many candidates are below it. It starts from that of the step before.
// - A path keeps one surviving candidate in its registers. Only the second candidate of a path
//   with two goes through threadgroup memory, to a path that has none.
// - The survivors of a step always have different trellis states, so only a path whose state
//   differs in the top bit alone can lead to the same next state: a table of who holds which
//   state finds it.
// - Branches cost more than most operations that they save. So does simd_shuffle from a lane
//   that is only known at run time: threadgroup memory is much faster.
// - A threadgroup should need no more than 2048 bytes of threadgroup memory, table included: a
//   GPU core then runs 32 of them at a time, and fewer if they need more. With 16 paths and
//   order 9 it is exactly that.
//-------------------------------------------------------------------------------------------
#if !defined(omega_engine_SDMTrellisMetalStep_h)
#define omega_engine_SDMTrellisMetalStep_h
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalCommon.h"

using namespace metal;
using namespace omega::engine;

// Paths per trellis: 16 (two trellises in a SIMD-group) or 32 (one).
constant int NP [[function_constant(0)]];

// The search for the survivors: the tries that always run, and how far the bits of the cost move,
// roughly, for one candidate more or less, in those tries and in the loop after them. They only
// decide how fast the search is. Measured.
constant int c_sdmTries = (NP == 16) ? 3 : 2;
constant int c_sdmFirstStep = (NP == 16) ? (5 << 17) : (5 << 16);
constant int c_sdmSearchStep = (NP == 16) ? (1 << 20) : (3 << 17);

//-------------------------------------------------------------------------------------------

struct SDMMemory
{
	// Who holds each trellis state, 2^order entries per trellis.
	threadgroup uchar *table;
	threadgroup float2 *costs;   // 32: of both candidates
	threadgroup ushort *states;  // 32
	threadgroup float4 *nState;  // 32
	threadgroup float2 *nPath;   // 16
};

#define SDM_DECLARE_MEMORY(name, tableMemory, sub, order) \
	threadgroup float2 name##_costs[32]; \
	threadgroup ushort name##_states[32]; \
	threadgroup float4 name##_nState[32]; \
	threadgroup float2 name##_nPath[16]; \
	const SDMMemory name = { tableMemory + ((sub) << (order)), name##_costs, name##_states, name##_nState, name##_nPath }

//-------------------------------------------------------------------------------------------

static inline uint sdmBallot(bool b)
{
	return (uint)(ulong)simd_ballot(b);
}

// The first lane of the trellis that this lane belongs to, and the lanes of it.
static inline uint sdmBase(uint lane)
{
	return (NP == 16) ? (lane & 16) : 0;
}

static inline uint sdmLanes(uint lane)
{
	return (NP == 16) ? (0xffffu << sdmBase(lane)) : ~0u;
}

//-------------------------------------------------------------------------------------------
// The next state of both candidates, but for the +1 (bit 0) or -1 (bit 1) in d[0], and their
// costs.
//-------------------------------------------------------------------------------------------

static inline float2 sdmStateAndCost(thread const float *s, thread float *d, float cost, float x, constant SDMTrellisMetalStepParams &p)
{
	d[0] = x + s[0] - (p.g[0] * s[1]);
	d[1] = s[0] + s[1];
	d[2] = s[1] + s[2] - (p.g[1] * s[3]);
	d[3] = s[2] + s[3];
	d[4] = s[3] + s[4] - (p.g[2] * s[5]);
	d[5] = s[4] + s[5];
	d[6] = s[5] + s[6] - (p.g[3] * s[7]);
	d[7] = s[6] + s[7];
	float v = x;
	for(int j = 0; j < 8; j++)
	{
		v += p.a[j] * d[j];
	}
	return cost + float2((v + 1.0f) * (v + 1.0f), (v - 1.0f) * (v - 1.0f));
}

//-------------------------------------------------------------------------------------------
// The lowest cost of the trellis, and the output bit: the oldest one of the cheapest path.
//-------------------------------------------------------------------------------------------

static inline float sdmLowestCost(float2 c, uint path, bool ok, uint lane, thread uint &bit)
{
	const float own = ok ? min(c.x, c.y) : 1e30f;
	float lowest;
	if(NP == 32)
	{
		lowest = simd_min(own);
	}
	else
	{
		lowest = min(own, simd_shuffle_xor(own, 8));
		lowest = min(lowest, simd_shuffle_xor(lowest, 4));
		lowest = min(lowest, quad_shuffle_xor(lowest, 2));
		lowest = min(lowest, quad_shuffle_xor(lowest, 1));
	}
	bit = extract_bits(sdmBallot((path >> 31) != 0), ctz(sdmBallot(own == lowest) & sdmLanes(lane)), 1);
	return lowest;
}

//-------------------------------------------------------------------------------------------
// Which of the two candidates lead to the same next state as a cheaper one. Of two that cost
// the same the one of the lower lane stays.
//-------------------------------------------------------------------------------------------

static inline bool2 sdmDuplicates(float2 c, uint path, bool ok, int order, uint lane, SDMMemory mem)
{
	const uint topBit = 1u << (order - 1);
	const uint stateMask = (2 * topBit) - 1;
	const uint state = path & stateMask;
	if(NP == 16)
	{
		// A lane without a path must not touch the table. It writes to its own state, which does not
		// matter: see costs below.
		*(ok ? (mem.table + state) : (threadgroup uchar *)(mem.states + lane)) = (uchar)lane;
	}
	else if(ok)
	{
		mem.table[state] = (uchar)lane;
	}
	// A lane without a path is dearer than any other, so it never makes one a duplicate.
	mem.costs[lane] = ok ? c : float2(1e30f);
	mem.states[lane] = (ushort)state;
	simdgroup_barrier(mem_flags::mem_threadgroup);
	// The entry can be an old one: check that the lane is in this trellis and holds that state now.
	const uint q = mem.table[state ^ topBit] & 31;
	const float2 other = mem.costs[q];
	const bool pair = (mem.states[q] == (state ^ topBit)) && ((q & ~(uint)(NP - 1)) == sdmBase(lane));
	// No barrier here: before the next write to this memory comes the one of sdmViterbiStep.
	// Costs are never negative, so their bits are in the same order as they are.
	return pair && (as_type<uint2>(other) < (as_type<uint2>(c) + (uint)(q < lane)));
}

//-------------------------------------------------------------------------------------------
// The cheapest "wanted" live candidates of the trellis, or all if there are not so many: a bit
// for every lane whose first (x) or second (y) candidate is one of them. The low 6 bits of the
// cost make way for the number of the candidate, so that no two keys are the same and a
// threshold with exactly the wanted number of keys below it always exists. threshold is where
// the search starts and is set to where it ends.
//-------------------------------------------------------------------------------------------

struct SDMSearch
{
	uint2 chosen;
	uint t;        // the threshold
	uint low;      // too few keys are below low, and too many below high
	uint high;
	int missing;   // 0 when done
};

static inline void sdmTry(thread SDMSearch &search, uint2 key, int wanted, uint lanes)
{
	search.chosen = uint2(sdmBallot(key.x < search.t), sdmBallot(key.y < search.t)) & lanes;
	search.missing = wanted - (int)(popcount(search.chosen.x) + popcount(search.chosen.y));
}

static inline void sdmBounds(thread SDMSearch &search)
{
	search.low = (search.missing > 0) ? search.t : search.low;
	search.high = (search.missing < 0) ? search.t : search.high;
}

static inline void sdmNext(thread SDMSearch &search)
{
	sdmBounds(search);
	const uint next = search.t + (uint)(search.missing * c_sdmSearchStep);
	const uint middle = search.low + ((search.high - search.low) >> 1);
	search.t = (search.missing == 0) ? search.t : ((next > search.low && next < search.high) ? next : middle);
}

static inline uint2 sdmSelect(float2 c, bool2 live, int wanted, uint lane, thread uint &threshold)
{
	const uint2 key = select(uint2(~0u), (as_type<uint2>(c) & ~63u) | uint2(lane, lane + 32), live);
	const uint lanes = sdmLanes(lane);
	const uint2 all = uint2(sdmBallot(live.x), sdmBallot(live.y)) & lanes;
	const bool isAll = (int)(popcount(all.x) + popcount(all.y)) <= wanted;
	SDMSearch search = { all, threshold, 0, ~0u, 0 };
	for(int i = 0; i < c_sdmTries; i++)
	{
		sdmTry(search, key, wanted, lanes);
		search.missing = isAll ? 0 : search.missing;
		if(NP == 16)
		{
			sdmBounds(search);
		}
		search.t += (uint)(search.missing * c_sdmFirstStep);
	}
	// With 16 paths one of the two trellises can be done before the other. That is all right: a
	// ballot has no bits for lanes that do not take part, and each trellis only looks at its own.
	while(search.missing != 0)
	{
		sdmTry(search, key, wanted, lanes);
		sdmNext(search);
	}
	threshold = search.t;
	return isAll ? all : search.chosen;
}

//-------------------------------------------------------------------------------------------
// From the candidates (d, c) of the paths to the paths of the next step, in no particular order.
// Returns the output bit, the same in every lane of the trellis.
//-------------------------------------------------------------------------------------------

static inline uint sdmViterbiStep(thread const float *d, float2 c, thread float *s, thread float &cost, thread uint &path,
	thread bool &ok, int order, uint lane, SDMMemory mem, thread uint &threshold)
{
	uint bit;
	const float lowest = sdmLowestCost(c, path, ok, lane, bit);
	const bool2 dup = sdmDuplicates(c, path, ok, order, lane, mem);
	const bool2 live = (ok && ((path >> 31) == bit)) && !dup;
	const uint2 chosen = sdmSelect(c, live, NP, lane, threshold);

	// The n-th lane with two survivors gives its second one to the n-th lane with none. There are
	// never more of the first than of the second, and so at most NP / 2.
	const uint two = chosen.x & chosen.y;
	const uint none = ~(chosen.x | chosen.y) & sdmLanes(lane);
	const uint own = 1u << lane;
	const uint base = sdmBase(lane) >> 1;
	if((two & own) != 0)
	{
		const uint t = base + popcount(two & (own - 1));
		mem.nState[2 * t] = float4(d[0] - 1.0f, d[1], d[2], d[3]);
		mem.nState[(2 * t) + 1] = float4(d[4], d[5], d[6], d[7]);
		mem.nPath[t] = float2(c.y - lowest, as_type<float>((path << 1) | 1));
	}
	simdgroup_barrier(mem_flags::mem_threadgroup);
	const bool second = (chosen.x & own) == 0;
	s[0] = d[0] + (second ? -1.0f : 1.0f);
	for(int i = 1; i < 8; i++)
	{
		s[i] = d[i];
	}
	cost = (second ? c.y : c.x) - lowest;
	path = (path << 1) | (uint)second;
	const uint n = popcount(none & (own - 1));
	const bool isNone = (none & own) != 0;
	ok = !isNone || (n < popcount(two));
	if(isNone)
	{
		// A lane that gets nothing reads something, which does not matter.
		const uint t = base + min(n, (uint)(NP / 2) - 1);
		const float4 h0 = mem.nState[2 * t];
		const float4 h1 = mem.nState[(2 * t) + 1];
		for(int i = 0; i < 4; i++)
		{
			s[i] = h0[i];
			s[i + 4] = h1[i];
		}
		cost = mem.nPath[t].x;
		path = as_type<uint>(mem.nPath[t].y);
	}
	// No barrier here: before the next write to this memory comes the one of sdmDuplicates.
	return bit;
}

//-------------------------------------------------------------------------------------------

// The samples that a SIMD-group reads at a time.
constant int c_sdmSamplesPerRead = 16;

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
