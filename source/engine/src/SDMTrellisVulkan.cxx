//-------------------------------------------------------------------------------------------
// SDMTrellisVulkan.cxx: the block Viterbi trellis on the GPU with Vulkan, the host side of the
// shaders resource/vulkan/sdm*.comp. See SDMTrellisVulkan.h.
//
// All the work goes to the one queue of OmegaVulkanCommon.h. Every command buffer begins with a
// barrier for all that was submitted before it, so nothing waits before the end of a run but
// for a free command buffer.
//-------------------------------------------------------------------------------------------
#include "engine/inc/SDMTrellisVulkan.h"

#if defined(OMEGA_VULKAN)

#include "engine/inc/OmegaVulkanCommon.h"
#include "engine/inc/SDMTrellis.h"
#include "engine/src/SDMTrellisVulkanCommon.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------
// The structures of the shaders have the same layout (std430). Everything in them is 4 bytes wide
// apart from the 64 bit integers, which sit on an 8 byte boundary in both.
//-------------------------------------------------------------------------------------------

static_assert(sizeof(SDMTrellisDataVulkan) == 1344, "SDMTrellisDataVulkan must match sdmCommon.glsl");
static_assert(sizeof(SDMTrellisBlockVulkan) == 20, "SDMTrellisBlockVulkan must match sdmCommon.glsl");
static_assert(sizeof(SDMTrellisSpliceFilterVulkan) == 336, "SDMTrellisSpliceFilterVulkan must match sdmCommon.glsl");
static_assert(offsetof(SDMTrellisBlockDataVulkan, block) == 2708, "SDMTrellisBlockDataVulkan must match sdmCommon.glsl");
static_assert(offsetof(SDMTrellisBlockDataVulkan, partialSum) == 84632, "SDMTrellisBlockDataVulkan must match sdmCommon.glsl");
static_assert(offsetof(SDMTrellisBlockDataVulkan, spliceFilter) == 117400, "SDMTrellisBlockDataVulkan must match sdmCommon.glsl");
static_assert(sizeof(SDMTrellisVulkanSumParams) == 16, "SDMTrellisVulkanSumParams must match sdmCommon.glsl");
static_assert(sizeof(SDMTrellisVulkanStepParams) == 48, "SDMTrellisVulkanStepParams must match sdmCommon.glsl");
static_assert(sizeof(SDMTrellisVulkanRunParams) == 80, "SDMTrellisVulkanRunParams must match sdmRun.comp");
static_assert(sizeof(SDMTrellisVulkanTestCase) == 1672, "SDMTrellisVulkanTestCase must match sdmTestStep.comp");
static_assert(sizeof(SDMTrellisVulkanTestResult) == 1676, "SDMTrellisVulkanTestResult must match sdmTestStep.comp");

//-------------------------------------------------------------------------------------------
// The pipelines, made once and never released. Those of the trellis step are made for a number of
// paths and an order: the ones of the default order with the first use of the trellis, others and
// those of the unit tests when they are asked for.
//-------------------------------------------------------------------------------------------

static const uint32_t c_sdmLanes = 32;	// of the subgroups that the shaders are written for
static const int c_sdmDefaultOrder = 9;	// PCMToDSDTrellis::c_defaultTrellisOrder

static OmegaVulkanPipeline g_sdmSums, g_sdmSplices, g_sdmPack;
static bool g_isSdmVulkan = false;
static std::once_flag g_sdmVulkanOnce;
static std::mutex g_sdmStepMutex;
static std::map<std::pair<QByteArray, std::vector<int32_t> >, OmegaVulkanPipeline> g_sdmStep;

//-------------------------------------------------------------------------------------------

static const OmegaVulkanPipeline *sdmTrellisVulkanPipeline(const char *name, int noBuffers, uint32_t noConstantBytes, const std::vector<int32_t>& constants)
{
	std::lock_guard<std::mutex> lock(g_sdmStepMutex);
	OmegaVulkanPipeline& pipeline = g_sdmStep[std::make_pair(QByteArray(name), constants)];
	if(pipeline.pipeline == VK_NULL_HANDLE && !omegaVulkanMakePipeline(name, noBuffers, noConstantBytes, c_sdmLanes, &pipeline, constants))
	{
		return nullptr;
	}
	return &pipeline;
}

static const OmegaVulkanPipeline *sdmTrellisVulkanRunPipeline(SDMTrellisVulkanPaths paths, int order)
{
	// The table of trellis states, and the rest that sdmStep.glsl, sdmIntegrator.glsl and sdmRun.comp share.
	const uint32_t c_otherMemory = 1280;
	if((((32u / static_cast<uint32_t>(paths)) << order) + c_otherMemory) > omegaVulkan()->properties.limits.maxComputeSharedMemorySize)
	{
		return nullptr;
	}
	return sdmTrellisVulkanPipeline("sdmRun.comp", 4, sizeof(SDMTrellisVulkanRunParams), { static_cast<int32_t>(paths), order });
}

//-------------------------------------------------------------------------------------------

bool isSDMTrellisVulkanAvailable()
{
	std::call_once(g_sdmVulkanOnce, []()
	{
		if(omegaVulkan() == nullptr)
		{
			return;
		}
		if(!omegaVulkan()->hasSmallInts)
		{
			fprintf(stderr, "SDMTrellisVulkan: the GPU has no 8 and 16 bit integers\n");
			return;
		}
		g_isSdmVulkan = omegaVulkanMakePipeline("sdmPartialSums.comp", 2, sizeof(SDMTrellisVulkanSumParams), 0, &g_sdmSums)
			&& omegaVulkanMakePipeline("sdmFindSplices.comp", 2, sizeof(int), c_sdmLanes, &g_sdmSplices)
			&& omegaVulkanMakePipeline("sdmPack.comp", 3, sizeof(SDMTrellisVulkanPackParams), 0, &g_sdmPack)
			&& sdmTrellisVulkanRunPipeline(e_sdmVulkanPathsLow, c_sdmDefaultOrder) != nullptr
			&& sdmTrellisVulkanRunPipeline(e_sdmVulkanPathsHigh, c_sdmDefaultOrder) != nullptr;
	});
	return g_isSdmVulkan;
}

//-------------------------------------------------------------------------------------------
// A full GPU runs one workgroup per subgroup that it has room for. More blocks than that only wait
// for the others to finish.
//-------------------------------------------------------------------------------------------

int sdmTrellisVulkanQueryBlockDimensions(int noChannels, SDMTrellisVulkanPaths paths)
{
	if(noChannels <= 0 || (paths != e_sdmVulkanPathsLow && paths != e_sdmVulkanPathsHigh) || !isSDMTrellisVulkanAvailable())
	{
		return -1;
	}
	const int blocksPerGroup = 32 / static_cast<int>(paths);
	return (std::max)((omegaVulkan()->noSubgroups * blocksPerGroup) / noChannels, 1);
}

