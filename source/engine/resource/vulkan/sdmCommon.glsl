// Shared by the shaders of the trellis (sdm*.comp): the structures, which must be the same as those
// of SDMTrellisVulkan.h and SDMTrellisVulkanCommon.h, and the functions that more than one uses.
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
#extension GL_EXT_shader_explicit_arithmetic_types_int8 : require
#extension GL_KHR_memory_scope_semantics : require
#extension GL_KHR_shader_subgroup_basic : require
#extension GL_KHR_shader_subgroup_arithmetic : require
#extension GL_KHR_shader_subgroup_ballot : require
#extension GL_KHR_shader_subgroup_shuffle : require
#extension GL_KHR_shader_subgroup_vote : require

struct SDMTrellisData
{
	float states[32][8];
	float cost[32];
	uint path[32];
	float filterA[8];
	float filterG[4];
	int noCandidates;
	int order;
	int rate;
	float gain;
};

struct SDMTrellisBlock
{
	int start;
	int from;
	int to;
	int splice;
	float minEnergy;
};

struct SDMSpliceFilter
{
	float b0[4];
	float b1[4];
	float b2[4];
	float a1[4];
	float a2[4];
	float gramian[8][8];
};

// The memory of SDMTrellisBlockDataVulkan, at binding 0 of every shader that needs it.
#define SDM_BLOCK_DATA(access) \
layout(set = 0, binding = 0, std430) access buffer BlockData \
{ \
	SDMTrellisData trellis; \
	SDMTrellisData lastTrellis; \
	int prefBlockSamples; \
	int overlay; \
	int warmup; \
	int preroll; \
	int noBlocks; \
	SDMTrellisBlock block[4096]; \
	uint64_t partialSum[4096]; \
	SDMSpliceFilter spliceFilter; \
} data;

struct SDMSumParams
{
	uint64_t integrator;	// integratorInvariant of the trellis that block 0 continues from, as partialSum
	float gain;
	int noBlocks;
};

struct SDMStepParams
{
	float a[8];
	float g[4];
};

// All lanes of the subgroup get here, and what they wrote to shared memory before it can be read
// after it. A workgroup of the trellis is one subgroup.
void sdmBarrier()
{
	controlBarrier(gl_ScopeSubgroup, gl_ScopeSubgroup, gl_StorageSemanticsShared, gl_SemanticsAcquireRelease);
}
