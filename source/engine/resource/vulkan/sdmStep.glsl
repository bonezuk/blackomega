//-------------------------------------------------------------------------------------------
// One step of the trellis, for a subgroup of 32 lanes. Used by the shader that runs the trellis,
// sdmRun.comp, and by the one that tests its functions, sdmTestStep.comp.
//
// One lane per surviving path, and each lane makes both candidates of its path:
// - The trellis needs to know which candidates are the cheapest, but not their order. The cost
//   that separates the survivors from the others is searched for, by counting with ballots how
//   many candidates are below it. It starts from that of the step before.
// - A path keeps one surviving candidate in its registers. Only the second candidate of a path
//   with two goes through shared memory, to a path that has none.
// - The survivors of a step always have different trellis states, so only a path whose state
//   differs in the top bit alone can lead to the same next state: a table of who holds which
//   state finds it.
//
// With 16 paths a subgroup holds two trellises. Both always take the same way through the code:
// Vulkan does not promise what a ballot in a branch sees when only some lanes enter it.
//
// Measured on this GPU (RTX 2080 SUPER, the compare.sh medians of the step-6 iterations): the
// votes that ask the subgroup are load-bearing, not overhead; leaving them out for 32 paths
// cost 8 %, and an equivalent !subgroupAll form cost 3 %. A double-buffered prefetch of the
// samples was flat: the latency is already hidden, or the barrier waits for it. The counts of
// tries per step (2 or 3) and of thresholds are not levers either: the search loop is not
// tunable through them. This design is the fastest of everything measured.
//-------------------------------------------------------------------------------------------

// Paths per trellis: 16 (two trellises in a subgroup) or 32 (one), and the order of the trellis.
layout(constant_id = 0) const int NP = 16;
layout(constant_id = 1) const int ORDER = 9;

// The search for the survivors: the tries that always run, and how far the bits of the cost move,
// roughly, for one candidate more or less, in those tries and in the loop after them. They only
// decide how fast the search is.
const int c_sdmTries = (NP == 16) ? 3 : 2;
const int c_sdmFirstStep = (NP == 16) ? (5 << 17) : (5 << 16);
const int c_sdmSearchStep = (NP == 16) ? (1 << 20) : (3 << 17);
// Where the search starts in the first step of all.
const uint c_sdmFirstThreshold = 0x40400000u;

const int c_sdmStates = 1 << ORDER;
const int c_sdmTableSize = c_sdmStates * (32 / NP);

// Who holds each trellis state, 2^ORDER entries per trellis.
shared uint8_t s_table[c_sdmTableSize];
shared vec2 s_costs[32];	// of both candidates
shared uint16_t s_states[32];
shared vec4 s_nState[32];
shared uvec2 s_nPath[16];

//-------------------------------------------------------------------------------------------

// The first lane of the trellis that this lane belongs to, and the lanes of it.
uint sdmBase(uint lane)
{
	return (NP == 16) ? (lane & 16u) : 0u;
}

uint sdmLanes(uint lane)
{
	return (NP == 16) ? (0xffffu << sdmBase(lane)) : ~0u;
}

//-------------------------------------------------------------------------------------------
// The next state of both candidates, but for the +1 (bit 0) or -1 (bit 1) in d[0], and their
// costs.
//-------------------------------------------------------------------------------------------

vec2 sdmStateAndCost(float s[8], out float d[8], float cost, float x, SDMStepParams p)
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
	return cost + vec2((v + 1.0) * (v + 1.0), (v - 1.0) * (v - 1.0));
}

//-------------------------------------------------------------------------------------------
// The lowest cost of the trellis, and the output bit: the oldest one of the cheapest path.
//-------------------------------------------------------------------------------------------

float sdmLowestCost(vec2 c, uint path, bool ok, uint lane, out uint bit)
{
	const float own = ok ? min(c.x, c.y) : 1e30;
	float lowest;
	if(NP == 32)
	{
		lowest = subgroupMin(own);
	}
	else
	{
		lowest = min(own, subgroupShuffleXor(own, 8u));
		lowest = min(lowest, subgroupShuffleXor(lowest, 4u));
		lowest = min(lowest, subgroupShuffleXor(lowest, 2u));
		lowest = min(lowest, subgroupShuffleXor(lowest, 1u));
	}
	const uint oldest = subgroupBallot((path >> 31) != 0u).x;
	bit = (oldest >> findLSB(subgroupBallot(own == lowest).x & sdmLanes(lane))) & 1u;
	return lowest;
}

//-------------------------------------------------------------------------------------------
// Which of the two candidates lead to the same next state as a cheaper one. Of two that cost
// the same the one of the lower lane stays.
//-------------------------------------------------------------------------------------------