//-------------------------------------------------------------------------------------------

size_t sdmTrellisVulkanRecommendedMemory()
{
	return isSDMTrellisVulkanAvailable() ? omegaVulkanMemoryBudget() : 0;
}

//-------------------------------------------------------------------------------------------
// Set-up on the CPU
//-------------------------------------------------------------------------------------------

bool initSDMTrellisVulkan(int dsdRate, int order, bool isClans, SDMTrellisDataVulkan *pData)
{
	if(pData == nullptr || order < c_minSDMTrellisVulkanOrder || order > c_maxSDMTrellisVulkanOrder)
	{
		return false;
	}
	const SDMTrellisFilterBase *filter = getTrellisBaseFilter(dsdRate, isClans);
	if(filter == nullptr)
	{
		return false;
	}

	memset(pData, 0, sizeof(SDMTrellisDataVulkan));
	for(int i = 0; i < 8; i++)
	{
		pData->filterA[i] = static_cast<float>(filter->a[i]);
	}
	for(int i = 0; i < 4; i++)
	{
		pData->filterG[i] = static_cast<float>(filter->g[2 * i]);
	}
	for(int i = 0; i < c_SDMTrellisVulkanMaxNoPaths; i++)
	{
		pData->path[i] = 0x55555555;
	}
	pData->noCandidates = 1;
	pData->order = order;
	pData->rate = dsdRate;
	pData->gain = static_cast<float>(filter->gain);
	return true;
}

//-------------------------------------------------------------------------------------------
bool initSDMTrellisSpliceFilterVulkan(int rate, int baseFrequency, SDMTrellisSpliceFilterVulkan *filter)
{
	if(filter == nullptr)
	{
		return false;
	}
	struct SDMTrellisSpliceFilter design;
	initSDMTrellisSpliceFilter(rate, baseFrequency, &design);

	memset(filter, 0, sizeof(SDMTrellisSpliceFilterVulkan));
	for(int i = 0; i < 4; i++)
	{
		filter->b0[i] = static_cast<float>(design.lpB0[i]);
		filter->b1[i] = static_cast<float>(design.lpB1[i]);
		filter->b2[i] = static_cast<float>(design.lpB2[i]);
		filter->a1[i] = static_cast<float>(design.lpA1[i]);
		filter->a2[i] = static_cast<float>(design.lpA2[i]);
	}
	for(int i = 0; i < 8; i++)
	{
		for(int j = 0; j < 8; j++)
		{
			filter->gramian[i][j] = static_cast<float>(design.gramian[i][j]);
		}
	}
	return true;
}

//-------------------------------------------------------------------------------------------

