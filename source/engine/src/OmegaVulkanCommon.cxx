//-------------------------------------------------------------------------------------------
// OmegaVulkanCommon.cxx: see OmegaVulkanCommon.h.
//-------------------------------------------------------------------------------------------
#include "engine/inc/OmegaVulkanShaders.h"

#if defined(OMEGA_VULKAN)

#include "engine/inc/OmegaVulkanCommon.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include <mutex>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------
// The device. Made once and never released: it lives as long as the process.
//-------------------------------------------------------------------------------------------

static OmegaVulkan g_vulkan;
static bool g_isVulkan = false;
static std::once_flag g_vulkanOnce;
static VkSemaphore g_vulkanDone = VK_NULL_HANDLE;	// a timeline: the number of the last work done
static uint64_t g_vulkanSubmitted = 0;	// under queueMutex

//-------------------------------------------------------------------------------------------

static bool omegaVulkanHasExtension(VkPhysicalDevice device, const char *name)
{
	uint32_t count = 0;
	vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
	std::vector<VkExtensionProperties> list(count);
	vkEnumerateDeviceExtensionProperties(device, nullptr, &count, list.data());
	for(const auto& e : list)
	{
		if(!strcmp(e.extensionName, name))
		{
			return true;
		}
	}
	return false;
}

//-------------------------------------------------------------------------------------------
// The queue family for the work: compute without graphics if there is one, so that drawing the
// desktop does not hold up the music. -1: none.

