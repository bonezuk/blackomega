//-------------------------------------------------------------------------------------------
// SDMTrellisMetal_V1.metal: iteration 1 of the trellis step.
//
// One lane of a SIMD-group per surviving path. Each lane makes both candidates of its path.
// The survivors of a step always have different trellis states, so only a parent whose state
// differs in the top bit alone can lead to the same next state: a table of who holds which
// state finds it. The candidates are ranked by counting how many are cheaper, and the kept ones
// go through threadgroup memory to the lane of their rank.
//-------------------------------------------------------------------------------------------

#include "SDMTrellisMetalCommon.h"

using namespace metal;
using namespace omega::engine;

// Paths per trellis: 16 (two trellises in a SIMD-group) or 32 (one).
constant int NP [[function_constant(0)]];

//-------------------------------------------------------------------------------------------

struct SDMMemory
{
	// Who holds each trellis state, 2^order entries per trellis.
	threadgroup uchar *table;
	threadgroup uint4 *keys;     // 16
	threadgroup float4 *nState;  // 64
	threadgroup float2 *nPath;   // 32
};

#define SDM_DECLARE_MEMORY(name, tableMemory, sub, order) \
	threadgroup uint4 name##_keys[16]; \
	threadgroup float4 name##_nState[64]; \
	threadgroup float2 name##_nPath[32]; \
	const SDMMemory name = { tableMemory + ((sub) << (order)), name##_keys, name##_nState, name##_nPath }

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
	bit = simd_shuffle(path, (ushort)ctz(sdmBallot(own == lowest) & sdmLanes(lane))) >> 31;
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
	simdgroup_barrier(mem_flags::mem_threadgroup);
	// The entry can be an old one: check that the lane is in this trellis and holds that state now.
	const ushort q = (ushort)(mem.table[state ^ topBit] & 31);
	const uint okMask = sdmBallot(ok);
	const uint otherPath = simd_shuffle(path, q);
	const float2 otherCost = simd_shuffle(c, q);
	const bool pair = ((okMask >> q) & 1) && (((otherPath ^ path) & stateMask) == topBit) && ((q & ~(NP - 1)) == sdmBase(lane));
	return pair && ((q < lane) ? (otherCost <= c) : (otherCost < c));
}

//-------------------------------------------------------------------------------------------
// The rank of each live candidate among those of its trellis. The low 6 bits of the cost make
// way for the number of the candidate, so that no two keys are the same.
//-------------------------------------------------------------------------------------------

static inline ushort2 sdmRank(float2 c, bool2 live, uint lane, SDMMemory mem)
{
	const uint2 key = select(uint2(~0u), (as_type<uint2>(c) & ~63u) | uint2(lane, lane + 32), live);
	((threadgroup uint2 *)mem.keys)[lane] = key;
	simdgroup_barrier(mem_flags::mem_threadgroup);
	ushort2 rank = 0;
	const int from = (int)(sdmBase(lane) >> 1);
	for(int i = 0; i < NP / 2; i++)
	{
		const uint4 k = mem.keys[from + i];
		const ushort4 a = ushort4(k < key.x);
		const ushort4 b = ushort4(k < key.y);
		rank.x += a.x + a.y + a.z + a.w;
		rank.y += b.x + b.y + b.z + b.w;
	}
	return rank;
}

//-------------------------------------------------------------------------------------------
// From the candidates (d, c) of the paths to the paths of the next step. Returns the output
// bit, the same in every lane of the trellis.
//-------------------------------------------------------------------------------------------

static inline uint sdmViterbiStep(thread const float *d, float2 c, thread float *s, thread float &cost, thread uint &path,
	thread bool &ok, int order, uint lane, SDMMemory mem, thread uint &)
{
	uint bit;
	const float lowest = sdmLowestCost(c, path, ok, lane, bit);
	const bool2 dup = sdmDuplicates(c, path, ok, order, lane, mem);
	const bool2 live = (ok && ((path >> 31) == bit)) && !dup;
	const ushort2 rank = sdmRank(c, live, lane, mem);

	const uint base = sdmBase(lane);
	const uint lanes = sdmLanes(lane);
	const bool2 keep = live && (rank < (ushort)NP);
	const uint n = popcount(sdmBallot(keep.x) & lanes) + popcount(sdmBallot(keep.y) & lanes);
	for(int j = 0; j < 2; j++)
	{
		if(keep[j])
		{
			const uint t = base + rank[j];
			mem.nState[2 * t] = float4(d[0] + (j ? -1.0f : 1.0f), d[1], d[2], d[3]);
			mem.nState[(2 * t) + 1] = float4(d[4], d[5], d[6], d[7]);
			mem.nPath[t] = float2(c[j] - lowest, as_type<float>((path << 1) | j));
		}
	}
	simdgroup_barrier(mem_flags::mem_threadgroup);
	ok = (lane - base) < n;
	const float4 h0 = mem.nState[2 * lane];
	const float4 h1 = mem.nState[(2 * lane) + 1];
	s[0] = h0.x;
	s[1] = h0.y;
	s[2] = h0.z;
	s[3] = h0.w;
	s[4] = h1.x;
	s[5] = h1.y;
	s[6] = h1.z;
	s[7] = h1.w;
	cost = mem.nPath[lane].x;
	path = as_type<uint>(mem.nPath[lane].y);
	simdgroup_barrier(mem_flags::mem_threadgroup);
	return bit;
}

//-------------------------------------------------------------------------------------------

#define SDM_KERNEL(name) name##_V1
#include "SDMTrellisMetalKernels.h"

//-------------------------------------------------------------------------------------------