bool initSDMTrellisBlockVulkan(int dsdRate, int order, bool isClans, SDMTrellisBlockDataVulkan *pData, int baseFrequency)
{
	if(pData == nullptr || baseFrequency <= 0)
	{
		return false;
	}
	memset(pData, 0, sizeof(SDMTrellisBlockDataVulkan));
	if(!initSDMTrellisVulkan(dsdRate, order, isClans, &pData->trellis))
	{
		return false;
	}
	memcpy(&pData->lastTrellis, &pData->trellis, sizeof(SDMTrellisDataVulkan));
	if(!initSDMTrellisSpliceFilterVulkan(dsdRate, baseFrequency, &pData->spliceFilter))
	{
		return false;
	}
	pData->warmup = c_SDMTrellisBlockWarmUpPerRate * dsdRate;
	pData->overlay = c_SDMTrellisBlockOverlapPerRate * dsdRate;
	pData->preroll = c_SDMTrellisBlockPreRollPerRate * dsdRate;
	return true;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisVulkanCalcBlockSize(SDMTrellisBlockDataVulkan *pBlock, int noSamples)
{
	if(pBlock == nullptr || noSamples <= 0 || pBlock->prefBlockSamples <= 0)
	{
		return -1;
	}
	int noBlocks = noSamples / pBlock->prefBlockSamples;
	if((noSamples % pBlock->prefBlockSamples) != 0)
	{
		noBlocks++;
	}
	noBlocks = (std::min)(noBlocks, c_SDMTrellisVulkanMaxNoBlocks);

	const int blockSize = noSamples / noBlocks;
	const int halfOverlay = pBlock->overlay >> 1;
	for(int i = 0; i < noBlocks; i++)
	{
		const int from = (blockSize * i) - halfOverlay;
		SDMTrellisBlockVulkan& block = pBlock->block[i];
		block.start = (std::max)(from - pBlock->warmup, 0);
		block.from = (std::max)(from, 0);
		block.to = (i < (noBlocks - 1)) ? (std::min)((blockSize * (i + 1)) + halfOverlay, noSamples) : noSamples;
	}
	pBlock->noBlocks = noBlocks;
	return noBlocks;
}

//-------------------------------------------------------------------------------------------

int sdmTrellisVulkanBlockOutputSize(const SDMTrellisBlockDataVulkan *pBlock, int idx)
{
	return pBlock->block[idx].to - pBlock->block[idx].from;
}

//-------------------------------------------------------------------------------------------

double sdmTrellisVulkanIntegratorInvariant(const SDMTrellisDataVulkan *pData)
{
	const double g0 = static_cast<double>(pData->filterG[0]);
	const double g2 = static_cast<double>(pData->filterG[1]);
	const double g4 = static_cast<double>(pData->filterG[2]);
	const float *s = pData->states[0];
	return static_cast<double>(s[0]) + (g0 * static_cast<double>(s[2])) +
		(g0 * g2 * static_cast<double>(s[4])) + (g0 * g2 * g4 * static_cast<double>(s[6]));
}

//-------------------------------------------------------------------------------------------
// Command buffers for one object. Not for more than one thread at a time.
//-------------------------------------------------------------------------------------------

class SDMVulkanCommands
{
	public:
		SDMVulkanCommands() : m_pool(VK_NULL_HANDLE), m_times(VK_NULL_HANDLE), m_commands(), m_numbers(), m_seconds(), m_idx(0) {}
		~SDMVulkanCommands();
		bool init();

		bool waitForRoom();	// until no more than c_maxAhead are unfinished
		// The next command buffer, begun, or NULL. The GPU's time for it is added to *seconds when it is
		// known. Waits for room. Must be followed by submit().
		VkCommandBuffer begin(double *seconds = nullptr);
		uint64_t submit();	// 0 on failure
		bool finish();	// waits for all of them

	private:
		static const int c_noCommands = 3;
		static const int c_maxAhead = 2;

		VkCommandPool m_pool;
		VkQueryPool m_times;	// the start and the end of each command buffer
		VkCommandBuffer m_commands[c_noCommands];
		uint64_t m_numbers[c_noCommands];
		double *m_seconds[c_noCommands];
		int m_idx;

		bool wait(int idx);
};

//-------------------------------------------------------------------------------------------

SDMVulkanCommands::~SDMVulkanCommands()
{
	finish();
	if(m_times != VK_NULL_HANDLE)
	{
		vkDestroyQueryPool(omegaVulkan()->device, m_times, nullptr);
	}
	if(m_pool != VK_NULL_HANDLE)
	{
		vkDestroyCommandPool(omegaVulkan()->device, m_pool, nullptr);
	}
}

//-------------------------------------------------------------------------------------------

bool SDMVulkanCommands::init()
{
	OmegaVulkan *v = omegaVulkan();
	VkCommandPoolCreateInfo ci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	ci.queueFamilyIndex = v->family;
	if(vkCreateCommandPool(v->device, &ci, nullptr, &m_pool) != VK_SUCCESS)
	{
		m_pool = VK_NULL_HANDLE;
		return false;
	}
	VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	ai.commandPool = m_pool;
	ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	ai.commandBufferCount = c_noCommands;
	if(vkAllocateCommandBuffers(v->device, &ai, m_commands) != VK_SUCCESS)
	{
		return false;
	}
	VkQueryPoolCreateInfo qi{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
	qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
	qi.queryCount = 2 * c_noCommands;
	if(!v->hasTimestamps || vkCreateQueryPool(v->device, &qi, nullptr, &m_times) != VK_SUCCESS)
	{
		m_times = VK_NULL_HANDLE;
	}
	return true;
}

//-------------------------------------------------------------------------------------------

bool SDMVulkanCommands::wait(int idx)
{
	if(!m_numbers[idx])
	{
		return true;
	}
	const bool res = omegaVulkanWait(m_numbers[idx]);
	uint64_t t[2] = {};
	if(res && m_seconds[idx] != nullptr && m_times != VK_NULL_HANDLE && vkGetQueryPoolResults(omegaVulkan()->device, m_times,
		static_cast<uint32_t>(2 * idx), 2, sizeof(t), t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS)
	{
		*m_seconds[idx] += static_cast<double>(t[1] - t[0]) * omegaVulkan()->properties.limits.timestampPeriod * 1.0e-9;
	}
	m_numbers[idx] = 0;
	m_seconds[idx] = nullptr;
	return res;
}

//-------------------------------------------------------------------------------------------

bool SDMVulkanCommands::waitForRoom()
{
	static_assert(c_noCommands == c_maxAhead + 1, "the one to use next is the oldest");
	return wait(m_idx);
}

//-------------------------------------------------------------------------------------------

VkCommandBuffer SDMVulkanCommands::begin(double *seconds)
{
	VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	VkCommandBuffer commands = m_commands[m_idx];
	if(!waitForRoom() || vkBeginCommandBuffer(commands, &bi) != VK_SUCCESS)
	{
		return VK_NULL_HANDLE;
	}
	omegaVulkanBarrier(commands);
	m_seconds[m_idx] = seconds;
	if(seconds != nullptr && m_times != VK_NULL_HANDLE)
	{
		vkCmdResetQueryPool(commands, m_times, static_cast<uint32_t>(2 * m_idx), 2);
		vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, m_times, static_cast<uint32_t>(2 * m_idx));
	}
	return commands;
}

//-------------------------------------------------------------------------------------------

uint64_t SDMVulkanCommands::submit()
{
	VkCommandBuffer commands = m_commands[m_idx];
	if(m_seconds[m_idx] != nullptr && m_times != VK_NULL_HANDLE)
	{
		vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, m_times, static_cast<uint32_t>((2 * m_idx) + 1));
	}
	const uint64_t number = (vkEndCommandBuffer(commands) == VK_SUCCESS) ? omegaVulkanSubmit(commands) : 0;
	if(number)
	{
		m_numbers[m_idx] = number;
		m_idx = (m_idx + 1) % c_noCommands;
	}
	return number;
}

//-------------------------------------------------------------------------------------------

bool SDMVulkanCommands::finish()
{
	bool res = true;
	for(int i = 0; i < c_noCommands; i++)
	{
		res = wait((m_idx + i) % c_noCommands) && res;
	}
	return res;
}

//-------------------------------------------------------------------------------------------
// Runs a pipeline. As omegaVulkanBind, and noRows times noGroups workgroups. The least that a GPU has
// to allow of each is 65535.

static void sdmTrellisVulkanDispatch(VkCommandBuffer commands, const OmegaVulkanPipeline& pipeline, const std::vector<VkBuffer>& buffers,
	const void *constants, uint32_t noConstantBytes, int noGroups, int noRows = 1)
{
	omegaVulkanBind(commands, pipeline, buffers.data(), static_cast<int>(buffers.size()), constants, noConstantBytes);
	vkCmdDispatch(commands, static_cast<uint32_t>(noGroups), static_cast<uint32_t>(noRows), 1);
}

//-------------------------------------------------------------------------------------------
// The CPU sees what was copied to a readback buffer only after a barrier that names the CPU.

static void sdmTrellisVulkanCopyToHost(VkCommandBuffer commands, VkBuffer from, VkBuffer to, size_t offset, size_t noBytes)
{
	const VkBufferCopy copy{ offset, offset, noBytes };
	omegaVulkanBarrier(commands);
	vkCmdCopyBuffer(commands, from, to, 1, &copy);
	VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
	mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

//-------------------------------------------------------------------------------------------
// The block data. For the caller it is a plain pointer to the first member of this structure, so
// it is looked up which pointers are ours.
//-------------------------------------------------------------------------------------------

struct SDMVulkanBlockData
{
	SDMTrellisBlockDataVulkan data;
	OmegaVulkanBuffer device, upload, readback;

	SDMVulkanBlockData() { memset(&data, 0, sizeof(data)); }
	~SDMVulkanBlockData()
	{
		omegaVulkanFree(&device);
		omegaVulkanFree(&upload);
		omegaVulkanFree(&readback);
	}

	// Copies the data to the GPU. The command buffer must be the next one submitted, and the work
	// before it that used this block data must have finished.
	void toDevice(VkCommandBuffer commands)
	{
		memcpy(upload.host, &data, sizeof(data));
		const VkBufferCopy copy{ 0, 0, sizeof(data) };
		vkCmdCopyBuffer(commands, upload.buffer, device.buffer, 1, &copy);
		omegaVulkanBarrier(commands);
	}
	template <typename T> const T *fromDevice(const T& member) const
	{
		return reinterpret_cast<const T *>(static_cast<const uint8_t *>(readback.host) + offset(member));
	}
	template <typename T> void toHost(VkCommandBuffer commands, const T& member) const
	{
		sdmTrellisVulkanCopyToHost(commands, device.buffer, readback.buffer, offset(member), sizeof(T));
	}
	template <typename T> size_t offset(const T& member) const
	{
		return static_cast<size_t>(reinterpret_cast<const uint8_t *>(&member) - reinterpret_cast<const uint8_t *>(&data));
	}
};

static std::mutex g_sdmBlockMutex;
static std::map<const void *, std::unique_ptr<SDMVulkanBlockData> > g_sdmBlocks;

static SDMVulkanBlockData *sdmTrellisVulkanBlock(const SDMTrellisBlockDataVulkan *pBlock)
{
	std::lock_guard<std::mutex> lock(g_sdmBlockMutex);
	const auto it = g_sdmBlocks.find(pBlock);
	return (it != g_sdmBlocks.end()) ? it->second.get() : nullptr;
}

//-------------------------------------------------------------------------------------------

SDMTrellisBlockDataVulkan *allocateSDMTrellisVulkanBlockData()
{
	if(!isSDMTrellisVulkanAvailable())
	{
		return nullptr;
	}
	std::unique_ptr<SDMVulkanBlockData> block(new SDMVulkanBlockData());
	const size_t size = sizeof(SDMTrellisBlockDataVulkan);
	if(!omegaVulkanAllocate(size, e_vulkanDevice, &block->device) || !omegaVulkanAllocate(size, e_vulkanUpload, &block->upload)
		|| !omegaVulkanAllocate(size, e_vulkanReadback, &block->readback))
	{
		return nullptr;
	}
	SDMTrellisBlockDataVulkan *pBlock = &block->data;
	std::lock_guard<std::mutex> lock(g_sdmBlockMutex);
	g_sdmBlocks[pBlock] = std::move(block);
	return pBlock;
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisVulkanBlockData(SDMTrellisBlockDataVulkan *pBlock)
{
	std::lock_guard<std::mutex> lock(g_sdmBlockMutex);
	g_sdmBlocks.erase(pBlock);
}

//-------------------------------------------------------------------------------------------
// The input
//-------------------------------------------------------------------------------------------

static const size_t c_sdmUploadSamples = 1 << 22;	// at a time

struct s_SDMTrellisInputVulkan
{
	OmegaVulkanBuffer buffer;
	size_t noSamples = 0;
	// For copies from the CPU: two halves, one filled while the other is copied. Made by the first.
	OmegaVulkanBuffer upload;
	uint64_t halves[2] = {};
	int halfIdx = 0;
	SDMVulkanCommands commands;
	// The last copy, and whether they all could be submitted, since the last run or wait.
	mutable uint64_t number = 0;
	mutable bool isGood = true;

	~s_SDMTrellisInputVulkan()
	{
		commands.finish();
		omegaVulkanWait(number);
		omegaVulkanFree(&buffer);
		omegaVulkanFree(&upload);
	}
};

//-------------------------------------------------------------------------------------------

SDMTrellisInputVulkan *allocateSDMTrellisVulkanInput(size_t noSamples)
{
	if(!isSDMTrellisVulkanAvailable() || noSamples < 1 || noSamples > (static_cast<size_t>(omegaVulkan()->maxAllocation) / sizeof(float)))
	{
		return nullptr;
	}
	std::unique_ptr<SDMTrellisInputVulkan> input(new SDMTrellisInputVulkan());
	if(!input->commands.init() || !omegaVulkanAllocate(noSamples * sizeof(float), e_vulkanDevice, &input->buffer))
	{
		return nullptr;
	}
	input->noSamples = noSamples;
	return input.release();
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisVulkanInput(SDMTrellisInputVulkan *pInput)
{
	delete pInput;
}

//-------------------------------------------------------------------------------------------

size_t sdmTrellisVulkanInputSize(const SDMTrellisInputVulkan *pInput)
{
	return (pInput != nullptr) ? pInput->noSamples : 0;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisVulkanCopyToInput(SDMTrellisInputVulkan *pInput, const float *in, size_t offset, size_t noSamples)
{
	if(pInput == nullptr || in == nullptr || offset > pInput->noSamples || noSamples > (pInput->noSamples - offset))
	{
		return false;
	}
	const size_t half = (std::min)(c_sdmUploadSamples, pInput->noSamples);
	if(pInput->upload.buffer == VK_NULL_HANDLE && !omegaVulkanAllocate(2 * half * sizeof(float), e_vulkanUpload, &pInput->upload))
	{
		return false;
	}
	for(size_t pos = 0; pos < noSamples; pos += half)
	{
		const size_t count = (std::min)(half, noSamples - pos);
		const size_t from = static_cast<size_t>(pInput->halfIdx) * half;
		if(!omegaVulkanWait(pInput->halves[pInput->halfIdx]))
		{
			return false;
		}
		memcpy(static_cast<float *>(pInput->upload.host) + from, in + pos, count * sizeof(float));
		VkCommandBuffer commands = pInput->commands.begin();
		if(commands == VK_NULL_HANDLE)
		{
			return false;
		}
		const VkBufferCopy copy{ from * sizeof(float), (offset + pos) * sizeof(float), count * sizeof(float) };
		vkCmdCopyBuffer(commands, pInput->upload.buffer, pInput->buffer.buffer, 1, &copy);
		const uint64_t number = pInput->commands.submit();
		if(!number)
		{
			pInput->isGood = false;
			return false;
		}
		pInput->number = number;
		pInput->halves[pInput->halfIdx] = number;
		pInput->halfIdx ^= 1;
	}
	return true;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisVulkanCopyFIRToInput(SDMTrellisInputVulkan *pInput, const FIRConvVulkanBuffer *in, size_t offset, size_t noSamples)
{
	if(pInput == nullptr || in == nullptr || noSamples < 1 || offset > pInput->noSamples || noSamples > (pInput->noSamples - offset))
	{
		return false;
	}
	const uint64_t number = omegaVulkanCopyFIROutput(in, pInput->buffer.buffer, offset, noSamples);
	if(number)
	{
		pInput->number = number;
	}
	return (number != 0);
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisVulkanWaitForInput(const SDMTrellisInputVulkan *pInput)
{
	if(pInput == nullptr)
	{
		return false;
	}
	const bool res = omegaVulkanWait(pInput->number) && pInput->isGood;
	pInput->isGood = true;
	return res;
}

//-------------------------------------------------------------------------------------------
// The output
//-------------------------------------------------------------------------------------------

struct s_SDMTrellisBlockOutputVulkan
{
	OmegaVulkanBuffer bits;
	// The paths of every block between two segments of a run.
	OmegaVulkanBuffer saved;
	// The packed bytes, on the GPU and for the CPU.
	OmegaVulkanBuffer packed, packedHost;
	int noBlocks = 0;
	int wordsPerBlock = 0;
	SDMTrellisVulkanTimes times = {};
	mutable SDMVulkanCommands commands;

	~s_SDMTrellisBlockOutputVulkan()
	{
		commands.finish();
		for(OmegaVulkanBuffer *b : { &bits, &saved, &packed, &packedHost })
		{
			omegaVulkanFree(b);
		}
	}
};

//-------------------------------------------------------------------------------------------
// The room that the blocks need, in 32 bit words each.

static int sdmTrellisVulkanWordsPerBlock(const SDMTrellisBlockDataVulkan *pBlock)
{
	int noSamples = 0;
	for(int blk = 0; blk < pBlock->noBlocks; blk++)
	{
		noSamples = (std::max)(noSamples, pBlock->block[blk].to - pBlock->block[blk].start);
	}
	return (noSamples + 31) >> 5;
}

//-------------------------------------------------------------------------------------------

static bool sdmTrellisVulkanAllocateOutput(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput)
{
	if(pBlock == nullptr || pBlock->noBlocks < 1 || pBlock->noBlocks > c_SDMTrellisVulkanMaxNoBlocks)
	{
		return false;
	}
	const int noBlocks = pBlock->noBlocks;
	const int wordsPerBlock = sdmTrellisVulkanWordsPerBlock(pBlock);
	if(wordsPerBlock < 1)
	{
		return false;
	}
	OmegaVulkanBuffer bits, saved;
	// 32 paths for each block, whatever the quality setting.
	if(!omegaVulkanAllocate(static_cast<size_t>(noBlocks) * wordsPerBlock * sizeof(uint32_t), e_vulkanDevice, &bits)
		|| !omegaVulkanAllocate(static_cast<size_t>(noBlocks) * 32 * c_sdmTrellisVulkanSavedPathSize, e_vulkanDevice, &saved))
	{
		omegaVulkanFree(&bits);
		return false;
	}
	pOutput->commands.finish();
	omegaVulkanFree(&pOutput->bits);
	omegaVulkanFree(&pOutput->saved);
	pOutput->bits = bits;
	pOutput->saved = saved;
	pOutput->noBlocks = noBlocks;
	pOutput->wordsPerBlock = wordsPerBlock;
	pOutput->times = SDMTrellisVulkanTimes();
	return true;
}

//-------------------------------------------------------------------------------------------

SDMTrellisBlockOutputVulkan *allocateSDMTrellisVulkanBlockOutput(const SDMTrellisBlockDataVulkan *pBlock)
{
	if(!isSDMTrellisVulkanAvailable())
	{
		return nullptr;
	}
	std::unique_ptr<SDMTrellisBlockOutputVulkan> output(new SDMTrellisBlockOutputVulkan());
	if(!output->commands.init() || !sdmTrellisVulkanAllocateOutput(pBlock, output.get()))
	{
		return nullptr;
	}
	return output.release();
}

//-------------------------------------------------------------------------------------------

void freeSDMTrellisVulkanBlockOutput(SDMTrellisBlockOutputVulkan *pOutput)
{
	delete pOutput;
}

//-------------------------------------------------------------------------------------------

static bool sdmTrellisVulkanHasRoom(const SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisBlockOutputVulkan *pOutput)
{
	return pBlock->noBlocks <= pOutput->noBlocks && sdmTrellisVulkanWordsPerBlock(pBlock) <= pOutput->wordsPerBlock;
}

//-------------------------------------------------------------------------------------------

bool reallocIfRequiredSDMTrellisVulkanBlockOutput(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput)
{
	if(pBlock == nullptr || pOutput == nullptr)
	{
		return false;
	}
	return sdmTrellisVulkanHasRoom(pBlock, pOutput) || sdmTrellisVulkanAllocateOutput(pBlock, pOutput);
}

//-------------------------------------------------------------------------------------------
// Running the shaders
//-------------------------------------------------------------------------------------------
// true if the first noBlocks blocks are set up and lie within the input.

static bool sdmTrellisVulkanCheckBlocks(const SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput, int noBlocks)
{
	if(pBlock == nullptr || pInput == nullptr || noBlocks < 1 || noBlocks > pBlock->noBlocks || noBlocks > c_SDMTrellisVulkanMaxNoBlocks)
	{
		return false;
	}
	for(int i = 0; i < noBlocks; i++)
	{
		const SDMTrellisBlockVulkan& block = pBlock->block[i];
		if(block.start < 0 || block.to <= block.start || static_cast<size_t>(block.to) > pInput->noSamples)
		{
			return false;
		}
		if(i > 0 && block.start < pBlock->block[i - 1].start)
		{
			return false;
		}
	}
	return true;
}

//-------------------------------------------------------------------------------------------

static SDMTrellisVulkanSumParams sdmTrellisVulkanSumParams(const SDMTrellisBlockDataVulkan *pBlock, int noBlocks)
{
	SDMTrellisVulkanSumParams params;
	const double invariant = fmod(sdmTrellisVulkanIntegratorInvariant(&pBlock->trellis), 2.0);
	params.integrator = static_cast<int64_t>(llrint(ldexp(invariant, 61))) * 2;
	params.gain = pBlock->trellis.gain;
	params.noBlocks = noBlocks;
	return params;
}

//-------------------------------------------------------------------------------------------

static void sdmTrellisVulkanRecordSums(VkCommandBuffer commands, const SDMVulkanBlockData *block, const SDMTrellisInputVulkan *pInput,
	const SDMTrellisVulkanSumParams& params)
{
	sdmTrellisVulkanDispatch(commands, g_sdmSums, { block->device.buffer, pInput->buffer.buffer }, &params, sizeof(params), params.noBlocks);
}

//-------------------------------------------------------------------------------------------
// The trellis. Work that keeps the GPU busy for long stalls the display and is in the end stopped
// by the driver, so the steps are divided into segments of at most about 30ms each. The speed of the
// GPU used for that is a low one: about 1us per step when there are few blocks, and 250 (16 paths)
// or 100 (32 paths) million steps per second when there are many.
//-------------------------------------------------------------------------------------------

static std::atomic<int> g_sdmTrellisVulkanSegmentSteps(0);

static int sdmTrellisVulkanSegmentSteps(int noBlocks, SDMTrellisVulkanPaths paths)
{
	const int noSteps = g_sdmTrellisVulkanSegmentSteps;
	if(noSteps > 0)
	{
		return noSteps;
	}
	const double c_segmentTime = 0.030;
	const double stepTime = (std::max)(1.0e-6, static_cast<double>(noBlocks) / ((paths == e_sdmVulkanPathsLow) ? 250.0e6 : 100.0e6));
	return (std::max)(static_cast<int>(c_segmentTime / stepTime) & ~31, 32);
}

//-------------------------------------------------------------------------------------------

static SDMTrellisVulkanStepParams sdmTrellisVulkanStepParams(const SDMTrellisDataVulkan *pTrellis)
{
	SDMTrellisVulkanStepParams params;
	memcpy(params.a, pTrellis->filterA, sizeof(params.a));
	memcpy(params.g, pTrellis->filterG, sizeof(params.g));
	return params;
}

//-------------------------------------------------------------------------------------------

bool runSDMTrellisVulkan(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput,
	SDMTrellisBlockOutputVulkan *pOutput, int noBlocks, SDMTrellisVulkanPaths paths, const volatile bool *pIsRunning)
{
	SDMVulkanBlockData *block = sdmTrellisVulkanBlock(pBlock);
	if(block == nullptr || pOutput == nullptr || (paths != e_sdmVulkanPathsLow && paths != e_sdmVulkanPathsHigh))
	{
		return false;
	}
	if(!sdmTrellisVulkanCheckBlocks(pBlock, pInput, noBlocks) || !sdmTrellisVulkanHasRoom(pBlock, pOutput))
	{
		return false;
	}
	const int order = pBlock->trellis.order;
	if(order < c_minSDMTrellisVulkanOrder || order > c_maxSDMTrellisVulkanOrder || pBlock->trellis.noCandidates < 1)
	{
		return false;
	}
	const OmegaVulkanPipeline *pipeline = sdmTrellisVulkanRunPipeline(paths, order);
	if(pipeline == nullptr)
	{
		return false;
	}

	int maxSteps = 0;
	for(int i = 0; i < noBlocks; i++)
	{
		maxSteps = (std::max)(maxSteps, pBlock->block[i].to - pBlock->block[i].start);
	}
	const int blocksPerGroup = 32 / static_cast<int>(paths);

	SDMTrellisVulkanRunParams params;
	params.sum = sdmTrellisVulkanSumParams(pBlock, noBlocks);
	params.step = sdmTrellisVulkanStepParams(&pBlock->trellis);
	params.segmentSteps = sdmTrellisVulkanSegmentSteps(noBlocks, paths);
	params.wordsPerBlock = pOutput->wordsPerBlock;
	params.unused = 0;
	pOutput->times.sums = 0.0;
	pOutput->times.trellis = 0.0;

	SDMVulkanCommands& queue = pOutput->commands;
	bool isStopped = false;
	VkCommandBuffer commands = queue.begin(&pOutput->times.sums);
	bool res = (commands != VK_NULL_HANDLE);
	if(res)
	{
		block->toDevice(commands);
		sdmTrellisVulkanRecordSums(commands, block, pInput, params.sum);
		res = (queue.submit() != 0);
	}
	for(int64_t start = 0; res && start < maxSteps; start += params.segmentSteps)
	{
		// First wait and then look at the flag, so that no more than two segments run after a stop.
		res = queue.waitForRoom();
		isStopped = (pIsRunning != nullptr && !*pIsRunning);
		commands = (res && !isStopped) ? queue.begin(&pOutput->times.trellis) : VK_NULL_HANDLE;
		if(commands == VK_NULL_HANDLE)
		{
			res = false;
			break;
		}
		params.segmentStart = static_cast<int>(start);
		sdmTrellisVulkanDispatch(commands, *pipeline, { block->device.buffer, pInput->buffer.buffer, pOutput->bits.buffer, pOutput->saved.buffer },
			&params, sizeof(params), (noBlocks + blocksPerGroup - 1) / blocksPerGroup);
		res = (queue.submit() != 0);
	}
	if(res)
	{
		commands = queue.begin();
		res = (commands != VK_NULL_HANDLE);
	}
	if(res)
	{
		block->toHost(commands, pBlock->lastTrellis);
		block->toHost(commands, pBlock->partialSum);
		res = (queue.submit() != 0);
	}
	res = queue.finish() && res;
	res = sdmTrellisVulkanWaitForInput(pInput) && res;
	if(res)
	{
		memcpy(&pBlock->lastTrellis, block->fromDevice(pBlock->lastTrellis), sizeof(pBlock->lastTrellis));
		memcpy(pBlock->partialSum, block->fromDevice(pBlock->partialSum), sizeof(pBlock->partialSum));
		memcpy(&pBlock->trellis, &pBlock->lastTrellis, sizeof(SDMTrellisDataVulkan));
	}
	else if(!isStopped)
	{
		fprintf(stderr, "SDMTrellisVulkan: the trellis failed\n");
	}
	return res;
}

//-------------------------------------------------------------------------------------------
// true if the blocks have room in the output and lie as the splices need them.

static bool sdmTrellisVulkanCheckOutput(const SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisBlockOutputVulkan *pOutput, int noBlocks)
{
	if(pOutput == nullptr || noBlocks < 1 || noBlocks > pBlock->noBlocks || pBlock->noBlocks > c_SDMTrellisVulkanMaxNoBlocks)
	{
		return false;
	}
	for(int i = 0; i < noBlocks; i++)
	{
		if(pBlock->block[i].start < 0 || pBlock->block[i].to <= pBlock->block[i].start)
		{
			return false;
		}
	}
	return sdmTrellisVulkanHasRoom(pBlock, pOutput);
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisVulkanFindSplices(SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput, int noBlocks)
{
	SDMVulkanBlockData *block = sdmTrellisVulkanBlock(pBlock);
	if(block == nullptr || !sdmTrellisVulkanCheckOutput(pBlock, pOutput, noBlocks))
	{
		return false;
	}
	if(noBlocks < 2)
	{
		return true;
	}
	for(int i = 1; i < noBlocks; i++)
	{
		// Both blocks must hold the whole overlap.
		const int from = pBlock->block[i - 1].to - pBlock->overlay;
		if(pBlock->overlay < 1 || from < pBlock->block[i - 1].start || from < pBlock->block[i].start || pBlock->block[i].to < pBlock->block[i - 1].to)
		{
			return false;
		}
	}
	const int noSplices = noBlocks - 1;
	const int wordsPerBlock = pOutput->wordsPerBlock;
	pOutput->times.splices = 0.0;
	VkCommandBuffer commands = pOutput->commands.begin(&pOutput->times.splices);
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	block->toDevice(commands);
	sdmTrellisVulkanDispatch(commands, g_sdmSplices, { block->device.buffer, pOutput->bits.buffer }, &wordsPerBlock, sizeof(wordsPerBlock), noSplices);
	block->toHost(commands, pBlock->block);
	if(!pOutput->commands.submit() || !pOutput->commands.finish())
	{
		return false;
	}
	memcpy(pBlock->block, block->fromDevice(pBlock->block), noSplices * sizeof(SDMTrellisBlockVulkan));
	return true;
}

//-------------------------------------------------------------------------------------------
// Packs into pOutput->packedHost.

static bool sdmTrellisVulkanRunPack(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput, int noOutBytes, bool isLSB)
{
	SDMVulkanBlockData *block = sdmTrellisVulkanBlock(pBlock);
	if(block == nullptr || noOutBytes < 1 || noOutBytes > ((std::numeric_limits<int>::max)() >> 3) - 4 ||
		!sdmTrellisVulkanCheckOutput(pBlock, pOutput, pBlock->noBlocks))
	{
		return false;
	}
	for(int i = 1; i < pBlock->noBlocks; i++)
	{
		// The splice must lie in both blocks, and after the splice before it.
		const int splice = pBlock->block[i - 1].splice;
		const int before = (i > 1) ? pBlock->block[i - 2].splice : 0;
		if(splice < before || splice < pBlock->block[i].start || splice > pBlock->block[i - 1].to || splice > pBlock->block[i].to)
		{
			return false;
		}
	}
	if(pBlock->block[0].start != 0)
	{
		return false;
	}
	SDMTrellisVulkanPackParams params;
	params.noBlocks = pBlock->noBlocks;
	params.wordsPerBlock = pOutput->wordsPerBlock;
	params.isLSB = (isLSB) ? 1 : 0;
	params.noWords = (noOutBytes + 3) >> 2;
	const int c_rowGroups = 256;
	const int noGroups = (params.noWords + 255) / 256;
	const size_t size = static_cast<size_t>(params.noWords) * sizeof(uint32_t);
	if(pOutput->packedHost.size < size)
	{
		omegaVulkanFree(&pOutput->packed);
		omegaVulkanFree(&pOutput->packedHost);
		if(!omegaVulkanAllocate(size, e_vulkanDevice, &pOutput->packed) || !omegaVulkanAllocate(size, e_vulkanReadback, &pOutput->packedHost))
		{
			return false;
		}
	}
	pOutput->times.pack = 0.0;
	VkCommandBuffer commands = pOutput->commands.begin(&pOutput->times.pack);
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	block->toDevice(commands);
	sdmTrellisVulkanDispatch(commands, g_sdmPack, { block->device.buffer, pOutput->bits.buffer, pOutput->packed.buffer }, &params, sizeof(params),
		(std::min)(noGroups, c_rowGroups), (noGroups + c_rowGroups - 1) / c_rowGroups);
	sdmTrellisVulkanCopyToHost(commands, pOutput->packed.buffer, pOutput->packedHost.buffer, 0, size);
	return pOutput->commands.submit() != 0 && pOutput->commands.finish();
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisVulkanPack(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput, uint8_t *out, int noOutBytes, bool isLSB)
{
	if(out == nullptr || !sdmTrellisVulkanRunPack(pBlock, pOutput, noOutBytes, isLSB))
	{
		return false;
	}
	memcpy(out, pOutput->packedHost.host, noOutBytes);
	return true;
}

//-------------------------------------------------------------------------------------------

bool sdmTrellisVulkanPackByBlock(const SDMTrellisBlockDataVulkan *pBlock, SDMTrellisBlockOutputVulkan *pOutput, int noDSDBytes, bool isLSB,
	const std::vector<uint8_t *>& outBlocks, int blkSize, uint8_t *cpuOutput)
{
	if(blkSize < 1 || !sdmTrellisVulkanRunPack(pBlock, pOutput, noDSDBytes, isLSB))
	{
		return false;
	}
	const uint8_t *packed = static_cast<const uint8_t *>(pOutput->packedHost.host);
	if(cpuOutput != nullptr)
	{
		memcpy(cpuOutput, packed, noDSDBytes);
	}
	int64_t pos = 0;
	for(size_t idx = 0; idx < outBlocks.size() && pos < noDSDBytes; idx++, pos += blkSize)
	{
		memcpy(outBlocks[idx], packed + pos, static_cast<size_t>((std::min)(static_cast<int64_t>(blkSize), noDSDBytes - pos)));
	}
	return true;
}

//-------------------------------------------------------------------------------------------
// Unit test API
//-------------------------------------------------------------------------------------------

// Buffers for one use.
struct SDMVulkanTestBuffer : public OmegaVulkanBuffer
{
	SDMVulkanTestBuffer(size_t noBytes, OmegaVulkanMemory type) { omegaVulkanAllocate(noBytes, type, this); }
	~SDMVulkanTestBuffer() { omegaVulkanFree(this); }
	SDMVulkanTestBuffer(const SDMVulkanTestBuffer&) = delete;
	SDMVulkanTestBuffer& operator=(const SDMVulkanTestBuffer&) = delete;
};

//-------------------------------------------------------------------------------------------

std::vector<uint32_t> testSDMTrellisVulkanOutputWords(const SDMTrellisBlockOutputVulkan *pOutput, int *pWordsPerBlock)
{
	std::vector<uint32_t> words;
	SDMVulkanTestBuffer host(static_cast<size_t>(pOutput->bits.size), e_vulkanReadback);
	VkCommandBuffer commands = (host.host != nullptr) ? pOutput->commands.begin() : VK_NULL_HANDLE;
	if(commands != VK_NULL_HANDLE)
	{
		sdmTrellisVulkanCopyToHost(commands, pOutput->bits.buffer, host.buffer, 0, static_cast<size_t>(host.size));
		if(pOutput->commands.submit() && pOutput->commands.finish())
		{
			const uint32_t *p = static_cast<const uint32_t *>(host.host);
			words.assign(p, p + (static_cast<size_t>(pOutput->noBlocks) * pOutput->wordsPerBlock));
			*pWordsPerBlock = pOutput->wordsPerBlock;
		}
	}
	return words;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisVulkanSetOutputWords(SDMTrellisBlockOutputVulkan *pOutput, const std::vector<uint32_t>& words)
{
	SDMVulkanTestBuffer host(static_cast<size_t>(pOutput->bits.size), e_vulkanUpload);
	if(host.host == nullptr || (words.size() * sizeof(uint32_t)) != host.size)
	{
		return false;
	}
	memcpy(host.host, words.data(), words.size() * sizeof(uint32_t));
	VkCommandBuffer commands = pOutput->commands.begin();
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	const VkBufferCopy copy{ 0, 0, host.size };
	vkCmdCopyBuffer(commands, host.buffer, pOutput->bits.buffer, 1, &copy);
	return pOutput->commands.submit() != 0 && pOutput->commands.finish();
}

//-------------------------------------------------------------------------------------------

void testSDMTrellisVulkanSetSegmentSteps(int noSteps)
{
	g_sdmTrellisVulkanSegmentSteps = noSteps;
}

//-------------------------------------------------------------------------------------------

SDMTrellisVulkanTimes testSDMTrellisVulkanTimes(const SDMTrellisBlockOutputVulkan *pOutput)
{
	return pOutput->times;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisVulkanStep(SDMTrellisVulkanTestFunction function, SDMTrellisVulkanPaths paths,
	const SDMTrellisDataVulkan *pTrellis, const SDMTrellisVulkanTestCase *cases, SDMTrellisVulkanTestResult *results, int noCases)
{
	if(!isSDMTrellisVulkanAvailable() || noCases < 1)
	{
		return false;
	}
	SDMTrellisVulkanTestParams params;
	params.step = sdmTrellisVulkanStepParams(pTrellis);
	params.noCases = noCases;
	const OmegaVulkanPipeline *pipeline = sdmTrellisVulkanPipeline("sdmTestStep.comp", 2, sizeof(params),
		{ static_cast<int32_t>(paths), pTrellis->order, static_cast<int32_t>(function) });
	SDMVulkanTestBuffer in(noCases * sizeof(SDMTrellisVulkanTestCase), e_vulkanUpload);
	SDMVulkanTestBuffer out(noCases * sizeof(SDMTrellisVulkanTestResult), e_vulkanDevice);
	SDMVulkanTestBuffer host(noCases * sizeof(SDMTrellisVulkanTestResult), e_vulkanReadback);
	SDMVulkanCommands queue;
	if(pipeline == nullptr || in.host == nullptr || out.buffer == VK_NULL_HANDLE || host.host == nullptr || !queue.init())
	{
		return false;
	}
	memcpy(in.host, cases, noCases * sizeof(SDMTrellisVulkanTestCase));
	VkCommandBuffer commands = queue.begin();
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	vkCmdFillBuffer(commands, out.buffer, 0, VK_WHOLE_SIZE, 0);
	omegaVulkanBarrier(commands);
	sdmTrellisVulkanDispatch(commands, *pipeline, { in.buffer, out.buffer }, &params, sizeof(params), (std::min)(noCases, 16));
	sdmTrellisVulkanCopyToHost(commands, out.buffer, host.buffer, 0, static_cast<size_t>(host.size));
	if(!queue.submit() || !queue.finish())
	{
		return false;
	}
	memcpy(results, host.host, noCases * sizeof(SDMTrellisVulkanTestResult));
	return true;
}

//-------------------------------------------------------------------------------------------

static bool sdmTrellisVulkanTestSums(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput, int noBlocks, float *integrator)
{
	SDMVulkanBlockData *block = sdmTrellisVulkanBlock(pBlock);
	if(block == nullptr || !sdmTrellisVulkanCheckBlocks(pBlock, pInput, noBlocks))
	{
		return false;
	}
	const SDMTrellisVulkanSumParams params = sdmTrellisVulkanSumParams(pBlock, noBlocks);
	const OmegaVulkanPipeline *pipeline = sdmTrellisVulkanPipeline("sdmTestFirstIntegrator.comp", 2, sizeof(params), {});
	SDMVulkanTestBuffer out(noBlocks * sizeof(float), e_vulkanDevice);
	SDMVulkanTestBuffer host(noBlocks * sizeof(float), e_vulkanReadback);
	SDMVulkanCommands queue;
	if(pipeline == nullptr || out.buffer == VK_NULL_HANDLE || host.host == nullptr || !queue.init())
	{
		return false;
	}
	VkCommandBuffer commands = queue.begin();
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	block->toDevice(commands);
	sdmTrellisVulkanRecordSums(commands, block, pInput, params);
	omegaVulkanBarrier(commands);
	sdmTrellisVulkanDispatch(commands, *pipeline, { block->device.buffer, out.buffer }, &params, sizeof(params), noBlocks);
	block->toHost(commands, pBlock->partialSum);
	sdmTrellisVulkanCopyToHost(commands, out.buffer, host.buffer, 0, static_cast<size_t>(host.size));
	if(!queue.submit() || !queue.finish())
	{
		return false;
	}
	memcpy(pBlock->partialSum, block->fromDevice(pBlock->partialSum), sizeof(pBlock->partialSum));
	if(integrator != nullptr)
	{
		memcpy(integrator, host.host, noBlocks * sizeof(float));
	}
	return true;
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisVulkanPartialSums(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput, int noBlocks)
{
	return sdmTrellisVulkanTestSums(pBlock, pInput, noBlocks, nullptr);
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisVulkanFirstIntegrator(SDMTrellisBlockDataVulkan *pBlock, const SDMTrellisInputVulkan *pInput, int noBlocks, float *integrator)
{
	return (integrator != nullptr) && sdmTrellisVulkanTestSums(pBlock, pInput, noBlocks, integrator);
}

//-------------------------------------------------------------------------------------------

bool testSDMTrellisVulkanSpliceFilter(const SDMTrellisSpliceFilterVulkan *filter, const float *x, int noSignals, int noSamples, float *z, float *energy)
{
	if(!isSDMTrellisVulkanAvailable())
	{
		return false;
	}
	const int params[2] = { noSignals, noSamples };
	const size_t size = static_cast<size_t>(noSignals) * noSamples * sizeof(float);
	const size_t stateSize = static_cast<size_t>(noSignals) * 8 * sizeof(float);
	const OmegaVulkanPipeline *pipeline = sdmTrellisVulkanPipeline("sdmTestSpliceFilter.comp", 4, sizeof(params), {});
	SDMVulkanTestBuffer f(sizeof(*filter), e_vulkanUpload), in(size, e_vulkanUpload), states(stateSize, e_vulkanReadback), out(size, e_vulkanReadback);
	SDMVulkanCommands queue;
	if(pipeline == nullptr || f.host == nullptr || in.host == nullptr || states.host == nullptr || out.host == nullptr || !queue.init())
	{
		return false;
	}
	memcpy(f.host, filter, sizeof(*filter));
	memcpy(in.host, x, size);
	VkCommandBuffer commands = queue.begin();
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	sdmTrellisVulkanDispatch(commands, *pipeline, { f.buffer, in.buffer, states.buffer, out.buffer }, params, sizeof(params), (noSignals + 31) / 32);
	VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
	mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
	mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
	if(!queue.submit() || !queue.finish())
	{
		return false;
	}
	memcpy(z, states.host, stateSize);
	memcpy(energy, out.host, size);
	return true;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
