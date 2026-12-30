// Version B of sdmRun.comp: the design of the CUDA trellis (kSDMTrellisViterbiStepCore_V3_64Lane), one
// lane per candidate. A workgroup has one block: one subgroup for 16 paths, two for 32. The paths are
// kept in shared memory, in the order of their costs: each candidate counts how many are cheaper.
// groups: noBlocks
layout(local_size_x = 2 * NP) in;

layout(constant_id = 1) const int ORDER = 9;

struct SDMSavedPath
{
	float states[8];
	float cost;
	uint path;
	uint isUsed;
	uint unused;
};

SDM_BLOCK_DATA(restrict)
layout(set = 0, binding = 1, std430) readonly buffer In { float x[]; } src;
layout(set = 0, binding = 2, std430) buffer Out { uint words[]; } dst;
layout(set = 0, binding = 3, std430) buffer Saved { SDMSavedPath path[]; } saved;
layout(push_constant, std430) uniform Params
{
	SDMSumParams sum;
	SDMStepParams step_;
	int segmentStart;
	int segmentSteps;
	int wordsPerBlock;
} p;

#include "sdmIntegrator.glsl"

shared vec4 s_state[2 * NP];	// 2 for each path
shared float s_cost[NP];
shared uint s_path[NP];
shared uint8_t s_table[1 << ORDER];	// the path that holds each trellis state
shared float s_nCost[2 * NP];	// of the candidates
shared uvec4 s_keys[NP / 2];	// of the candidates
shared float s_lowest[2];	// of each subgroup
shared uint s_bit[2];
const int c_samplesPerRead = 32;
shared float s_samples[c_samplesPerRead];

