//-------------------------------------------------------------------------------------------
// SDMTrellisMetal_V2.metal: iteration 2 of the trellis step.
//
// The trellis needs to know which candidates are the cheapest, but not their order, and most
// paths have exactly one candidate that stays. So:
// - The cost that separates the survivors from the others is searched for, by counting with
//   ballots how many candidates are below it. It starts from the cost of the step before and
//   takes about 3 tries.
// - A path keeps one surviving candidate in its registers. Only the second candidate of a path
//   with two goes through threadgroup memory, to a path that has none.
// - Threadgroup memory rather than simd_shuffle to read from a lane that only the GPU knows:
//   measured on an Apple7 GPU it is much faster.
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalCommon.h"

using namespace metal;
using namespace omega::engine;

// Paths per trellis: 16 (two trellises in a SIMD-group) or 32 (one).
constant int NP [[function_constant(0)]];

// How far the bits of the cost move, roughly, for one candidate more or less. It only decides
// how fast the search is. Measured.
constant int c_sdmSearchStep = (NP == 16) ? (3 << 18) : (1 << 19);

//-------------------------------------------------------------------------------------------

struct SDMMemory
{
	// Who holds each trellis state, 2^order entries per trellis.
	threadgroup uchar *table;
	threadgroup float4 *own;     // 32: the costs of both candidates, the path, is it in use
	threadgroup float4 *nState;  // 32
	threadgroup float2 *nPath;   // 16
};

#define SDM_DECLARE_MEMORY(name, tableMemory, sub, order) \
	threadgroup float4 name##_own[32]; \
	threadgroup float4 name##_nState[32]; \
	threadgroup float2 name##_nPath[16]; \
	const SDMMemory name = { tableMemory + ((sub) << (order)), name##_own, name##_nState, name##_nPath }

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
		const float m0 = simd_min((lane < 16) ? own : 1e30f);
		const float m1 = simd_min((lane < 16) ? 1e30f : own);
		lowest = (lane < 16) ? m0 : m1;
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
	if(ok)
	{
		mem.table[state] = (uchar)lane;
	}
	mem.own[lane] = float4(c, as_type<float>(path), as_type<float>((uint)ok));
	simdgroup_barrier(mem_flags::mem_threadgroup);
	// The entry can be an old one: check that the lane is in this trellis and holds that state now.
	const uint q = mem.table[state ^ topBit] & 31;
	const float4 other = mem.own[q];
	simdgroup_barrier(mem_flags::mem_threadgroup);
	const bool pair = (as_type<uint>(other.w) != 0) && (((as_type<uint>(other.z) ^ path) & stateMask) == topBit) &&
		((q & ~(uint)(NP - 1)) == sdmBase(lane));
	return pair && ((q < lane) ? (other.xy <= c) : (other.xy < c));
}

//-------------------------------------------------------------------------------------------
// The cheapest "wanted" live candidates of the trellis, or all if there are not so many: a bit
// for every lane whose first (x) or second (y) candidate is one of them. The low 6 bits of the
// cost make way for the number of the candidate, so that no two keys are the same and a
// threshold with exactly the wanted number of keys below it always exists. threshold is where
// the search starts and is set to where it ends.
//-------------------------------------------------------------------------------------------

static inline uint2 sdmSelect(float2 c, bool2 live, int wanted, uint lane, thread uint &threshold)
{
	const uint2 key = select(uint2(~0u), (as_type<uint2>(c) & ~63u) | uint2(lane, lane + 32), live);
	const uint lanes = sdmLanes(lane);
	uint2 chosen = uint2(sdmBallot(live.x), sdmBallot(live.y)) & lanes;
	// With 16 paths only one of the two trellises may be in here. That is all right: a ballot has
	// no bits for lanes that do not take part, and each trellis only looks at its own.
	if((int)(popcount(chosen.x) + popcount(chosen.y)) > wanted)
	{
		// Too few keys are below low, and too many below high.
		uint low = 0;
		uint high = ~0u;
		uint t = threshold;
		while(true)
		{
			chosen = uint2(sdmBallot(key.x < t), sdmBallot(key.y < t)) & lanes;
			const int missing = wanted - (int)(popcount(chosen.x) + popcount(chosen.y));
			if(missing == 0)
			{
				break;
			}
			if(missing > 0)
			{
				low = t;
			}
			else
			{
				high = t;
			}
			const uint next = t + (uint)(missing * c_sdmSearchStep);
			t = (next > low && next < high) ? next : (low + ((high - low) >> 1));
		}
		threshold = t;
	}
	return chosen;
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
	ok = true;
	if((none & own) != 0)
	{
		const uint n = popcount(none & (own - 1));
		ok = (n < popcount(two));
		if(ok)
		{
			const float4 h0 = mem.nState[2 * (base + n)];
			const float4 h1 = mem.nState[(2 * (base + n)) + 1];
			for(int i = 0; i < 4; i++)
			{
				s[i] = h0[i];
				s[i + 4] = h1[i];
			}
			cost = mem.nPath[base + n].x;
			path = as_type<uint>(mem.nPath[base + n].y);
		}
	}
	simdgroup_barrier(mem_flags::mem_threadgroup);
	return bit;
}

//-------------------------------------------------------------------------------------------

#define SDM_KERNEL(name) name##_V2
#define SDM_SELECTS
#define SDM_INPUT_IN_THREADGROUP 32
#include "SDMTrellisMetalKernels.h"

//-------------------------------------------------------------------------------------------