bvec2 sdmDuplicates(vec2 c, uint path, bool ok, uint lane)
{
	const uint topBit = uint(c_sdmStates) >> 1;
	const uint state = path & uint(c_sdmStates - 1);
	const uint table = (lane / uint(NP)) << ORDER;
	if(ok)
	{
		s_table[table + state] = uint8_t(lane);
	}
	// A lane without a path is dearer than any other, so it never makes one a duplicate.
	s_costs[lane] = ok ? c : vec2(1e30);
	s_states[lane] = uint16_t(state);
	sdmBarrier();
	// The entry can be an old one: check that the lane is in this trellis and holds that state now.
	const uint q = uint(s_table[table + (state ^ topBit)]) & 31u;
	const vec2 other = s_costs[q];
	const bool pair = (uint(s_states[q]) == (state ^ topBit)) && ((q & ~uint(NP - 1)) == sdmBase(lane));
	// No barrier here: before the next write to this memory comes the one of sdmViterbiStep.
	// Costs are never negative, so their bits are in the same order as they are.
	const uvec2 limit = floatBitsToUint(c) + ((q < lane) ? 1u : 0u);
	const uvec2 cost = floatBitsToUint(other);
	return bvec2(pair && (cost.x < limit.x), pair && (cost.y < limit.y));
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
	uvec2 chosen;
	uint t;	// the threshold
	uint low;	// too few keys are below low, and too many below high
	uint high;
	int missing;	// 0 when done
};

void sdmTry(inout SDMSearch search, uvec2 key, int wanted, uint lanes, bool isAll)
{
	search.chosen = uvec2(subgroupBallot(key.x < search.t).x, subgroupBallot(key.y < search.t).x) & lanes;
	search.missing = isAll ? 0 : (wanted - bitCount(search.chosen.x) - bitCount(search.chosen.y));
}

void sdmBounds(inout SDMSearch search)
{
	search.low = (search.missing > 0) ? search.t : search.low;
	search.high = (search.missing < 0) ? search.t : search.high;
}

void sdmNext(inout SDMSearch search)
{
	sdmBounds(search);
	const uint next = search.t + uint(search.missing * c_sdmSearchStep);
	const uint middle = search.low + ((search.high - search.low) >> 1);
	search.t = (search.missing == 0) ? search.t : ((next > search.low && next < search.high) ? next : middle);
}

uvec2 sdmSelect(vec2 c, bvec2 live, int wanted, uint lane, inout uint threshold)
{
	const uvec2 key = mix(uvec2(~0u), (floatBitsToUint(c) & ~63u) | uvec2(lane, lane + 32u), live);
	const uint lanes = sdmLanes(lane);
	const uvec2 all = uvec2(subgroupBallot(live.x).x, subgroupBallot(live.y).x) & lanes;
	const bool isAll = (bitCount(all.x) + bitCount(all.y)) <= wanted;
	SDMSearch search = SDMSearch(all, threshold, 0u, ~0u, 0);
	for(int i = 0; i < c_sdmTries; i++)
	{
		sdmTry(search, key, wanted, lanes, isAll);
		if(NP == 16)
		{
			sdmBounds(search);
		}
		search.t += uint(search.missing * c_sdmFirstStep);
	}
	// A trellis that is done changes nothing any more while the other one goes on.
	while(subgroupAny(search.missing != 0))
	{
		sdmTry(search, key, wanted, lanes, isAll);
		sdmNext(search);
	}
	threshold = search.t;
	return isAll ? all : search.chosen;
}

//-------------------------------------------------------------------------------------------
// From the candidates (d, c) of the paths to the paths of the next step, in no particular order.
// Returns the output bit, the same in every lane of the trellis.
//-------------------------------------------------------------------------------------------

uint sdmViterbiStep(float d[8], vec2 c, inout float s[8], inout float cost, inout uint path, inout bool ok, uint lane, inout uint threshold)
{
	uint bit;
	const float lowest = sdmLowestCost(c, path, ok, lane, bit);
	const bvec2 dup = sdmDuplicates(c, path, ok, lane);
	const bool isLive = ok && ((path >> 31) == bit);
	const uvec2 chosen = sdmSelect(c, bvec2(isLive && !dup.x, isLive && !dup.y), NP, lane, threshold);

	// The n-th lane with two survivors gives its second one to the n-th lane with none. There are
	// never more of the first than of the second, and so at most NP / 2.
	const uint two = chosen.x & chosen.y;
	const uint none = ~(chosen.x | chosen.y) & sdmLanes(lane);
	const uint own = 1u << lane;
	const uint base = sdmBase(lane) >> 1;
	if((two & own) != 0u)
	{
		const uint t = base + uint(bitCount(two & (own - 1u)));
		s_nState[2 * t] = vec4(d[0] - 1.0, d[1], d[2], d[3]);
		s_nState[(2 * t) + 1] = vec4(d[4], d[5], d[6], d[7]);
		s_nPath[t] = uvec2(floatBitsToUint(c.y - lowest), (path << 1) | 1u);
	}
	sdmBarrier();
	const uint n = uint(bitCount(none & (own - 1u)));
	if((none & own) == 0u)
	{
		const bool second = (chosen.x & own) == 0u;
		s = d;
		s[0] += second ? -1.0 : 1.0;
		cost = (second ? c.y : c.x) - lowest;
		path = (path << 1) | (second ? 1u : 0u);
		ok = true;
	}
	else
	{
		// A lane that gets nothing reads something, which does not matter.
		const uint t = base + min(n, uint(NP / 2) - 1u);
		const vec4 h0 = s_nState[2 * t];
		const vec4 h1 = s_nState[(2 * t) + 1];
		s = float[8](h0.x, h0.y, h0.z, h0.w, h1.x, h1.y, h1.z, h1.w);
		const uvec2 h = s_nPath[t];
		cost = uintBitsToFloat(h.x);
		path = h.y;
		ok = n < uint(bitCount(two));
	}
	// No barrier here: before the next write to this memory comes the one of sdmDuplicates.
	return bit;
}