static int omegaVulkanFamily(VkPhysicalDevice device)
{
	uint32_t count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
	std::vector<VkQueueFamilyProperties> list(count);
	vkGetPhysicalDeviceQueueFamilyProperties(device, &count, list.data());
	int any = -1;
	for(uint32_t i = 0; i < count; i++)
	{
		if((list[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && list[i].queueCount > 0)
		{
			if(!(list[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
			{
				return static_cast<int>(i);
			}
			if(any < 0)
			{
				any = static_cast<int>(i);
			}
		}
	}
	return any;
}

//-------------------------------------------------------------------------------------------
// Can this device do all that the engine's shaders need? The reason if not, or NULL.

static const char *omegaVulkanMisses(VkPhysicalDevice device)
{
	VkPhysicalDeviceProperties p;
	vkGetPhysicalDeviceProperties(device, &p);
	if(p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
	{
		return "it is a software driver";
	}
	if(p.apiVersion < VK_API_VERSION_1_3)
	{
		return "no Vulkan 1.3";
	}
	if(!omegaVulkanHasExtension(device, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME))
	{
		return "no push descriptors";
	}
	if(omegaVulkanFamily(device) < 0)
	{
		return "no compute queue";
	}
	VkPhysicalDeviceVulkan13Properties p13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES };
	VkPhysicalDeviceVulkan12Properties p12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES, &p13 };
	VkPhysicalDeviceVulkan11Properties p11{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES, &p12 };
	VkPhysicalDeviceProperties2 p2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &p11 };
	vkGetPhysicalDeviceProperties2(device, &p2);
	VkPhysicalDeviceVulkan13Features f13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	VkPhysicalDeviceVulkan12Features f12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13 };
	VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
	vkGetPhysicalDeviceFeatures2(device, &f2);
	const VkSubgroupFeatureFlags c_ops = VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_ARITHMETIC_BIT
		| VK_SUBGROUP_FEATURE_BALLOT_BIT | VK_SUBGROUP_FEATURE_SHUFFLE_BIT;
	const bool canForce32 = f13.subgroupSizeControl && p13.minSubgroupSize <= 32 && p13.maxSubgroupSize >= 32
		&& (p13.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT);
	// MoltenVK, for testing on a Mac: the size cannot be forced, but Apple's GPUs use 32.
	const bool isAlways32 = (p12.driverID == VK_DRIVER_ID_MOLTENVK && p11.subgroupSize == 32);
	if((!canForce32 && !isAlways32) || !f13.subgroupSizeControl || !f13.computeFullSubgroups
		|| !(p11.subgroupSupportedStages & VK_SHADER_STAGE_COMPUTE_BIT)
		|| (p11.subgroupSupportedOperations & c_ops) != c_ops)
	{
		return "no subgroups of 32";
	}
	if(!f2.features.shaderInt64 || !f12.timelineSemaphore)
	{
		return "no 64-bit integers or timeline semaphores";
	}
	return nullptr;
}

//-------------------------------------------------------------------------------------------
// How many subgroups of 32 the GPU runs at a time. NVIDIA tells it, and AMD tells the number of compute
// units, each good for about 32.

static int omegaVulkanNoSubgroups(VkPhysicalDevice device)
{
	VkPhysicalDeviceProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
	uint32_t number = 0;
	if(omegaVulkanHasExtension(device, VK_NV_SHADER_SM_BUILTINS_EXTENSION_NAME))
	{
		VkPhysicalDeviceShaderSMBuiltinsPropertiesNV sm{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SM_BUILTINS_PROPERTIES_NV };
		p.pNext = &sm;
		vkGetPhysicalDeviceProperties2(device, &p);
		number = sm.shaderSMCount * sm.shaderWarpsPerSM;
	}
	else if(omegaVulkanHasExtension(device, VK_AMD_SHADER_CORE_PROPERTIES_EXTENSION_NAME))
	{
		VkPhysicalDeviceShaderCorePropertiesAMD core{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CORE_PROPERTIES_AMD };
		p.pNext = &core;
		vkGetPhysicalDeviceProperties2(device, &p);
		number = core.shaderEngineCount * core.shaderArraysPerEngineCount * core.computeUnitsPerShaderArray * 32;
	}
	return (number > 0) ? static_cast<int>(number) : 256;
}

//-------------------------------------------------------------------------------------------
// What not every GPU has: hasSmallInts and hasTimestamps, and the features for vkCreateDevice.

static void omegaVulkanOptional(VkPhysicalDeviceVulkan12Features *f12, VkPhysicalDeviceFeatures2 *f2)
{
	VkPhysicalDeviceVulkan12Features has12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	VkPhysicalDeviceFeatures2 has{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &has12 };
	vkGetPhysicalDeviceFeatures2(g_vulkan.physicalDevice, &has);
	g_vulkan.hasSmallInts = has12.shaderInt8 && has.features.shaderInt16;
	f12->shaderInt8 = (g_vulkan.hasSmallInts) ? VK_TRUE : VK_FALSE;
	f2->features.shaderInt16 = f12->shaderInt8;

	uint32_t count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(g_vulkan.physicalDevice, &count, nullptr);
	std::vector<VkQueueFamilyProperties> list(count);
	vkGetPhysicalDeviceQueueFamilyProperties(g_vulkan.physicalDevice, &count, list.data());
	g_vulkan.hasTimestamps = list[g_vulkan.family].timestampValidBits > 0;
	g_vulkan.noSubgroups = omegaVulkanNoSubgroups(g_vulkan.physicalDevice);
}

//-------------------------------------------------------------------------------------------

static bool omegaVulkanBuild()
{
	if(volkInitialize() != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: there is no Vulkan on this computer\n");
		return false;
	}
	if(volkGetInstanceVersion() < VK_API_VERSION_1_3)
	{
		fprintf(stderr, "OmegaVulkan: the Vulkan loader is older than 1.3\n");
		return false;
	}

	VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
	app.pApplicationName = "BlackOmega";
	app.apiVersion = VK_API_VERSION_1_3;
	VkInstanceCreateInfo ii{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	ii.pApplicationInfo = &app;
	std::vector<const char *> names;
	uint32_t count = 0;
	vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
	std::vector<VkExtensionProperties> list(count);
	vkEnumerateInstanceExtensionProperties(nullptr, &count, list.data());
	for(const auto& e : list)
	{
		if(!strcmp(e.extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
		{
			names.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
			ii.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
		}
	}
	ii.enabledExtensionCount = static_cast<uint32_t>(names.size());
	ii.ppEnabledExtensionNames = names.data();
	if(vkCreateInstance(&ii, nullptr, &g_vulkan.instance) != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: no instance\n");
		return false;
	}
	volkLoadInstanceOnly(g_vulkan.instance);

	// The best device: discrete before integrated before anything else.
	count = 0;
	vkEnumeratePhysicalDevices(g_vulkan.instance, &count, nullptr);
	std::vector<VkPhysicalDevice> devices(count);
	vkEnumeratePhysicalDevices(g_vulkan.instance, &count, devices.data());
	int best = 0;
	for(VkPhysicalDevice device : devices)
	{
		VkPhysicalDeviceProperties p;
		vkGetPhysicalDeviceProperties(device, &p);
		const char *reason = omegaVulkanMisses(device);
		if(reason != nullptr)
		{
			fprintf(stderr, "OmegaVulkan: %s is not used: %s\n", p.deviceName, reason);
			continue;
		}
		const int rank = (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 3
			: ((p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) ? 2 : 1);
		if(rank > best)
		{
			best = rank;
			g_vulkan.physicalDevice = device;
			g_vulkan.properties = p;
		}
	}
	if(!best)
	{
		fprintf(stderr, "OmegaVulkan: no suitable GPU\n");
		return false;
	}
	vkGetPhysicalDeviceMemoryProperties(g_vulkan.physicalDevice, &g_vulkan.memory);
	VkPhysicalDeviceVulkan13Properties p13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES };
	VkPhysicalDeviceVulkan11Properties p11{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES, &p13 };
	VkPhysicalDeviceProperties2 p2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &p11 };
	vkGetPhysicalDeviceProperties2(g_vulkan.physicalDevice, &p2);
	g_vulkan.canForceSubgroupSize = (p13.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0;
	g_vulkan.maxAllocation = p11.maxMemoryAllocationSize;
	if(g_vulkan.maxAllocation > g_vulkan.properties.limits.maxStorageBufferRange)
	{
		g_vulkan.maxAllocation = g_vulkan.properties.limits.maxStorageBufferRange;
	}

	g_vulkan.family = static_cast<uint32_t>(omegaVulkanFamily(g_vulkan.physicalDevice));
	const float priority = 1.0f;
	VkDeviceQueueCreateInfo qi{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	qi.queueFamilyIndex = g_vulkan.family;
	qi.queueCount = 1;
	qi.pQueuePriorities = &priority;
	names.assign(1, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
	if(omegaVulkanHasExtension(g_vulkan.physicalDevice, "VK_KHR_portability_subset"))
	{
		names.push_back("VK_KHR_portability_subset");
	}
	VkPhysicalDeviceVulkan13Features f13{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	f13.subgroupSizeControl = VK_TRUE;
	f13.computeFullSubgroups = VK_TRUE;
	VkPhysicalDeviceVulkan12Features f12{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13 };
	f12.timelineSemaphore = VK_TRUE;
	VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
	f2.features.shaderInt64 = VK_TRUE;
	omegaVulkanOptional(&f12, &f2);
	VkDeviceCreateInfo di{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2 };
	di.queueCreateInfoCount = 1;
	di.pQueueCreateInfos = &qi;
	di.enabledExtensionCount = static_cast<uint32_t>(names.size());
	di.ppEnabledExtensionNames = names.data();
	if(vkCreateDevice(g_vulkan.physicalDevice, &di, nullptr, &g_vulkan.device) != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: no device\n");
		return false;
	}
	volkLoadDevice(g_vulkan.device);
	vkGetDeviceQueue(g_vulkan.device, g_vulkan.family, 0, &g_vulkan.queue);

	VkSemaphoreTypeCreateInfo st{ VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO };
	st.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
	VkSemaphoreCreateInfo si{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &st };
	VkCommandPoolCreateInfo ci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	ci.queueFamilyIndex = g_vulkan.family;
	VkFenceCreateInfo fi{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	if(vkCreateSemaphore(g_vulkan.device, &si, nullptr, &g_vulkanDone) != VK_SUCCESS
		|| vkCreateCommandPool(g_vulkan.device, &ci, nullptr, &g_vulkan.fftPool) != VK_SUCCESS
		|| vkCreateFence(g_vulkan.device, &fi, nullptr, &g_vulkan.fftFence) != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: no semaphore, command pool or fence\n");
		return false;
	}
	return omegaVulkanLoadShaders(&g_vulkan);
}

//-------------------------------------------------------------------------------------------

OmegaVulkan *omegaVulkan()
{
	std::call_once(g_vulkanOnce, []() { g_isVulkan = omegaVulkanBuild(); });
	return (g_isVulkan) ? &g_vulkan : nullptr;
}

//-------------------------------------------------------------------------------------------
// Work
//-------------------------------------------------------------------------------------------

uint64_t omegaVulkanSubmit(VkCommandBuffer commands)
{
	std::lock_guard<std::mutex> lock(g_vulkan.queueMutex);
	const uint64_t number = g_vulkanSubmitted + 1;
	VkTimelineSemaphoreSubmitInfo ti{ VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO };
	ti.signalSemaphoreValueCount = 1;
	ti.pSignalSemaphoreValues = &number;
	VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO, &ti };
	si.commandBufferCount = 1;
	si.pCommandBuffers = &commands;
	si.signalSemaphoreCount = 1;
	si.pSignalSemaphores = &g_vulkanDone;
	const VkResult res = vkQueueSubmit(g_vulkan.queue, 1, &si, VK_NULL_HANDLE);
	if(res != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: submit failed (%d)\n", static_cast<int>(res));
		return 0;
	}
	g_vulkanSubmitted = number;
	return number;
}

//-------------------------------------------------------------------------------------------

bool omegaVulkanWait(uint64_t number)
{
	VkSemaphoreWaitInfo wi{ VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
	wi.semaphoreCount = 1;
	wi.pSemaphores = &g_vulkanDone;
	wi.pValues = &number;
	// 10 s: no work of the engine takes long, so then the GPU hangs.
	const VkResult res = vkWaitSemaphores(g_vulkan.device, &wi, 10000000000ull);
	if(res != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: waiting for the GPU failed (%d)\n", static_cast<int>(res));
	}
	return (res == VK_SUCCESS);
}

//-------------------------------------------------------------------------------------------

void omegaVulkanBarrier(VkCommandBuffer commands)
{
	const VkPipelineStageFlags c_stages = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
	mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
	mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
	vkCmdPipelineBarrier(commands, c_stages, c_stages, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

//-------------------------------------------------------------------------------------------
// Memory
//-------------------------------------------------------------------------------------------

static int omegaVulkanMemoryType(uint32_t allowed, VkMemoryPropertyFlags flags)
{
	for(uint32_t i = 0; i < g_vulkan.memory.memoryTypeCount; i++)
	{
		if((allowed & (1u << i)) && (g_vulkan.memory.memoryTypes[i].propertyFlags & flags) == flags)
		{
			return static_cast<int>(i);
		}
	}
	return -1;
}

//-------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------
// Host-visible buffers are recycled. The driver keeps a little system memory of every
// host-visible allocation it is handed back, so asking for and freeing the same sizes over
// and over makes that retention grow (FIRConvolutionAddOverlapVulkan.freesItsMemory). Handing
// the buffers out again removes the churn. Keyed on size; only buffers the CPU has mapped.
//-------------------------------------------------------------------------------------------

static std::mutex g_hostBufferMutex;
static std::vector<OmegaVulkanBuffer> g_hostBufferCache;
static const size_t c_hostBufferCacheMax = 256;

// Give a cached buffer back to the driver for real: it is mapped, so unmap it first.
static void omegaVulkanHostCacheDrop(OmegaVulkanBuffer *buffer)
{
	if(buffer->host != nullptr)
	{
		vkUnmapMemory(g_vulkan.device, buffer->memory);
	}
	if(buffer->buffer != VK_NULL_HANDLE)
	{
		vkDestroyBuffer(g_vulkan.device, buffer->buffer, nullptr);
	}
	if(buffer->memory != VK_NULL_HANDLE)
	{
		vkFreeMemory(g_vulkan.device, buffer->memory, nullptr);
	}
}

//-------------------------------------------------------------------------------------------

bool omegaVulkanAllocate(size_t noBytes, OmegaVulkanMemory type, OmegaVulkanBuffer *buffer)
{
	const VkMemoryPropertyFlags c_host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VkDevice device = g_vulkan.device;

	*buffer = OmegaVulkanBuffer();
	if(!noBytes || noBytes > g_vulkan.maxAllocation)
	{
		fprintf(stderr, "OmegaVulkan: a buffer of %.0f MB is not possible\n", static_cast<double>(noBytes) / 1048576.0);
		return false;
	}
	if(type != e_vulkanDevice)
	{
		std::lock_guard<std::mutex> lock(g_hostBufferMutex);
		for(size_t i = 0; i < g_hostBufferCache.size(); i++)
		{
			if(g_hostBufferCache[i].size == noBytes)
			{
				*buffer = g_hostBufferCache[i];
				g_hostBufferCache.erase(g_hostBufferCache.begin() + i);
				return true;
			}
		}
	}
	VkBufferCreateInfo bi{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bi.size = noBytes;
	bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if(vkCreateBuffer(device, &bi, nullptr, &buffer->buffer) != VK_SUCCESS)
	{
		*buffer = OmegaVulkanBuffer();
		return false;
	}
	VkMemoryRequirements need;
	vkGetBufferMemoryRequirements(device, buffer->buffer, &need);
	int index;
	if(type == e_vulkanDevice)
	{
		index = omegaVulkanMemoryType(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	}
	else
	{
		index = (type == e_vulkanReadback) ? omegaVulkanMemoryType(need.memoryTypeBits, c_host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) : -1;
		if(index < 0)
		{
			index = omegaVulkanMemoryType(need.memoryTypeBits, c_host);
		}
	}
	VkMemoryAllocateInfo ai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	ai.allocationSize = need.size;
	ai.memoryTypeIndex = static_cast<uint32_t>(index);
	if(index < 0 || vkAllocateMemory(device, &ai, nullptr, &buffer->memory) != VK_SUCCESS
		|| vkBindBufferMemory(device, buffer->buffer, buffer->memory, 0) != VK_SUCCESS
		|| (type != e_vulkanDevice && vkMapMemory(device, buffer->memory, 0, VK_WHOLE_SIZE, 0, &buffer->host) != VK_SUCCESS))
	{
		fprintf(stderr, "OmegaVulkan: no memory for a buffer of %.0f MB\n", static_cast<double>(noBytes) / 1048576.0);
		omegaVulkanFree(buffer);
		return false;
	}
	buffer->size = noBytes;
	return true;
}

//-------------------------------------------------------------------------------------------

void omegaVulkanFree(OmegaVulkanBuffer *buffer)
{
	if(buffer->host != nullptr)
	{
		// Host-visible: hand it back to the recycle cache, still mapped. The driver keeps
		// system memory of freed host-visible allocations anyway, so re-using them is both
		// cheaper and keeps the driver's retention from growing.
		std::lock_guard<std::mutex> lock(g_hostBufferMutex);
		if(g_hostBufferCache.size() >= c_hostBufferCacheMax)
		{
			omegaVulkanHostCacheDrop(&g_hostBufferCache.front());
			g_hostBufferCache.erase(g_hostBufferCache.begin());
		}
		g_hostBufferCache.push_back(*buffer);
	}
	else
	{
		if(buffer->buffer != VK_NULL_HANDLE)
		{
			vkDestroyBuffer(g_vulkan.device, buffer->buffer, nullptr);
		}
		if(buffer->memory != VK_NULL_HANDLE)
		{
			vkFreeMemory(g_vulkan.device, buffer->memory, nullptr);
		}
	}
	*buffer = OmegaVulkanBuffer();
}

//-------------------------------------------------------------------------------------------

size_t omegaVulkanMemoryBudget()
{
	VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
	VkPhysicalDeviceMemoryProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
	const bool isKnown = omegaVulkanHasExtension(g_vulkan.physicalDevice, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
	p.pNext = (isKnown) ? &budget : nullptr;
	vkGetPhysicalDeviceMemoryProperties2(g_vulkan.physicalDevice, &p);
	VkDeviceSize most = 0;
	for(uint32_t i = 0; i < p.memoryProperties.memoryHeapCount; i++)
	{
		if(p.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
		{
			most = (std::max)(most, (isKnown) ? budget.heapBudget[i] : ((p.memoryProperties.memoryHeaps[i].size / 4) * 3));
		}
	}
	return static_cast<size_t>(most);
}

//-------------------------------------------------------------------------------------------

size_t omegaVulkanMemoryUsed()
{
	size_t used = 0;
	if(omegaVulkan() != nullptr && omegaVulkanHasExtension(g_vulkan.physicalDevice, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME))
	{
		VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
		VkPhysicalDeviceMemoryProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, &budget };
		vkGetPhysicalDeviceMemoryProperties2(g_vulkan.physicalDevice, &p);
		for(uint32_t i = 0; i < p.memoryProperties.memoryHeapCount; i++)
		{
			used += static_cast<size_t>(budget.heapUsage[i]);
		}
	}
	return used;
}

//-------------------------------------------------------------------------------------------
// Pipelines
//-------------------------------------------------------------------------------------------

bool omegaVulkanMakePipeline(const char *name, int noBuffers, uint32_t noConstantBytes, uint32_t subgroupSize, OmegaVulkanPipeline *pipeline,
	const std::vector<int32_t>& constants)
{
	const QByteArray code = omegaVulkanCompile(name);
	if(code.isEmpty())
	{
		return false;
	}
	VkDevice device = g_vulkan.device;
	if(!g_vulkan.canForceSubgroupSize)
	{
		subgroupSize = 0;
	}

	std::vector<VkDescriptorSetLayoutBinding> bindings(static_cast<size_t>(noBuffers));
	for(int i = 0; i < noBuffers; i++)
	{
		bindings[i] = VkDescriptorSetLayoutBinding{ static_cast<uint32_t>(i), VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
	}
	VkDescriptorSetLayoutCreateInfo di{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	di.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
	di.bindingCount = static_cast<uint32_t>(noBuffers);
	di.pBindings = bindings.data();
	const VkPushConstantRange range{ VK_SHADER_STAGE_COMPUTE_BIT, 0, noConstantBytes };
	VkPipelineLayoutCreateInfo li{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	li.setLayoutCount = 1;
	li.pSetLayouts = &pipeline->setLayout;
	li.pushConstantRangeCount = (noConstantBytes) ? 1 : 0;
	li.pPushConstantRanges = &range;
	VkShaderModuleCreateInfo mi{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
	mi.codeSize = static_cast<size_t>(code.size());
	mi.pCode = reinterpret_cast<const uint32_t *>(code.constData());
	VkPipelineShaderStageRequiredSubgroupSizeCreateInfo ri{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO };
	ri.requiredSubgroupSize = subgroupSize;
	std::vector<VkSpecializationMapEntry> entries(constants.size());
	for(size_t i = 0; i < constants.size(); i++)
	{
		entries[i] = VkSpecializationMapEntry{ static_cast<uint32_t>(i), static_cast<uint32_t>(i * sizeof(int32_t)), sizeof(int32_t) };
	}
	const VkSpecializationInfo special{ static_cast<uint32_t>(entries.size()), entries.data(), constants.size() * sizeof(int32_t), constants.data() };
	VkShaderModule module = VK_NULL_HANDLE;
	bool res = false;

	if(vkCreateDescriptorSetLayout(device, &di, nullptr, &pipeline->setLayout) == VK_SUCCESS
		&& vkCreatePipelineLayout(device, &li, nullptr, &pipeline->layout) == VK_SUCCESS
		&& vkCreateShaderModule(device, &mi, nullptr, &module) == VK_SUCCESS)
	{
		VkComputePipelineCreateInfo pi{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		pi.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		pi.stage.pNext = (subgroupSize) ? &ri : nullptr;
		pi.stage.flags = (subgroupSize) ? VK_PIPELINE_SHADER_STAGE_CREATE_REQUIRE_FULL_SUBGROUPS_BIT : 0;
		pi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		pi.stage.module = module;
		pi.stage.pName = "main";
		pi.stage.pSpecializationInfo = (constants.empty()) ? nullptr : &special;
		pi.layout = pipeline->layout;
		res = (vkCreateComputePipelines(device, g_vulkan.pipelineCache, 1, &pi, nullptr, &pipeline->pipeline) == VK_SUCCESS);
	}
	if(module != VK_NULL_HANDLE)
	{
		vkDestroyShaderModule(device, module, nullptr);
	}
	if(!res)
	{
		fprintf(stderr, "OmegaVulkan: no pipeline for %s\n", name);
	}
	return res;
}

//-------------------------------------------------------------------------------------------

OMEGA_VULKAN_HIDDEN void omegaVulkanBind(VkCommandBuffer commands, const OmegaVulkanPipeline& pipeline, const VkBuffer *buffers, int noBuffers, const void *constants, uint32_t noConstantBytes)
{
	const int c_maxBuffers = 16;
	VkDescriptorBufferInfo info[c_maxBuffers];
	VkWriteDescriptorSet write[c_maxBuffers];
	for(int i = 0; i < noBuffers && i < c_maxBuffers; i++)
	{
		info[i] = VkDescriptorBufferInfo{ buffers[i], 0, VK_WHOLE_SIZE };
		write[i] = VkWriteDescriptorSet{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
		write[i].dstBinding = static_cast<uint32_t>(i);
		write[i].descriptorCount = 1;
		write[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		write[i].pBufferInfo = &info[i];
	}
	vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline.pipeline);
	vkCmdPushDescriptorSetKHR(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline.layout, 0, static_cast<uint32_t>(noBuffers), write);
	if(noConstantBytes)
	{
		vkCmdPushConstants(commands, pipeline.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, noConstantBytes, constants);
	}
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