void main()
{
	const int i = int((gl_SubgroupID * 32) + gl_SubgroupInvocationID);
	const int parent = i >> 1;
	const uint own = uint(i & 1);
	const int blk = int(gl_WorkGroupID.x);
	const int start = data.block[blk].start;
	const int blockLength = data.block[blk].to - start;
	const int end = clamp(blockLength, p.segmentStart, p.segmentStart + p.segmentSteps);
	int pos = p.segmentStart;
	if(end == pos)
	{
		return;
	}

	int noPaths = 1;
	if(pos == 0)
	{
		float integrator = 0.0;
		if(blk > 0 && gl_SubgroupID == 0)
		{
			integrator = sdmFirstIntegrator(p.sum, blk, gl_SubgroupInvocationID);
		}
		if(i < NP)
		{
			float s[8] = float[8]((i == 0) ? integrator : 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
			float cost = 0.0;
			uint path = 0x55555555u;
			if(blk == 0)
			{
				s = data.trellis.states[i];
				cost = data.trellis.cost[i];
				path = data.trellis.path[i];
			}
			s_state[2 * i] = vec4(s[0], s[1], s[2], s[3]);
			s_state[(2 * i) + 1] = vec4(s[4], s[5], s[6], s[7]);
			s_cost[i] = cost;
			s_path[i] = path;
		}
		noPaths = (blk == 0) ? data.trellis.noCandidates : 1;
	}
	else
	{
		if(i < NP)
		{
			const float s[8] = saved.path[(blk * 32) + i].states;
			s_state[2 * i] = vec4(s[0], s[1], s[2], s[3]);
			s_state[(2 * i) + 1] = vec4(s[4], s[5], s[6], s[7]);
			s_cost[i] = saved.path[(blk * 32) + i].cost;
			s_path[i] = saved.path[(blk * 32) + i].path;
		}
		noPaths = int(saved.path[blk * 32].isUsed);
	}

	const int words = blk * p.wordsPerBlock;
	const uint topBit = 1u << (ORDER - 1);
	const uint stateMask = (2u * topBit) - 1u;
	uint word = 0u;
	if(i == 0 && (pos & 31) != 0)
	{
		word = dst.words[words + (pos >> 5)] & ((1u << (pos & 31)) - 1u);
	}
	barrier();

	while(pos < end)
	{
		const int count = min(c_samplesPerRead - (pos & (c_samplesPerRead - 1)), end - pos);
		if(i < c_samplesPerRead)
		{
			s_samples[i] = (i < count) ? (src.x[start + pos + i] * p.sum.gain) : 0.0;
		}
		barrier();
		for(int k = 0; k < count; k++)
		{
			// The candidate: path number "parent" followed by bit "own".
			const float x = s_samples[k];
			const vec4 h0 = s_state[2 * parent];
			const vec4 h1 = s_state[(2 * parent) + 1];
			float d[8];
			d[0] = x + h0.x - (p.step_.g[0] * h0.y);
			d[1] = h0.x + h0.y;
			d[2] = h0.y + h0.z - (p.step_.g[1] * h0.w);
			d[3] = h0.z + h0.w;
			d[4] = h0.w + h1.x - (p.step_.g[2] * h1.y);
			d[5] = h1.x + h1.y;
			d[6] = h1.y + h1.z - (p.step_.g[3] * h1.w);
			d[7] = h1.z + h1.w;
			float v = x;
			for(int j = 0; j < 8; j++)
			{
				v += p.step_.a[j] * d[j];
			}
			const float y = (own != 0u) ? -1.0 : 1.0;
			v += y;
			d[0] += y;
			const bool ok = parent < noPaths;
			const float cost = ok ? (s_cost[parent] + (v * v)) : 1e30;
			const uint path = s_path[parent];
			const uint state = path & stateMask;
			s_nCost[i] = cost;
			if(ok && own == 0u)
			{
				s_table[state] = uint8_t(parent);
			}
			// The cheapest candidate of this subgroup, and its oldest bit.
			float lowest = subgroupMin(cost);
			const uint oldest = subgroupBallot((path >> 31) != 0u).x;
			uint bit = (oldest >> findLSB(subgroupBallot(cost == lowest).x)) & 1u;
			if(NP == 32 && gl_SubgroupInvocationID == 0u)
			{
				s_lowest[gl_SubgroupID] = lowest;
				s_bit[gl_SubgroupID] = bit;
			}
			barrier();
			if(NP == 32)
			{
				const bool isSecond = s_lowest[1] < s_lowest[0];
				lowest = isSecond ? s_lowest[1] : s_lowest[0];
				bit = isSecond ? s_bit[1] : s_bit[0];
			}
			// A duplicate leads to the same next state as a cheaper one: only the path whose state differs
			// in the top bit can. The entry can be an old one, so check it.
			const int q = int(uint(s_table[state ^ topBit])) & (NP - 1);
			const bool pair = q < noPaths && (s_path[q] & stateMask) == (state ^ topBit);
			const float other = s_nCost[(2 * q) + int(own)];
			const bool dup = pair && ((other < cost) || (other == cost && q < parent));
			const bool isLive = ok && !dup && ((path >> 31) == bit);
			const uint key = isLive ? floatBitsToUint(cost) : ~0u;
			s_keys[i >> 2][i & 3] = key;
			const uvec4 live = subgroupBallot(isLive);
			barrier();
			// The number of keys before this one: cheaper, or as cheap and of a lower lane.
			int rank = 0;
			int noLive = 0;
			for(int j = 0; j < NP / 2; j++)
			{
				const uvec4 other4 = s_keys[j];
				const uvec4 before = uvec4(lessThan(ivec4(0, 1, 2, 3) + (4 * j), ivec4(i)));
				const uvec4 isLess = uvec4(lessThan(other4, uvec4(key) + (isLive ? before : uvec4(0u))));
				rank += int(isLess.x + isLess.y + isLess.z + isLess.w);
				const uvec4 isKey = uvec4(notEqual(other4, uvec4(~0u)));
				noLive += int(isKey.x + isKey.y + isKey.z + isKey.w);
			}
			barrier();
			if(isLive && rank < NP)
			{
				s_state[2 * rank] = vec4(d[0], d[1], d[2], d[3]);
				s_state[(2 * rank) + 1] = vec4(d[4], d[5], d[6], d[7]);
				s_cost[rank] = cost - lowest;
				s_path[rank] = (path << 1) | own;
			}
			noPaths = min(noLive, NP);
			word |= bit << ((pos + k) & 31);
			barrier();
		}
		pos += count;
		if((pos & 31) == 0)
		{
			if(i == 0)
			{
				dst.words[words + (pos >> 5) - 1] = word;
			}
			word = 0u;
		}
	}

	if(i == 0 && (pos & 31) != 0)
	{
		dst.words[words + (pos >> 5)] = word;
	}
	if(i < NP)
	{
		const vec4 h0 = s_state[2 * i];
		const vec4 h1 = s_state[(2 * i) + 1];
		const float s[8] = float[8](h0.x, h0.y, h0.z, h0.w, h1.x, h1.y, h1.z, h1.w);
		const int store = (blk * 32) + i;
		saved.path[store].states = s;
		saved.path[store].cost = s_cost[i];
		saved.path[store].path = s_path[i];
		saved.path[store].isUsed = uint(noPaths);
		if(blk == p.sum.noBlocks - 1 && end == blockLength)
		{
			const bool ok = i < noPaths;
			for(int j = 0; j < 8; j++)
			{
				data.lastTrellis.states[i][j] = ok ? s[j] : 0.0;
			}
			data.lastTrellis.cost[i] = ok ? s_cost[i] : 0.0;
			data.lastTrellis.path[i] = ok ? s_path[i] : 0u;
			if(i == 0)
			{
				data.lastTrellis.noCandidates = noPaths;
			}
		}
	}
}
